#pragma once
#include "capability_registry.hpp"
#include "protocol_ui.hpp"
#include "personal_data.hpp"

namespace ai::desktop {
using namespace canvas::wm;
using std::string;

inline const char* stateName(Status s){
    switch(s){
        case Status::Starting:return "starting";
        case Status::Running:return "running";
        case Status::Idle:return "idle";
        case Status::Exited:return "exited";
        case Status::Background:return "background";
        case Status::Failed:return "failed";
        default:return "absent";
    }
}
inline bool live(const Windows& wm,App a){
    return a!=App::None&&a<App::Count&&wm.status[unsigned(a)]!=Status::Absent;
}
inline Json catalog(const Windows& wm){
    Json list=Json::array();
    for(auto a:canvas::wm::apps)if(a!=App::Orbit&&live(wm,a))
        list.push_back({{"id",code(a)},{"name",label(a)},{"state",stateName(wm.status[unsigned(a)])}});
    return list;
}
inline Json launcher(const demo::UI& ui){
    const auto& d=ui.dock;
    auto keys=Json::array();
    for(auto a:canvas::wm::apps)if(live(ui.windows,a))keys.push_back(code(a));
    for(auto key:{"folders","inbox","library","preferences"})keys.push_back(key);
    Json spec={{"keys",keys},{"visible",d.showing()},{"accent",d.design.accent},
               {"preset",d.design.compact?"compact":"grid"}};
    if(!d.design.slots.empty()){
        Json items=Json::array();
        for(auto& s:d.design.slots){
            const auto& b=s.box;
            Json item={{"key",s.key},{"x",b.x},{"y",b.y},{"w",b.w},{"h",b.h},{"style",s.row?"row":"tile"}};
            if(!s.tone.empty())item["tone"]=s.tone;
            items.push_back(item);
        }
        spec["slots"]=std::move(items);
    }
    return spec;
}
inline void observe(const demo::UI& ui,Json& board){
    const auto& wm=ui.windows;
    const auto& d=ui.dock;
    if(d.enabled)board["dock"]=launcher(ui);
    auto list=catalog(wm);
    if(!list.empty())board["linux_apps"]=std::move(list);
    // IDs originate in the compositor, not clients. Never include an XDG
    // title, command line, page, text input, dialog contents or image.
    for(const auto& w:wm.written){
        const auto& b=w.box;
        if(w.key.kind==Kind::Launcher){
            board["windows"].push_back({{"role","dock_card"},{"title","程序坞"},{"tool","dock_card"},
                {"bounds",{b.x,b.y,b.w,b.h}},{"state","visible"},{"page",d.page+1},
                {"view",d.menu==Dock::Menu::Apps?"apps":d.menu==Dock::Menu::Windows?"windows":"group"}});
        }else if(w.key.kind==Kind::Linux&&!w.popup&&!w.modal){
            bool blocked=false;
            for(const auto& child:wm.written)
                if(child.modal&&child.parent==w.key&&child.app==w.app&&!child.minimized)blocked=true;
            board["windows"].push_back({{"role","linux_app"},{"title",label(w.app)},{"app",code(w.app)},
                {"window",w.key.token()},{"tool","linux_app"},{"bounds",{b.x,b.y,b.w,b.h}},
                {"focused",wm.focused()==w.key},{"dialog",blocked},{"state",w.minimized?"minimized":"visible"}});
        }
    }
}

inline Json tools(bool linuxAvailable){
    const Json tones={"blue","mint","violet","amber","rose","slate"};
    auto number=[](int min,int max)->Json{return {{"type","integer"},{"minimum",min},{"maximum",max}};};
    auto slot=objectSchema({
        {"key",{{"type","string"},{"description","Exact identity from board.dock.keys, once only."}}},
        {"x",number(0,68)},{"y",number(0,29)},{"w",number(12,80)},{"h",number(7,36)},
        {"style",{{"type","string"},{"enum",{"tile","row"}}}},
        {"tone",{{"type","string"},{"enum",tones}}}});
    slot["required"]={"key","x","y","w","h"};
    auto position=objectSchema({{"x",number(0,65535)},{"y",number(canvas::workspace::top,65535)}});
    position["required"]={"x","y"};
    auto card=objectSchema({
        {"action",{{"type","string"},{"enum",{"show","hide","reset"}}}},
        {"view",{{"type","string"},{"enum",{"apps","windows"}}}},
        {"position",position},
        {"preset",{{"type","string"},{"enum",{"grid","compact"}}}},
        {"accent",{{"type","string"},{"enum",tones}}},
        {"slots",{{"type","array"},{"minItems",1},{"maxItems",14},{"items",slot}}}});
    card["required"]={"action"};
    Json out=Json::array();
    out.push_back(CapabilityRegistry::descriptor("dock_card",
        "Show, redesign, hide or reset the actual app launcher on the Canvas. Use show to edit. "
        "Show view apps (default) or windows (live overview). Optional position is the absolute x,y "
        "top left in VU, snapped to grid. Fit the 86x53 card above the bottom 10 VU of board.area_vu. "
        "Apps only: choose grid or compact to replace layout, or draw a custom first page using slots in a local "
        "80 x 36 VU area. Integer rectangles must not overlap. Tile min 12x13, row min 19x7. "
        "Unplaced entries remain on subsequent pages. Accent alone retains geometry. "
        "Hide or reset takes no other fields. Reset shows the default grid. Session only. "
        "Does not start any application. One call alone.",card));
    if(linuxAvailable){
        auto app=objectSchema({
            {"action",{{"type","string"},{"enum",{"open","close"}}}},
            {"app",{{"type","string"},{"description","Exactly one current board.linux_apps[].id. Never a name or path."}}},
            {"window",{{"type","string"},{"description","Use board.windows[].window for an existing Linux window. Required for closing one of several."}}}});
        app["required"]={"action","app"};
        out.push_back(CapabilityRegistry::descriptor("linux_app",
            "Open, focus or restore a native Linux app, or request graceful closure of one existing window. "
            "Only on explicit request. Use the current app ID. Do not substitute Orbit or a card. "
            "A close may leave an application in the background or waiting for user input. "
            "Cannot force quit, install, type, read content or pass arguments. One call alone.",app));
    }
    return out;
}

inline Json reject(const string& error){
    return {{"status","rejected"},{"error",error},{"verified",false},{"requested",false}};
}
inline string field(const Json& obj,const char* name){
    auto it=obj.find(name);
    return it!=obj.end()&&it->is_string()?it->get<string>():"";
}
inline bool known(const Json& obj,std::initializer_list<const char*> allowed){
    if(!obj.is_object())return false;
    for(auto it=obj.begin();it!=obj.end();++it)
        if(std::find(allowed.begin(),allowed.end(),it.key())==allowed.end())return false;
    return true;
}

// Validate a complete replacement off-screen, then bind just the allowed
// slot IDs. A rejected proposal cannot open, hide or reorder anything.
inline Json compose(const Json& args,const Json& offer,LauncherLayout& next){
    if(!known(args,{"action","view","position","accent","preset","slots"}))return reject("invalid_arguments");
    const auto action=field(args,"action");
    if(action=="reset"||action=="hide"){
        if(args.size()!=1)return reject("invalid_arguments");
        if(action=="reset")next={};
        return nullptr;
    }
    if(action!="show")return reject("invalid_arguments");
    if(args.contains("view")&&field(args,"view")!="apps"&&field(args,"view")!="windows")
        return reject("invalid_view");
    if(field(args,"view")=="windows"&&(args.contains("slots")||args.contains("preset")))
        return reject("invalid_view");
    if(args.contains("accent")){
        auto color=field(args,"accent");
        if(!LauncherLayout::validTone(color))return reject("invalid_accent");
        next.accent=color;
    }
    if(args.contains("preset")){
        auto name=field(args,"preset");
        if(name!="grid"&&name!="compact")return reject("invalid_preset");
        next.compact=name=="compact";
        next.slots.clear();
    }
    if(!args.contains("slots"))return nullptr;
    const auto& list=args.at("slots");
    const auto& keys=offer.at("keys");
    if(!list.is_array()||list.empty()||list.size()>14)return reject("invalid_slots");
    next.slots.clear();
    for(auto& item:list){
        auto key=field(item,"key");
        if(!known(item,{"key","x","y","w","h","style","tone"})||
           std::find(keys.begin(),keys.end(),key)==keys.end())return reject("invalid_slot_key");
        for(auto prop:{"x","y","w","h"})
            if(!item.contains(prop)||!aios::personal::integer(item.at(prop),0,80))return reject("invalid_slot_bounds");
        auto type=item.contains("style")?field(item,"style"):"tile";
        auto tone=field(item,"tone");
        if((type!="tile"&&type!="row")||(item.contains("tone")&&!LauncherLayout::validTone(tone)))
            return reject("invalid_slot_style");
        if(!next.append({key,{item.at("x").get<int>(),item.at("y").get<int>(),
                              item.at("w").get<int>(),item.at("h").get<int>()},type=="row",tone}))
            return reject("invalid_slot_layout");
    }
    return nullptr;
}

// Each mutation gets exactly one submission. Polling observes only the
// published stack and hit map; an absent window alone is never a close.
struct Operation {
    App app=App::None;
    Dock::Menu view=Dock::Menu::Apps;
    cp::Box placed{};
    Key target{};
    uint64_t frame=0;
    long long until=0;
    bool close=false,started=false;
    Json run(demo::UI& ui,const Json& offered,const string& name,const Json& args,long long now){
        const string action=field(args,"action");
        auto& wm=ui.windows;
        auto& d=ui.dock;
        frame=ui.frame().serial;
        if(name=="dock_card"){
            if(!d.enabled||!offered.contains("dock")||offered.at("dock")!=launcher(ui))return reject("stale");
            auto next=d.design;
            auto err=compose(args,offered.at("dock"),next);
            if(!err.is_null())return err;
            close=action=="hide";
            if(close)d.fold();
            else{
                const auto area=ui.model.runtime.discover().area;
                if(args.contains("position")){
                    const auto& pos=args.at("position");
                    if(!known(pos,{"x","y"})||pos.size()!=2||
                       !aios::personal::integer(pos.at("x"),0,area.w-Dock::cardWidth)||
                       !aios::personal::integer(pos.at("y"),canvas::workspace::top,area.h-Dock::railSpace-Dock::cardHeight))
                        return reject("invalid_position");
                }
                d.design=std::move(next);
                if(action=="reset")d.manual=false;
                view=field(args,"view")=="windows"?Dock::Menu::Windows:Dock::Menu::Apps;
                d.show(view);
                d.keys=false;
                if(args.contains("position")){
                    const auto& pos=args.at("position");
                    d.moveTo(area,pos.at("x").get<int>(),pos.at("y").get<int>());
                }else d.place(area);
                placed=d.box;
                wm.raise(d.key());
            }
            target=d.key();
            until=now+4000;
            return {{"status","pending"}};
        }
        if(name!="linux_app"||!wm.external||!offered.contains("linux_apps")||
           !known(args,{"action","app","window"})||(action!="open"&&action!="close"))
            return reject("invalid_arguments");
        app=appOf(field(args,"app"));
        if(!live(wm,app)||app==App::Orbit)return reject("unknown_app");
        const auto& listed=offered.at("linux_apps");
        if(std::none_of(listed.begin(),listed.end(),[&](const Json& a){
            return a.at("id")==code(app)&&a.at("name")==label(app);
        }))return reject("stale");
        close=action=="close";
        const bool specific=args.contains("window");
        const string token=field(args,"window");
        int count=0;
        for(const auto& row:offered.at("windows")){
            if(row.at("role")!="linux_app"||row.at("app")!=code(app))continue;
            auto found=std::find_if(wm.written.begin(),wm.written.end(),[&](const auto& w){
                return w.app==app&&!w.popup&&!w.modal&&w.key.token()==row.at("window");
            });
            if(found==wm.written.end())return reject("stale_window");
            ++count;
        }
        int actual=0;
        for(auto& w:wm.written)if(w.app==app&&!w.popup&&!w.modal){
            ++actual;
            if(specific?w.key.token()==token:(!target||!w.minimized))target=w.key;
        }
        if(count!=actual)return reject("stale_window");
        if(specific&&!target)return reject("unknown_window");
        if(close&&count>1&&!specific)return reject("ambiguous_window");
        const auto state=wm.status[unsigned(app)];
        if(!target){
            if(close)return reject("no_window");
            if(state==Status::Background)return reject("background");
            if(state==Status::Starting)return reject("starting");
            if(state==Status::Running)return reject("no_window");
            started=wm.external->launch(app);
            if(!started)return reject("unavailable");
        }else{
            if(close)for(const auto& w:wm.written)
                if(w.modal&&!w.minimized&&w.parent==target&&w.app==app)return reject("user_dialog");
            if(!wm.external->manage(ui,target,close?Action::Close:Action::Activate))
                return reject("unavailable");
        }
        d.fold();
        until=now+(close?6500:60000);
        return {{"status","pending"}};
    }
    Json observe(const demo::UI& ui,bool ready,long long now)const{
        const auto& wm=ui.windows;
        const auto& d=ui.dock;
        auto result=[&](bool verified,const char* state)->Json{
            Json out={{"status",verified?"committed":"unconfirmed"},{"verified",verified},
                      {"requested",true},{"state",state}};
            if(app!=App::None){
                out["app"]=code(app);
                out["app_state"]=stateName(wm.status[unsigned(app)]);
                out["action"]=close?"close":"open";
            }
            return out;
        };
        if(ready&&ui.frame().serial!=frame){
            if(app==App::None){
                const bool present=wm.get(target)&&d.showing()&&d.key()==target;
                const bool hit=std::any_of(ui.hits.begin(),ui.hits.end(),[&](auto& h){
                    return h.window==target&&h.action=="dock/fold";
                });
                if(close&&!d.open&&!present&&!hit)return result(true,"hidden");
                if(!close&&present&&hit&&wm.focused()==target){
                    const auto& b=wm.get(target)->box;
                    if(d.menu!=view||b.x!=placed.x||b.y!=placed.y||b.w!=placed.w||b.h!=placed.h)
                        return result(false,"changed");
                    for(int i=0;i<d.visible();++i){
                        const auto id="dock/"+d.rows[d.first()+i].id;
                        if(std::none_of(ui.hits.begin(),ui.hits.end(),[&](auto& h){
                            return h.window==target&&h.action==id&&ui.hit(h.rect.cx(),h.rect.cy()).action==id;
                        }))return result(false,"incomplete_hits");
                    }
                    return result(true,"shown");
                }
            }else{
                auto state=wm.status[unsigned(app)];
                if(state==Status::Absent||state==Status::Failed)return result(false,"unavailable");
                if(close){
                    if(!wm.get(target)&&wm.external&&wm.external->withdrawn(target)&&
                       std::none_of(ui.hits.begin(),ui.hits.end(),
                        [&](auto& h){return h.window==target;}))return result(true,"window_closed");
                    for(auto& w:wm.written)
                        if(w.app==app&&w.modal&&w.parent==target&&!w.minimized)return result(false,"user_dialog");
                }else if(auto w=wm.get(wm.focused());w&&w->app==app&&!w->popup&&!w->minimized&&
                         (started||w->key==target||(w->modal&&w->parent==target))){
                    if(std::any_of(ui.hits.begin(),ui.hits.end(),[&](auto& h){
                        return h.window==w->key&&h.action=="linux/content";
                    }))return result(true,started?"opened":"activated");
                }
            }
        }
        if(now>=until)return result(false,"not_confirmed");
        return nullptr;
    }
};
} // namespace ai::desktop
