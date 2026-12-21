#pragma once

#include "conversation.hpp"
#include <chrono>
#include <dirent.h>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

namespace ai {

// Host-only PL011 or private VirtIO port. Neither accepts shell commands.
// Acquire before privilege drop. Neither console nor network is involved.
class KeyPort {
    int fd=-1;
    char frame[272]{};
    size_t used=0;
    bool reject=false,deepseek=false,offered=false;
    using Clock=std::chrono::steady_clock;
    Clock::time_point until{};
    static int openDeepSeek(){
        // Linux assigns the controller number in device discovery order.
        // Accept exactly one named port. Never substitute a tty or console.
        const std::string root="/sys/class/virtio-ports/";
        DIR* dir=opendir(root.c_str());
        if(!dir)return -1;
        std::string device;
        while(auto* entry=readdir(dir)){
            const std::string port=entry->d_name;
            if(port.rfind("vport",0)!=0)continue;
            int name=::open((root+port+"/name").c_str(),O_RDONLY|O_CLOEXEC);
            if(name<0)continue;
            char value[64]{};
            const auto n=read(name,value,sizeof(value));
            close(name);
            if(n<=0||std::string_view(value,n)!="org.aios.deepseek\n")continue;
            if(!device.empty()){device.clear();break;}
            device="/dev/"+port;
        }
        closedir(dir);
        if(device.empty())return -1;
        return ::open(device.c_str(),O_RDWR|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
    }
    void reset(){
        explicit_bzero(frame,sizeof(frame));
        used=0;
        reject=false;
    }
    void reply(const char* text){
        if(::write(fd,text,std::strlen(text))<0)until={};
    }
    bool accept(Conversation& chat){
        auto now=Clock::now();
        std::string_view line(frame,used);
        if(!deepseek&&line=="AIOS-HELLO"){
            until=now+std::chrono::seconds(5);
            reply("AIOS-READY\n");
            return false;
        }
        bool eligible=now<until;
        until={};
        if(!eligible||line.substr(0,9)!="AIOS-KEY ")return false;
        std::string key(line.substr(9));
        bool loaded=(!deepseek||chat.readyForDeepSeek())&&chat.loadDefaultKey(key);
        explicit_bzero(key.data(),key.size());
        reply(loaded?"AIOS-OK\n":"AIOS-DENIED\n");
        return loaded;
    }
public:
    KeyPort()=default;
    KeyPort(const KeyPort&)=delete;
    KeyPort& operator=(const KeyPort&)=delete;
    ~KeyPort(){reset();if(fd>=0)close(fd);}
    void open(bool useDeepSeek=false){
        if(useDeepSeek){
            fd=openDeepSeek();
            deepseek=true;
            return;
        }
        fd=::open("/dev/ttyAMA1",O_RDWR|O_NOCTTY|O_NONBLOCK|O_CLOEXEC);
        if(fd<0)return;
        termios t{};
        if(!tcgetattr(fd,&t)){
            cfmakeraw(&t);
            t.c_cflag|=CLOCAL|CREAD;
            cfsetspeed(&t,B115200);
            if(!tcsetattr(fd,TCSAFLUSH,&t))return;
        }
        close(fd);fd=-1;
    }
    bool tick(Conversation& chat){
        if(fd<0)return false;
        // Offer exactly once per boot. In particular, ai off cannot cause
        // re-enrollment. Only the launcher that owns this port sees the offer.
        if(deepseek&&!offered&&chat.readyForDeepSeek()){
            offered=true;
            until=Clock::now()+std::chrono::seconds(5);
            reply("AIOS-READY deepseek-flash\n");
        }
        if(until!=Clock::time_point{}&&Clock::now()>=until){until={};reset();}
        char bytes[320];
        // QEMU's Windows stdio backend can deliver one VirtIO packet per
        // byte. Drain a bounded batch now instead of waiting one UI tick per
        // byte and exhausting the handshake window on ordinary keys.
        size_t count=0;
        do {
            const auto n=read(fd,bytes+count,sizeof(bytes)-count);
            if(n<=0)break;
            count+=size_t(n);
        } while(deepseek&&count<sizeof(bytes));
        bool loaded=false;
        for(size_t i=0;i<count;++i){
            char c=bytes[i];
            if(c=='\n'){
                if(!reject)loaded=accept(chat)||loaded;
                else until={};
                reset();
            }else if(c<32||c>126||used==sizeof(frame))reject=true;
            else frame[used++]=c;
        }
        if(count>0)explicit_bzero(bytes,sizeof(bytes));
        if(deepseek&&offered&&until==Clock::time_point{}){
            reset();
            close(fd);
            fd=-1;
        }
        return loaded;
    }
};
} // namespace ai
