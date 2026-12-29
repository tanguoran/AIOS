#include "arrange_service.hpp"
#include "card_arranger.hpp"
#include "protocol_ui.hpp"
#include "folder_cards.hpp"
#ifdef AIOS_ORBIT
#include "host.hpp"
#include "linux_host.hpp"
#endif
#ifdef AIOS_WEB_CARDS
#include "cards-host.hpp"
#endif
#include <tuple>

namespace canvas::arrange {
using wm::Kind;
namespace {
bool same(const wm::Placement& a,const wm::Placement& b){
    return equal(a.box,b.box)&&a.full==b.full&&(!a.full||equal(a.normal,b.normal));
}
bool order(const Item& a,const Item& b){
    auto key=[](wm::Key k){return std::make_tuple(k.kind,k.id,k.generation);};
    return key(a.key)<key(b.key);
}
}
int State::index(wm::Key key)const{
    for(size_t i=0;i<items.size();++i)if(items[i].key==key)return int(i);
    return -1;
}
bool State::matches(const State& b)const{
    if(error||b.error||!equal(area,b.area)||items.size()!=b.items.size())return false;
    for(size_t i=0;i<items.size();++i){
        const auto& x=items[i];
        const auto& y=b.items[i];
        if(x.key!=y.key||x.version!=y.version||x.tile.locked!=y.tile.locked||
           bool(x.tile.minW)!=bool(y.tile.minW)||bool(x.tile.minH)!=bool(y.tile.minH)||
           !same(x.placement,y.placement))return false;
    }
    return true;
}

State Service::read()const{
    const auto& s=ui.model;
    State state;
    state.area=workspace::usable(s.runtime.discover().area);
    auto fail=[](const char* error){State result;result.error=error;return result;};
    if(!ui.dock.enabled||!s.runtime.discover().gridFrames)return fail("unavailable");
    if(!s.frameReady||!ui.frame().ready||s.presentedRevision!=s.runtime.revision()||
       s.presentedInteraction!=s.interactionSerial)return fail("frame_unavailable");
    if(s.runtime.captured()||ui.drag.owner||ui.prefs.dragging||ui.transcript.placing||
       ui.dock.dragging||folders.captured()||ui.folders.dragging)return fail("busy");
#ifdef AIOS_ORBIT
    if((ui.appHost&&(ui.appHost->captured()||ui.appHost->window().state=="pending"))||
       (ui.linuxHost&&ui.linuxHost->captured()))return fail("busy");
#endif
#ifdef AIOS_WEB_CARDS
    if(ui.cardsHost&&(ui.cardsHost->captured()||ui.cardsHost->busy()||ui.cardsHost->restoring()))
        return fail("busy");
#endif
    for(const auto& w:ui.windows.written){
        const auto k=w.key;
        if(w.minimized||k.kind==Kind::Launcher)continue;
        if(w.popup||w.modal)return fail("finish_dialog");
        Item item;
        item.key=k;
        auto& p=item.placement;
        auto& tile=item.tile;
        p.box=w.box;
        switch(k.kind){
        case Kind::Board:{
            const auto& roots=s.view.root.children;
            auto n=std::find_if(roots.begin(),roots.end(),[&](const auto& r){return r.id==k.id;});
            if(n==roots.end()||!n->visible||n->generation!=k.generation)return fail("scene_changed");
            p.box=n->bounds;
            tile.locked=n->pinned;
            item.version=n->contentRevision;
            break;
        }
        case Kind::Folder:{
            auto* v=ui.folders.get(k.id);
            if(!v||v->minimized)return fail("scene_changed");
            p={v->box,v->normal,v->maximized};
            tile.minW=demo::folder::minWidth;tile.minH=demo::folder::minHeight;
            tile.natural={0,0,demo::folder::normalWidth,demo::folder::normalHeight};
            break;
        }
        case Kind::Settings:
            if(!ui.prefs.visible()||ui.prefs.generation!=k.generation)return fail("scene_changed");
            p.box=ui.prefs.box;
            break;
        case Kind::Answer:
            // Floating chat belongs to the user, never a model-editable reference.
            if(!ui.transcript.open)continue;
            p.box=ui.transcript.box;
            tile.locked=true;
            break;
#ifdef AIOS_ORBIT
        case Kind::Orbit:{
            if(!ui.appHost)return fail("scene_changed");
            const auto& host=*ui.appHost;
            const auto live=host.window();
            if(live.state!="visible"&&live.state!="collapsed")return fail("scene_changed");
            p={live.bounds,host.normalBounds(),live.maximized};
            const auto actions=host.windowActions();
            tile.locked=live.launcher||std::find(actions.begin(),actions.end(),"resize")==actions.end();
            if(!tile.locked){
                const auto minimum=host.minimumSize(ui);
                tile.minW=minimum.w;tile.minH=minimum.h;
            }
            break;
        }
        case Kind::Linux:
            if(!ui.linuxHost||!ui.linuxHost->arrangementFrame(k,p))return fail("busy");
            if(!w.fixedSize){
                tile.minW=std::min(w.box.w,45);
                tile.minH=std::min(w.box.h,27);
            }
            break;
#endif
#ifdef AIOS_WEB_CARDS
        case Kind::Web:{
            bool flexible=false;
            if(!ui.cardsHost||!ui.cardsHost->arrangementFrame(ui,k,p,flexible,item.version))
                return fail("frame_unavailable");
            if(flexible){
                // A readable viewport floor for a responsive document. Avoid
                // turning a small utility into a screen-sized empty panel.
                auto natural=p.full?p.normal:p.box;
                tile.minW=std::max(web::minWidth,workspace::up(natural.w*2/3));
                tile.minH=std::max(web::minHeight+web::bar,workspace::up(natural.h*2/3));
                tile.maxW=natural.w*2;tile.maxH=natural.h*2;
            }
            break;
        }
#endif
        default:return fail("unsupported_window");
        }
        if(!equal(w.box,p.box)||p.full!=w.maximized)return fail("scene_changed");
        tile.box=p.box;
        if(!tile.natural.w)tile.natural=p.full?p.normal:p.box;
        state.items.push_back(item);
    }
    std::sort(state.items.begin(),state.items.end(),order);
    // Preserve intrinsic limits when switching layout styles repeatedly.
    if(canUndo(state))for(size_t i=0;i<state.items.size();++i){
        auto& t=state.items[i].tile;
        const auto b=t.box;
        t=last->before.items[i].tile;
        t.box=b;
    }
    return state;
}

// All lookups, grants, minimum sizes, obstacles and the entire plan have
// been checked on the display thread. The only fallible geometry mutation
// builds a private Canvas tree first. Repaint, publish hits and issue app
// buffer acknowledgements through the normal compositor, once per batch.
bool Service::publish(const State& before,const State& after){
    vector<cp::Shift> native;
    for(size_t i=0;i<before.items.size();++i){
        const auto& a=before.items[i];
        const auto& b=after.items[i];
        if(same(a.placement,b.placement))continue;
        if(a.tile.locked)return false;
        if(a.key.kind==Kind::Board)
            native.push_back({a.key.id,a.placement.box,b.placement.box});
    }
    if(!native.empty()){
        if(!ui.model.runtime.arrangeFrames(native))return false;
        ui.model.view=ui.model.runtime.inspect();
    }
    for(size_t i=0;i<before.items.size();++i){
        const auto& a=before.items[i];
        const auto& p=after.items[i].placement;
        if(same(a.placement,p))continue;
        switch(a.key.kind){
        case Kind::Settings:ui.prefs.box=p.box;break;
        case Kind::Folder:folders.arrangeFrame(*ui.folders.get(a.key.id),p);break;
#ifdef AIOS_ORBIT
        case Kind::Linux:ui.linuxHost->arrangeFrame(ui,a.key,p);break;
        case Kind::Orbit:ui.appHost->arrangeFrame(ui,p.box,p.normal,p.full);break;
#endif
#ifdef AIOS_WEB_CARDS
        case Kind::Web:ui.cardsHost->arrangeFrame(ui,int(a.key.id),p);break;
#endif
        default:break;
        }
    }
    target=after;
    serial=ui.frame().serial;
    return true;
}
bool Service::verified() const{
    return ui.frame().serial>serial&&target.matches(read());
}
Result Service::run(Options options,bool undo,const State* offered){
    State before=read();
    if(before.error)return {before.error};
    if(offered&&!offered->matches(before))return {"scene_changed"};
    if(ui.panel!=demo::Panel::None||ui.typing)return {"busy"};
    const bool current=canUndo(before);
    State after=before;
    if(undo){
        if(!last)return {"nothing_to_undo"};
        if(!current)return {"scene_changed"};
        after=last->before;
    }else if(!current||!(last->options==options)){
        vector<Tile> input;
        for(const auto& item:before.items)input.push_back(item.tile);
        const auto plan=solve(before.area,input,options);
        if(!plan)return {plan.error};
        for(size_t i=0;i<plan.boxes.size();++i){
            auto& item=after.items[i];
            const auto b=plan.boxes[i];
            if(equal(b,item.placement.box))continue;
            item.placement={b,b,false};
            item.tile.box=b;
        }
    }
    Result result;
    for(size_t i=0;i<before.items.size();++i){
        const auto& item=before.items[i];
        if(item.tile.locked)continue;
        const auto a=item.placement.box,b=after.items[i].placement.box;
        ++result.count;
        result.moved+=a.x!=b.x||a.y!=b.y;
        result.resized+=a.w!=b.w||a.h!=b.h;
    }
    if(result.changed()){
        if(!publish(before,after))return {"scene_changed"};
        if(undo)last.reset();
        else last=History{std::move(before),std::move(after),options};
    }
    ui.arrangementUndo=last.has_value();
    return result;
}
} // namespace canvas::arrange
