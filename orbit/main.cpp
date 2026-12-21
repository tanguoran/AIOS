#include "session.hpp"
#include "site.hpp"
#include <cstdlib>
#include <cstdio>
#include <deque>
#include <poll.h>
#include <unistd.h>

int main(){
    using namespace orbit;
    if(getuid()!=1001)return 1;
    Client app;
    Session tab;
    std::string error;
    const char* mode=std::getenv("AIOS_ORBIT_MODE");
    const bool online=mode&&*mode=='W';
    if(!tab.start(online)||!tab.browser.configure(online?'W':'C',"",error))return 1;
    while(!app.connect("/run/orbit/app.sock",1000))usleep(20000);
    std::unique_ptr<canvas::Raster> screen;
    bool dirty=true;
    std::deque<std::pair<uint64_t,uint64_t>> mapped;
    uint64_t previous=0;
    while(app.poll()&&!app.closing()){
        dirty|=tab.pump();
        if(app.width()&&(!screen||screen->W!=app.width()||screen->H!=app.height())){
            screen=std::make_unique<canvas::Raster>(app.width(),app.height());
            if(!screen->openType("/usr/share/aios/type.bin"))return 2;
            tab.browser.resize(screen->W,screen->H); dirty=true;
        }
        while(!mapped.empty()&&mapped.front().first<=app.presented()){
            if(mapped.front().first==app.presented()&&mapped.front().second)
                tab.web.presented(mapped.front().second);
            mapped.pop_front();
        }
        tab.web.visibility(app.visible());
        Input ev;
        while(app.input(ev)){tab.browser.input(ev);dirty=true;}
        if(screen&&dirty&&app.visible()){
            tab.browser.draw(*screen,{0,0,screen->W,screen->H});
            // Publish a domain with its snapshot, never a draft URL or path.
            auto host=online&&tab.browser.hasFrame()?std::string(publicHost(tab.state.url)):std::string{};
            if(app.submit(screen->pixels.data(),screen->W,screen->H,host)){
                dirty=false;
                auto frame=tab.browser.hasFrame()?tab.received:0;
                mapped.emplace_back(app.submitted(),frame);
                if(mapped.size()>8)mapped.pop_front();
                if(frame&&frame!=previous){
                    previous=frame;
                    if(frame<4||frame%60==0)std::fprintf(stderr,"Orbit %c frame=%llu\n",online?'W':'C',(unsigned long long)frame);
                }
            }
        }
        pollfd wait[]={{app.fd(),POLLIN,0},{tab.web.fd(),POLLIN,0}};
        poll(wait,2,dirty?8:30);
    }
    return 0;
}
