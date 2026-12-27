#include "linux_wire.h"
#include "network.hpp"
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
bool onlineBoot(){
    FILE* f=std::fopen("/proc/cmdline","r");
    if(!f)_exit(125);
    bool online=false,net=false,wa=false;
    char word[256];
    while(std::fscanf(f,"%255s",word)==1){
        online|=std::strcmp(word,"aios.wechat=online")==0;
        net|=std::strcmp(word,"aios.net=1")==0;
        wa|=std::strcmp(word,"aios.orbit=WA")==0;
    }
    std::fclose(f);
    if(online&&(!net||!wa))_exit(125);
    return online;
}
int flush(){
    // BusyBox init runs this before it stops the display and remounts /data.
    int fd=open(stopPath,O_WRONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0&&errno==ENOENT)return 0;
    signal(SIGPIPE,SIG_IGN);
    if(fd>=0){
        char request=1;
        if(write(fd,&request,1)!=1)std::perror("Linux profile stop");
        close(fd);
    }
    for(int i=0;i<160;i++){
        if(access(stopPath,F_OK)<0&&errno==ENOENT)return 0;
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
    FILE* resolver=std::fopen("/linux/run/resolv.conf","w");
    if(!resolver)_exit(125);
    std::fputs("nameserver 10.73.0.3\noptions timeout:2 attempts:3\n",resolver);
    check(std::fclose(resolver),"resolver");
    bind("/linux/run/resolv.conf","/linux/etc/resolv.conf",true);
    bind("/etc/ssl/certs/ca-certificates.crt","/linux/etc/ssl/certs/ca-certificates.crt",true);
    check(mkfifo(stopPath,0600),"profile stop endpoint");
    int request=check(open(stopPath,O_RDWR|O_CLOEXEC|O_NONBLOCK|O_NOFOLLOW),"profile stop");
    std::fprintf(stderr,"LINUX profile mounted app=wechat persistent=1 net=private-nat\n");
    return request;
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
[[noreturn]] void launch(int slot,int socketfd,bool online){
    check(dup2(socketfd,GUI_FD),"channel");
    check(fcntl(GUI_FD,F_SETFD,0),"channel flags");
    check(syscall(SYS_close_range,GUI_FD+1,~0u,0),"close inherited descriptors");
    lifetime();
    int original=online?linuxnet::channel():-1;
    int nic=online?linuxnet::device():-1;
    check(unshare(CLONE_NEWNS|CLONE_NEWPID|CLONE_NEWNET|CLONE_NEWIPC|CLONE_NEWUTS),"namespaces");
    check(mount(nullptr,"/",nullptr,MS_REC|MS_PRIVATE,nullptr),"private mounts");
    check(sethostname("aios",4),"hostname");
    int net=check(socket(AF_INET,SOCK_DGRAM|SOCK_CLOEXEC,0),"loopback");
    ifreq loop{};
    std::strcpy(loop.ifr_name,"lo");
    loop.ifr_flags=IFF_UP;
    check(ioctl(net,SIOCSIFFLAGS,&loop),"loopback up");
    close(net);
    if(online)linuxnet::moveAndConfigure(original,nic);
    int fd=-1;
    for(int i=0;i<100&&(fd=open("/dev/vdc",O_RDONLY|O_CLOEXEC))<0;++i)usleep(50000);
    check(fd,"volume");
    int ro=0;
    check(ioctl(fd,BLKROGET,&ro),"volume mode");
    if(!ro)_exit(125);
    close(fd);
    check(mount("/dev/vdc","/linux","ext4",MS_RDONLY|MS_NODEV|MS_NOSUID,"noload"),"linux volume");
    bind("/usr/bin/aios-wayland","/linux/usr/bin/aios-wayland",true);
    for(auto name:{"null","zero","random","urandom","tty","full"}){
        char path[64];
        std::snprintf(path,sizeof path,"/linux/dev/%s",name);
        bind(path+6,path,false);
    }
    tmp("/linux/tmp","mode=1777,size=192m");
    tmp("/linux/dev/shm","mode=1777,size=256m");
    if(!online)tmp("/linux/home","mode=0755,size=512m");
    tmp("/linux/run","mode=0755,size=16m");
    check(mkdir("/linux/tmp/.X11-unix",01777),"x11");
    check(chmod("/linux/tmp/.X11-unix",01777),"x11 permissions");
    unsigned uid=gui_apps[slot].uid;
    check(mkdir("/linux/run/app",0700),"runtime directory");
    check(chown("/linux/run/app",uid,uid),"runtime owner");
    int request=-1;
    if(online){
        request=mountHome(uid);
    }else{
        check(mkdir("/linux/home/app",0700),"private directory");
        check(chown("/linux/home/app",uid,uid),"private owner");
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
        if(online)close(request);
        while(waitpid(init,nullptr,0)<0&&errno==EINTR){}
        if(online)finishHome();
        _exit(0);
    }
    lifetime();
    if(online){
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
    env("USER",gui_apps[slot].user);
    env("PATH","/usr/bin:/bin");env("LANG","zh_CN.UTF-8");
    env("GSETTINGS_BACKEND","memory");env("LIBGL_ALWAYS_SOFTWARE","1");
    env("XDG_SESSION_TYPE","wayland");
    if(online){
        env("AIOS_WX_STOP","1");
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
    bool online=onlineBoot();
    check(mkdir("/linux",0700),"linux directory");
    for(int i=0;i<GUI_COUNT;i++){
        int pair[2];
        check(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair),"socketpair");
        if(!check(fork(),"session"))launch(i,pair[1],online&&i==GUI_WX);
        close(pair[1]);
        check(dup2(pair[0],GUI_FIRST+i),"publish");
        close(pair[0]);
    }
    env("AIOS_LINUX","1");
    execl("/usr/bin/orbit-launch","orbit-launch",nullptr);
    check(-1,"orbit launch");
}
