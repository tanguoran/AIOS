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
    canvas::input::clipboard().forward=[&](int id,const std::string& text){app.selection(id,text);};
    Session tab;
    std::string error;
    const char* mode=std::getenv("AIOS_ORBIT_MODE");
    const bool online=mode&&*mode=='W';
    if(!tab.start(online)||!tab.browser.configure(online?'W':'C',"",error))return 1;
    while(!app.connect("/run/orbit/app.sock",1000))usleep(20000);
    std::unique_ptr<canvas::Raster> screen;
    bool dirty=true;
    std::deque<std::pair<uint64_t,uint64_t>> mapped;
    uint64_t previous=0,configuration=0;
    std::string initial;
    bool accepted=false;
    while(app.poll()&&!app.closing()){
        dirty|=tab.pump();
        if(configuration!=app.configuration()){
            configuration=app.configuration();
            mapped.clear();
            if(!screen||screen->W!=app.width()||screen->H!=app.height()){
                screen=std::make_unique<canvas::Raster>(app.width(),app.height());
                if(!screen->openType("/usr/share/aios/type.bin"))return 2;
                tab.browser.resize(screen->W,screen->H);
            }else tab.browser.input({Input::Cancel});
            dirty=true;
        }
        // The launch signal contains only the host PID. The address stays
        // on the authenticated local socket and is consumed exactly once.
        std::string address;
        while(app.receive(address)){
            if(accepted || !(online?publicAddress(address):allowedAddress(address)))return 3;
            accepted=true;
            initial=std::move(address);
        }
        if(!initial.empty() && tab.ready()){
            if(!tab.action)tab.browser.userVisit(initial);
            initial.clear();
            dirty=true;
        }
        while(!mapped.empty()&&mapped.front().first<=app.presented()){
            if(mapped.front().first==app.presented()&&mapped.front().second)
                tab.web.presented(mapped.front().second);
            mapped.pop_front();
        }
        tab.web.visibility(app.visible());
        Input ev;
        while(app.input(ev))dirty|=tab.browser.input(ev);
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
