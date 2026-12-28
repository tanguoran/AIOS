// Runs from init in the dedicated Orbit guest only.
#include "playback.hpp"
#include "download_stage.hpp"
#include <cerrno>
#include "../src/linux_wire.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <fcntl.h>
#include <grp.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dirent.h>
#include <unistd.h>

namespace {
[[noreturn]] void fatal(const char* op) {
    std::perror(op);
    _exit(1);
}
void check(int result, const char* op) { if (result < 0) fatal(op); }
void dir(const char* path, mode_t mode, int uid=0, int gid=0) {
    if (mkdir(path,mode) && errno!=EEXIST) fatal(path);
    check(chown(path,uid,gid),path);
    check(chmod(path,mode),path);
}
void identify(int uid) {
    std::string name="/run/orbit-pids/"+std::to_string(uid);
    int fd=open(name.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);
    check(fd,"pid file");
    if (dprintf(fd,"%ld\n",long(getpid()))<1) fatal("pid");
    close(fd);
}
void publishMode(const char* path,char mode) {
    int fd=open(path,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);
    if(fd<0||write(fd,&mode,1)!=1)fatal(path);
    check(close(fd),path);
}
void drop(int uid, int gid=1000) {
    check(setgroups(0,nullptr),"groups");
    check(setgid(gid),"gid");
    check(setuid(uid),"uid");
    check(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0),"no-new-privileges");
}
void bind(const char* source, const char* path) {
    check(mount(source,path,nullptr,MS_BIND,nullptr),source);
}
// This VM has at most one virtual output codec. Project only playback
// nodes into the private root, never the whole sound device directory.
void exposePlayback() {
    if (access("/dev/snd/pcmC0D0p", F_OK)) return;
    initializePlayback();
    check(mount("tmpfs","/web/dev/snd","tmpfs",MS_NOSUID|MS_NOEXEC,"mode=0755,size=64k"),"sound mount");
    for (const char* name: {"controlC0","pcmC0D0p","timer"}) {
        auto src=std::string("/dev/snd/")+name;
        struct stat st{};
        if (lstat(src.c_str(),&st) || !S_ISCHR(st.st_mode)) continue;
        auto dst=std::string("/web")+src;
        check(mknod(dst.c_str(),S_IFCHR|0600,st.st_rdev),"sound device");
        check(chown(dst.c_str(),1002,1000),"sound access");
    }
}
void startEgress(int external) {
    // Create the listener inside the private namespace. Only the relay
    // child returns to the guest uplink namespace, before dropping privilege.
    int fd=socket(AF_INET,SOCK_STREAM|SOCK_NONBLOCK,0);
    check(fd,"web listener");
    sockaddr_in local{};
    local.sin_family=AF_INET;
    local.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    local.sin_port=htons(8877);
    check(::bind(fd,reinterpret_cast<sockaddr*>(&local),sizeof local),"web loopback");
    check(listen(fd,32),"web listen");
    pid_t parent=getpid();
    auto owner=std::to_string(parent);
    pid_t relay=fork();
    check(relay,"network relay");
    if(!relay){
        check(setns(external,CLONE_NEWNET),"guest uplink");
        close(external);
        drop(1003,1003);
        check(prctl(PR_SET_PDEATHSIG,SIGTERM),"relay lifetime");
        if(getppid()!=parent)_exit(1);
        clearenv();
        auto handle=std::to_string(fd);
        execl("/usr/bin/orbit-egress","orbit-egress",handle.c_str(),owner.c_str(),nullptr);
        fatal("exec egress");
    }
    close(fd);
    close(external);
}
#ifdef AIOS_WEB_CARDS
// The offline UI runtime reuses only the read-only WPE volume. Its own
// mount namespace projects one listener directory and the host PID record.
void cardMounts() {
    check(mount("tmpfs","/web/run","tmpfs",MS_NOSUID|MS_NODEV|MS_NOEXEC,"size=64k,mode=0755"),"card sockets");
    dir("/web/run/cards",0755);
    bind("/run/cards","/web/run/cards");
    dir("/web/run/orbit-pids",0755);
    const char* record="/web/run/orbit-pids/1000";
    int fd=open(record,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC,0644);
    check(fd,record);
    check(close(fd),record);
    bind("/run/orbit-pids/1000",record);
    // Use the existing empty binary mount point in this namespace only.
    bind("/usr/bin/cards-runtime","/web/usr/bin/web-runtime");
    bind("/etc/cards-passwd","/web/etc/passwd");
}
#endif

void webRoot(bool online, bool cards=false, bool staging=false) {
    const int uid=cards ? 1004 : 1002;
    int external=-1;
    if(online){
        external=open("/proc/self/ns/net",O_RDONLY|O_CLOEXEC);
        check(external,"save guest network");
    }
    check(unshare(CLONE_NEWNET|CLONE_NEWIPC|CLONE_NEWUTS),"web namespaces");
    if(!cards){
        int net=socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0);
        check(net,"loopback");
        ifreq loop{};
        std::strcpy(loop.ifr_name,"lo");
        loop.ifr_flags=IFF_UP;
        check(ioctl(net,SIOCSIFFLAGS,&loop),"loopback up");
        close(net);
        if(online)startEgress(external);
    }
    // Keep the relay on the initramfs mount tree. Moving the WPE root on
    // top of / would otherwise hide the DHCP resolver from its sibling.
    check(unshare(CLONE_NEWNS),"web mounts");
    check(mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr),"private mounts");
    dir("/web",0755);
    const char* disk=access("/etc/aios-portable",F_OK)==0?"/dev/vda3":"/dev/vdb";
    int fd=-1;
    for (int i=0;i<100 && (fd=open(disk,O_RDONLY|O_CLOEXEC))<0;++i) usleep(50000);
    check(fd,"Orbit web disk");
    char label[16]={};
    if (pread(fd,label,sizeof label,1024+120)!=sizeof label || memcmp(label,"ORBITWEB\0",9))
        fatal("unexpected web partition");
    close(fd);
    check(mount(disk,"/web","ext4",MS_RDONLY|MS_NOSUID|MS_NODEV,"noload"),"web mount");
    check(mount("tmpfs","/web/tmp","tmpfs",MS_NOSUID|MS_NODEV,"size=128m,mode=1777"),"web temporary");
    check(mount("tmpfs","/web/dev/shm","tmpfs",MS_NOSUID|MS_NODEV,
                cards ? "size=512m,mode=1777" : "size=128m,mode=1777"),"shm");
    for (const char* name: {"/dev/null","/dev/zero","/dev/random","/dev/urandom","/dev/full"}) {
        auto target=std::string("/web")+name;
        bind(name,target.c_str());
    }
#ifdef AIOS_WEB_CARDS
    if(cards)cardMounts();
    else
#endif
    {
        for (const char* name: {"/dev/tty","/run/orbit","/run/orbit-pids","/usr/bin/web-runtime"}) {
            auto target=std::string("/web")+name;
            bind(name,target.c_str());
        }
        exposePlayback();
        if(staging){
            const char* dest="/web/tmp/incoming";
            dir(dest,0700);
            bind(orbit::staging::drop,dest);
            check(mount(nullptr,dest,nullptr,MS_BIND|MS_REMOUNT|MS_NOSUID|MS_NODEV|MS_NOEXEC,nullptr),
                  "download staging flags");
        }
    }
    // Bubblewrap writes its own uid_map when entering a user namespace.
    check(mount("proc","/web/proc","proc",MS_NOSUID|MS_NODEV|MS_NOEXEC,"hidepid=2"),"web proc");
    bind("/sys","/web/sys");
    check(mount(nullptr,"/web/sys",nullptr,MS_BIND|MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,nullptr),"web sys");
    if(online){
        const char* ca="/web/etc/ssl/certs/ca-certificates.crt";
        bind("/etc/ssl/certs/ca-certificates.crt",ca);
        check(mount(nullptr,ca,nullptr,MS_BIND|MS_REMOUNT|MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC,nullptr),"web trust roots");
    }else if(!cards){
        pid_t parent=getpid(),site=fork();
        check(site,"test site");
        if(!site){
            drop(1003);
            check(prctl(PR_SET_PDEATHSIG,SIGTERM),"site lifetime");
            if(getppid()!=parent)_exit(1);
            auto owner=std::to_string(parent);
            execl("/usr/bin/orbit-site","orbit-site",owner.c_str(),nullptr);
            fatal("test site");
        }
    }
    dir("/web/tmp/home",0700,uid,1000);
    dir("/web/tmp/xdg",0700,uid,1000);
    check(chdir("/web"),"enter web mount");
    // Initramfs is an absolute root. Move the new mount only in this namespace.
    check(mount(".","/",nullptr,MS_MOVE,nullptr),"move web root");
    check(chroot("."),"switch web root");
    check(chdir("/"),"web cwd");
    drop(uid);
    clearenv();
    setenv("HOME","/tmp/home",1);
    setenv("XDG_RUNTIME_DIR","/tmp/xdg",1);
    setenv("PATH","/usr/bin:/bin",1);
    setenv("LANG","C.UTF-8",1);
    setenv("GSETTINGS_BACKEND","memory",1);
}

#ifdef AIOS_WEB_CARDS
void startCards(pid_t parent) {
    pid_t pid=fork();
    check(pid,"card fork");
    if(pid)return;
    identify(1004);
    int fd=open("/dev/null",O_RDONLY|O_CLOEXEC);
    check(fd,"card stdin");
    check(dup2(fd,STDIN_FILENO),"card stdin");
    close(fd);
    webRoot(false,true);
    check(prctl(PR_SET_PDEATHSIG,SIGTERM),"card lifetime");
    if(getppid()!=parent)_exit(1);
    execl("/usr/bin/web-runtime","cards-runtime",nullptr);
    fatal("exec cards");
}
#endif

pid_t startWeb(const char* mode, bool staging) {
    pid_t parent=getpid();
    pid_t pid=fork();
    check(pid,"web fork");
    if(!pid) {
        identify(1002);
        webRoot(*mode=='W',false,staging);
        check(prctl(PR_SET_PDEATHSIG,SIGTERM),"web lifetime");
        if(getppid()!=parent)_exit(1);
        execl("/usr/bin/web-runtime","web-runtime",mode,nullptr);
        fatal("exec web");
    }
    return pid;
}

bool reopen(pid_t host) {
    const char* path="/run/orbit/reopen";
    int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC);
    if(fd<0)return false;
    struct stat s{};
    char data[40];
    auto expected=std::to_string(host)+"\n";
    bool ok=!fstat(fd,&s)&&S_ISREG(s.st_mode)&&s.st_uid==1000&&(s.st_mode&0777)==0600&&
        read(fd,data,sizeof data)==ssize_t(expected.size())&&!memcmp(data,expected.data(),expected.size());
    close(fd);
    unlink(path);
    return ok;
}

// Sample aggregate resident pages, including shared pages in each process.
// Do not read command lines, network state, page contents or user data.
long sample(int& processes,int& handles) {
    processes=handles=0;
    long total=0;
    DIR* all=opendir("/proc");
    if(!all)return -1;
    while(auto entry=readdir(all)){
        if(entry->d_name[0]<'1'||entry->d_name[0]>'9')continue;
        auto path=std::string("/proc/")+entry->d_name;
        struct stat s{};
        if(stat(path.c_str(),&s)||s.st_uid<1001||s.st_uid>1003)continue;
        FILE* f=fopen((path+"/statm").c_str(),"r");
        if(!f)continue;
        long pages=0;
        if(fscanf(f,"%*d %ld",&pages)==1){total+=pages;++processes;}
        fclose(f);
        DIR* files=opendir((path+"/fd").c_str());
        if(!files)continue;
        while(auto item=readdir(files))if(item->d_name[0]!='.')++handles;
        closedir(files);
    }
    closedir(all);
    return total*(sysconf(_SC_PAGESIZE)/1024);
}

// Only init's root shutdown hook may request this. Have the live parent
// signal its own unreaped children, never a PID read from a file. Removal
// of the private spool acknowledges that its writable handles are gone.
constexpr const char* shutdownMarker="/run/orbit-pids/stopping";
bool stopping(){return access(shutdownMarker,F_OK)==0;}
int drain(){
    if(!orbit::staging::writable())return 0;
    if(mkdir(shutdownMarker,0700)&&errno!=EEXIST)return 1;
    for(int i=0;i<100;++i){
        if(access(orbit::staging::drop,F_OK))return errno==ENOENT?0:1;
        usleep(50000);
    }
    return 1;
}

[[noreturn]] void supervise(pid_t host,const char* mode) {
    check(prctl(PR_SET_PDEATHSIG,SIGTERM),"supervisor lifetime");
    // Reap sandbox helpers and the fixture even when the web UI exits first.
    check(prctl(PR_SET_CHILD_SUBREAPER,1),"session subreaper");
    if(getppid()!=host)_exit(1);
    pid_t parent=getpid();
#ifdef AIOS_WEB_CARDS
    startCards(parent);
#endif
    const bool standalone=!std::strcmp(mode,"C")||!std::strcmp(mode,"W");
    for(;;) {
        if(stopping())_exit(0);
        pid_t app=-1;
        if(standalone) {
            app=fork();
            check(app,"app fork");
            if(!app) {
                identify(1001);
                drop(1001);
                check(prctl(PR_SET_PDEATHSIG,SIGTERM),"app lifetime");
                if(getppid()!=parent)_exit(1);
                execl("/usr/bin/orbit","orbit",nullptr);
                fatal("exec orbit");
            }
        }
        bool staging=orbit::staging::prepare(true);
        pid_t web=startWeb(mode,staging);
        int count=0,handles=0,status=0,draining=0;
        long peak=0;
        // A/B controls live in the host. Closing their browser session ends
        // only WebKit and its helpers, leaving the host and listener alive.
        while(waitpid(standalone?app:web,&status,WNOHANG)==0) {
            if(staging&&stopping()){
                if(draining==0||draining==10){
                    const int signal=draining?SIGKILL:SIGTERM;
                    if(standalone)kill(app,signal);
                    kill(web,signal);
                }
                ++draining;
            }
            long rss=sample(count,handles);
            if(rss>peak)peak=rss;
            usleep(100000);
        }
        // Do not reuse a PID or a session. Give WPE a grace period for teardown.
        for(int round=0;standalone&&waitpid(web,&status,WNOHANG)==0;++round) {
            if(round==10)kill(web,SIGTERM);
            if(round==30)kill(web,SIGKILL);
            usleep(50000);
        }
        if(standalone)unlink("/run/orbit-pids/1001");
        unlink("/run/orbit-pids/1002");
        long rss=0;
        for(int i=0;i<20;++i){
            while(waitpid(-1,&status,WNOHANG)>0){}
            rss=sample(count,handles);
            if(!count)break;
            usleep(50000);
        }
        fprintf(stderr,"Orbit closed peak_rss_kib=%ld remaining=%d rss_kib=%ld fds=%d\n",peak,count,rss,handles);
        // A new session must not overlap any helper of the old one.
        while(count){
            usleep(50000);
            while(waitpid(-1,&status,WNOHANG)>0){}
            sample(count,handles);
        }
        if(staging)orbit::staging::prepare(false);
        while(!reopen(host)){
            if(stopping())_exit(0);
            usleep(50000);
            while(waitpid(-1,&status,WNOHANG)>0){}
        }
    }
}
}

int main(int argc,char** argv) {
    if (geteuid()!=0) return 1;
    if (argc==2&&!std::strcmp(argv[1],"--drain"))return drain();
    if (argc!=1||getppid()!=1) return 1;
    char line[4096]{};
    FILE* args=std::fopen("/proc/cmdline","r");
    if (!args || !std::fgets(line,sizeof line,args)) return 1;
    std::fclose(args);
    std::string flags=" "+std::string(line);
    if(flags.back()!='\n')return 1; // Never parse a truncated boot option.
    flags.back()=' ';
    // The profile selects both the web network and the local UI owner.
    // WA/WB retain A/B's Core authorization and do not start a full-window app.
    const std::string option=" aios.orbit=";
    std::string profile="C";
    auto pos=flags.find(option);
    if(pos!=std::string::npos){
        pos+=option.size();
        if(flags.find(option,pos)!=std::string::npos)return 1;
        profile=flags.substr(pos,flags.find(' ',pos)-pos);
        if(profile!="A"&&profile!="B"&&profile!="C"&&profile!="W"&&
           profile!="WA"&&profile!="WB")return 1;
    }
    const auto scenePos=flags.find(" aios.scene=");
    const bool scene=scenePos!=std::string::npos;
    if(scene&&(profile!="WA" || flags.find(" aios.scene=1 ")!=scenePos ||
              flags.find(" aios.scene=",scenePos+1)!=std::string::npos))return 1;
    check(unsetenv("AIOS_ORBIT_SCENE"),"clear scene flag");
    const char mode=profile.back();
    const char choice[]{mode,0};
    umask(0022);
    dir("/run/orbit-pids",0755);
    dir("/run/orbit",01770,0,1000);
#ifdef AIOS_CARDS
    if(profile!="A")return 1;
#endif
#ifdef AIOS_WEB_CARDS
    dir("/run/cards",0750,1000,1000);
#endif
    publishMode("/run/orbit-pids/mode",mode);
    identify(1000);
    check(setenv("AIOS_ORBIT_MODE",choice,1),"orbit mode");
    if(profile=="WA"||profile=="WB"){
        publishMode("/run/orbit-pids/public",mode);
        check(setenv("AIOS_ORBIT_PUBLIC","1",1),"orbit public");
    }else
        check(unsetenv("AIOS_ORBIT_PUBLIC"),"orbit local");
    std::fprintf(stderr,"Orbit boot mode=%s\n",profile.c_str());
    pid_t host=getpid(),pid=fork();
    check(pid,"supervisor fork");
    if(!pid){
        if(getenv("AIOS_LINUX"))
            for(int i=GUI_FIRST;i<=GUI_INSTALLER_FD;++i)close(i);
        supervise(host,profile.c_str());
    }
    // The scene changes composition only. The web service still runs as WA.
    if(scene)check(setenv("AIOS_ORBIT_SCENE","1",1),"orbit scene");
    execl("/usr/bin/aios-protocol","aios-protocol",nullptr);
    fatal("exec protocol");
}
