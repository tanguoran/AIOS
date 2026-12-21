#pragma once

#include "conversation.hpp"
#include <chrono>
#include <fcntl.h>
#include <termios.h>
#include <unistd.h>

namespace ai {

// Host-only PL011. It accepts no commands, endpoint names, or arbitrary text.
// Acquire before privilege drop. Neither console nor network is involved.
class KeyPort {
    int fd=-1;
    char frame[272]{};
    size_t used=0;
    bool reject=false;
    using Clock=std::chrono::steady_clock;
    Clock::time_point until{};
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
        if(line=="AIOS-HELLO"){
            until=now+std::chrono::seconds(5);
            reply("AIOS-READY\n");
            return false;
        }
        bool eligible=now<until;
        until={};
        if(!eligible||line.substr(0,9)!="AIOS-KEY ")return false;
        std::string key(line.substr(9));
        bool loaded=chat.loadDefaultKey(key);
        explicit_bzero(key.data(),key.size());
        reply(loaded?"AIOS-OK\n":"AIOS-DENIED\n");
        return loaded;
    }
public:
    KeyPort()=default;
    KeyPort(const KeyPort&)=delete;
    KeyPort& operator=(const KeyPort&)=delete;
    ~KeyPort(){reset();if(fd>=0)close(fd);}
    void open(){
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
        if(until!=Clock::time_point{}&&Clock::now()>=until){until={};reset();}
        char bytes[320];
        auto count=read(fd,bytes,sizeof(bytes));
        bool loaded=false;
        for(ssize_t i=0;i<count;++i){
            char c=bytes[i];
            if(c=='\n'){
                if(!reject)loaded=accept(chat)||loaded;
                else until={};
                reset();
            }else if(c<32||c>126||used==sizeof(frame))reject=true;
            else frame[used++]=c;
        }
        if(count>0)explicit_bzero(bytes,sizeof(bytes));
        return loaded;
    }
};
} // namespace ai
