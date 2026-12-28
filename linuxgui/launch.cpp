#include "linux_wire.h"
#include "network.hpp"
#include "../orbit/download_stage.hpp"
#include <poll.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <grp.h>
#include <initializer_list>
#include <linux/fs.h>
#include <net/if.h>
#include <sched.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/random.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
int check(int status,const char* stage){
    if(status<0){
        std::fprintf(stderr,"Linux startup stage=%s errno=%d\n",stage,errno);
        _exit(125);
    }
    return status;
}
void tmp(const char* path,const char* opts){
    check(mount("tmpfs",path,"tmpfs",MS_NODEV|MS_NOSUID|MS_NOEXEC,opts),"tmpfs");
}
void bind(const char* path,const char* dst,bool ro){
    check(mount(path,dst,nullptr,MS_BIND,nullptr),"bind");
    if(ro)check(mount(nullptr,dst,nullptr,MS_BIND|MS_REMOUNT|MS_RDONLY|MS_NODEV|MS_NOSUID,nullptr),"readonly");
}
void env(const char* key,const char* value){
    check(setenv(key,value,1),"env");
}
void lifetime(){
    check(prctl(PR_SET_PDEATHSIG,SIGKILL),"lifetime");
}
constexpr auto stopPath="/run/aios-wechat-stop";
constexpr auto appRoot="/files/.aios-apps";
constexpr auto library="/files/.aios-apps/catalog";
constexpr int manager=GUI_COUNT;
constexpr unsigned installerUid=1019;
struct Profile {bool wechat,desktop,apps;};
Profile boot(){
    FILE* f=std::fopen("/proc/cmdline","r");
    if(!f)_exit(125);
    bool online=false,net=false,wa=false,desktop=false,apps=false;
    char word[256];
    while(std::fscanf(f,"%255s",word)==1){
        online|=std::strcmp(word,"aios.wechat=online")==0;
        desktop|=std::strcmp(word,"aios.apps=desktop")==0;
        apps|=std::strcmp(word,"aios.apps=online")==0;
        net|=std::strcmp(word,"aios.net=1")==0;
        wa|=std::strcmp(word,"aios.orbit=WA")==0;
    }
    std::fclose(f);
    if(((online||desktop||apps)&&(!net||!wa))||(desktop&&(online||apps))||(apps&&!online))_exit(125);
    return {online,desktop,desktop||apps};
}
// Each live namespace gets its own one-way shutdown request. Only the
// supervisor owns the underlying mount and removes its endpoint after exit.
void stopName(int slot,char* path){
    std::snprintf(path,64,"/run/aios-linux-stop-%d",slot);
}
int stopChannel(const char* path){
    check(mkfifo(path,0600),"stop endpoint");
    return check(open(path,O_RDWR|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW),"stop channel");
}
void stop(const char* path){
    // BusyBox init runs this before it stops the display and remounts /data.
    int fd=open(path,O_WRONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0&&errno==ENOENT)return;
    signal(SIGPIPE,SIG_IGN);
    if(fd>=0){
        char request=1;
        if(write(fd,&request,1)!=1)std::perror("Linux profile stop");
        close(fd);
    }
}

int flush(){
    stop(stopPath);
    char path[64];
    for(int slot=GUI_TERMINAL;slot<=manager;++slot){stopName(slot,path);stop(path);}
    for(int i=0;i<200;i++){
        bool finished=access(stopPath,F_OK)<0&&errno==ENOENT;
        for(int slot=GUI_TERMINAL;slot<=manager;++slot){
            stopName(slot,path);
            if(access(path,F_OK)==0||errno!=ENOENT)finished=false;
        }
        if(finished)return 0;
        usleep(50000);
    }
    std::fprintf(stderr,"LINUX profile stop timeout\n");
    sync();
    return 1;
}
int mountHome(unsigned uid){
    int disk=-1;
    for(int i=0;i<100&&(disk=open("/dev/vdd",O_RDONLY|O_CLOEXEC))<0;++i)usleep(50000);
    check(disk,"profile disk");
    int ro=1;
    check(ioctl(disk,BLKROGET,&ro),"profile mode");
    unsigned char sb[1024]{};
    if(ro||pread(disk,sb,sizeof sb,1024)!=sizeof sb||sb[56]!=0x53||sb[57]!=0xef||
       std::memcmp(sb+120,"AIOSWECHAT",sizeof("AIOSWECHAT"))){
        errno=EINVAL;
        check(-1,"unexpected profile");
    }
    close(disk);
    check(mount("/dev/vdd","/linux/home","ext4",MS_NODEV|MS_NOSUID|MS_NOEXEC|MS_NOATIME,
                "errors=remount-ro"),"profile mount");
    struct stat app{},id{},root{};
    check(lstat("/linux/home",&root),"profile root");
    check(lstat("/linux/home/app",&app),"profile directory");
    check(lstat("/linux/home/machine-id",&id),"profile identity");
    if(root.st_uid||(root.st_mode&0022)||!S_ISDIR(app.st_mode)||app.st_uid!=uid||app.st_gid!=uid||
       (app.st_mode&0777)!=0700||!S_ISREG(id.st_mode)||id.st_uid||id.st_size!=33||(id.st_mode&0022)){
        errno=EACCES;
        check(-1,"profile ownership");
    }
    bind("/linux/home/machine-id","/linux/etc/machine-id",true);
    int request=stopChannel(stopPath);
    std::fprintf(stderr,"LINUX profile mounted app=wechat persistent=1 net=private-nat\n");
    return request;
}
void resolverSetup(){
    FILE* resolver=std::fopen("/linux/run/resolv.conf","w");
    if(!resolver)_exit(125);
    std::fputs("nameserver 10.73.0.3\noptions timeout:2 attempts:3\n",resolver);
    check(std::fclose(resolver),"resolver");
    bind("/linux/run/resolv.conf","/linux/etc/resolv.conf",true);
    bind("/etc/ssl/certs/ca-certificates.crt","/linux/etc/ssl/certs/ca-certificates.crt",true);

}
void finishHome(){
    int home=check(open("/linux/home",O_RDONLY|O_CLOEXEC|O_DIRECTORY),"profile flush");
    check(syncfs(home),"profile sync");
    close(home);
    check(umount("/linux/etc/machine-id"),"profile identity unmount");
    check(umount("/linux/home"),"profile unmount");
    std::fprintf(stderr,"LINUX profile unmounted app=wechat\n");
    check(unlink(stopPath),"profile stop complete");
}
bool privateDir(const char* path,unsigned uid){
    if(!mkdir(path,0700)){
        if(chown(path,uid,uid))return false;
    }else if(errno!=EEXIST)return false;
    struct stat st{};
    return !lstat(path,&st)&&S_ISDIR(st.st_mode)&&st.st_uid==uid&&st.st_gid==uid&&(st.st_mode&07777)==0700;
}
void mountApp(int slot){
    // The only executable projection of the noexec Files volume is an
    // immutable per-install tree. Pin the directory before binding it.
    char name[24],source[64];
    std::snprintf(name,sizeof name,"%d",slot-GUI_USER);
    int root=check(open(library,O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC),"library");
    int tree=check(openat(root,name,O_NOFOLLOW|O_DIRECTORY|O_CLOEXEC),"install");
    struct stat st{};
    check(fstat(tree,&st),"install owner");
    if(st.st_uid!=installerUid||(st.st_mode&0022))_exit(125);
    std::snprintf(source,sizeof source,"/proc/self/fd/%d",tree);
    bind(source,"/linux/app",true);
    close(tree);close(root);
}
[[noreturn]] void launch(int slot,int socketfd,bool online,bool stored){
    const bool install=slot==manager;
    const bool wx=slot==GUI_WX&&online;
    const bool persistent=stored&&slot>=GUI_TERMINAL;
    const unsigned uid=install?installerUid:gui_apps[slot].uid;
    check(dup2(socketfd,GUI_FD),"channel");
    check(fcntl(GUI_FD,F_SETFD,0),"channel flags");
    check(syscall(SYS_close_range,GUI_FD+1,~0u,0),"close inherited descriptors");
    lifetime();
    if(slot>=GUI_USER&&!install){
        // Waiting slots have neither a client nor a compositor. Wake on the
        // first launch issued by Canvas after receiving the installed catalog.
        gui_packet packet{};
        ssize_t got;
        do {got=recv(GUI_FD,&packet,sizeof packet,MSG_PEEK);} while(got<0&&errno==EINTR);
        if(got!=sizeof packet||packet.magic!=GUI_MAGIC||packet.type!=GUI_LAUNCH)_exit(0);
    }
    const auto number=static_cast<unsigned char>(wx?1:slot);
    int original=online?linuxnet::channel():-1;
    int nic=online?linuxnet::device(number):-1;
    check(unshare(CLONE_NEWNS|CLONE_NEWPID|CLONE_NEWNET|CLONE_NEWIPC|CLONE_NEWUTS),"namespaces");
    check(mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr),"private mounts");
    check(sethostname("aios",4),"hostname");
    int net=check(socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0),"loopback");
    ifreq loop{};
    std::strcpy(loop.ifr_name,"lo");
    loop.ifr_flags=IFF_UP;
    check(ioctl(net,SIOCSIFFLAGS,&loop),"loopback up");
    close(net);
    if(online)linuxnet::moveAndConfigure(original,nic,number);
    const char* runtime=access("/etc/aios-portable",F_OK)==0?"/dev/vda4":"/dev/vdc";
    int fd=-1;
    for(int i=0;i<100&&(fd=open(runtime,O_RDONLY|O_CLOEXEC))<0;++i)usleep(50000);
    check(fd,"volume");
    int ro=0;
    check(ioctl(fd,BLKROGET,&ro),"volume mode");
    if(!ro)_exit(125);
    close(fd);
    check(mount(runtime,"/linux","ext4",MS_RDONLY|MS_NODEV|MS_NOSUID,"noload"),"linux volume");
    if(install)bind("/usr/bin/aios-apps","/linux/usr/bin/aios-apps",true);
    else bind("/usr/bin/aios-wayland","/linux/usr/bin/aios-wayland",true);
    if(slot==GUI_TERMINAL){
        bind("/usr/bin/aios-terminal","/linux/usr/bin/aios-terminal",true);
        check(mount("devpts","/linux/dev/pts","devpts",MS_NOSUID|MS_NOEXEC,
                    "newinstance,ptmxmode=0666,mode=0620"),"private pty");
    }
    for(auto name:{"null","zero","random","urandom","tty","full"}){
        char path[64];
        std::snprintf(path,sizeof path,"/linux/dev/%s",name);
        bind(path+6,path,false);
    }
    tmp("/linux/tmp","mode=1777,size=192m");
    tmp("/linux/dev/shm","mode=1777,size=256m");
    if(!wx)tmp("/linux/home","mode=0755,size=512m");
    tmp("/linux/run","mode=0755,size=16m");
    check(mkdir("/linux/tmp/.X11-unix",01777),"x11");
    check(chmod("/linux/tmp/.X11-unix",01777),"x11 permissions");
    char endpoint[64];stopName(slot,endpoint);
    check(mkdir("/linux/run/app",0700),"runtime directory");
    check(chown("/linux/run/app",uid,uid),"runtime owner");
    int request=-1;
    if(online)resolverSetup();
    if(wx){
        request=mountHome(uid);
    }else{
        check(mkdir("/linux/home/app",0700),"private directory");
        check(chown("/linux/home/app",uid,uid),"private owner");
        if(persistent){
            if(install)bind(library,"/linux/app",false);
            else{
                char home[96];
                std::snprintf(home,sizeof home,"%s/%s",appRoot,gui_apps[slot].user);
                if(!privateDir(home,uid))_exit(125);
                bind(home,"/linux/home/app",false);
                if(slot>=GUI_USER)mountApp(slot);
            }
            request=stopChannel(endpoint);
        }
        unsigned char rnd[16];
        if(getrandom(rnd,sizeof rnd,0)!=sizeof rnd)_exit(125);
        FILE* f=fopen("/linux/run/machine-id","w");
        if(!f)_exit(125);
        for(auto n:rnd)fprintf(f,"%02x",n);
        fprintf(f,"\n");
        check(fclose(f),"machine-id");
        bind("/linux/run/machine-id","/linux/etc/machine-id",true);
    }
    // The first child in the new PID namespace owns its procfs. Killing the
    // compositor also removes any client helpers still in that namespace.
    pid_t init=check(fork(),"namespace init");
    if(init){
        close(GUI_FD);
        if(request>=0)close(request);
        while(waitpid(init,nullptr,0)<0&&errno==EINTR){}
        if(wx)finishHome();
        if(persistent){
            int volume=check(open(appRoot,O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW),"flush apps");
            check(syncfs(volume),"sync apps");
            close(volume);
            check(unlink(endpoint),"apps stopped");
        }
        _exit(0);
    }
    lifetime();
    if(request>=0){
        // Keep the supervisor's mount tree intact for syncfs and unmount.
        check(unshare(CLONE_NEWNS),"client mount namespace");
        check(dup2(request,GUI_SHUTDOWN_FD),"shutdown channel");
        check(fcntl(GUI_SHUTDOWN_FD,F_SETFD,0),"shutdown flags");
        if(request!=GUI_SHUTDOWN_FD)close(request);
    }
    check(mount("proc","/linux/proc","proc",MS_NOSUID|MS_NODEV|MS_NOEXEC,"hidepid=2"),"private proc");
    check(chdir("/linux"),"enter");
    check(mount(".","/",nullptr,MS_MOVE,nullptr),"root mount");
    check(chroot("."),"root");
    check(chdir("/home/app"),"home");
    rlimit core{};
    check(setrlimit(RLIMIT_CORE,&core),"disable coredumps");
    check(prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0),"no new privileges");
    check(setgroups(0,nullptr),"groups");
    check(setgid(uid),"gid");
    check(setuid(uid),"uid");
    lifetime();
    umask(0077);
    clearenv();
    env("HOME","/home/app");env("XDG_RUNTIME_DIR","/run/app");
    env("USER",install?"installer":gui_apps[slot].user);
    env("PATH","/usr/bin:/bin");env("LANG","zh_CN.UTF-8");
    env("GSETTINGS_BACKEND","memory");env("LIBGL_ALWAYS_SOFTWARE","1");
    env("XDG_SESSION_TYPE","wayland");
    if(install){
        execl("/usr/bin/aios-apps","aios-apps",nullptr);
        check(-1,"installer");_exit(125);
    }
    // The host frame owns the window controls. Leave the client toolbar intact.
    env("GTK_CSD","0");
    env("QT_WAYLAND_DISABLE_WINDOWDECORATION","1");
    if(request>=0)env("AIOS_SESSION_STOP","1");
    if(online){
        env("SSL_CERT_FILE","/etc/ssl/certs/ca-certificates.crt");
    }
    execl("/usr/bin/aios-wayland","aios-wayland",gui_apps[slot].key,nullptr);
    check(-1,"exec compositor");
    _exit(125);
}
}

int main(int argc,char** argv){
    if(geteuid()||getppid()!=1)return 1;
    if(argc==2&&std::strcmp(argv[1],"--flush")==0)return flush();
    if(argc!=1)return 1;
    auto profile=boot();
    // Imported disks also run with only the primary NIC. Never let apps
    // fall back to the namespace containing the browser and AI backend.
    if(access("/etc/aios-portable",F_OK)==0){
        if(!profile.desktop||access("/run/aios-mounted",F_OK))return 1;
        profile.apps=linuxnet::device(GUI_TERMINAL,true)>=0;
        std::fprintf(stderr,"AIOS: portable desktop apps_net=%s\n",profile.apps?"dedicated":"offline");
    }
    bool stored=orbit::staging::writable()&&privateDir(appRoot,0)&&privateDir(library,installerUid);
    check(mkdir("/linux",0700),"linux directory");
    for(int i=0;i<=manager;i++){
        if((profile.desktop&&i<GUI_TERMINAL)||(!stored&&i>=GUI_USER))continue;
        int pair[2];
        check(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair),"socketpair");
        if(!check(fork(),"session"))launch(i,pair[1],(profile.wechat&&i==GUI_WX)||
                (profile.apps&&i>=GUI_TERMINAL&&i<manager),stored);
        close(pair[1]);
        check(dup2(pair[0],GUI_FIRST+i),"publish");
        close(pair[0]);
    }
    env("AIOS_LINUX","1");
    if(stored)env("AIOS_APP_LIBRARY","1");
    if(profile.desktop)env("AIOS_APP_DESKTOP","1");
    if(profile.apps)env("AIOS_LINUX_NET","1");
    execl("/usr/bin/orbit-launch","orbit-launch",nullptr);
    check(-1,"orbit launch");
}
