#include "bridge.hpp"
#include "mcp_tools.hpp"
#include "workspace.hpp"
#include "native_provider.hpp"
#include "intent.hpp"
#include "site.hpp"
#include "session.hpp"
#include "scene-view.hpp"
#include "canvas_core.hpp"
#include <cstdlib>
#include <cstdio>

namespace orbit {
namespace {
class Service final:public canvas::native::Provider {
public:
    std::string name()const override{return "Orbit";}
    std::string role()const override{return "browser";}
    bool discover()const override{return bridgeDiscover();}
    bool available()const override{return offerLayout();}
    bool prefabOnly()const override{return layoutMode()=='B';}
    nlohmann::json mcpTools()const override;
    std::string mcpLayoutGuide()const override;
    nlohmann::json mcpCall(const std::string&,const nlohmann::json&)override;
    std::string parameters()const override{return sceneParameters(layoutMode());}
    std::string contract()override{return bindingContract(true);}
    std::string apply(const std::string& raw,nlohmann::json& detail)override{return installLayout(raw,detail);}
    bool presented()const override{return layoutPresented();}
    std::map<std::string,bool> visibility()const override;
    std::map<std::string,bool> shownConditions;
    std::string arrangement()const override{return layoutName();}
    std::string order()const override{return prefabOnly()?"":layoutOrder();}
    std::string scene()const override{return layoutScene();}
    cp::Box viewport()const override{return layoutViewport();}
    bool retryable(const std::string& error)const override{return retryableLayout(error);}
};
std::map<std::string,bool> Service::visibility()const{
    if(prefabOnly()||!presented())return {};
    return shownConditions;
}
struct Bridge {
    Service service;
    canvas::native::Attachment attachment;
    Session tab;
    char mode='C';
    int w=0,h=0;
    canvas::scene::Viewport minimum=minimumViewport;
    bool active=false, visible=true;
    uint64_t interaction=0, pending=0;
    uint64_t drawn=0, shown=0, pendingDocument=0;
    bool online=false, planning=false;
    bool prepared=false, controlsOnly=false;
    bool initialControls=false, requestWindow=false;
    bool scene=false;
    double scale=0;
    SceneView view;
    Controls external;
    canvas::scene::Viewport desktop{160,100},screen{};
    unsigned turn=0, grant=0;
    WebIntent intent;
    std::string layout="none";
    std::string order, declaration;
    Bridge(){
        auto value=std::getenv("AIOS_ORBIT_MODE");
        if(value&&*value=='W'){mode='W';return;}
        if(!value||(*value!='A'&&*value!='B'))return;
        mode=*value;
        online=std::getenv("AIOS_ORBIT_PUBLIC")!=nullptr;
        scene=online&&mode=='A'&&std::getenv("AIOS_ORBIT_SCENE")!=nullptr;
        active=tab.start(online);
        if(!active)std::perror("Orbit web listener");
        else attachment.attach(service);
        tab.authorize=[this](unsigned seq,const std::string& op){
            std::string request=op;
            if(tab.opening){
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
McpView publicView(const Service& source){
    const auto& b=bridge();
    // Recheck the same frozen session for discovery and use. Never call
    // bindingContract here: discovery must not consume the user's plan.
    if(canvas::native::provider()!=&source||b.scene||(!b.prepared&&!b.controlsOnly)||
       b.grant||b.tab.opening||!currentWindow(b)||!bridgeDiscover())return {};
    const auto viewport=layoutViewport();
    return {b.mode,b.layout,b.tab.browser.ready(),layoutPresented(),{viewport.w,viewport.h}};
}
nlohmann::json Service::mcpTools()const{
    return publicView(*this).tools();
}
nlohmann::json Service::mcpCall(const std::string& name,const nlohmann::json& args){
    return publicView(*this).call(name,args);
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
bool takeWindowRequest(){
    auto& b=bridge();
    const bool request=b.requestWindow;
    b.requestWindow=false;
    return request;
}
bool bridgeIdleStart(){
    const auto& b=bridge();
    return b.active&&!b.scene&&b.tab.browser.idleStart();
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
    b.service.shownConditions=b.tab.browser.visibility();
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
    if(ev.type==Input::Down||ev.type==Input::Wheel||ev.type==Input::KeyDown||ev.transfer())++b.interaction;
    if(b.tab.browser.ready())b.tab.dirty|=b.tab.browser.input(ev);
    return true;
}
void bridgeSize(int w,int h,double scale,int screenWidth,int screenHeight){
    auto& b=bridge();
    if(w!=b.w||h!=b.h||scale!=b.scale)++b.interaction;
    b.scale=scale;
    b.screen={screenWidth,screenHeight};
    const auto grid=canvas::workspace::extent(screenWidth,screenHeight);
    b.desktop={grid.w,grid.h};
    b.w=w;b.h=h;
    // The initial or restored viewport can be smaller than the resize
    // handle's floor on a small display. Keep that bound while maximized.
    if(w>0&&h>0){
        b.minimum.width=std::min(b.minimum.width,w);
        b.minimum.height=std::min(b.minimum.height,h);
    }
    if(b.tab.browser.ready())b.tab.browser.resize(w,h);
    else if(b.active&&!b.scene&&!b.initialControls&&w>0&&h>0){
        // A/B start with the same ordinary, replaceable prefab as a fresh
        // address launcher. Bind once, independently of any visit or model.
        b.initialControls=bridgePrepareVisit();
    }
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
        canvas::native::View waiting;
        canvas::native::Item content;
        content.id=portId(Part::Page);
        content.role=canvas::native::Role::Surface;
        content.box={0,0,r.w,r.h};
        waiting.items.push_back(content);
        auto& state=waiting.surfaces[content.id];
        state.title="Orbit";
        state.icon=canvas::native::Symbol::Globe;
        state.subtitle=!b.active?"Browser service unavailable.":b.scene?"Ask AIOS to place controls.":"Preparing controls...";
        canvas::native::paint(ui,r,waiting);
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
    if(!b.active||!b.visible)return {};
    return b.tab.browser.headerNotice();
}
void discardOrbit(){
    auto& b=bridge();
    if(b.grant)canvas::CoreClient{}.webAccess(b.mode,"revoke "+std::to_string(b.grant),"revoked");
    b.grant=0;
    b.intent={};
    b.prepared=false;
    b.planning=false;
    b.tab.opening=false;
    b.controlsOnly=false;
}
char layoutMode(){
    const auto& b=bridge();
    return b.scene?'S':(b.mode=='A'||b.mode=='B')?b.mode:0;
}
std::string layoutName(){return layoutMode()?bridge().layout:"";}
std::string layoutOrder(){return layoutMode()?bridge().order:"";}
std::string layoutScene(){return layoutMode()?bridge().declaration:"";}
cp::Box layoutViewport(){
    const auto& b=bridge();
    if(!layoutMode()||!b.visible||b.scale<=0)return {};
    if(b.scene)return {0,0,b.desktop.width,b.desktop.height};
    return {0,0,int(std::lround(b.w/b.scale)),int(std::lround(b.h/b.scale))};
}
static std::string viewportHint(){
    auto v=layoutViewport();
    if(!v.w||!v.h||bridge().scene)return {};
    return catalog().hint({v.w,v.h},bridge().minimum);
}
std::string Service::mcpLayoutGuide()const{
    const auto& b=bridge();
    if(b.scene){
        if(canvas::native::provider()!=this||!canPlan(b))return {};
        return schema('S',b.desktop)+
            " Preserve unchanged boxes where possible. Last declared VU boxes (name@x,y,w,h): "+
            (b.order.empty()?"none":b.order)+".";
    }
    return b.prepared?publicView(*this).layoutGuide(b.minimum):std::string{};
}
bool layoutPresented(){
    const auto& b=bridge();
    return layoutMode()&&b.active&&b.visible&&b.tab.web.connected()&&b.tab.browser.ready()&&b.drawn>0;
}
std::string prepareOrbit(std::string& user,bool hasEmail){
    discardOrbit();
    auto& b=bridge();
    // Redact even for a private, hidden or disconnected browser. Freeze the
    // window before the first model round, not after it chooses a capability.
    b.pending=b.interaction;
    b.pendingDocument=b.tab.document;
    const bool visible=currentWindow(b);
    const auto issue=b.intent.prepare(user,b.online&&visible,visible&&bridgeDiscover()?layoutMode():0);
    if(!issue.empty())return issue;
    // The external-controls experiment also uses the JSON planner for
    // layout alone. Without an explicit target, keep that path UI-only.
    // A contact address never offers a homepage or navigation authorization.
    if((b.scene||hasEmail)&&b.intent.target==WebIntent::Homepage)b.intent.target=WebIntent::None;
    b.prepared=currentWindow(b);
    return {};
}
std::string availableNavigation(){
    const auto& b=bridge();
    if(!canPlan(b))return {};
    if(!b.online)return {};
    if(b.intent.target==WebIntent::Literal)return "literal";
    if(b.scene)return {};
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
        return "Use canvas_layout with the following declaration directly as arguments. "
            "For a general layout change choose a different arrangement. Preserve other details for specific edits. "
            "Current arrangement="+b.layout+". "+schema(layoutMode(),b.desktop)+viewportHint();
    }
    if(b.online){
        if(b.scene)
            return b.intent.contract('S',b.tab.browser.ready(),b.desktop)+
                " These are independent Canvas nodes. No legacy toolbar or layout template. "
                "Use generous page space and compact, aligned controls with consistent gaps. "
                "While rearranging, preserve unchanged boxes when possible. Current VU boxes "
                "(name@x,y,w,h): "+(b.order.empty()?"none":b.order)+".";
        return b.intent.contract(b.mode,b.tab.browser.ready())+(b.tab.browser.ready()?"":viewportHint())+
            " Current arrangement="+b.layout+".";
    }
    return {};
}
namespace {
bool consumePlan(Bridge& b,bool controlsOnly){
    if(!b.planning||b.controlsOnly!=controlsOnly)return false;
    b.planning=false;
    return currentWindow(b)&&bridgeDiscover();
}
std::string checkControls(const Bridge& b,const std::string& json,Controls& plan,SceneView& view,
                          nlohmann::json* diagnostic=nullptr){
    std::string error;
    if(!compileControls(b.scene?'S':b.mode,json,plan,error,b.minimum,diagnostic,b.desktop))return error;
    if(b.scene&&!view.project(plan,b.scale,b.screen))return "unsupported_projection";
    return {};
}
std::string applyControls(Bridge& b,Controls& plan,SceneView& view){
    std::string layout=plan.free?"canvas03":plan.custom?"custom":plan.compact?"compact":"normal";
    if(plan.prefab&&!plan.declaration.empty()){
        const auto desc=canvas::native::parseDeclaration(plan.declaration);
        if(desc.value("variant","")=="reading")layout="reading";
        if(desc.value("variant","")=="daily")layout="daily";
    }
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
    if(b.controlsOnly&&b.tab.browser.ready()&&layout==b.layout&&order==b.order&&
       plan.declaration==b.declaration)return "unchanged";
    // A layout edit reuses the original session. Never reset its action cursor.
    auto binding=b.tab.browser.ready()?"relayout":"bind";
    if(!canvas::CoreClient{}.webAccess(b.mode,binding,"bound"))return "denied";
    if(plan.free){
        b.external=plan;
        b.tab.browser.bindExternal(plan,view.local);
        b.view=std::move(view);
        b.w=b.view.local[Part::Page].w;
        b.h=b.view.local[Part::Page].h;
    }else{
        b.tab.browser.install(b.mode,plan,b.online);
        b.tab.browser.resize(b.w,b.h);
    }
    b.tab.dirty=true;
    b.drawn=b.shown=0;
    b.declaration=std::move(plan.declaration);
    b.layout=layout;
    b.order=std::move(order);
    ++b.interaction;
    std::fprintf(stderr,"Orbit binding mode=%c layout=%s controls=%zu\n",b.mode,b.layout.c_str(),plan.order.size());
    return {};
}
}
// The window host ends the session. Drop pending model grants before
// the WebKit process and its document disappear.
void bridgeClose(){
    auto& b=bridge();
    discardOrbit();
    ++b.interaction;
    b.visible=b.requestWindow=false;
    b.drawn=b.shown=0;
    b.service.shownConditions.clear();
    b.tab.web.closeRequest();
    b.tab.clear();
}
bool bridgeConnected(){return bridge().tab.web.connected();}
bool bridgeCanVisit(){return bridge().tab.ready();}
bool bridgePrepareVisit(){
    auto& b=bridge();
    if(!b.active)return false;
    discardOrbit();
    // Resolve the initial preset with the same ACL as a later AI layout.
    // A live binding survives close/reopen and must never be overwritten.
    if(!b.tab.browser.ready()){
        Controls plan;
        SceneView view;
        std::string issue;
        if(!compileControls(b.mode,R"({"version":"0.3","ref":"app/orbit/NavigationBar@2.0.0","variant":"daily"})",
                            plan,issue,b.minimum)||!applyControls(b,plan,view).empty())return false;
    }
    return true;
}
bool bridgeVisit(const std::string& address){
    auto& b=bridge();
    if(!b.active||!b.tab.ready())return false;
    ++b.interaction;
    return b.tab.browser.userVisit(address);
}
bool bridgeFit(bool full){
    auto& b=bridge();
    if(!b.view.frame.w)return false;
    auto plan=b.external;
    if(full){
        // The floating controls of an external scene stay on the whiteboard.
        // Move the first row below the trusted caption only while maximized.
        plan.boxes[size_t(Part::Page)]={0,canvas::workspace::top,b.desktop.width,b.desktop.height-canvas::workspace::top};
        for(auto part:plan.order){
            auto& r=plan.boxes[size_t(part)];
            r.y=std::max(r.y,canvas::workspace::top+5);
        }
    }
    SceneView view;
    if(!view.project(plan,b.scale,b.screen))return false;
    b.tab.browser.bindExternal(plan,view.local);
    b.view=std::move(view);
    b.drawn=0;
    ++b.interaction;
    return true;
}
bool retryableLayout(const std::string& error){
    return canvas::native::repairable(error);
}
std::string installLayout(const std::string& args,nlohmann::json& diagnostic){
    auto& b=bridge();
    if(!consumePlan(b,true))return "stale";
    if(!layoutMode()||b.grant)return "denied";
    Controls plan;
    SceneView view;
    auto error=checkControls(b,args,plan,view,&diagnostic);
    if(error.empty())error=applyControls(b,plan,view);
    // Rebase the read-only receipt for this layout's own epoch increment.
    // Both planning flags stay consumed. A later user action still expires it.
    if(error.empty()){
        b.pending=b.interaction;
        b.requestWindow=true;
    }
    // Only pure, pre-authorization validation failures may be revised.
    // Keep the original frozen window and document, with no navigation grant.
    if(retryableLayout(error)&&currentWindow(b))b.planning=true;
    return error;
}
std::string installBinding(const std::string& json,bool& navigated,bool& canRepair){
    navigated=canRepair=false;
    auto& b=bridge();
    if(!consumePlan(b,false)||b.grant)return "stale";
    WebIntent::Plan plan;
    if(b.online){
        auto error=b.intent.validate(json,b.tab.browser.ready(),plan,b.scene);
        // This code is only returned after checking the exact non-null
        // destination. A declined or forged target never enters correction.
        if(error=="missing_initial_ui"&&layoutMode()&&currentWindow(b))
            canRepair=b.planning=true;
        if(!error.empty())return error;
        if(plan.url.empty()&&b.intent.target==WebIntent::Literal)return "target_not_selected";
    }else plan.ui=json;
    // Validate the entire composition BEFORE reserving a single-use open.
    // Only a rejected initial UI can re-enter planning, with the same target
    // and frozen session. A null visit never becomes a grant on retry.
    Controls controls;
    SceneView view;
    if(!plan.ui.empty()||!b.online){
        auto error=checkControls(b,plan.ui,controls,view);
        if(!error.empty()){
            if(layoutMode()&&!b.tab.browser.ready()&&(!b.online||!plan.url.empty())&&
               retryableLayout(error)&&currentWindow(b))
                canRepair=b.planning=true;
            return error;
        }
    }
    // Discovery and layout-only plans never obtain navigation permission.
    // The grant is local to this validated, single-use plan.
    if(!plan.url.empty()){
        if(b.turn==UINT32_MAX||!canvas::CoreClient{}.webAccess(b.mode,"reserve "+std::to_string(++b.turn),"reserved"))
            return "denied";
        b.grant=b.turn;
    }
    if(!plan.ui.empty()){
        auto error=applyControls(b,controls,view);
        if(!error.empty())return error;
    }
    // The layout configures the viewport before the first navigation.
    // A navigation receipt is not a TLS commit or a displayed document.
    if(!plan.url.empty()){
        const auto previous=b.tab.action;
        b.tab.opening=true;
        b.tab.browser.navigatePublic(plan.url);
        b.tab.opening=false;
        if(b.tab.action<=previous)return "navigation_refused";
        navigated=true;
        b.grant=0;
    }
    // Discovery, rejected plans and ordinary turns never expand a launcher.
    if(navigated||!plan.ui.empty())b.requestWindow=true;
    return {};
}
}
