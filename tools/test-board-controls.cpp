#include "board_controls.hpp"
#include <cassert>
#include <cstdio>

using demo::BoardControls;
using demo::Hit;
using demo::UI;

namespace {
void present(UI& ui) {
    ui.draw();
    auto& s=ui.model;
    s.presentedRevision=s.view.revision;
    s.presentedInteraction=s.interactionSerial;
    s.frameReady=true;
    ui.recordFrame(true);
    assert(ui.frame().ready);
}

cp::Id create(UI& ui,cp::Box box,bool interactive=false) {
    auto& s=ui.model;
    cp::Op op;
    op.kind="create";
    op.node.type="window";
    op.node.box=box;
    if(interactive){
        op.node.state["enabled"]={true,1,1};
        cp::Node toggle;
        toggle.type="switch";
        toggle.box={box.w-14,0,14,6};
        toggle.text="On";
        toggle.bindings["value"]=toggle.eventTarget="enabled";
        toggle.eventMap="value";
        op.node.children.push_back(toggle);
    }
    cp::Request req;
    req.request=s.next++;
    req.base=s.view.revision;
    req.viewport=s.view.viewport;
    req.turn=s.turn;
    req.purpose="workspace";
    req.fallback="keep";
    req.ops.push_back(op);
    assert(s.runtime.apply(req).status=="committed");
    s.view=s.runtime.inspect();
    return s.view.root.children.back().id;
}

Hit closeFor(const UI& ui,cp::Id id) {
    for(const auto& h:ui.hits)if(h.owner==id && BoardControls::owns(h))return h;
    return {};
}

void point(UI& ui,canvas::Rect box) {
    ui.mx=box.cx();
    ui.my=box.cy();
}

void checkPreviewAndSelection() {
    UI ui(1280,800);
    ui.cloud=ui.hostCursor=true;
    auto& s=ui.model;
    const auto id=create(ui,{11,15,24,12});
    s.aiRoots=s.adaptedRoots={id};
    assert(s.move(id,89,84) && s.runtime.manual(id));
    ui.selectedView=id;
    ui.working=true;
    present(ui);
    const auto bubble=ui.physical(ui.answerPreview());
    assert(bubble.cx()<ui.W/2 && ui.hit(bubble.cx(),bubble.cy()).action=="read");
    assert(ui.frame().views.at(id).clear && closeFor(ui,id).owner==id);
    ui.working=false;
    ui.answer="Ready";
    assert(s.showClock());
    const auto clock=s.view.find("clock")->id;
    assert(s.move(clock,95,39));
    ui.selectedView=clock;
    present(ui);
    assert(ui.frame().views.at(id).clear && !closeFor(ui,id).owner);
    // A local clock has the same displayed identity as any other root.
    // Registering it must not change the AI-owned set.
    assert(closeFor(ui,clock).owner==clock && ui.frame().views.at(clock).placed);
    assert(ui.frame().views.at(clock).id.matches(*s.view.get(clock)) && s.aiRoots==std::vector<cp::Id>{id});
    assert(ui.hit(bubble.cx(),bubble.cy()).action=="read");
    assert(s.move(id,11,15));
    present(ui);
    assert(ui.answerPreview().x==s.runtime.discover().area.w/2+6 && ui.frame().views.at(id).clear);
}

void exercise(int width,int height) {
    UI ui(width,height);
    ui.cloud=ui.hostCursor=true;
    auto& s=ui.model;
    const auto id=create(ui,{10,15,36,24},true);
    const auto area=s.runtime.discover().area;
    const auto other=create(ui,{area.w-12,area.h-10,8,6});
    const auto child=s.view.get(id)->children.front().id;
    s.aiRoots=s.adaptedRoots={id};
    present(ui);
    assert(!closeFor(ui,id).owner && !closeFor(ui,other).owner);
    auto card=ui.physical(s.view.get(id)->bounds);
    point(ui,card);
    present(ui);
    auto close=closeFor(ui,id);
    assert(close.owner==id && !closeFor(ui,child).owner);
    const auto toggle=ui.physical(s.view.get(child)->bounds);
    assert(!close.overlaps(toggle) && ui.hit(toggle.cx(),toggle.cy()).target==child);
    assert(ui.hit(card.cx(),card.cy()).action=="drag");
    assert(!close.contains(close.rect.x,close.rect.y));
    const auto pixel=close.rect.cy()*width+close.rect.cx();
    auto normal=ui.pixels[pixel];
    point(ui,close.rect);
    present(ui);
    assert(ui.pixels[pixel]!=normal && BoardControls::owns(ui.hit(ui.mx,ui.my)));
    point(ui,card);
    assert(!BoardControls::release(ui,close)); // released outside
    ui.mx=ui.my=-1;
    ui.selectedView=id;
    present(ui);
    assert(closeFor(ui,id).owner==id);
    ui.previewDrag(id,13,20);
    present(ui);
    assert(!closeFor(ui,id).owner);
    ui.drag={};
    assert(s.move(id,31,35) && s.runtime.manual(id));
    present(ui);
    point(ui,close.rect);
    assert(!BoardControls::release(ui,close)); // stale position
    close=closeFor(ui,id);
    point(ui,close.rect);
    assert(s.localEvent(child));
    assert(!BoardControls::release(ui,close)); // stale frame
    present(ui);
    assert(!BoardControls::release(ui,close)); // new frame, old press, same revision
    close=closeFor(ui,id);
    ui.hits.push_back({close.rect,"surface"});
    assert(!BoardControls::release(ui,close)); // higher surface got the release
    ui.panel=demo::Panel::Power;
    present(ui);
    assert(!closeFor(ui,id).owner && !BoardControls::release(ui,close));
    ui.panel=demo::Panel::None;
    assert(s.runtime.pin(id,true));
    s.view=s.runtime.inspect();
    present(ui);
    assert(!s.removeView(id)); // No explicit selection grant on this path.
    assert(!BoardControls::release(ui,close)); // superseded by pin
    close=closeFor(ui,id);
    point(ui,close.rect);
    s.runtime.busy(id);
    assert(!BoardControls::release(ui,close));
    s.runtime.busy(0);
    const auto next=s.next,rev=s.view.revision;
    s.next=1; // simulate a transaction rejected after staging the unpin
    assert(!BoardControls::release(ui,close));
    assert(s.runtime.revision()==rev && s.runtime.inspect().get(id)->pinned);
    s.next=next;
    assert(BoardControls::release(ui,close)==id);
    assert(!s.frameReady && !s.view.get(id) && !s.view.get(child) && s.view.get(other));
    assert(s.aiRoots.empty() && s.adaptedRoots.empty() && !s.runtime.manual(id));
    assert(!BoardControls::release(ui,close));
    // A plain, unowned top-level View remains closable with model assistance off.
    s.runtime.suppress(true);
    ui.selectedView=0;
    point(ui,ui.physical(s.view.get(other)->bounds));
    present(ui);
    assert(ui.hit(ui.mx,ui.my).action=="drag");
    close=closeFor(ui,other);
    point(ui,close.rect);
    present(ui);
    assert(BoardControls::release(ui,close)==other && s.view.root.children.empty());
}
}

int main() {
    checkPreviewAndSelection();
    exercise(1024,768);
    exercise(1920,1080);
    std::puts("PASS whiteboard user close, hover, selection, hit order and atomic unpin");
}
