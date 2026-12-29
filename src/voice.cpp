#include "voice.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace demo::voice {
namespace {
constexpr char directory[]="/usr/lib/aios-voice";
constexpr char loader[]="/usr/lib/aios-voice/loader";
constexpr char alsaOut[]="/usr/lib/aios-voice/aplay";
constexpr char alsaIn[]="/usr/lib/aios-voice/arecord";
constexpr char engine[]="/usr/lib/aios-voice/espeak-ng";
constexpr char mandarin[]="/usr/lib/aios-voice/voice-zh";

pid_t spawn(const char* const argv[],int in,int out){
    const auto parent=getpid();
    const pid_t id=fork();
    if(id!=0)return id;
    // The compositor may hold private device, key and client descriptors.
    // Child setup is async-signal-safe and uses no shell or inherited env.
    if(prctl(PR_SET_PDEATHSIG,SIGKILL)||getppid()!=parent||prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0))_exit(126);
    int blank=open("/dev/null",O_RDWR|O_CLOEXEC);
    if(blank<0||dup2(in<0?blank:in,0)<0||dup2(out<0?blank:out,1)<0||dup2(blank,2)<0)_exit(126);
    if(syscall(SYS_close_range,3u,~0u,0u))_exit(126);
    char locale[]="LANG=C.UTF-8",home[]="HOME=/nonexistent";
    char dataPath[]="ESPEAK_DATA_PATH=/usr/share/aios/espeak-ng-data";
    char* const env[]={locale,home,dataPath,nullptr};
    execve(loader,const_cast<char* const*>(argv),env);
    _exit(127);
}
void retire(pid_t& pid){
    if(pid<=0)return;
    kill(pid,SIGKILL);
    while(waitpid(pid,nullptr,0)<0&&errno==EINTR){}
    pid=-1;
}
void reap(pid_t& pid,bool& failed){
    if(pid<=0)return;
    int status=0;
    const pid_t got=waitpid(pid,&status,WNOHANG);
    if(got==0||(got<0&&errno==EINTR))return;
    failed|=got<0||!WIFEXITED(status)||WEXITSTATUS(status)!=0;
    pid=-1;
}
const char* language(std::string_view text){
    bool han=false;
    for(size_t i=0;i+2<text.size();++i){
        unsigned a=uint8_t(text[i]),b=uint8_t(text[i+1]);
        if(a==0xe3&&b>=0x81&&b<=0x83)return "ja";
        han|=(a==0xe4&&b>=0xb8)||(a>=0xe5&&a<=0xe9);
    }
    return han?"cmn":"en-us";
}
std::string audible(const std::string& text){
    std::string out;
    for(size_t i=0;i<text.size();){
        if(text.compare(i,8,"https://")==0||text.compare(i,7,"http://")==0){
            i=text.find_first_of(" \t\n)",i);
            out+=' ';
            continue;
        }
        char c=text[i++];
        if(c=='*'||c=='#'||c=='('||c==')'||c==91||c==93||c==96)c=' ';
        out+=c;
    }
    return out;
}
} // namespace

Detector::State Detector::feed(std::string_view bytes){
    constexpr unsigned start=5,trail=51;
    if(state==Ready||state==Empty)return state;
    pcm.append(bytes.data(),bytes.size());
    while(processed+frame<=pcm.size()){
        const auto* p=reinterpret_cast<const unsigned char*>(pcm.data()+processed);
        int64_t sum=0,squares=0;
        for(size_t i=0;i<frame;i+=2){
            const int n=int16_t(p[i]|(p[i+1]<<8));
            sum+=n;
            squares+=int64_t(n)*n;
        }
        processed+=frame;
        constexpr double samples=frame/2;
        const double dc=sum/samples;
        const auto rms=std::sqrt(std::max(0.,squares/samples-dc*dc));
        level=std::clamp(int(std::log2(1+rms/60.)*1.65),0,10);
        const double threshold=std::max(130.,noise*(state==Hearing?2.0:3.1));
        if(rms>=threshold){
            // Learn a steady fan or room hum even when it was already
            // present on the first sample. Require a sustained, low,
            // nearly stationary floor so ordinary syllables do not set it.
            if(!voiced){first=processed>frame*16?processed-frame*16:0;peak=0;}
            peak=std::max(peak,rms);
            if(!stable||std::max(crest,rms)>1.42*std::min(trough,rms)){
                stable=0;
                crest=trough=rms;
            }
            crest=std::max(crest,rms);
            trough=std::min(trough,rms);
            if(++stable>=trail&&crest<1200.){
                if(peak>2.1*crest){
                    quiet=trail;
                    return state=Ready;
                }
                noise=crest;
                voiced=quiet=stable=0;
                state=Waiting;
                if(processed>=frame*400)return state=Empty;
                continue;
            }
            ++voiced;
            quiet=0;
            if(voiced>=start)state=Hearing;
        }else{
            stable=0;
            if(state==Waiting){
                noise=std::clamp(.95*noise+.05*rms,20.,1200.);
                if(++quiet>=3)voiced=0;
            }else if(++quiet>=trail)return state=Ready;
        }
        if(state==Waiting&&processed>=frame*400)return state=Empty;
        if(processed>=frame*5500)return state=state==Hearing?Ready:Empty;
    }
    return state;
}
std::string Detector::take(){
    if(state!=Ready)return {};
    // Keep a short tail for final consonants; don't bill for all the silence.
    const auto end=processed-(quiet>12?quiet-12:0)*frame;
    const auto len=end-first;
    std::string wav="RIFF";
    auto u16=[&](uint32_t n){wav+=char(n&255);wav+=char(n>>8);};
    auto u32=[&](uint32_t n){u16(n);u16(n>>16);};
    u32(36+len);wav+="WAVEfmt ";u32(16);u16(1);u16(1);u32(16000);u32(32000);
    u16(2);u16(16);wav+="data";u32(len);wav.append(pcm,first,len);
    *this={};
    return wav;
}
Device::~Device(){stop();}
void Device::stop(){
    if(pipeIn>=0)close(pipeIn);
    pipeIn=-1;
    retire(recorder);retire(synth);retire(player);
    detector={};
    failed=false;
}
bool Device::listen(){
    stop();
    int pipefd[2];
    if(access(loader,X_OK)||access("/dev/snd/pcmC0D0c",R_OK)||pipe2(pipefd,O_CLOEXEC))return false;
    const char* args[]={loader,"--library-path",directory,alsaIn,"-q","-D","plughw:0,0","-t","raw",
                        "-f","S16_LE","-r","16000","-c","1","--buffer-time=120000",nullptr};
    pipeIn=pipefd[0];
    if(fcntl(pipeIn,F_SETFL,O_NONBLOCK)>=0)recorder=spawn(args,-1,pipefd[1]);
    close(pipefd[1]);
    if(recorder<0){stop();return false;}
    began=lastAudio=Clock::now();
    return true;
}
bool Device::read(const std::string& text){
    stop();
    auto plain=audible(text);
    if(plain.find_first_not_of(" \t\r\n")==std::string::npos)return true;
    if(access(loader,X_OK)||access("/dev/snd/pcmC0D0p",W_OK))return false;
    // Anonymous memory only. A long answer must not block the display on a
    // full pipe. Neither the answer nor its origin appears in command lines.
    const int input=int(syscall(SYS_memfd_create,"speech",1u));
    if(input<0)return false;
    size_t i=0;
    while(i<plain.size()){
        auto n=write(input,plain.data()+i,plain.size()-i);
        if(n<0&&errno==EINTR)continue;
        if(n<=0)break;
        i+=n;
    }
    int fds[2];
    if(i!=plain.size()||lseek(input,0,SEEK_SET)||pipe2(fds,O_CLOEXEC)){close(input);return false;}
    const char* lang=language(plain);
    const bool chinese=std::string_view(lang)=="cmn"&&!access(mandarin,X_OK);
    const char* zh[]={loader,"--library-path",directory,mandarin,nullptr};
    const char* say[]={loader,"--library-path",directory,engine,"--path=/usr/share/aios","-v",lang,
                       "-s","165","-b","1","--stdin","--stdout",nullptr};
    const char* play[]={loader,"--library-path",directory,alsaOut,"-q","-D","plughw:0,0",nullptr};
    const char* pcm[]={loader,"--library-path",directory,alsaOut,"-q","-D","plughw:0,0",
                       "-t","raw","-f","S16_LE","-r","22050","-c","1",nullptr};
    player=spawn(chinese?pcm:play,fds[0],-1);
    if(player>0)synth=spawn(chinese?zh:say,input,fds[1]);
    close(input);close(fds[0]);close(fds[1]);
    if(player<0||synth<0){stop();return false;}
    return true;
}
Device::Event Device::tick(std::string& wave){
    reap(player,failed);reap(synth,failed);
    if(failed){stop();return PlaybackFailed;}
    if(!listening())return None;
    const auto now=Clock::now();
    char data[8192];
    for(int i=0;i<8;++i){
        const auto n=::read(pipeIn,data,sizeof data);
        if(n<0&&(errno==EAGAIN||errno==EINTR))break;
        if(n<=0){stop();return NoDevice;}
        lastAudio=now;
        auto state=detector.feed({data,size_t(n)});
        if(state==Detector::Ready){
            wave=detector.take();
            stop();return Spoken;
        }
        if(state==Detector::Empty){stop();return NoVoice;}
    }
    if(now-lastAudio>std::chrono::seconds(4)){stop();return NoDevice;}
    if(now-began>std::chrono::seconds(120)){stop();return NoVoice;}
    return None;
}
} // namespace demo::voice
