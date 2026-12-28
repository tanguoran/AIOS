#include "session.hpp"
#include "site.hpp"
#include <nlohmann/json.hpp>
#include <cstdio>

namespace orbit {
using Json=nlohmann::json;
bool Session::start(bool publicWeb){
    online=publicWeb;
    browser.command=[this](const std::string& op,const std::string& url){command(op,url);};
    browser.pageInput=[this](const Input& input){web.input(input);};
    browser.pageSize=[this](int w,int h){if(web.configure(w,h))received=0;};
    return web.listen("/run/orbit/web.sock",1002);
}

void Session::clear(){
    // Keep the authenticated listener, layout and the Core authorization
    // callback. Core action serials belong to this boot, not to a WebView.
    web.disconnect();
    action=received=stateSeq=document=afterFrame=0;
    documentReady=false;
    state={};
    browser.reset();
    dirty=true;
}

void Session::command(const std::string& op,const std::string& url){
    dirty=true;
    auto fail=[&](const char* id){
        // Keep the committed URL and pixels. Only the rejected action failed.
        state.error=id;
        browser.state(state);
    };
    if(!web.connected())return fail("process");
    if(op=="navigate"){
        if(online){
            if(const char* issue=publicAddressIssue(url))return fail(issue);
        }else if(!allowedAddress(url))return fail("policy");
    }
    if(attempt>=UINT32_MAX)return fail("denied");
    const auto serial=++attempt;
    if(authorize&&!authorize(unsigned(serial),op))return fail("denied");
    const auto next=action+1;
    if(!web.send(Json{{"id",next},{"op",op},{"url",url},
                      {"manual",op=="navigate"&&!opening}}.dump()))return fail("process");
    action=next;
    std::fprintf(stderr,"Orbit submit id=%llu op=%s\n",(unsigned long long)next,op.c_str());
}
bool Session::pump(){
    bool connected=web.connected();
    bool changed=web.poll();
    auto reset=[this](){
        web.disconnect();
        stateSeq=received=document=afterFrame=0;
        documentReady=false;
        state={};state.error="process";
        browser.frame(nullptr,0,0);browser.state(state);
        return true;
    };
    if(connected&&!web.connected())return reset();
    std::string wire;
    while(web.receive(wire)){
        auto v=Json::parse(wire,nullptr,false);
        if(!v.is_object()||!v["seq"].is_number_unsigned()||!v["action"].is_number_unsigned()||
           !v["document"].is_number_unsigned()||!v["after"].is_number_unsigned()||
           !v["url"].is_string()||!v["busy"].is_boolean()||!v["back"].is_boolean()||
           !v["forward"].is_boolean()||!v["error"].is_string()||
           !runtimeStatus(v["error"].get_ref<const std::string&>())||
           v["seq"].get<uint64_t>()!=stateSeq+1)return reset();
        ++stateSeq;
        const auto epoch=v["document"].get<uint64_t>(),cut=v["after"].get<uint64_t>();
        if(epoch!=document){
            if(epoch<=document||epoch!=document+1||cut<afterFrame||cut<received)return reset();
            // poll() can coalesce several images and state messages. Invalidate
            // even on same-URL commits and on superseded action receipts.
            document=epoch;
            afterFrame=cut;
            received=0;
            documentReady=false;
            browser.frame(nullptr,0,0);
            changed=true;
        }else if(cut!=afterFrame)return reset();
        if(v["action"].get<uint64_t>()<action)continue;
        auto url=v["url"].get<std::string>();
        if(!url.empty()&&(!document||!(online?publicAddress(url):allowedAddress(url))))return reset();
        documentReady=!url.empty();
        state={url,v["error"].get<std::string>(),v["busy"].get<bool>(),
               v["back"].get<bool>(),v["forward"].get<bool>()};
        browser.state(state);
        changed=true;
    }
    if(documentReady && web.ready() && web.frame()>afterFrame && web.frame()!=received){
        received=web.frame();
        browser.frame(web.pixels(),web.width(),web.height());
        changed=true;
    }
    if(dirty){changed=true;dirty=false;}
    return changed;
}
std::string Session::status()const{
    return " bound="+std::to_string(browser.ready())+" service="+std::to_string(web.connected())+
        " actions="+std::to_string(action)+" states="+std::to_string(stateSeq)+
        " frames="+std::to_string(received)+" content="+std::to_string(browser.hasFrame())+
        " busy="+std::to_string(state.busy)+" back="+std::to_string(state.canBack)+
        " forward="+std::to_string(state.canForward)+" error="+(state.error.empty()?"none":state.error)+
        " document="+std::to_string(document)+" after="+std::to_string(afterFrame);
}
}
