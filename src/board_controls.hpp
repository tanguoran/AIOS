#pragma once
#include "protocol_ui.hpp"

namespace demo {

// Trusted whiteboard chrome. Only the display owner adds these hits, after
// the root's children and before higher windows, app surfaces and overlays.
struct BoardControls {
    static bool owns(const Hit& h) {
        return h.owner && !h.target && h.action.rfind("view/close/",0)==0;
    }

    static void draw(UI& ui,const cp::Node& root,Rect bounds) {
        if(!ui.cloud || ui.panel!=Panel::None || ui.drag.owner || !root.id ||
           root.internal || !root.visible || (ui.selectedView!=root.id && !bounds.contains(ui.mx,ui.my)))return;
        const auto r=button(ui,root.id,bounds);
        if(r.w<1 || r.x<ui.clip.x || r.y<ui.clip.y ||
           r.x+r.w>ui.clip.x+ui.clip.w || r.y+r.h>ui.clip.y+ui.clip.h)return;
        // Local control changes and resizes can leave the scene revision intact.
        const auto action="view/close/"+std::to_string(ui.model.interactionSerial)+"/"+
                          std::to_string(ui.model.view.viewport);
        const Hit close{r,action,root.id,0,ui.model.view.revision,r.w/2};
        ui.hits.push_back(close);
        const bool hover=close.contains(ui.mx,ui.my);
        ui.box(r,hover?0xd63846:ui.darkChrome?0x546986:0xd3deed,r.w/2);
        if(!hover && r.w>4)ui.box({r.x+1,r.y+1,r.w-2,r.h-2},ui.darkChrome?0x293a55:0xf8faff,r.w/2-1);
        const auto stroke=hover?0xffffff:ui.darkChrome?0xd1def1:0x475c77;
        const float weight=std::max(1.f,r.w*.066f);
        const int a=std::max(1,int(std::round(r.w*.19)));
        ui.line(r.cx()-a,r.cy()-a,r.cx()+a,r.cy()+a,stroke,weight);
        ui.line(r.cx()-a,r.cy()+a,r.cx()+a,r.cy()-a,stroke,weight);
    }

    // Called after releasing capture. Require the same frontmost button in
    // the last successfully written frame. Never retarget a neighbouring view.
    static Id release(UI& ui,const Hit& pressed) {
        auto& s=ui.model;
        const auto& frame=ui.frame();
        if(!owns(pressed) || !ui.cloud || ui.panel!=Panel::None || ui.drag.owner ||
           !pressed.contains(ui.mx,ui.my) || s.runtime.captured() ||
           !s.frameReady || !frame.ready || pressed.revision!=s.view.revision ||
           frame.revision!=s.view.revision || frame.viewport!=s.view.viewport ||
           frame.interaction!=s.interactionSerial || s.presentedRevision!=frame.revision ||
           s.presentedInteraction!=frame.interaction || s.runtime.revision()!=frame.revision ||
           s.runtime.discover().viewport!=frame.viewport || s.runtime.currentTurn()!=s.turn)return 0;
        const auto now=ui.hit(ui.mx,ui.my);
        if(!owns(now) || now.action!=pressed.action || now.owner!=pressed.owner || now.revision!=pressed.revision ||
           !same(now.rect,pressed.rect))return 0;
        const auto id=now.owner;
        const auto& roots=s.view.root.children;
        auto root=std::find_if(roots.begin(),roots.end(),[&](const auto& n){return n.id==id;});
        if(root==roots.end() || root->internal || !root->visible ||
           !same(now.rect,button(ui,id,ui.physical(root->bounds))))return 0;
        auto visible=root->bindings.find("visible");
        if(visible!=root->bindings.end() && !s.localValue(visible->second))return 0;

        // A physical close is independent of AI edit grants. Stage unpin and
        // removal together so a rejected edit can never leave a view unpinned.
        auto candidate=s.runtime;
        if(root->pinned && !candidate.pin(id,false))return 0;
        cp::Request req;
        req.base=candidate.revision();
        req.viewport=frame.viewport;
        req.request=s.next;
        req.turn=s.turn;
        req.purpose="workspace";
        req.fallback="关闭视图失败";
        cp::Op op;
        op.kind="remove";
        op.target=id;
        req.ops.push_back(std::move(op));
        const auto receipt=candidate.apply(req);
        if(receipt.status!="committed" || receipt.replay)return 0;
        auto view=candidate.inspect();
        if(view.get(id))return 0;
        s.runtime=std::move(candidate);
        s.view=std::move(view);
        ++s.next;
        ++s.interactionSerial;
        for(auto* list:{&s.aiRoots,&s.adaptedRoots})
            list->erase(std::remove(list->begin(),list->end(),id),list->end());
        if(s.selected.chart && !s.view.get(s.selected.chart))s.selected={};
        s.frameReady=false;
        return id;
    }

private:
    static bool same(Rect a,Rect b) {
        return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;
    }
    static Rect button(const UI& ui,Id owner,Rect bounds) {
        const int shortSide=std::min(bounds.w,bounds.h);
        const int inset=std::min(shortSide/10,std::max(1,int(std::round(ui.unit*.55))));
        // Preserve a drag corridor through the centre of short chips. A
        // tall, narrow object still has room to grab it below the button.
        const int axis=bounds.h>bounds.w*2?bounds.h:bounds.w;
        const int half=(axis-1)/2;
        const int d=std::min({shortSide-2*inset,half-inset,std::max(16,int(std::round(ui.unit*3.6)))});
        const int left=bounds.x+inset, right=bounds.x+bounds.w-inset-d;
        const int top=bounds.y+inset, bottom=bounds.y+bounds.h-inset-d;
        const Rect corners[]={{right,top,d,d},{left,top,d,d},{right,bottom,d,d},{left,bottom,d,d}};
        // Prefer a free corner. A full-window control still needs its centre
        // for taps, keyboard focus and presentation verification.
        for(auto r:corners){
            if(std::none_of(ui.hits.begin(),ui.hits.end(),[&](const Hit& h){
                return h.owner==owner && h.action!="drag" && !owns(h) && h.overlaps(r);
            }))return r;
        }
        return corners[0];
    }
};
} // namespace demo
