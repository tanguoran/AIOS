// Debian application installer for the read-only Linux runtime. This process
// is UID 1019 in its own PID, mount and network namespaces. /app is its only
// persistent writable projection. No dpkg scripts, shell or download helper.
#include "app_install.hpp"
#include <archive.h>
#include <archive_entry.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <elf.h>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include <vector>

namespace {
using namespace apps;
using std::string;
using std::string_view;
constexpr uint64_t expanded=1536ull<<20;
#if defined(__x86_64__)
constexpr auto native="amd64",libdir="/usr/lib/x86_64-linux-gnu/";
constexpr int machine=EM_X86_64;
#elif defined(__aarch64__)
constexpr auto native="arm64",libdir="/usr/lib/aarch64-linux-gnu/";
constexpr int machine=EM_AARCH64;
#else
#error Unsupported architecture
#endif
struct Folder {
    int fd;
    explicit Folder(int d):fd(d){}
    ~Folder(){if(fd>=0)close(fd);}
    Folder(const Folder&)=delete;
};
bool put(int fd,const void* bytes,size_t size){
    auto p=static_cast<const char*>(bytes);
    while(size){
        auto n=write(fd,p,size);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)return false;
        p+=n;size-=n;
    }
    return true;
}
bool store(const char* file,const void* bytes,size_t size){
    Folder out(open(file,O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC,0644));
    return out.fd>=0&&put(out.fd,bytes,size)&&!fsync(out.fd);
}
// Clean only the installer's own unpublished transaction. Never follow links.
bool cleanup(int parent,const char* name,unsigned depth=0){
    if(depth>36)return false;
    int fd=openat(parent,name,O_DIRECTORY|O_RDONLY|O_NOFOLLOW|O_CLOEXEC);
    if(fd<0)return errno==ENOENT;
    DIR* dir=fdopendir(fd);
    if(!dir){close(fd);return false;}
    bool ok=true;
    while(auto* e=readdir(dir)){
        if(!strcmp(e->d_name,".")||!strcmp(e->d_name,".."))continue;
        struct stat st{};
        if(fstatat(fd,e->d_name,&st,AT_SYMLINK_NOFOLLOW)||
           !(S_ISDIR(st.st_mode)?cleanup(fd,e->d_name,depth+1):!unlinkat(fd,e->d_name,0))){
            ok=false;break;
        }
    }
    closedir(dir);
    return ok&&!unlinkat(parent,name,AT_REMOVEDIR);
}
struct Tar {
    archive* in=archive_read_new();
    Tar(){
        archive_read_support_format_tar(in);
        archive_read_support_filter_gzip(in);
        archive_read_support_filter_xz(in);
        archive_read_support_filter_zstd(in);
        archive_read_support_filter_bzip2(in);
    }
    ~Tar(){archive_read_free(in);}
    bool open(string_view item){
        return !item.empty()&&archive_read_open_memory(in,item.data(),item.size())==ARCHIVE_OK;
    }
    bool text(archive_entry* item,string& out){
        auto n=archive_entry_size(item);
        if(n<=0||n>65536)return false;
        out.resize(n);
        return archive_read_data(in,out.data(),n)==n&&out.find('\0')==string::npos;
    }
};
string field(const string& data,const string& key){
    size_t offset=0;
    while(offset<data.size()){
        auto end=data.find('\n',offset);
        if(end==string::npos)end=data.size();
        auto line=string_view(data).substr(offset,end-offset);
        if(!line.empty()&&line.back()=='\r')line.remove_suffix(1);
        if(line.substr(0,key.size())==key){
            line.remove_prefix(key.size());
            while(!line.empty()&&(line.front()==' '||line.front()=='\t'))line.remove_prefix(1);
            return string(line);
        }
        offset=end+1;
    }
    return {};
}
template<size_t N>
bool assign(char (&dst)[N],const string& value){
    if(value.empty()||value.size()>=N)return false;
    std::memcpy(dst,value.c_str(),value.size()+1);
    return true;
}
bool splitDeb(string_view bytes,string_view& control,string_view& data){
    if(bytes.substr(0,8)!="!<arch>\n")return false;
    bytes.remove_prefix(8);
    for(int i=0;i<3;++i){
        if(bytes.size()<60||bytes.substr(58,2)!="\x60\n")return false;
        auto name=bytes.substr(0,16);
        name=name.substr(0,name.find_first_of("/ "));
        size_t length=0;
        bool trailing=false;
        for(char c:bytes.substr(48,10)){
            if(c==' '){trailing=true;continue;}
            if(c<'0'||c>'9'||trailing)return false;
            length=length*10+c-'0';
        }
        bytes.remove_prefix(60);
        if(!length||length+(length&1)>bytes.size())return false;
        auto member=bytes.substr(0,length);
        if(i==0){
            if(name!="debian-binary"||member!="2.0\n")return false;
        }else{
            string_view base=i==1?"control.tar":"data.tar";
            if(name.substr(0,base.size())!=base)return false;
            auto ext=name.substr(base.size());
            if(!ext.empty()&&ext!=".gz"&&ext!=".xz"&&ext!=".zst"&&ext!=".bz2")return false;
            if(i==1)control=member;else data=member;
        }
        bytes.remove_prefix(length+(length&1));
    }
    return control.size()<=8*1024*1024;
}
bool regular(archive_entry* m){
    return archive_entry_filetype(m)==AE_IFREG&&!archive_entry_hardlink(m)&&!archive_entry_symlink(m);
}
bool metadata(string_view bytes,Info& info){
    Tar t;
    if(!t.open(bytes))return false;
    archive_entry* m=nullptr;
    for(int i=0;i<128&&archive_read_next_header(t.in,&m)==ARCHIVE_OK;++i){
        const char* path=archive_entry_pathname(m);
        if(!path||archive_entry_size(m)>(1<<20))return false;
        if(strcmp(path,"control")&&strcmp(path,"./control"))continue;
        string text;
        if(!regular(m)||!t.text(m,text)||!assign(info.name,field(text,"Package:"))||
           !assign(info.version,field(text,"Version:"))||!assign(info.arch,field(text,"Architecture:"))||
           !valid(info))return false;
        string size=field(text,"Installed-Size:");
        if(!size.empty()&&size.size()<10&&size.find_first_not_of("0123456789")==string::npos)
            info.bytes=strtoull(size.c_str(),nullptr,10)*1024;
        return true;
    }
    return false;
}
bool normalize(const char* path,string& out){
    if(!path||strlen(path)>1024)return false;
    out=path;
    while(out.rfind("./",0)==0)out.erase(0,2);
    if(out=="."||out.empty()){out.clear();return true;}
    if(out[0]=='/'||out.find("//")!=string::npos||std::count(out.begin(),out.end(),'/')>30)return false;
    if(out.back()=='/')out.pop_back();
    string full="/"+out+"/";
    return full.find("/../")==string::npos&&full.find("/./")==string::npos&&
           std::none_of(out.begin(),out.end(),[](unsigned char c){return c<32||c==127||c=='\\';});
}
// Only a direct application ELF. No shell parsing, environment, switches,
// autostart, terminal programs, URLs or field-code substitutions.
string desktopEntry(string d){
    auto start=d.find("[Desktop Entry]");
    if(start==string::npos||(start&&d[start-1]!='\n'))return {};
    d=d.substr(start);
    auto end=d.find("\n[");
    if(end!=string::npos)d.resize(end);
    if(field(d,"Type=")!="Application"||field(d,"Terminal=")=="true"||
       field(d,"Hidden=")=="true"||field(d,"NoDisplay=")=="true")return {};
    auto cmd=field(d,"Exec=");
    auto args=cmd.find_first_of(" \t");
    if(args!=string::npos){
        auto rest=cmd.substr(args);
        if(rest!=" %F"&&rest!=" %f"&&rest!=" %U"&&rest!=" %u")return {};
        cmd.resize(args);
    }
    if(cmd.empty()||cmd.size()>450||cmd.find("..")!=string::npos||
       cmd.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789/_.+-")!=string::npos)
        return {};
    if(cmd.find('/')==string::npos)cmd="/usr/bin/"+cmd;
    if(cmd.rfind("/usr/bin/",0)&&cmd.rfind("/usr/lib/",0)&&cmd.rfind("/opt/",0))return {};
    return cmd.substr(1);
}
Error checkExecutable(const string& entry){
    Folder file(open(entry.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW));
    Elf64_Ehdr elf{};
    struct stat st{};
    if(file.fd<0||fstat(file.fd,&st)||!S_ISREG(st.st_mode)||!(st.st_mode&0111)||
       read(file.fd,&elf,sizeof elf)!=sizeof elf||memcmp(elf.e_ident,"\x7f" "ELF\x02\x01",6)||
       (elf.e_type!=ET_EXEC&&elf.e_type!=ET_DYN))return Error::Unsupported;
    if(elf.e_machine!=machine)return Error::Arch;
    if(!elf.e_phnum||elf.e_phnum>128||elf.e_phentsize!=sizeof(Elf64_Phdr)||elf.e_phoff>uint64_t(st.st_size))
        return Error::Invalid;
    Elf64_Phdr ph[128]{};
    ssize_t n=elf.e_phnum*sizeof(*ph);
    if(pread(file.fd,ph,n,elf.e_phoff)!=n)return Error::Invalid;
    // Reject missing direct runtime dependencies before publishing an icon.
    uint64_t strtab=0;
    std::vector<uint64_t> libraries;
    for(unsigned i=0;i<elf.e_phnum;i++){
        const auto& p=ph[i];
        if(p.p_type!=PT_DYNAMIC)continue;
        if(p.p_offset>uint64_t(st.st_size)||p.p_filesz>65536||p.p_filesz%sizeof(Elf64_Dyn))return Error::Invalid;
        std::vector<Elf64_Dyn> symbols(p.p_filesz/sizeof(Elf64_Dyn));
        if(pread(file.fd,symbols.data(),p.p_filesz,p.p_offset)!=ssize_t(p.p_filesz))return Error::Invalid;
        for(const auto& d:symbols){
            if(d.d_tag==DT_STRTAB)strtab=d.d_un.d_ptr;
            if(d.d_tag==DT_NEEDED)libraries.push_back(d.d_un.d_val);
        }
    }
    if(libraries.empty())return Error::None;
    for(unsigned i=0;i<elf.e_phnum;i++){
        const auto& p=ph[i];
        if(p.p_type!=PT_LOAD||p.p_vaddr>strtab||strtab-p.p_vaddr>=p.p_filesz)continue;
        if(p.p_offset>uint64_t(st.st_size)||p.p_filesz>uint64_t(st.st_size)-p.p_offset)return Error::Invalid;
        uint64_t pos=p.p_offset+(strtab-p.p_vaddr);
        for(auto off:libraries){
            char name[256]{};
            if(off>uint64_t(st.st_size)-pos||pread(file.fd,name,sizeof name,pos+off)<=0||
               !name[0]||!memchr(name,0,sizeof name)||strchr(name,'/')||strstr(name,".."))return Error::Invalid;
            if(access((string(libdir)+name).c_str(),R_OK)&&access((string("/usr/lib/")+name).c_str(),R_OK)&&
               access((entry.substr(0,entry.rfind('/')+1)+name).c_str(),R_OK))return Error::Library;
        }
        return Error::None;
    }
    return Error::Invalid;
}
bool stopping(){
    pollfd p{GUI_SHUTDOWN_FD,POLLIN,0};
    return poll(&p,1,0)>0;
}
Error extract(string_view payload,const Info& info,unsigned token,string& entry){
    Tar t;
    if(!t.open(payload))return Error::Invalid;
    archive_entry* m=nullptr;
    unsigned count=0;
    uint64_t total=0,completed=0,nextProgress=0;
    std::vector<string> entries;
    char buffer[131072];
    for(;;){
        if(stopping())return Error::Changed;
        auto result=archive_read_next_header(t.in,&m);
        if(result==ARCHIVE_EOF)break;
        if(result!=ARCHIVE_OK)return Error::Invalid;
        auto n=archive_entry_size(m);
        if(++count>50000||n<0||uint64_t(n)>expanded-total)return Error::Large;
        total+=n;
        string path;
        if(!normalize(archive_entry_pathname(m),path))return Error::Invalid;
        if(archive_entry_symlink(m)||archive_entry_hardlink(m)||archive_entry_filetype(m)==AE_IFDIR)continue;
        if(!regular(m)||path.empty())return Error::Invalid;
        if(path.rfind("usr/share/applications/",0)==0&&path.size()>8&&path.substr(path.size()-8)==".desktop"){
            string d;
            if(!t.text(m,d))return Error::Invalid;
            auto app=desktopEntry(d);
            if(!app.empty()&&entries.size()<64)entries.push_back(app);
            continue;
        }
        if(path.rfind("opt/",0)&&path.rfind("usr/bin/",0)&&path.rfind("usr/share/",0)&&
           path.rfind("usr/lib/",0)&&path.rfind("usr/libexec/",0))continue;
        // .work is created empty in a private namespace. Only this process
        // writes it. No links, no devices, no privilege bits and no overwrite.
        for(size_t i=0;(i=path.find('/',i))!=string::npos;i++){
            if(mkdir(path.substr(0,i).c_str(),0755)&&errno!=EEXIST)return Error::Storage;
        }
        Folder target(open(path.c_str(),O_WRONLY|O_NOFOLLOW|O_CLOEXEC|O_CREAT|O_EXCL,
                           (archive_entry_perm(m)&0111)?0755:0644));
        if(target.fd<0)return errno==EEXIST?Error::Invalid:Error::Storage;
        while(n>0){
            auto r=archive_read_data(t.in,buffer,std::min<size_t>(n,sizeof buffer));
            if(r<=0)return Error::Invalid;
            if(!put(target.fd,buffer,r))return Error::Storage;
            n-=r;completed+=r;
            if(completed>=nextProgress){
                if(stopping())return Error::Changed;
                Message update{magic,Op::Progress,token};
                update.info.bytes=completed;
                apps::send(GUI_FD,update);
                nextProgress=completed+(8u<<20);
            }
        }
        if(fsync(target.fd))return Error::Storage;
    }
    // Chrome's .desktop points at a symlink to its distribution shell wrapper.
    // Select the real binary; do not evaluate that wrapper or its postinst.
    if(!strcmp(info.name,"google-chrome-stable"))entries={"opt/google/chrome/chrome"};
    if(entries.empty())entries.push_back(string("usr/bin/")+info.name);
    Error reason=Error::Unsupported;
    for(auto& candidate:entries){
        auto checked=checkExecutable(candidate);
        if(checked==Error::None){
            entry="/app/"+candidate;
            return Error::None;
        }
        if(checked!=Error::Unsupported)reason=checked;
    }
    return reason;
}
struct Candidate {
    void* mapped=MAP_FAILED;
    size_t length=0;
    unsigned token=0,slot=capacity;
    Info info{};
    string_view payload;
    void clear(){
        if(mapped!=MAP_FAILED)munmap(mapped,length);
        *this=Candidate{};
    }
    Error probe(int fd,unsigned ticket){
        struct stat st{};
        constexpr int frozen=F_SEAL_SEAL|F_SEAL_WRITE|F_SEAL_GROW|F_SEAL_SHRINK;
        int seals=fcntl(fd,F_GET_SEALS);
        if(!ticket||seals<0||(seals&frozen)!=frozen||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size<=0)
            return Error::Invalid;
        if(uint64_t(st.st_size)>maxBytes)return Error::Large;
        length=st.st_size;
        mapped=mmap(nullptr,length,PROT_READ,MAP_PRIVATE,fd,0);
        if(mapped==MAP_FAILED)return Error::Storage;
        string_view control;
        if(!splitDeb(string_view(static_cast<const char*>(mapped),length),control,payload)||
           !metadata(control,info))return Error::Invalid;
        if(strcmp(info.arch,native)&&strcmp(info.arch,"all"))return Error::Arch;
        if(info.bytes>expanded)return Error::Large;
        token=ticket;
        return Error::None;
    }
    Error publish(int root){
        auto name=std::to_string(slot);
        if(!cleanup(root,".work")||mkdirat(root,".work",0755))return Error::Storage;
        Folder target(openat(root,".work",O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
        if(target.fd<0||fchdir(target.fd))return Error::Storage;
        string entry;
        Error result=extract(payload,info,token,entry);
        if(result==Error::None&&(!store(".entry",entry.c_str(),entry.size())||
           !store(".info",&info,sizeof info)||fsync(target.fd)))result=Error::Storage;
        if(fchdir(root))_exit(9);
        if(result==Error::None&&(stopping()||
           renameat2(root,".work",root,name.c_str(),RENAME_NOREPLACE)))result=Error::Storage;
        if(result!=Error::None)cleanup(root,".work");
        // A published app is visible even if durability could not be confirmed.
        if(fsync(root)&&result==Error::None)return Error::Unflushed;
        return result;
    }
};
bool catalog(int root,unsigned slot,Info& info){
    auto name=std::to_string(slot);
    Folder directory(openat(root,name.c_str(),O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC));
    if(directory.fd<0)return false;
    Folder data(openat(directory.fd,".info",O_RDONLY|O_NONBLOCK|O_NOFOLLOW|O_CLOEXEC));
    return data.fd>=0&&read(data.fd,&info,sizeof info)==sizeof info&&valid(info)&&
        (!strcmp(info.arch,native)||!strcmp(info.arch,"all"))&&
        !faccessat(directory.fd,".entry",R_OK,AT_SYMLINK_NOFOLLOW);
}
}
int main(){
    if(getuid()!=1019||getpid()!=1)return 1;
    umask(0022);
    rlimit memory{2304ull<<20,2304ull<<20};
    if(setrlimit(RLIMIT_AS,&memory))return 2;
    Folder root(open("/app",O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC));
    if(root.fd<0||fchdir(root.fd)||!cleanup(root.fd,".work"))return 3;
    Candidate candidate;
    Info installed[capacity]{};
    for(unsigned i=0;i<capacity;++i){
        if(catalog(root.fd,i,installed[i])){
            if(!apps::send(GUI_FD,{magic,Op::Catalog,0,i,Error::None,installed[i]}))return 4;
        }
    }
    std::fprintf(stderr,"APPS installer ready slots=%u arch=%s\n",capacity,native);
    for(;;){
        pollfd p[]={{GUI_FD,POLLIN,0},{GUI_SHUTDOWN_FD,POLLIN,0}};
        int ready=poll(p,2,candidate.token?300000:-1);
        if(ready<0&&errno==EINTR)continue;
        if(ready<0||p[1].revents||p[0].revents&(POLLHUP|POLLERR|POLLNVAL))break;
        if(!ready){candidate.clear();continue;}
        Message request;
        int input=-1;
        int n=apps::receive(GUI_FD,request,&input);
        if(n<0)break;
        if(!n)continue;
        Folder rights(input);
        Message reply{magic,Op::Failed,request.token};
        if(request.op==Op::Probe){
            candidate.clear();
            reply.error=candidate.probe(input,request.token);
            if(reply.error==Error::None){
                for(unsigned i=0;i<capacity;i++){
                    if(!installed[i].name[0]&&candidate.slot==capacity)candidate.slot=i;
                    if(!strcmp(installed[i].name,candidate.info.name)){
                        reply.slot=i;reply.op=Op::Existing;reply.error=Error::Already;break;
                    }
                }
                if(reply.error==Error::None&&candidate.slot==capacity)reply.error=Error::Full;
            }
            if(reply.error==Error::None)reply.op=Op::Preview;
        }else if(request.op==Op::Cancel){
            if(request.token==candidate.token)candidate.clear();
            continue;
        }else if(request.op==Op::Confirm&&candidate.token&&request.token==candidate.token){
            reply.error=candidate.publish(root.fd);
            if(reply.error==Error::None||reply.error==Error::Unflushed){
                reply.slot=candidate.slot;reply.op=Op::Done;
                installed[reply.slot]=candidate.info;
            }
        }else reply.error=Error::Changed;
        reply.info=reply.op==Op::Existing?installed[reply.slot]:candidate.info;
        if(reply.op!=Op::Preview)candidate.clear();
        if(!apps::send(GUI_FD,reply))break;
    }
    candidate.clear();
    return 0;
}
