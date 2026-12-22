#include "bridge.hpp"
#include "intent.hpp"
#include "site.hpp"
#include "session.hpp"
#include "scene-view.hpp"
#include "canvas_core.hpp"
#include <cstdlib>
#include <cstdio>

namespace orbit {
namespace {
struct Bridge {
    Session tab;
    char mode='C';
    int w=0,h=0;
    bool active=false, visible=true;
    uint64_t interaction=0, pending=0;
    uint64_t drawn=0, shown=0, pendingDocument=0;
    bool online=false, planning=false, opening=false;
    bool prepared=false, controlsOnly=false;
    bool scene=false;
    double scale=0;
    SceneView view;
    unsigned turn=0, grant=0;
    WebIntent intent;
    std::string layout="none";
    std::string order;
    Bridge(){
        auto value=std::getenv("AIOS_ORBIT_MODE");
        if(value&&*value=='W'){mode='W';return;}
        if(!value||(*value!='A'&&*value!='B'))return;
        mode=*value;
        online=std::getenv("AIOS_ORBIT_PUBLIC")!=nullptr;
        scene=online&&mode=='A'&&std::getenv("AIOS_ORBIT_SCENE")!=nullptr;
        active=tab.start(online);
        if(!active)std::perror("Orbit web listener");
        tab.authorize=[this](unsigned seq,const std::string& op){
            std::string request=op;
            if(opening){
                if(op!="navigate"||!grant)return false;
                request="open "+std::to_string(grant);
            }
            return canvas::CoreClient{}.webAccess(mode,std::to_string(seq)+" "+request,"allowed");
        };
    }
};
Bridge& bridge(){static Bridge b;return b;}
bool currentWindow(const Bridge& b){
    return b.active&&b.visible&&b.tab.web.connected()&&b.w>=512&&b.h>=320&&
           b.pending==b.interaction&&b.pendingDocument==b.tab.document;
}
bool canPlan(const Bridge& b){
    return b.prepared&&!b.planning&&!b.grant&&currentWindow(b)&&bridgeDiscover();
}
}
bool bridgeTick(){
    auto& b=bridge();
    if(!b.active)return false;
    const bool connected=b.tab.web.connected();
    const bool changed=b.tab.pump();
    if(connected!=b.tab.web.connected())++b.interaction;
    return changed;
}
bool bridgeReady(){
    auto& b=bridge();
    return b.active && b.tab.browser.ready();
}
bool bridgeDiscover(){
    auto& b=bridge();
    return b.active&&canvas::CoreClient{}.webAccess(b.mode,"discover",b.mode=='A'?"controls":"prefab");
}
int bridgeFd(){return bridge().active?bridge().tab.web.fd():-1;}
void bridgePresented(){
    auto& b=bridge();
    if(!b.active||!b.tab.browser.ready())return;
    if(b.tab.browser.hasFrame()){
        b.tab.web.presented(b.tab.received);
        b.shown=b.tab.document;
    }else b.shown=0;
    ++b.drawn;
}
void bridgeVisibility(bool visible){
    auto& b=bridge();
    if(!visible)b.drawn=0;
    b.visible=visible;
    ++b.interaction;
    if(b.active)b.tab.web.visibility(visible);
}
bool bridgeInput(const Input& ev){
    auto& b=bridge();
    if(!b.active)return false;
    if(ev.type==Input::Down||ev.type==Input::Wheel||ev.type==Input::KeyDown)++b.interaction;
    if(b.tab.browser.ready())b.tab.dirty|=b.tab.browser.input(ev);
    return true;
}
void bridgeSize(int w,int h,double scale){
    auto& b=bridge();
    if(w!=b.w||h!=b.h||scale!=b.scale)++b.interaction;
    b.scale=scale;
    b.w=w;b.h=h;
    if(b.tab.browser.ready())b.tab.browser.resize(w,h);
}
cp::Box bridgeWindow(){return bridge().view.frame;}
const std::vector<cp::Box>& bridgeWidgets(){return bridge().view.widgets;}
void bridgeDrawWidgets(canvas::Raster& ui,canvas::Rect body){
    auto& b=bridge();
    if(b.scene&&b.active&&b.visible)b.tab.browser.drawExternal(ui,body);
}
bool bridgeDraw(canvas::Raster& ui,canvas::Rect r){
    auto& b=bridge();
    if(b.mode=='C'||b.mode=='W')return false;
    if(b.tab.browser.ready())b.tab.browser.draw(ui,r);
    else {
        ui.box(r,0xf6f8fc);
        ui.text(b.mode=='A'?"Orbit    /    Custom controls":"Orbit    /    Compact navigation",
                r.cx(),r.cy()-26,24,0x173051,1,true);
        ui.text(!b.active?"Browser service unavailable.":b.online?"Ask AIOS to open a website.":"Ask AIOS to set up the browser.",
                r.cx(),r.cy()+16,17,0x536785,1);
    }
    return true;
}
std::string bridgeStatus(){
    auto& b=bridge();
    if(b.mode=='C')return "Orbit mode=C private=1";
    if(b.mode=='W')return "Orbit mode=W private=1";
    return std::string("Orbit mode=")+b.mode+" layout="+b.layout+
        (b.mode!='A'||b.order.empty()?"":" order="+b.order)+" displayed="+
        std::to_string(b.visible&&b.drawn>0)+b.tab.status()+
        (b.online?" public=1 shown_document="+std::to_string(b.shown):"");
}
std::string bridgeDomain(){
    auto& b=bridge();
    if(!b.active||!b.online||!b.tab.browser.hasFrame()||!b.tab.documentReady)return {};
    return std::string(publicHost(b.tab.state.url));
}
std::string bridgeHeaderNotice(){
    auto& b=bridge();
    if(!b.active||!b.scene||!b.visible)return {};
    return b.tab.browser.headerNotice();
}
void discardOrbit(){
    auto& b=bridge();
    if(b.grant)canvas::CoreClient{}.webAccess(b.mode,"revoke "+std::to_string(b.grant),"revoked");
    b.grant=0;
    b.intent={};
    b.prepared=false;
    b.planning=false;
    b.opening=false;
    b.controlsOnly=false;
}
char layoutMode(){
    const auto& b=bridge();
    return !b.scene&&(b.mode=='A'||b.mode=='B')?b.mode:0;
}
std::string layoutName(){return layoutMode()?bridge().layout:"";}
std::string layoutOrder(){return layoutMode()?bridge().order:"";}
bool layoutPresented(){
    const auto& b=bridge();
    return layoutMode()&&b.active&&b.visible&&b.tab.web.connected()&&b.tab.browser.ready()&&b.drawn>0;
}
std::string prepareOrbit(std::string& user){
    discardOrbit();
    auto& b=bridge();
    // Redact even for a private, hidden or disconnected browser. Freeze the
    // window before the first model round, not after it chooses a capability.
    b.pending=b.interaction;
    b.pendingDocument=b.tab.document;
    const auto issue=b.intent.prepare(user,b.online&&currentWindow(b));
    if(!issue.empty())return issue;
    // The external-controls experiment also uses the JSON planner for
    // layout alone. Without an explicit target, keep that path UI-only.
    if(b.scene&&b.intent.target==WebIntent::Homepage)b.intent.target=WebIntent::None;
    b.prepared=currentWindow(b);
    return {};
}
std::string availableNavigation(){
    const auto& b=bridge();
    if(!canPlan(b))return {};
    if(!b.online)return b.tab.browser.ready()?"":"setup";
    if(b.intent.target==WebIntent::Literal)return "literal";
    if(b.scene)return "setup";
    if(b.intent.target==WebIntent::Homepage)return "homepage";
    return {};
}
bool offerLayout(){
    return layoutMode()&&canPlan(bridge());
}
std::string bindingContract(bool controlsOnly,const std::string& hostname){
    auto& b=bridge();
    if(controlsOnly ? !offerLayout() : availableNavigation().empty())return {};
    if(controlsOnly ? !hostname.empty() : !b.intent.bindHostname(hostname))return {};
    b.prepared=false;
    b.planning=true;
    b.controlsOnly=controlsOnly;
    if(controlsOnly){
        b.intent={};
        return std::string("Only arrange the Orbit address bar and buttons inside the existing browser window. ")+
            "No navigation, page access, outer window changes or other canvas edits. "
            "Current toolbar bound="+(b.tab.browser.ready()?"true":"false")+
            ", layout="+b.layout+", controls="+(b.order.empty()?"none":b.order)+
            ". For a general layout change choose a DIFFERENT arrangement, or install the first one if unbound. "
            "Use orbit_layout once with the following object directly as its arguments, without ui or open. "
            "If the request is unclear or unsupported, ask for clarification instead. "+schema(b.mode);
    }
    if(b.online){
        if(b.scene)
            return b.intent.contract('S',b.tab.browser.ready())+
                " These are independent Canvas nodes. No legacy toolbar or layout template. "
                "Use generous page space and compact, aligned controls with consistent gaps. "
                "While rearranging, preserve unchanged boxes when possible. Current VU boxes "
                "(name@x,y,w,h): "+(b.order.empty()?"none":b.order)+".";
        return b.intent.contract(b.mode,b.tab.browser.ready())+
            " Current toolbar layout="+b.layout+", controls="+b.order+".";
    }
    return "You are the Orbit UI planner. Return only one JSON object using the declared contract. "
           "The user chooses a layout for the local browser. Never execute navigation or invent content. "
           "There is one available tab alias tabA. If the user does not want browser UI, return {}. "
           "Current toolbar layout="+b.layout+", controls="+b.order+". "+schema(b.mode);
}
namespace {
bool consumePlan(Bridge& b,bool controlsOnly){
    if(!b.planning||b.controlsOnly!=controlsOnly)return false;
    b.planning=false;
    return currentWindow(b)&&bridgeDiscover();
}
std::string applyControls(Bridge& b,const std::string& json){
    Controls plan;
    std::string error;
    if(!compileControls(b.scene?'S':b.mode,json,plan,error))return error;
    SceneView view;
    if(b.scene&&!view.project(plan,b.scale))return "unsupported_projection";
    const char* edge=plan.edge==Edge::Top?"top":plan.edge==Edge::Bottom?"bottom":plan.edge==Edge::Left?"left":"right";
    const std::string layout=b.scene?"canvas03":b.mode=='B'?(plan.compact?"compact":"normal"):edge;
    // Only compiled enum names. Do not copy strings from the model or page.
    constexpr const char* names[]={"none","back","forward","reload","stop","home","address","go","page","start"};
    std::string order;
    auto nodes=plan.order;
    if(b.scene)nodes.insert(nodes.begin(),Part::Page);
    for(Part part:nodes){
        if(!order.empty())order+=b.scene?';':',';
        order+=names[static_cast<size_t>(part)];
        if(b.scene){
            const auto box=plan.boxes[size_t(part)];
            order+="@"+std::to_string(box.x)+","+std::to_string(box.y)+","+
                   std::to_string(box.w)+","+std::to_string(box.h);
        }
    }
    if(b.controlsOnly&&b.tab.browser.ready()&&layout==b.layout&&order==b.order)return "unchanged";
    // A layout edit reuses the original session. Never reset its action cursor.
    auto binding=b.tab.browser.ready()?"relayout":"bind";
    if(!canvas::CoreClient{}.webAccess(b.mode,binding,"bound"))return "denied";
    if(b.scene){
        b.tab.browser.bindExternal(plan,view.local);
        b.view=std::move(view);
        b.w=b.view.local[Part::Page].w;
        b.h=b.view.local[Part::Page].h;
    }else{
        if(!b.tab.browser.configure(b.mode,json,error,b.online))return error;
        b.tab.browser.resize(b.w,b.h);
    }
    b.tab.dirty=true;
    b.drawn=b.shown=0;
    b.layout=layout;
    b.order=std::move(order);
    ++b.interaction;
    std::fprintf(stderr,"Orbit binding mode=%c layout=%s controls=%zu\n",b.mode,b.layout.c_str(),plan.order.size());
    return {};
}
}
std::string installLayout(const std::string& args){
    auto& b=bridge();
    if(!consumePlan(b,true))return "stale";
    if(!layoutMode()||b.grant)return "denied";
    return applyControls(b,args);
}
std::string installBinding(const std::string& json,bool& navigated){
    navigated=false;
    auto& b=bridge();
    if(!consumePlan(b,false))return "stale";
    if(!b.online)return applyControls(b,json);
    WebIntent::Plan plan;
    auto error=b.intent.validate(json,b.tab.browser.ready(),plan,b.scene);
    if(!error.empty())return error;
    if(plan.url.empty()&&b.intent.target==WebIntent::Literal)return "target_not_selected";
    // Discovery and layout-only plans never obtain navigation permission.
    // The grant is local to this validated, single-use plan.
    if(!plan.url.empty()){
        if(b.turn==UINT32_MAX||!canvas::CoreClient{}.webAccess(b.mode,"reserve "+std::to_string(++b.turn),"reserved"))
            return "denied";
        b.grant=b.turn;
    }
    if(!plan.ui.empty()){
        error=applyControls(b,plan.ui);
        if(!error.empty())return error;
    }
    // The layout configures the viewport before the first navigation.
    // A navigation receipt is not a TLS commit or a displayed document.
    if(!plan.url.empty()){
        const auto previous=b.tab.action;
        b.opening=true;
        b.tab.browser.navigatePublic(plan.url);
        b.opening=false;
        if(b.tab.action<=previous)return "navigation_refused";
        navigated=true;
        b.grant=0;
    }
    return {};
}
}
