// Only this child runs as the terminal user. It has no catalog, Core or
// application descriptors. Its root is the same directory mounted at ~.
// The second directory fd is a private sibling used for atomic publication.
#include "file_home.hpp"
#include "file_channel.hpp"
#include "linux_catalog.h"
#include <algorithm>
#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/fs.h>
#include <linux/openat2.h>
#include <signal.h>
#include <sys/inotify.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>

namespace aios::files {
namespace {
constexpr auto apps="/files/.aios-apps";
constexpr auto home="/files/.aios-apps/terminal";
constexpr auto staging="/files/.aios-home-stage";
const uid_t user=gui_apps[GUI_TERMINAL].uid;

struct FD {
    int fd;
    explicit FD(int value=-1):fd(value){}
    FD(const FD&)=delete;
    FD& operator=(const FD&)=delete;
    ~FD(){if(fd>=0)close(fd);}
    int release(){int n=fd;fd=-1;return n;}
};

bool safe_dir(const char* path,uid_t owner,bool create) {
    if (create) {
        if (!mkdir(path,0700)) {
            if (chown(path,owner,owner)) return false;
        } else if (errno!=EEXIST) return false;
    }
    struct stat st{},root{};
    return !lstat("/files",&root) && !lstat(path,&st) && S_ISDIR(st.st_mode) &&
        st.st_dev==root.st_dev && st.st_uid==owner && st.st_gid==owner && (st.st_mode&07777)==0700;
}

int beneath(int dir,const string& path,int flags) {
    open_how how{};
    how.flags=O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK|flags;
    if (flags&O_CREAT) how.mode=0600;
    how.resolve=RESOLVE_BENEATH|RESOLVE_NO_SYMLINKS|RESOLVE_NO_XDEV|RESOLVE_NO_MAGICLINKS;
    return int(syscall(SYS_openat2,dir,path.c_str(),&how,sizeof how));
}

string io() {
    switch(errno){
        case EEXIST: case ENOTEMPTY:return "name_conflict";
        case ELOOP: case ENOENT: case ENOTDIR: case EXDEV:return "stale_target";
        case EACCES: case EPERM:return "denied";
        default:return file_error();
    }
}

string timestamp(const statx_timestamp& t) {
    return std::to_string(t.tv_sec)+"."+std::to_string(t.tv_nsec);
}

// ext4 birth time distinguishes inode reuse, including a same-name replacement.
// A rename retains identity. A content stream also checks ctime on every read.
Json metadata(int dir,const char* name) {
    struct statx st{};
    if (syscall(SYS_statx,dir,name,AT_SYMLINK_NOFOLLOW|AT_EMPTY_PATH,
                STATX_BASIC_STATS|STATX_BTIME,&st)) return nullptr;
    const bool directory=S_ISDIR(st.stx_mode);
    if (!(st.stx_mask&STATX_BTIME) || st.stx_uid!=user ||
        (!directory && (!S_ISREG(st.stx_mode) || st.stx_nlink!=1 || st.stx_size>uint64_t(max_bytes))))
        return {{"blocked",true}};
    string id=std::to_string(st.stx_ino)+":"+timestamp(st.stx_btime);
    string stamp=directory?"":std::to_string(st.stx_size)+":"+timestamp(st.stx_mtime)+":"+timestamp(st.stx_ctime);
    return {{"identity",id},{"stamp",stamp},{"dir",directory},{"size",directory?0:st.stx_size},
            {"modified",std::max<Number>(0,st.stx_mtime.tv_sec*1000+st.stx_mtime.tv_nsec/1000000)}};
}

struct Endpoint {
    FD parent;
    string name;
    // A relative path starts with "./". A bare random token addresses only
    // the staging directory. No caller can encode a traversal in either.
    string resolve(int vault,const string& path) {
        if (key(path)) {
            name=path;
            parent.fd=dup(vault);
        } else {
            if (path.rfind("./",0)!=0) return "invalid_name";
            const auto slash=path.rfind('/');
            name=path.substr(slash+1);
            if (!valid_name(name)) return "invalid_name";
            parent.fd=beneath(AT_FDCWD,path.substr(0,slash),O_RDONLY|O_DIRECTORY);
        }
        return parent.fd<0?io():string{};
    }
};

// Check the actual trash tree before the catalog can commit a purge. For
// instance, renaming a read-only directory into trash may succeed even when
// the terminal user cannot unlink its children. Keep that tree restorable.
string trash_tree(int dir,const string& name,bool remove,int depth=0) {
    if(depth>max_depth+1)return "depth_limit";
    FD fd(beneath(dir,name,O_DIRECTORY|O_RDONLY));
    if(fd.fd<0){
        if(errno==ENOENT)return {};
        if(errno!=ENOTDIR&&errno!=ELOOP)return io();
        if(remove&&unlinkat(dir,name.c_str(),0))return io();
        return {};
    }
    DIR* list=fdopendir(fd.fd);
    if(!list)return io();
    fd.release();
    string error;
    bool checked=false;
    for(;;){
        errno=0;
        auto* e=readdir(list);
        if(!e){if(errno)error=io();break;}
        string child=e->d_name;
        if(child=="."||child=="..")continue;
        if(!checked&&faccessat(dirfd(list),".",W_OK|X_OK,0)){error=io();break;}
        checked=true;
        error=trash_tree(dirfd(list),child,remove,depth+1);
        if(!error.empty())break;
    }
    closedir(list);
    if(!error.empty())return error;
    if(remove&&unlinkat(dir,name.c_str(),AT_REMOVEDIR))return io();
    return {};
}

class Agent {
    const int socket,vault;
    const bool readonly;
    FD events;
    bool watched=false;
    uint64_t ticket=0;
    Json rows;
    size_t nbytes=0,count=0;
    struct Watch {string path,identity;};
    std::map<int,Watch> watches;
    // File changes need only the affected parent(s). Rebuild topology when
    // a directory changes, the kernel drops events, or a watch is unavailable.
    bool changes(std::map<int,Watch>& affected){
        if(!watched||events.fd<0)return false;
        alignas(inotify_event) char buffer[16384];
        for(;;){
            auto got=read(events.fd,buffer,sizeof buffer);
            if(got<0&&errno==EINTR)continue;
            if(got<=0)return got<0&&errno==EAGAIN;
            for(ssize_t pos=0;pos<got;){
                auto* event=reinterpret_cast<const inotify_event*>(buffer+pos);
                auto item=watches.find(event->wd);
                if(item==watches.end()||!event->len||(event->mask&(IN_ISDIR|IN_Q_OVERFLOW|IN_IGNORED)))
                    return false;
                affected.emplace(*item);
                if(affected.size()>64)return false;
                pos+=sizeof(inotify_event)+event->len;
            }
        }
    }
    // Observe only metadata. No file contents are read to build a listing.
    string walk(int dir,const string& path,const string& parent,int depth,bool shallow=false) {
        if(depth>=max_depth)return {};
        if(watched&&!shallow){
            auto wd=inotify_add_watch(events.fd,path.c_str(),IN_ONLYDIR|IN_DONT_FOLLOW|IN_CREATE|IN_DELETE|
                   IN_MODIFY|IN_ATTRIB|IN_MOVED_FROM|IN_MOVED_TO|IN_DELETE_SELF|IN_MOVE_SELF);
            if(wd<0)watched=false;
            else watches.emplace(wd,Watch{path,parent});
        }
        FD copy(dup(dir));
        DIR* list=fdopendir(copy.fd);
        if(!list)return io();
        copy.release();
        string error;
        for(;;) {
            errno=0;
            auto* e=readdir(list);
            if(!e){if(errno)error=io();break;}
            string name=e->d_name;
            if(!valid_name(name))continue;
            auto entry=metadata(dir,name.c_str());
            if(entry.is_null()){error=errno==ENOENT?"stale_target":io();break;}
            auto id=str(entry,"identity");
            if(id.empty())continue;
            if(++count>100000){error="home_limit";break;}
            entry["name"]=name;
            entry["parent"]=parent;
            bool folder=entry["dir"].get<bool>();
            FD child;
            if(folder&&!shallow){
                child.fd=beneath(dir,name,O_DIRECTORY|O_RDONLY);
                // Permission to read the name list does not imply search
                // permission for statx on its contents (e.g. chmod 0400).
                if(child.fd<0||faccessat(child.fd,".",X_OK,0)){
                    if(errno!=EACCES&&errno!=EPERM){error=io();break;}
                    if(child.fd>=0)close(child.release());
                    entry["opaque"]=true;
                    // The parent watch observes chmod. Do not treat this
                    // folder as empty or discard its previously indexed data.
                }else if(str(metadata(child.fd,""),"identity")!=id){error="stale_target";break;}
            }
            nbytes+=entry.dump().size()+1;
            rows.push_back(std::move(entry));
            if(nbytes>48000){
                if(!send_packet(socket,ticket,Json{{"part",std::move(rows)}}.dump())){error="storage_io";break;}
                rows=Json::array();nbytes=0;
            }
            if(child.fd>=0){
                error=walk(child.fd,path+"/"+name,id,depth+1);
                if(!error.empty())break;
            }
        }
        closedir(list);
        return error;
    }
    string scan(bool force,Json& reply){
        std::map<int,Watch> affected;
        rows=Json::array();count=nbytes=0;
        if(!force&&changes(affected)){
            if(affected.empty()){reply["unchanged"]=true;return {};}
            reply["parents"]=Json::array();
            for(const auto& pair:affected){
                const auto& item=pair.second;
                FD dir(beneath(AT_FDCWD,item.path,O_DIRECTORY|O_RDONLY));
                if(dir.fd<0||(!item.identity.empty()&&str(metadata(dir.fd,""),"identity")!=item.identity))
                    return "stale_target";
                auto err=walk(dir.fd,item.path,item.identity,0,true);
                if(!err.empty())return err;
                reply["parents"].push_back(item.identity);
            }
        }else{
            if(events.fd>=0)close(events.fd);
            events.fd=inotify_init1(IN_CLOEXEC|IN_NONBLOCK);
            watched=events.fd>=0;
            watches.clear();
            FD root(beneath(AT_FDCWD,".",O_RDONLY|O_DIRECTORY));
            if(root.fd<0)return io();
            string error=walk(root.fd,".","",0);
            if(!error.empty()){watched=false;return error;}
        }
        reply["rows"]=std::move(rows);
        return {};
    }
    string request(const Json& q,Json& reply,FD& result) {
        auto op=str(q,"op"),path=str(q,"at");
        if(op=="scan")return scan(q.value("force",false),reply);
        if(op=="root"){
            reply=metadata(AT_FDCWD,".");
            return str(reply,"identity").empty()?"home_unavailable":"";
        }
        Endpoint a;
        auto error=a.resolve(vault,path);
        if(!error.empty())return error;
        if(op=="stat"){
            reply=metadata(a.parent.fd,a.name.c_str());
            if(reply.is_null()){
                if(errno!=ENOENT)return io();
                reply={{"absent",true}};
            }
            return {};
        }
        if(op=="open"){
            result.fd=beneath(a.parent.fd,a.name,O_RDONLY);
            if(result.fd<0)return io();
            reply=metadata(result.fd,"");
            if(!reply.is_object()||reply.value("dir",true)||
               str(reply,"identity")!=str(q,"expect")||str(reply,"stamp")!=str(q,"stamp"))return "stale_content";
            return {};
        }
        if(readonly)return "read_only";
        if(op=="stage"&&key(path)){
            if(q.value("dir",false)){
                if(mkdirat(vault,path.c_str(),0700))return io();
            }else{
                result.fd=beneath(vault,path,O_CREAT|O_EXCL|O_WRONLY);
                if(result.fd<0)return io();
            }
            reply=metadata(vault,path.c_str());
            return str(reply,"identity").empty()||fsync(vault)?"storage_io":"";
        }
        if(op=="check_purge"&&key(path))return trash_tree(vault,path,false);
        if(op=="discard"&&key(path)){
            if(q.value("purge",false)){
                auto err=trash_tree(vault,path,true);
                if(!err.empty())return err;
            }else if(unlinkat(vault,path.c_str(),q.value("dir",false)?AT_REMOVEDIR:0)&&errno!=ENOENT)return io();
            if(fsync(vault))return io();
            return {};
        }
        if(op!="move")return "invalid";
        Endpoint b;
        error=b.resolve(vault,str(q,"to"));
        if(!error.empty())return error;
        const auto id=str(q,"expect"),parent=str(q,"parent");
        if(!parent.empty()&&str(metadata(b.parent.fd,""),"identity")!=parent)return "stale_target";
        auto current=metadata(a.parent.fd,a.name.c_str());
        if(id.empty()||str(current,"identity")!=id)return "stale_target";
        if(!str(q,"stamp").empty()&&str(current,"stamp")!=str(q,"stamp"))return "stale_content";
        if(syscall(SYS_renameat2,a.parent.fd,a.name.c_str(),b.parent.fd,b.name.c_str(),RENAME_NOREPLACE))return io();
        reply=metadata(b.parent.fd,b.name.c_str());
        if(str(reply,"identity")!=id){
            // The shell raced the last lookup. Never overwrite its other file.
            syscall(SYS_renameat2,b.parent.fd,b.name.c_str(),a.parent.fd,a.name.c_str(),RENAME_NOREPLACE);
            return "stale_target";
        }
        if(fsync(b.parent.fd)||fsync(a.parent.fd))return io();
        return {};
    }
public:
    Agent(int sock,int stage,bool ro):socket(sock),vault(stage),readonly(ro){}
    void run(){
        string wire;
        while(receive_packet(socket,ticket,wire)){
            FD result;
            Json reply=Json::object();
            auto q=Json::parse(wire,nullptr,false);
            string err=q.is_object()?request(q,reply,result):"invalid";
            if(!err.empty())reply={{"error",err}};
            if(!send_packet(socket,ticket,reply.dump(),err.empty()?result.fd:-1))break;
        }
    }
};
} // namespace

bool prepare_home(bool readonly) {
    // A plain guest without the Linux runtime may also reopen an already
    // paired home. Never create a disconnected second catalog in that case.
    const bool linux=access("/usr/bin/linux-launch",X_OK)==0;
    if((!linux||readonly) && access(home,F_OK)!=0)return true;
    return safe_dir(apps,0,!readonly)&&safe_dir(home,user,!readonly)&&safe_dir(staging,user,!readonly);
}

int home_channel(bool readonly) {
    if(access(home,F_OK)!=0){
        if(errno!=ENOENT)return -2;
        return readonly||access("/usr/bin/linux-launch",X_OK)!=0?-1:-2;
    }
    if(!safe_dir(apps,0,false)||!safe_dir(home,user,false)||!safe_dir(staging,user,false))return -2;
    FD stage(open(staging,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC));
    int sockets[2];
    if(stage.fd<0||socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,sockets))return -2;
    FD client(sockets[0]),agent(sockets[1]);
    const auto owner=getpid();
    const auto pid=fork();
    if(pid<0)return -2;
    if(pid>0)return client.release();
    // The parent's lock and Core connection must not live on in this child.
    if(dup2(agent.fd,3)<0||dup2(stage.fd,4)<0)_exit(1);
    if(syscall(SYS_close_range,5u,~0u,0u)<0){
        const auto limit=sysconf(_SC_OPEN_MAX);
        if(limit<0)_exit(1);
        for(int fd=5;fd<limit;++fd)close(fd);
    }
    close(0);close(1);close(2);
    if(chroot(home)||chdir("/")||setgroups(0,nullptr)||setresgid(user,user,user)||
       setresuid(user,user,user)||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)||
       prctl(PR_SET_DUMPABLE,0)||prctl(PR_SET_NAME,"aios-home")||
       prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=owner)_exit(1);
    Agent(3,4,readonly).run();
    _exit(0);
}

string native_stamp(int fd){
    return str(metadata(fd,""),"stamp");
}
string native_read(int fd,const string& stamp,Number total,Number offset,Number length,string& bytes) {
    if(offset<0||offset>total||length<1||length>Number(block_limit))return "invalid_range";
    if(stamp.empty()||native_stamp(fd)!=stamp)return "stale_content";
    bytes.resize(std::min(total-offset,length));
    size_t done=0;
    while(done<bytes.size()){
        auto got=pread(fd,bytes.data()+done,bytes.size()-done,offset+done);
        if(got<0&&errno==EINTR)continue;
        if(got<=0)return "stale_content";
        done+=got;
    }
    return native_stamp(fd)==stamp?string{}:"stale_content";
}
} // namespace aios::files
