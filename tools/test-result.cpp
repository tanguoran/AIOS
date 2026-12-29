// Local evidence tests. No model, cloud credentials or tool dispatch.
#include "protocol_ui.hpp"
#include <cassert>
#include <cstdio>

namespace {
using ai::ResultGoal;
using ai::ResultVerification;
using cp::Node;

Node node(cp::Id id,std::string kind,cp::Box bounds){
    Node n;
    n.id=id;
    n.generation=n.contentRevision=4;
    n.type=std::move(kind);
    n.bounds=bounds;
    return n;
}

void present(demo::UI& ui,bool success){
    auto& s=ui.model;
    s.frameReady=false;
    ui.draw();
    if(success){
        s.presentedRevision=s.view.revision;
        s.presentedInteraction=s.interactionSerial;
        s.frameReady=true;
    }
    ui.recordFrame(success);
}

void rejected(){
    cp::Snapshot scene;
    scene.revision=3;
    for(int i=1;i<=3;++i)scene.root.children.push_back(node(i,"window",{i*40,20,30,30}));
    ai::FrameEvidence old;
    old.ready=true;
    old.revision=3;
    old.serial=old.hits=20;
    old.viewport=1;
    ResultVerification result;
    ResultGoal goal;
    goal.graphic=goal.schematic=goal.marker=true;
    result.begin(12,scene,goal);
    result.attempt(scene,"rejected","continuous_space",{},false,100);
    result.attempt(scene,"suppressed","area_limit",{},false,200);
    result.check(scene,old,0,true,220,5000);
    assert(result.action()&&result.attempts==2&&!result.commits&&!result.matched);
    assert(result.outcome=="not_submitted"&&result.reason=="area_limit");
    assert(result.feedback().find("未提交")!=std::string::npos);
    assert(result.feedback().find("空间不足")!=std::string::npos);
    for(const auto& issue:{"size_limit","invalid_request","continuous_space"}){
        result.attempt(scene,"rejected",issue,{},false,230);
        assert(!result.contentNotice().empty());
    }
    for(const auto& issue:{"protected","approval_required","interaction_changed","invalid_or_stale_target"}){
        result.attempt(scene,"rejected",issue,{},false,240);
        assert(result.contentNotice().empty());
    }
    result.begin(13,scene,goal);
    scene.revision=4;
    result.attempt(scene,"committed","",{1},true,10);
    result.check(scene,old,0,true,11,5000);
    assert(result.outcome=="partial"&&result.reason=="only_moved");
    result.begin(14,scene,{});
    assert(!result.action()&&result.outcome=="text");
}

void rendered(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    s.view.revision=3;
    ResultVerification result;
    ResultGoal goal;
    goal.required=goal.graphic=goal.control=true;
    result.begin(16,s.view,goal);
    result.attempt(s.view,"rejected","size_limit",{},false,50);
    auto root=node(7,"window",{60,40,36,35});
    auto g=node(8,"graphic",{62,42,31,18});
    cp::Mark mark;
    mark.type="line";
    mark.x=2;mark.x2=24;mark.y=mark.y2=8;
    mark.stroke="blue";
    g.marks.push_back(mark);
    auto b=node(9,"button",{62,62,15,5});
    b.text="Press";
    b.eventTarget="example.reset";
    b.eventMap="reset";
    root.state.emplace("example.reset",cp::Local{});
    root.children={g,b};
    s.view.root.children={root};
    s.view.revision=4;
    s.aiRoots={7};
    result.attempt(s.view,"committed","",{7},false,100);
    auto check=[&](long long now){
        result.check(s.view,ui.frame(),s.interactionSerial,s.frameReady,now,10000);
    };
    check(105);
    assert(result.outcome=="pending");
    present(ui,false);
    check(610);
    assert(result.outcome=="pending"&&ui.frame().serial==0&&!ui.frame().ready);
    auto late=result;
    late.check(s.view,ui.frame(),0,false,2100,10000);
    assert(late.outcome=="unconfirmed");
    late.check(s.view,ui.frame(),0,false,300,300);
    assert(late.outcome=="unconfirmed");
    present(ui,true);
    check(700);
    assert(result.outcome=="shown"&&result.matched==1&&result.commits==1&&result.attempts==2);
    assert(result.lastRefusal=="size_limit"&&result.frameRevision==4);
    auto stale=ui.frame();
    stale.hits=0;
    result.check(s.view,stale,0,true,730,10000);
    assert(result.outcome=="partial"&&result.reason=="control");
    ++s.interactionSerial;
    check(750);
    assert(result.outcome=="pending");
    ++s.view.revision;
    present(ui,true);
    check(800);
    assert(result.outcome=="shown"&&result.frameRevision==5&&result.revision==4);
    ui.transcript.begin("Question");
    ui.transcript.finish("A longer answer",{},false);
    ui.readAnswers();
    present(ui,true);
    check(850);
    assert(result.outcome=="unconfirmed"&&result.reason=="obscured");
    ui.blurAnswers(true);
    auto& live=s.view.root.children.front();
    ++live.generation;
    present(ui,true);
    check(900);
    assert(result.outcome=="invalidated");
    --live.generation;
    ++live.contentRevision;
    present(ui,true);
    check(920);
    assert(result.outcome=="invalidated");
    --live.contentRevision;
    goal.reuse=live.id;
    result.begin(17,s.view,goal);
    present(ui,true);
    check(950);
    assert(result.outcome=="reused"&&!result.commits);
    s.view.root.children.clear();
    check(1000);
    assert(result.outcome=="invalidated");
}

void liveEvidence(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    auto root=node(7,"window",{15,18,36,35});
    auto text=node(8,"text",{17,20,31,6});
    text.text="12:34:56";
    root.children={text};
    auto unrelated=node(10,"text",{80,20,30,6});
    unrelated.bindings["text"]="timeA.hms";
    s.aiRoots={7,10};
    s.view.root.children={root,unrelated};
    s.view.revision=4;
    ResultVerification check;
    ResultGoal goal;
    goal.required=true;
    goal.time=demo::TimeDisplay::Live;
    check.begin(16,s.view,goal);
    check.attempt(s.view,"committed","",{7},false,100);
    auto verify=[&](){
        present(ui,true);
        check.check(s.view,ui.frame(),0,true,120,1000);
    };
    verify();
    assert(check.outcome=="partial"&&check.reason=="missing_live_time");
    assert(ui.frame().views.at(10).hms&&!ui.frame().views.at(7).hms);
    goal.reuse=7;
    check.begin(17,s.view,goal);
    verify();
    assert(check.outcome=="not_submitted"&&check.reason=="missing_live_time");
    s.view.root.children.front().children.front().bindings["text"]="timeA.hms";
    verify();
    assert(check.outcome=="reused"&&check.matched==1);
    goal.time=demo::TimeDisplay::Analog;
    check.begin(18,s.view,goal);
    verify();
    assert(check.outcome=="not_submitted"&&check.reason=="missing_hands");
}

void captions(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    auto root=node(7,"window",{15,18,36,35});
    auto title=node(8,"text",{17,20,31,6});
    title.style="heading";
    title.publicTitle=true;
    title.text="Project Notes";
    auto body=node(9,"text",{17,30,30,6});
    body.text="Private body";
    root.children={title,body};
    s.view.root.children={root};
    s.aiRoots={7};
    s.view.revision=4;
    auto caption=[&](){
        present(ui,true);
        return ui.frame().views.at(7).captionText(s.view);
    };
    assert(caption()=="Project Notes");
    auto& children=s.view.root.children[0].children;
    children.resize(1);
    children[0].style.clear();
    children[0].text="Memos";
    assert(caption()=="Memos");
    children[0].internal=true;
    assert(caption().empty());
    children[0].internal=false;
    children[0].bindings["text"]="timeA.hms";
    assert(caption().empty());
    children[0].bindings.clear();
    children[0].visible=false;
    assert(caption().empty());
    children[0]=node(8,"graphic",{17,20,31,12});
    cp::Mark label;
    label.type="text";label.x=5;label.y=4;label.fill="ink";label.text="Diagram";
    children[0].marks.push_back(label);
    assert(caption()=="Diagram");
    children[0].marks[0].opacity=0;
    assert(caption().empty());
    present(ui,false);
    assert(!ui.frame().ready);
}

void removeView(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    cp::Request req;
    req.request=s.next++;
    req.version="0.2";
    for(auto name:{"memo","other","fixed","system","hidden","bound"}){
        auto& op=req.ops.emplace_back();
        op.kind="create";
        auto& root=op.node;
        root.name=name;
        root.type="window";
        root.box={int(req.ops.size())*22,18,20,16};
        auto& title=root.children.emplace_back();
        title.type="text";title.text=name;title.box={1,1,18,5};
        if(root.name=="other")root.state["kept"]={true,1,1};
        if(root.name=="hidden")root.visible=false;
        if(root.name=="bound"){
            root.state["shown"]={true,0,0};
            root.bindings["visible"]="shown";
        }
    }
    auto receipt=s.runtime.apply(req);
    assert(receipt.status=="committed");
    auto id=[&](const char* name){return receipt.created.at(name);};
    const auto memo=id("memo"),other=id("other"),fixed=id("fixed");
    s.aiRoots={memo,other,fixed,id("hidden"),id("bound")};
    s.adaptedRoots={memo,other};
    assert(s.runtime.pin(fixed,true));
    s.view=s.runtime.inspect();
    present(ui,true);
    assert(!s.removeView(0)&&!s.removeView(id("system"))&&!s.removeView(fixed));
    assert(!s.removeView(id("hidden"))&&!s.removeView(id("bound")));
    const auto child=s.view.get(memo)->children.front().id;
    assert(!s.removeView(child));
    // A bad last item must not dismiss preceding valid views.
    const auto next=s.next;
    for(auto invalid:{cp::Id{0},memo,child,id("system"),fixed,id("hidden"),id("bound")})
        assert(!s.removeViews({memo,other,invalid}));
    assert(s.next==next&&s.runtime.revision()==s.view.revision&&s.view.get(memo)&&s.view.get(other));
    assert(s.move(other,62,50)&&s.move(memo,22,50));
    assert(!s.removeView(memo)); // The new placement has not reached the display.
    present(ui,false);
    assert(!s.removeView(memo));
    present(ui,true);
    s.runtime.busy(other);
    assert(!s.removeView(memo));
    s.runtime.busy(0);
    ++s.interactionSerial;
    assert(!s.removeView(memo));
    present(ui,true);
    const auto before=s.view;
    const auto serial=ui.frame().serial;
    assert(ui.frame().views.at(memo).placed);
    assert(s.removeView(memo));
    assert(!s.view.get(memo)&&!s.view.get(child)&&!s.runtime.manual(memo));
    assert(s.view.revision==before.revision+1&&s.presentedRevision==before.revision);
    assert(s.aiRoots==std::vector<cp::Id>({other,fixed,id("hidden"),id("bound")}));
    assert(s.adaptedRoots==std::vector<cp::Id>{other});
    assert(s.runtime.manual(other)&&s.view.get(fixed)->pinned&&s.localValue("kept")==1);
    for(const auto& n:before.root.children)if(n.id!=memo){
        auto kept=s.view.get(n.id);
        assert(kept&&ai::ViewIdentity::from(n).matches(*kept));
        assert(kept->bounds.x==n.bounds.x&&kept->bounds.y==n.bounds.y);
    }
    present(ui,true);
    assert(ui.frame().ready&&ui.frame().serial>serial&&ui.frame().revision==s.view.revision);
    assert(!ui.frame().views.count(memo)&&ui.frame().views.at(other).placed);
    for(const auto& hit:ui.hits)assert(hit.owner!=memo);
    assert(!s.removeView(memo)&&!s.dismissed&&!s.runtime.suppressed());

    // The displayed selection can span manual, pinned and non-AI views.
    // A stale or hidden member must not release a pin or remove a subset.
    const auto current=s.view.revision;
    const auto system=id("system");
    for(auto invalid:{cp::Id{0},fixed,child,id("hidden"),id("bound")}){
        assert(!s.removeViews({system,other,fixed,invalid},true));
        assert(s.view.revision==current&&s.view.get(fixed)->pinned&&s.view.get(system)&&s.view.get(other));
    }
    s.runtime.suppress(true);
    assert(!s.removeViews({system,fixed},true));
    s.runtime.suppress(false);
    assert(s.removeViews({system,other,fixed},true));
    assert(s.view.revision==current+1&&!s.view.get(fixed)&&!s.view.get(system)&&!s.view.get(other));
    assert(s.view.get(id("hidden"))&&s.view.get(id("bound"))&&s.adaptedRoots.empty());
}

void removeViews(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    auto catalog=s.runtime.discover();
    catalog.maxOps=2;
    s.runtime=cp::Runtime(catalog);
    for(int i=0;i<3;++i){
        cp::Request req;
        req.version="0.2";
        req.request=s.next++;
        req.base=s.runtime.revision();
        auto& op=req.ops.emplace_back();
        op.kind="create";
        op.node.type="window";
        op.node.box={12+42*i,18,36,15};
        auto& body=op.node.children.emplace_back();
        body.type="text";
        body.box={2,4,32,6};
        if(i==1)body.text="Keep me";
        else body.bindings["text"]="timeA.hms";
        assert(s.runtime.apply(req).status=="committed");
    }
    s.view=s.runtime.inspect();
    for(const auto& root:s.view.root.children)s.aiRoots.push_back(root.id);
    s.adaptedRoots=s.aiRoots;
    const auto first=s.aiRoots[0],keep=s.aiRoots[1],last=s.aiRoots[2];
    const std::vector<cp::Id> clocks{last,first};
    present(ui,true);
    assert(!s.removeViews({})&&!s.removeViews(s.aiRoots)&&s.next==4); // Never split at maxOps.
    assert(s.move(first,12,42)&&s.move(keep,54,42));
    assert(!s.removeViews(clocks));
    present(ui,false);
    assert(!s.removeViews(clocks));
    present(ui,true);
    assert(ui.frame().views.at(first).hms&&ui.frame().views.at(last).hms);
    const auto before=s.view;
    const auto interaction=s.interactionSerial,next=s.next;
    s.runtime.busy(keep);
    assert(!s.removeViews(clocks));
    s.runtime.busy(0);
    for(int stale=0;stale<4;++stale){
        auto copy=s;
        if(stale==0)assert(copy.runtime.resize({0,0,159,100}));
        if(stale==1)assert(copy.runtime.pin(keep,true));
        if(stale==2)copy.runtime.turn(copy.turn+1);
        if(stale==3)++copy.interactionSerial;
        assert(!copy.removeViews(clocks)&&copy.next==next);
    }
    assert(s.next==next&&s.runtime.revision()==before.revision&&s.interactionSerial==interaction);
    assert(s.removeViews(clocks));
    assert(s.next==next+1&&s.view.revision==before.revision+1&&s.interactionSerial==interaction+1);
    assert(s.aiRoots==std::vector<cp::Id>{keep}&&s.adaptedRoots==s.aiRoots);
    assert(s.runtime.manual(keep)&&ai::ViewIdentity::from(*before.get(keep)).matches(*s.view.get(keep)));
    present(ui,true);
    for(auto id:clocks){
        assert(!s.view.get(id)&&!s.view.get(before.get(id)->children.at(0).id));
        assert(!s.runtime.manual(id)&&!ui.frame().views.count(id));
        for(const auto& hit:ui.hits)assert(hit.owner!=id);
    }
    assert(ui.frame().views.at(keep).placed&&!s.removeViews({keep,first})&&!s.removeViews(clocks));
    assert(s.view.get(keep)&&s.next==next+1&&!s.dismissed&&!s.runtime.suppressed());
}

void manualContent(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    cp::Request create;
    create.version="0.2";
    create.request=s.next++;
    auto& card=create.ops.emplace_back();
    card.kind="create";
    card.node.type="column";
    card.node.box={12,15,26,23};
    card.node.pad=2;
    auto& title=card.node.children.emplace_back();
    title.type="text"; title.text="Clock"; title.style="heading"; title.box={0,0,10,5};
    auto& value=card.node.children.emplace_back();
    value.type="text"; value.bindings["text"]="timeA.hms"; value.box={0,0,-1,6};
    auto& plot=card.node.children.emplace_back();
    plot.type="graphic"; plot.box={0,0,20,6};
    cp::Mark dot;
    dot.type="point"; dot.x=4; dot.y=3; dot.r=1; dot.fill="blue";
    plot.marks.push_back(dot);
    auto& privateLabel=card.node.children.emplace_back();
    privateLabel.type="text"; privateLabel.internal=true; privateLabel.box={0,0,10,2};
    auto& note=create.ops.emplace_back();
    note.kind="create";
    note.node.type="text"; note.node.text="hi"; note.node.box={65,15,14,8};
    assert(s.runtime.apply(create).status=="committed");
    s.view=s.runtime.inspect();
    const auto clock=s.view.root.children[0].id,hi=s.view.root.children[1].id;
    s.aiRoots=s.adaptedRoots={clock,hi};
    assert(s.move(clock,12,42)&&s.move(hi,65,42));
    present(ui,true);
    const auto before=s.view;
    const auto& children=before.get(clock)->children;
    const auto& frame=ui.frame().views.at(clock);
    assert(frame.hms&&!frame.red&&frame.captionText(before)=="Clock");
    assert(children[0].publicTitle&&!children[1].publicTitle&&!before.get(hi)->publicTitle);
    assert(frame.rendered==std::vector<cp::Id>({clock,children[0].id,children[1].id,children[2].id}));

    cp::Request edit;
    edit.assist=true; edit.version="0.2"; edit.base=before.revision;
    auto& rename=edit.ops.emplace_back();
    rename.kind="patch"; rename.target=children[0].id;
    rename.fields={"text","w"}; rename.node.text="Tokyo Clock"; rename.node.box.w=-1;
    auto& color=edit.ops.emplace_back();
    color.kind="patch"; color.target=children[2].id; color.fields={"marks"};
    dot.fill="red"; color.node.marks={dot};
    auto& word=edit.ops.emplace_back();
    word.kind="patch"; word.target=hi; word.fields={"text","style"};
    word.node.text="OK"; word.node.style="strong";
    const std::vector<cp::Id> allow{clock,hi};
    auto reject=[&](cp::Request r,const std::vector<cp::Id>& ids){
        r.request=s.next++;
        auto receipt=s.runtime.applyLayout(r,{},ids);
        assert(receipt.status=="rejected"&&s.runtime.revision()==edit.base);
        assert(s.runtime.inspect().get(children[0].id)->text==s.view.get(children[0].id)->text);
    };
    reject(edit,{});
    reject(edit,{clock}); // The last target lacks a grant. Nothing is published.
    reject(edit,{clock,clock,hi});
    for(auto id:{children[1].id,children[3].id}){
        auto copy=edit;
        copy.ops.back().target=id;
        reject(copy,allow); // Bound text and private descendants are not writable.
    }
    for(auto kind:{"remove","move","patch"}){
        auto copy=edit;
        auto& op=copy.ops.back();
        op={}; op.kind=kind; op.target=hi;
        if(op.kind=="move"){op.node.box.x=65; op.node.box.y=42;}
        if(op.kind=="patch"){op.fields={"w","text"};op.node.box.w=-1;op.node.text="NO";}
        reject(copy,allow);
    }
    s.runtime.busy(hi);
    reject(edit,allow);
    s.runtime.busy(0);
    auto pinned=s.runtime;
    assert(pinned.pin(hi,true));
    auto stale=edit;
    stale.request=s.next++;
    assert(pinned.applyLayout(stale,{},allow).error=="stale_scene");
    stale.base=pinned.revision(); stale.request=s.next++;
    assert(pinned.applyLayout(stale,{},allow).error=="denied");
    assert(pinned.inspect().get(hi)->text=="hi");

    edit.request=s.next++;
    assert(s.runtime.applyLayout(edit,{},allow).status=="committed");
    assert(s.runtime.applyLayout(edit,{},allow).replay);
    assert(s.runtime.applyLayout(edit,{}).error=="id_conflict");
    s.view=s.runtime.inspect();
    assert(s.view.revision==before.revision+1&&s.view.get(hi)->text=="OK");
    assert(s.view.get(clock)->bounds.w==27); // 26 requested VU, nine grid cells
    assert(s.view.get(children[0].id)->bounds.w==23); // full width, less padding
    for(auto id:allow){
        auto a=before.get(id),b=s.view.get(id);
        assert(s.runtime.manual(id)&&a->generation==b->generation&&b->contentRevision==s.view.revision);
        assert(a->bounds.x==b->bounds.x&&a->bounds.y==b->bounds.y&&
               a->bounds.w==b->bounds.w&&a->bounds.h==b->bounds.h);
    }
    assert(ui.proof(s.runtime,{clock},false,s.adaptedRoots).empty());
    present(ui,true);
    const auto& shown=ui.frame().views.at(clock);
    assert(shown.id.matches(*s.view.get(clock))&&shown.hms&&shown.red&&shown.captionText(s.view)=="Tokyo Clock");
    edit.base=s.view.revision;
    reject(edit,{}); // No surviving grant after success.

    cp::Request restyle;
    restyle.version="0.2"; restyle.assist=true; restyle.request=s.next++; restyle.base=s.view.revision;
    auto& style=restyle.ops.emplace_back();
    style.kind="patch"; style.fields={"style"}; style.target=hi; style.node.style="heading";
    assert(s.runtime.applyLayout(restyle,{},{hi}).status=="committed");
    s.view=s.runtime.inspect();
    present(ui,true);
    // Changing a font cannot upgrade private text to a public title.
    assert(!s.view.get(hi)->publicTitle&&!s.view.get(hi)->isHeading());
    assert(ui.frame().views.at(hi).body&&ui.frame().views.at(hi).captionRank<3);
}

void graphics(){
    demo::UI ui(1280,800);
    ui.cloud=true;
    auto& s=ui.model;
    ResultVerification result;
    ResultGoal goal;
    goal.graphic=goal.schematic=goal.marker=goal.red=true;
    result.begin(18,s.view,goal);
    auto root=node(7,"window",{15,18,36,35});
    auto g=node(8,"graphic",{17,20,31,18});
    cp::Mark mark;
    mark.type="point";mark.x=4;mark.y=3;mark.fill="red";mark.r=1;
    g.marks.push_back(mark);
    auto label=node(9,"text",{17,40,30,6});
    label.text="Example";
    root.children={g,label};
    s.view.root.children={root};
    s.aiRoots={7};
    s.view.revision=4;
    result.attempt(s.view,"committed","",{7},false,100);
    auto check=[&](std::string q){
        present(ui,true);
        result.check(s.view,ui.frame(),0,true,150,1000,q);
    };
    check("Where is Example?");
    assert(result.outcome=="partial");
    auto& marks=s.view.root.children[0].children[0].marks;
    for(int y:{6,8,10}){
        cp::Mark line;
        line.type="line";line.stroke="blue";
        line.y=line.y2=y;line.x=1;line.x2=22;
        marks.push_back(line);
    }
    check("Where is Other?");
    assert(result.outcome=="partial"&&result.reason=="label");
    check("Where is Example?");
    assert(result.outcome=="shown"&&result.feedback().find("示意")!=std::string::npos);
    auto mask=mark;
    mask.fill="blue";
    marks.push_back(mask);
    check("Where is Example?");
    assert(result.outcome=="partial"&&result.reason=="marker");
}
} // namespace

int main(){
    rejected();
    rendered();
    liveEvidence();
    captions();
    removeView();
    removeViews();
    manualContent();
    graphics();
    std::puts("PASS result evidence, rejection, frame failure, identity, visibility, controls, reuse, manual edits and atomic dismissal");
}
