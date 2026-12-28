#include "engine.hpp"
#include "surface.hpp"
#include "site.hpp"
#include <nlohmann/json.hpp>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <string_view>
#include <unistd.h>

using Json=nlohmann::json;
using namespace orbit;

// The web process has no route outside the private loopback namespace.
// Keep transport errors distinct from document load results.
int main(int argc,char** argv) {
    if(argc!=2 || getuid()!=1002) return 1;
    const std::string_view profile=argv[1];
    const bool standalone=profile=="C"||profile=="W";
    if(!standalone&&profile!="A"&&profile!="B"&&profile!="WA"&&profile!="WB")return 1;
    const bool online=profile.front()=='W';
    const int peer=standalone?1001:1000;
    FILE* events=stderr;
    if(online){
        // Keep third-party page diagnostics off the guest console. Only
        // counters and fixed status codes go to the original descriptor.
        int log=fcntl(STDERR_FILENO,F_DUPFD_CLOEXEC,3);
        if(log<0||!(events=fdopen(log,"w")))return 1;
        setvbuf(events,nullptr,_IONBF,0);
        if(!freopen("/dev/null","w",stderr)||!freopen("/dev/null","w",stdout)||
           !freopen("/dev/null","r",stdin))return 1;
    }
    Client output;
    while(!output.connect("/run/orbit/web.sock",peer)) usleep(50000);
    Engine engine;
    uint64_t lastAction=0,stateSeq=0,document=0,afterFrame=0,configuration=0;
    int width=0,height=0;
    bool failed=false,visible=true;
    engine.setPublic(online);
    engine.selection=[&](int ticket,const std::string& text){output.selection(ticket,text);};
    engine.allowed=[online](const std::string& url){return online?publicAddress(url):allowedAddress(url);};
    engine.state=[&](std::string url,bool busy,bool back,bool forward,std::string error){
        if(!url.empty()&&!engine.allowed(url)){
            const char* issue=online?publicAddressIssue(url):nullptr;
            url.clear();
            error=issue?issue:"policy";
        }
        if(document!=engine.documentEpoch()){
            document=engine.documentEpoch();
            // State and pixels share an ordered channel. All frames at or
            // below this watermark belong to an earlier document.
            afterFrame=output.submitted();
        }
        auto wire=Json{{"seq",++stateSeq},{"action",lastAction},{"url",url},{"busy",busy},
                       {"document",document},{"after",afterFrame},
                       {"back",back},{"forward",forward},{"error",error}}.dump();
        if(!output.send(wire))failed=true;
        std::fprintf(events,"Orbit state seq=%llu action=%llu busy=%d back=%d forward=%d result=%s document=%llu after=%llu\n",
            (unsigned long long)stateSeq,(unsigned long long)lastAction,busy,back,forward,
            error.empty()?"ok":error.c_str(),(unsigned long long)document,(unsigned long long)afterFrame);
    };
    engine.frame=[&](const uint32_t* pixels,int w,int h){
        return !failed && document && document==engine.documentEpoch() &&
               w==width && h==height && output.visible() && output.submit(pixels,w,h);
    };
    while(!failed && output.poll() && !output.closing()){
        if(configuration!=output.configuration()){
            configuration=output.configuration();
            bool first=width==0;
            width=output.width(); height=output.height();
            if(first){
                if(!engine.start(width,height)){std::fprintf(events,"Orbit engine start failed\n");return 2;}
                std::fprintf(events,"Orbit WPE started mode=%s size=%dx%d\n",argv[1],width,height);
            }else engine.resize(width,height);
        }
        std::string msg;
        while(output.receive(msg)){
            auto a=Json::parse(msg,nullptr,false);
            if(!width||!a.is_object()||a.size()!=4||!a["manual"].is_boolean()||!a["id"].is_number_unsigned()||
               !a["op"].is_string()||!a["url"].is_string())return 3;
            auto id=a["id"].get<uint64_t>();
            auto op=a["op"].get<std::string>(),url=a["url"].get<std::string>();
            if(id<=lastAction)continue;
            if(op!="navigate"&&(!url.empty()||a["manual"].get<bool>()))return 3;
            lastAction=id;
            if(op=="navigate"){
                if(!engine.allowed(url))return 3;
                engine.navigate(url,a["manual"].get<bool>());
            }else if(op=="back")engine.back();
            else if(op=="forward")engine.forward();
            else if(op=="reload")engine.reload();
            else if(op=="stop")engine.stop();
            else return 3;
        }
        Input ev;
        while(output.input(ev)){
            if(width && document && output.presented()>afterFrame)engine.input(ev);
        }
        if(width&&visible!=output.visible()){
            visible=output.visible();
            engine.visibility(visible);
        }
        if(width)engine.tick();
        pollfd fd{output.fd(),POLLIN,0};
        poll(&fd,1,width?6:30);
    }
    return failed?1:0;
}
