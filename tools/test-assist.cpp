// Isolated host checks. In-memory geometry fixtures never enter a guest,
// a model prompt, a demonstration scene or a production catalogue.
#include "ai_tools.hpp"
#include "assist_layout.hpp"
#include "layout_planner.hpp"
#include "presentation_plan.hpp"

#include <cassert>
#include <cstdio>

namespace {
using ai::Json;
using ai::Presentation;
using namespace ai::assist::sizing;

void checkContract() {
    const auto mode=Presentation::Compose;
    // UTF-8 byte limits apply before parsing, independently of the DOM size.
    static_assert(ai::maxToolArguments==65536);
    std::string bytes=R"({"q":"问"})";
    bytes.append(ai::maxToolArguments-bytes.size(), ' ');
    assert(ai::parseArguments(bytes).at("q")=="问");
    assert(ai::parseArguments(bytes+" ").is_null());
    assert(ai::parseArguments(bytes,16384).is_null());
    const auto schema=ai::tools(mode);
    bool found=false;
    for(const auto& entry:schema) {
        const auto& f=entry.at("function");
        if(f.at("name")!="canvas_apply")continue;
        found=true;
        const auto& params=f.at("parameters");
        const auto& props=params.at("properties");
        const auto& op=props.at("ops").at("items").at("properties");
        const auto& node=op.at("node").at("properties");
        assert(op.at("y").at("maximum")==99 && node.at("y").at("maximum")==99);
        assert(node.at("h").at("maximum")==94 && node.at("y").at("minimum")==0);
        for(const char* key:{"preset","title","items"})assert(!props.contains(key));
        assert(props.contains("series") && props.contains("definitions"));
        const auto& required=params.at("required");
        for(const char* key:{"base_rev","viewport_rev","catalog_rev","ops"})
            assert(std::find(required.begin(),required.end(),key)!=required.end());
    }
    assert(found);
    ai::Intent text;
    text.textOnly=true;
    assert(ai::adaptivePrompt(text).find("canvas_apply")==string::npos);
    for(bool precise:{false,true}) {
        ai::Intent intent;
        ai::PresentationPlan plan;
        assert(ai::PresentationPlan::fromDecision({{"action","canvas"},{"relation","update"},
            {"sizing",precise?"exact":"fit"}},intent,7,plan));
        const auto prompt=ai::adaptivePrompt(intent)+plan.prompt();
        assert(prompt.find("canvas_inspect")<prompt.find("canvas_apply"));
        assert(prompt.find("canvas_apply")!=string::npos);
        assert(prompt.find("kind=patch")!=string::npos&&prompt.find("position_locked")!=string::npos);
        assert((prompt.find("Exact sizing selected")!=string::npos)==precise);
        assert((prompt.find("automatic packing")!=string::npos)!=precise);
        assert(prompt.find("explorer")==string::npos && prompt.find("clock card")==string::npos);
    }
    demo::Workbench s;
    ai::Assistance a;
    const auto catalog=ai::execute(s,"canvas_discover",Json::object(),{},mode,&a);
    assert(catalog.at("limits").at("args_bytes")==ai::maxToolArguments);
    assert(catalog.at("limits").at("batch_args_bytes")==ai::maxBatchArguments);
    assert(catalog.at("limits").at("definitions_bytes")==8192);
    for(const auto& prompt:{ai::adaptivePrompt({}),ai::systemPrompt(mode)}) {
        assert(prompt.find(std::to_string(ai::maxToolArguments)+" UTF-8 bytes")!=std::string::npos);
        assert(prompt.find("8192 bytes for the definitions array")!=std::string::npos);
        assert(prompt.find("y=6..99")!=std::string::npos);
        assert(prompt.find("(80,95)")!=std::string::npos);
    }
    assert(!catalog.contains("presets") && !a.inspected);
    const auto area=catalog.at("workspace");
    const auto fit=ai::execute(s,"canvas_inspect",Json::object(),{},mode,&a);
    assert(a.inspected && fit.at("layout")=="fit");
    const int w=area.at("w"),h=area.at("h");
    assert(w==160 && h==94 && area.at("y")==6);
    assert(fit.at("max_vu")==Json::array({w*45/100,canvas::workspace::up(h*60/100)}));
    assert(fit.at("max_area_vu2")==w*h*22/100);
    a.precise=true;
    const auto exact=ai::execute(s,"canvas_inspect",Json::object(),{},mode,&a);
    assert(exact.at("layout")=="precise" && !exact.contains("max_vu"));
    a.inspected=false;
    s.quiet=true;
    const auto quiet=ai::execute(s,"canvas_inspect",Json::object(),{},mode,&a);
    assert(!a.inspected && quiet.at("drawing")=="text_only");
    assert(!quiet.contains("ai_nodes") && !quiet.contains("occupied"));
    assert(!s.view.revision && s.view.root.children.empty());
    std::puts("PASS composition schema, read-only inspection, VU budgets and quiet mode");
}

void checkNarrowLayout(demo::UI& ui) {
    using namespace ai::layout;
    const auto node=Json::parse(R"({
        "type":"column","children":[
            {"type":"title","text":"Sample"},
            {"type":"graphic","w":40,"h":16,"marks":[
                {"type":"line","key":"spin","x1":12,"y1":8,"x2":12,"y2":2,
                 "stroke":"ink","width":0.5,"pivot":[12,8]},
                {"type":"text","x":24,"y":8,"size":2,"text":"12 ms"}],
             "bindings":{"mark/spin/rotation":"timeA.second"}}]})");
    auto check=[&](cp::Box obstacle,int expectedWidth,size_t copies=1){
        demo::Workbench s;
        ai::Assistance a;
        a.layout.exclusions={obstacle};
        a.layout.direct=true;
        a.layout.shareGeometry=false;
        a.active=[](){return true;};
        int proofs=0,limited=0;
        a.measure=[&](cp::Node& n,int pass,int width){
            if(width<maxWidth)++limited;
            return ai::assist::layout(n,ui,{0,6,160,94},false,pass,width);
        };
        a.proof=[&](const auto& candidate,const auto& roots,const auto& adapted){
            ++proofs;
            assert(roots.size()==copies&&s.view.root.children.empty());
            ai::ResultGoal goal;
            if(copies>1)goal.time=demo::TimeDisplay::Live;
            return ui.proof(candidate,roots,false,adapted,{},goal);
        };
        auto inspect=ai::execute(s,"canvas_inspect",Json::object(),{},Presentation::Compose,&a);
        assert(!inspect.contains("options")&&!inspect.contains("occupied"));
        Json op={{"kind","create"},{"node",node}};
        if(copies>1)op["node"]["children"].push_back({{"type","text"},{"bindings",{{"text","timeA.hms"}}}});
        const Json request={{"base_rev",s.view.revision},{"viewport_rev",s.view.viewport},
                            {"catalog_rev",s.catalogRev},{"ops",Json(copies,op)}};
        if(copies>1){
            auto broken=request;
            broken["ops"].back()["node"]["children"].back()={{"type","text"},{"text","12:34:56"}};
            const auto rejected=ai::execute(s,"canvas_apply",broken,{},Presentation::Compose,&a);
            assert(rejected.at("issue")=="missing_live_time"&&proofs==2);
            assert(!s.runtime.revision()&&!s.view.revision&&!a.created&&s.aiRoots.empty());
            proofs=0;
        }
        const auto result=ai::execute(s,"canvas_apply",request,{},Presentation::Compose,&a);
        if(!expectedWidth){
            assert(result.at("issue")=="continuous_space"&&!proofs&&!s.view.revision);
            return;
        }
        assert(result.at("status")=="committed"&&result.at("layout_pass")==0);
        assert(!result.contains("bounds")&&a.shiftedRoots.empty()&&proofs==1);
        assert(s.view.revision==1&&a.created==copies&&a.confirmedRoots==s.aiRoots);
        for(const auto& item:s.view.root.children){
            assert(onGrid(item.bounds)&&!close(item.bounds,obstacle)&&item.bounds.w==expectedWidth);
            for(const auto& other:s.view.root.children)
                if(item.id!=other.id)assert(!close(item.bounds,other.bounds));
        }
        const auto& root=s.view.root.children.at(0);
        assert((limited>0)==(expectedWidth<44));
        const auto& graphic=root.children.at(1);
        const auto& line=graphic.marks.at(0);
        const double scale=(std::min(44,expectedWidth)-4)/40.;
        assert(std::abs(line.x-12*scale)<1e-6&&std::abs(line.y2-2*scale)<1e-6);
        assert(line.px==line.x&&line.py==line.y&&graphic.marks.at(1).size>=1.75);
        assert(graphic.bindings.at("mark/spin/rotation")=="timeA.second");
    };
    check({2,12,117,72},36); // Right gap after the surface and grid alignment.
    check({2,12,117,72},36,2); // Both roots must fit and pass live pixel checks.
    check({42,6,118,94},39); // A left gap is equally usable.
    check({2,12,117,54},45); // Enough room underneath for the original design.
    check({2,12,137,72},0);  // Leave a very thin strip unused.
}

void checkNarrowText(demo::UI& ui){
    using namespace ai::layout;
    // At 2 VU per glyph the long line fits a full-width compact column.
    // Its wrapped height changes the feasible width on a crowded board.
    const string line="五花肉蒜苗豆瓣酱姜片料酒豆豉甜面酱酱油葱段白糖花椒少许食用油准备好备用";
    assert(ui.textWidthVU(line,2)==70);
    Json children=Json::array({{{"type","title"},{"text","回锅肉"}},{{"type","text"},{"text",line}}});
    for(auto text:{"清洗五花肉切大块备用","锅中凉水放肉和姜片葱段","肉煮到筷子能轻松穿透",
                   "捞出晾凉切成薄片","蒜苗切段分开根和叶","热锅放肉片煸炒出油","将肥肉煸出灯盏窝",
                   "锅边放豆瓣酱炒出红油","放入甜面酱豆豉和白糖","先放蒜苗根再放叶","翻炒均匀即可装盘"})
        children.push_back({{"type","text"},{"text",text}});
    auto check=[&](std::vector<cp::Box> exclusions,int expectedHeight){
        demo::Workbench s;
        ai::Assistance a;
        a.layout.direct=true;
        a.layout.exclusions=exclusions;
        a.layout.shareGeometry=false;
        a.active=[](){return true;};
        const int budget=Planner(s,a).remaining();
        int proofs=0,measurements=0;
        std::vector<int> narrow;
        a.measure=[&](cp::Node& node,int pass,int width){
            ++measurements;
            auto result=ai::assist::layout(node,ui,{0,6,160,94},false,pass,width);
            if(pass==1){
                if(width!=maxWidth)narrow.push_back(width);
                else if(children.size()==13){
                    assert(result=="assist_budget"&&node.box.w==72&&node.box.h==54);
                }else{
                    assert(result.empty()&&node.box.w==72&&node.box.h==45&&72*45>budget);
                }
            }
            return result;
        };
        a.proof=[&](const auto& candidate,const auto& roots,const auto& adapted){
            ++proofs;
            assert(!s.view.revision&&roots.size()==1&&roots==adapted);
            return ui.proof(candidate,roots,false,adapted);
        };
        const auto mode=Presentation::Compose;
        auto info=ai::execute(s,"canvas_inspect",Json::object(),{},mode,&a);
        assert(!info.contains("options")&&!info.contains("occupied"));
        Json node={{"type","column"},{"gap",1},{"children",children}};
        if(expectedHeight==57){
            Json probe={{"draft",node}};
            auto hidden=ai::execute(s,"canvas_inspect",probe,{},mode,&a);
            assert(hidden.at("draft_fit").at("error")=="measurement_unavailable");
            a.layout.shareGeometry=true;
            const auto next=s.next;
            auto measure=[&](){
                auto receipt=ai::execute(s,"canvas_inspect",probe,{},mode,&a);
                assert(receipt.at("status")=="ok"&&receipt.dump().find("五花肉")==string::npos);
                assert(!s.view.revision&&s.next==next&&!proofs&&!a.corrections&&!a.created);
                return receipt.at("draft_fit");
            };
            auto fit=measure();
            assert(fit.at("fits")==true&&fit.at("available_vu")==Json::array({39,57}));
            assert(fit.at("measured_vu")==Json::array({39,57})&&fit.at("child_heights_vu")[1]==6);
            probe["draft"]["children"].push_back({{"type","text"},{"text","多出一行"}});
            auto tooLarge=measure();
            assert(tooLarge.at("fits")==false&&tooLarge.at("excess_h")==3);
            probe["draft"]["children"][1]["text"]="换\n行";
            assert(measure().at("field")=="text");
            a.layout.shareGeometry=false;
            measurements=0;
            narrow.clear();
        }
        Json op={{"kind","create"},{"node",node}};
        Json args={{"base_rev",0},{"viewport_rev",1},{"catalog_rev",1},{"ops",Json::array({op})}};
        auto reply=ai::execute(s,"canvas_apply",args,{},mode,&a);
        assert(measurements<=15&&!narrow.empty()&&!reply.contains("bounds")&&a.shiftedRoots.empty());
        if(!expectedHeight){
            assert(reply.at("status")!="committed"&&!s.view.revision&&!proofs&&s.aiRoots.empty());
            return;
        }
        assert(reply.at("status")=="committed"&&reply.at("layout_pass")==1&&proofs==1);
        assert(s.view.revision==1&&s.aiRoots.size()==1&&narrow.back()==39);
        if(children.size()==11)assert(narrow.size()==2&&narrow.front()==42);
        const auto& root=s.view.root.children.front();
        auto box=root.bounds;
        assert(onGrid(box)&&box.w==39&&box.h==expectedHeight&&box.w*box.h<=budget);
        for(auto b:exclusions)assert(!close(box,b));
        assert(root.children.size()==children.size()&&root.children[1].bounds.h==6);
        for(size_t i=0;i<children.size();++i)assert(root.children[i].text==children[i].at("text").get<std::string>());
    };
    check({{0,12,117,72},ui.answerPreview()},57); // Original area exceeds the per-view ceiling.
    children.erase(children.end()-2,children.end());
    check({{0,6,100,94},{100,69,60,31}},48); // 42 VU wraps, 39 VU fits the remaining area.
    check({{0,6,100,94},{100,66,60,34}},0);  // No fitting width within the allowed range.
}

void checkContent(demo::UI& ui){
    cp::Request req;
    req.request=1;req.version="0.2";
    auto& op=req.ops.emplace_back();
    op.kind="create";
    auto& root=op.node;
    root.type="window";root.box={20,20,32,30};
    cp::Node text;
    text.type="text";text.box={2,2,28,5};text.text="Clock test";
    root.children={text};
    auto proof=[&](const char* target){
        ai::PresentationPlan plan;
        ai::Intent intent;
        assert(ai::PresentationPlan::fromDecision({{"action","canvas"},{"goal",target}},intent,0,plan));
        auto candidate=ui.model.runtime;
        assert(candidate.apply(req).status=="committed");
        const auto id=candidate.inspect().root.children.front().id;
        return ui.proof(candidate,{id},intent.effect,{id},{},plan.goal());
    };
    assert(proof("live_time")=="missing_live_time");
    root.children.front().text="12:34:56";
    assert(proof("live_time")=="missing_live_time");
    assert(proof("default").empty()); // Static labels are still legal when requested.
    assert(proof("graphic")=="graphic");
    assert(proof("control")=="control");
    text.text.clear();text.bindings["text"]="timeA.hms";
    text.box.y=10;
    root.state["off"]={true,0,0};
    text.bindings["visible"]="off";
    root.children.push_back(text);
    assert(proof("live_time")=="missing_live_time");
    root.children.back().bindings.erase("visible");
    ui.secondsOfDay=86399;
    assert(proof("live_time").empty()&&ui.secondsOfDay==86399);
    assert(proof("analog_clock")=="missing_hands");
    cp::Node g;
    g.type="graphic";g.box={2,7,22,22};
    cp::Mark hand;
    hand.type="line";hand.key="H";hand.stroke="blue";hand.width=.5;
    hand.x=hand.px=hand.x2=hand.y=hand.py=11;hand.y2=6;
    g.marks.push_back(hand);
    hand.key="M";hand.y2=2;
    g.marks.push_back(hand);
    g.bindings["mark/H/rotation"]="timeA.hour";
    g.bindings["mark/M/rotation"]="timeA.second";
    root.children.back()=g;
    assert(proof("analog_clock")=="missing_hands");
    auto& face=root.children.back();
    face.bindings["mark/M/rotation"]="timeA.minute";
    ui.secondsOfDay=0; // Hands may fully overlap at the actual sample.
    assert(proof("analog_clock").empty());
    face.marks.front().py-=2;
    assert(proof("analog_clock")=="missing_hands");
    face.marks.front().py+=2;
    face.marks.front().rotation=90;
    assert(proof("analog_clock")=="missing_hands");
    face.marks.front().rotation=0;
    assert(proof("digital_clock")=="missing_live_time");
    assert(proof("live_time").empty());
    face.marks.front().opacity=0;
    assert(proof("live_time")=="missing_live_time");
    face.marks.front().opacity=1;
    cp::Mark mask;
    mask.type="rect";mask.fill="ink";mask.w=mask.h=22;
    face.marks.push_back(mask);
    assert(proof("live_time")=="missing_live_time");
    // A working switch passes the control contract. The effect contract
    // also requires visible feedback outside the switch itself.
    cp::Node toggle;
    toggle.type="switch";toggle.text="Show";toggle.box={2,10,26,6};
    toggle.eventTarget="off";toggle.eventMap="value";toggle.bindings["value"]="off";
    root.children.back()=toggle;
    assert(proof("control").empty());
    assert(proof("effect")=="missing_effect");
    root.children.front().bindings["visible"]="off";
    assert(proof("effect").empty());
    assert(!ui.secondsOfDay&&ui.model.view.root.children.empty());
}

void checkManualEdits(demo::UI& ui){
    using namespace ai::layout;
    demo::Workbench s({0,0,159,99},true);
    const auto mode=Presentation::Compose;
    const auto initial=Json::parse(R"({"base_rev":0,"viewport_rev":1,"catalog_rev":1,"ops":[
        {"kind":"create","node":{"type":"column","x":20,"y":18,"w":17,"h":13,"pad":2,"gap":1,
          "children":[{"type":"title","text":"Clock","w":7,"h":4},
                      {"type":"text","bindings":{"text":"timeA.hms"},"w":13,"h":4}]}},
        {"kind":"create","node":{"type":"column","x":42,"y":18,"w":8,"h":7,"pad":2,
          "children":[{"type":"text","text":"hi","w":3,"h":3}]}},
        {"kind":"create","node":{"type":"text","x":116,"y":18,"w":17,"h":6,"text":"Spare"}}
    ]})");
    assert(ai::execute(s,"canvas_apply",initial,{},mode).at("status")=="committed");
    const auto clock=s.aiRoots.at(0),tile=s.aiRoots.at(1),spare=s.aiRoots.at(2);
    s.adaptedRoots=s.aiRoots;
    assert(s.move(clock,54,84)&&s.move(tile,33,90));
    const auto before=s.view;
    const auto title=before.get(clock)->children.at(0).id;
    const auto digits=before.get(clock)->children.at(1).id;
    const auto label=before.get(tile)->children.front().id;
    auto patch=[](cp::Id id,Json set){return Json{{"kind","patch"},{"target",id},{"set",set}};};
    auto request=[&](Json ops){return Json{{"base_rev",s.view.revision},{"viewport_rev",s.view.viewport},
        {"catalog_rev",s.catalogRev},{"ops",ops}};};
    auto rename=patch(title,{{"text","JST Clock"}});
    auto update=patch(label,{{"text","OK"},{"style","strong"}});
    auto serial=ai::execute(s,"canvas_inspect",Json::object(),{},mode);
    assert(serial.at("occupied").size()==2&&serial.at("ai_nodes").size()==1);
    assert(ai::execute(s,"canvas_apply",request(Json::array({rename})),{},mode).at("status")=="rejected");
    ai::Assistance a;
    a.inputEpoch=s.interactionSerial;
    a.layout.direct=true;
    a.layout.restrictEdits=true;
    a.layout.exclusions={{0,9,117,72}};
    a.active=[](){return true;};
    int proofs=0;
    a.proof=[&](const auto& candidate,const auto& roots,const auto& adapted){
        ++proofs;
        return ui.proof(candidate,roots,false,adapted);
    };
    auto inspect=[&](){return ai::execute(s,"canvas_inspect",Json::object(),{},mode,&a);};
    auto apply=[&](Json ops){return ai::execute(s,"canvas_apply",request(ops),{},mode,&a);};
    assert(inspect().at("ai_nodes").empty());
    assert(apply(Json::array({rename})).at("status")!="committed");
    a.layout.editable={clock,tile};
    auto nodes=inspect().at("ai_nodes");
    assert(nodes.size()==5&&nodes[0].at("manual")==true&&nodes[3].at("manual")==true);
    assert(nodes[1].at("style")=="heading"&&nodes[1].at("text_source")=="literal");
    assert(nodes[2].at("text_source")=="timeA.hms"&&!nodes[2].contains("text"));
    for(const auto& n:nodes)assert(!n.contains("text")&&!n.contains("name")&&!n.contains("bindings"));
    for(const auto& invalid:{patch(spare,{{"text","no"}}),patch(digits,{{"text","fake"}}),
            patch(title,{{"text","oops"},{"w",-1}}),patch(tile,{{"x",17}}),
            Json{{"kind","remove"},{"target",clock}}})
        assert(apply(Json::array({update,invalid})).at("status")!="committed");
    a.layout.frozen={clock};
    assert(inspect().at("ai_nodes").size()==2);
    assert(apply(Json::array({update,rename})).at("status")!="committed");
    a.layout.frozen.clear();
    s.runtime.busy(label);
    assert(inspect().at("error")=="interaction_changed");
    assert(apply(Json::array({update})).at("error")=="busy");
    s.runtime.busy(0);
    assert(!proofs&&s.view.revision==before.revision&&s.view.get(label)->text=="hi");
    a.layout.editable.push_back(spare);
    assert(inspect().at("ai_nodes").size()==6);
    const auto ops=Json::array({rename,update,patch(spare,{{"text","ok"}})});
    auto reply=apply(ops);
    assert(reply.at("status")=="committed"&&proofs==2&&a.confirmedRoots.size()==3);
    assert(s.view.revision==before.revision+1&&s.runtime.manual(clock)&&s.runtime.manual(tile));
    for(auto id:s.aiRoots)assert(same(before.get(id)->bounds,s.view.get(id)->bounds));
    assert(s.view.get(label)->text=="OK"&&s.view.get(label)->style=="strong"&&s.view.get(spare)->text=="ok");
    assert(s.view.get(title)->text=="JST Clock"&&s.view.get(title)->bounds.w==14);
    assert(s.view.get(digits)->bindings.at("text")=="timeA.hms");
    assert(same(before.get(digits)->bounds,s.view.get(digits)->bounds));
    assert(inspect().at("scene_rev")==s.view.revision);
    // Compare only the digits. A changed title or system label cannot
    // stand in for a successfully restyled live binding.
    auto sample=[&](){
        std::swap(ui.model.view,s.view);
        std::swap(ui.model.adaptedRoots,s.adaptedRoots);
        ui.draw();
        std::swap(ui.model.adaptedRoots,s.adaptedRoots);
        std::swap(ui.model.view,s.view);
        const auto r=ui.physical(s.view.get(digits)->bounds);
        std::vector<canvas::RGB> pixels;
        for(int row=0;row<r.h;++row){
            auto line=ui.pixels.begin()+(r.y+row)*ui.W+r.x;
            pixels.insert(pixels.end(),line,line+r.w);
        }
        return pixels;
    };
    auto original=sample();
    assert(apply(Json::array({patch(digits,{{"style","value"}})})).at("status")=="committed");
    auto styled=sample();
    assert(original!=styled&&ui.liveSeconds);
    ++ui.secondsOfDay;
    assert(styled!=sample());
    --ui.secondsOfDay;
    // Styling the only live content as a heading must not reduce it to
    // decoration or turn the bound text into a public title.
    for(auto style:{"heading","headline"}){
        assert(apply(Json::array({patch(digits,{{"style",style}})})).at("status")=="committed");
        assert(!s.view.get(digits)->isHeading()&&s.view.get(digits)->bindings.at("text")=="timeA.hms");
        const auto frame=sample();
        ++ui.secondsOfDay;
        assert(frame!=sample());
        --ui.secondsOfDay;
    }
    // The user stacks two cards. The third can still be edited and must
    // pass a real proof even when the existing windows exhaust the budget.
    assert(s.move(spare,35,93));
    a.inputEpoch=s.interactionSerial;
    a.layout.exclusions={{0,6,159,78},{0,84,30,15},{78,84,81,15}};
    const auto stacked=s.view;
    assert(close(stacked.get(tile)->bounds,stacked.get(spare)->bounds,0));
    assert(!Planner(s,a).remaining());
    const int priorProofs=proofs;
    assert(apply(Json::array({patch(title,{{"text","Clock"}})})).at("status")=="committed");
    assert(proofs==priorProofs+1&&s.view.get(title)->text=="Clock");
    for(auto id:s.aiRoots)assert(same(stacked.get(id)->bounds,s.view.get(id)->bounds));
    a.precise=true;
    a.measure=[](cp::Node&,int,int){return std::string{};};
    const auto collision=Json::parse(R"({"kind":"create","node":{"type":"text","x":33,"y":90,"w":8,"h":7,"text":"no"}})");
    assert(apply(Json::array({collision})).at("status")=="suppressed");
    assert(s.view.revision==stacked.revision+1&&proofs==priorProofs+1);
    a.precise=false;
    ++s.interactionSerial;
    assert(apply(Json::array({patch(label,{{"text","no"}})})).at("error")=="interaction_changed");
    assert(s.view.get(label)->text=="OK");
    std::printf("PASS %g px/VU manual content patches, width retry, atomic rollback and preserved clock\n",ui.unit);
}

void checkExplicitViews(demo::UI& ui){
    demo::Workbench s;
    cp::Request req;
    req.request=s.next++;
    req.version="0.2";
    for(int i=0;i<3;++i){
        auto& op=req.ops.emplace_back();
        op.kind="create";
        auto& root=op.node;
        root.type="window";
        root.box={10+i*43,20,32,20};
        if(i==1)root.prefab="local/Tile";
        auto& line=root.children.emplace_back();
        line.type="text";
        line.text="Hello";
        line.box={2,3,23,6};
        line.internal=i==1;
    }
    assert(s.runtime.apply(req).status=="committed");
    s.view=s.runtime.inspect();
    const auto card=s.view.root.children[0].id,part=s.view.root.children[1].id,native=s.view.root.children[2].id;
    const auto label=s.view.get(card)->children.front().id;
    const auto child=s.view.get(part)->children.front().id;
    const auto caption=s.view.get(native)->children.front().id;
    s.aiRoots={card,part};
    s.adaptedRoots={card};
    assert(s.runtime.markManual(card)&&s.runtime.pin(card,true));
    s.view=s.runtime.inspect();

    ai::Assistance a;
    a.layout.direct=a.layout.restrictEdits=a.layout.explicitViews=true;
    a.layout.editable={card,part,native};
    a.layout.rendered={card,label,part,native,caption};
    a.active=[](){return true;};
    a.proof=[&](const auto& candidate,const auto& roots,const auto& adapted){
        return ui.proof(candidate,roots,false,adapted);
    };
    auto inspect=[&](){return ai::execute(s,"canvas_inspect",Json::object(),{},Presentation::Compose,&a);};
    auto apply=[&](Json ops){
        Json request={{"base_rev",s.view.revision},{"viewport_rev",s.view.viewport},
                      {"catalog_rev",s.catalogRev},{"ops",ops}};
        return ai::execute(s,"canvas_apply",request,{},Presentation::Compose,&a);
    };
    auto patch=[](cp::Id id,Json set){return Json{{"kind","patch"},{"target",id},{"set",set}};};
    const auto move=patch(card,{{"x",33},{"y",68},{"w",42},{"h",21}});
    const auto rename=patch(label,{{"text","Changed"}});
    const auto before=s.view.revision;
    auto nodes=inspect().at("ai_nodes");
    assert(nodes.size()==5&&!nodes.front().contains("geometry_editable"));
    assert(apply(Json::array({move})).at("status")!="committed");
    a.layout.selected={card};
    nodes=inspect().at("ai_nodes");
    assert(nodes.front().at("geometry_editable")==true&&nodes[2].at("type")=="prefab");
    assert(apply(Json::array({rename,patch(caption,{{"text","Other"}})})).at("status")!="committed");
    assert(apply(Json::array({rename,patch(card,{{"y",0}})})).at("status")!="committed");
    assert(s.view.revision==before&&s.view.get(label)->text=="Hello"&&s.view.get(card)->pinned);
    auto result=apply(Json::array({move,rename}));
    assert(result.at("status")=="committed"&&s.view.revision==before+1);
    assert(ai::layout::same(s.view.get(card)->bounds,{33,68,42,21})&&s.runtime.manual(card));
    assert(s.view.get(label)->text=="Changed"&&s.view.get(card)->pinned&&!a.movedOnly);

    a.layout.selected={part,native};
    inspect();
    const auto resize=patch(part,{{"w",38}});
    Json relocate={{"kind","move"},{"target",native},{"x",88},{"y",55}};
    assert(apply(Json::array({resize})).at("status")!="committed");
    assert(apply(Json::array({patch(child,{{"text","Other"}}),relocate})).at("status")!="committed");
    assert(s.view.revision==before+1);
    assert(apply(Json::array({resize,relocate})).at("status")=="committed");
    assert(s.view.get(part)->bounds.w==38&&s.view.get(child)->text=="Hello");
    assert(s.view.get(native)->bounds.x==88&&s.view.get(native)->bounds.y==55);
    assert(!a.movedOnly&&a.confirmedRoots==std::vector<cp::Id>({part,native}));
    a.layout.selected={native};
    inspect();
    assert(apply(Json::array({patch(caption,{{"text","Local"}})})).at("status")=="committed");
    assert(s.view.get(caption)->text=="Local"&&s.aiRoots==std::vector<cp::Id>({card,part}));
    const Json addLine={{"kind","create"},{"target",card},
        {"node",{{"type","text"},{"text","Extra"},{"x",2},{"y",11},{"w",21},{"h",5}}}};
    a.layout.selected={card};
    inspect();
    assert(apply(Json::array({addLine})).at("status")=="committed");
    const auto extra=s.view.get(card)->children.back().id;
    assert(extra!=label&&s.view.get(extra)->text=="Extra");
    a.layout.rendered.insert(extra);
    inspect();
    assert(apply(Json::array({Json{{"kind","remove"},{"target",extra}}})).at("status")=="committed");
    assert(!s.view.get(extra)&&s.view.get(card)->children.size()==1);
    assert(s.view.get(card)->pinned&&s.runtime.manual(card));
    std::printf("PASS %g px/VU selected pinned, manually positioned, prefab and non-AI views\n",ui.unit);
}

void checkMetrics(double unit,const char* atlas) {
    demo::UI ui(int(160*unit),int(100*unit));
    assert(ui.openType(atlas) && ui.unit==std::floor(unit));
    unit=ui.unit;
    ui.cloud=true;
    checkNarrowLayout(ui);
    checkNarrowText(ui);
    checkContent(ui);
    checkManualEdits(ui);
    checkExplicitViews(ui);
    // Sum independent atlas advances before rounding to whole VU. Mixed scripts
    // and proportional Latin text catch byte counts and fixed-cell estimates.
    for(bool bold:{false,true}) {
        const double size=ui.adaptiveTextSize(bold?"heading":"label","速度 18 ms");
        assert(ui.adaptiveTextSize("result","18 ms")==3.);
        const std::string longResult="合计 34 ms，最慢的阶段为等待显示 16 ms";
        const double body=ui.adaptiveTextSize("result",longResult);
        assert(body==2.2 && ui.textLines(longResult,body,68,true)==1);
        double advance=0;
        for(char32_t c:std::u32string(U"速度 18 ms")) {
            const auto glyph=ui.type.find(unsigned(c)+65536u*bold);
            assert(glyph!=ui.type.end());
            advance+=glyph->second.advance;
        }
        const int width=int(std::ceil(advance*std::round(size*unit)/(48*64*unit)));
        assert(ui.textWidthVU("速度 18 ms",size,bold)==width);
        assert(ui.textLines("速度 18 ms",size,width,bold)==1);
        assert(ui.textLines("速度 18 ms",size,width/2,bold)>1);
        assert(ui.textWidthVU("iiii",size,bold)<ui.textWidthVU("WWWW",size,bold));
        assert(ui.textLines("速度速度速度",size,ui.textWidthVU("速度",size,bold),bold)==3);
    }
    assert(numberWidth(ui,-.000888888)>numberWidth(ui,0));
    assert(Measurer::sameRow({0,0,8,6},{9,1,16,4}));
    assert(!Measurer::sameRow({0,0,8,6},{9,7,16,4}));
    const auto left=cp::project({3,0,7,4},unit);
    const auto right=cp::project({10,0,9,4},unit);
    assert(left.x+left.w==right.x);
    // Synthetic VU footprints only. The glyph atlas and final pixel checks
    // use the same display scale as the running layout engine.
    cp::Node plot;
    plot.type="graphic";
    plot.box={0,0,32,16};
    cp::Mark label;
    label.type="text";label.text="12 ms";label.align="center";label.size=2;
    label.x=12;label.y=6;label.stroke="none";label.fill="ink";
    plot.marks={label,label};
    plot.marks[1].x+=1;
    cp::Mark point;
    point.type="point";point.x=13;point.y=9;point.r=.5;point.fill="red";point.stroke="none";
    plot.marks.push_back(point);
    auto trial=plot;
    assert(fitGraphic(trial,ui,52,0).empty());
    assert(trial.marks[1].y<6&&trial.marks[1].y>=3.25&&trial.marks[1].x==13);
    assert(trial.marks[1].size==2&&trial.marks[0].y==6);
    assert(trial.marks[2].x==point.x&&trial.marks[2].y==point.y&&trial.marks[2].r==point.r);
    auto dynamic=plot;
    dynamic.marks[0].rotation=15;
    dynamic.marks[1].key="spin";
    dynamic.bindings["mark/spin/rotation"]="timeA.second";
    separateLabels(dynamic,ui);
    assert(dynamic.marks[0].y==6&&dynamic.marks[1].y==6);
    auto exact=plot;
    assert(ai::assist::layout(exact,ui,{0,6,160,94},true,0,12).empty()&&exact.marks[1].y==6);
    cp::Request req;
    req.request=1;req.version="0.2";
    auto& op=req.ops.emplace_back();
    op.kind="create";op.node=plot;op.node.box.x=20;op.node.box.y=21;
    op.node.marks[1].x=op.node.marks[0].x;
    auto crowded=ui.model.runtime;
    assert(crowded.apply(req).status=="committed");
    const auto original=crowded.inspect().root.children.front().id;
    assert(ui.proof(crowded,{original},false,{original})=="text_overlap");
    op.node=std::move(trial);op.node.box.x=20;op.node.box.y=21;
    auto candidate=ui.model.runtime;
    assert(candidate.apply(req).status=="committed");
    const auto id=candidate.inspect().root.children.front().id;
    assert(ui.proof(candidate,{id},false,{id}).empty());
    assert(ui.proof(candidate,{id},false,{id},"Where is Test?")=="schematic");
    // A large caption and root do not make a cluster of samples readable.
    label.text="Test";
    op.node.marks={label};
    point.fill="blue";
    point.r=.3;
    point.y=11;
    for(int x:{8,9,10}){
        point.x=x;
        op.node.marks.push_back(point);
    }
    auto probe=[&](){
        auto isolated=ui.model.runtime;
        assert(isolated.apply(req).status=="committed");
        const auto root=isolated.inspect().root.children.front().id;
        return ui.proof(isolated,{root},false,{root},"Where is Test?");
    };
    assert(probe()=="graphic_cluster");
    op.node.marks.back().x=23;
    assert(probe().empty());
    op.node.marks.front().text="Other";
    assert(probe()=="label");
    assert(ui.model.view.root.children.empty() && !ui.model.view.revision);
    std::printf("PASS %g px/VU metrics, narrow layouts, overlap rejection, label separation and pixel proof\n",unit);
}

// Only rectangles and test labels. The measurement seam lets us specify
// exact minimum footprints without encoding a card or a graphic.
struct Fixture {
    demo::Workbench s;
    ai::LayoutHistory history;
    ai::Assistance a;
    cp::Id anchor;
    Fixture(){
        // A 32x26 view (33x27) fits to the left. A 40x30 view (42x30) needs the anchor
        // shifted by the full allowed 12 VU to fit below the toolbar.
        for(cp::Box b:std::array<cp::Box,3>{{{39,27,30,54},{72,36,18,30},{93,33,42,45}}}){
            cp::Request req;
            req.request=s.next++;
            req.base=s.view.revision;
            req.version="0.2";
            auto& op=req.ops.emplace_back();
            op.kind="create";
            auto& node=op.node;
            node.type="group";
            node.box=b;
            node.state["checked"]={true,0,1};
            for(int i=0;i<(req.base==2?5:4);++i){
                auto& child=node.children.emplace_back();
                child.type="text";
                child.text="test";
                child.box={1,1+i*4,10,3};
            }
            assert(s.runtime.apply(req).status=="committed");
            s.view=s.runtime.inspect();
            s.aiRoots.push_back(s.view.root.children.back().id);
        }
        s.adaptedRoots=s.aiRoots;
        anchor=s.aiRoots.front();
        a.history=&history;
        a.active=[](){return true;};
        a.layout.restrictEdits=true;
        a.layout.relation="nearby";
        a.layout.anchor=anchor;
        a.measure=[](cp::Node& n,int,int){n.box={0,0,40,30};return std::string{};};
        a.proof=[](const auto&,const auto&,const auto&){return std::string{};};
    }
    Json batch(const Json& ops){
        ai::execute(s,"canvas_inspect",Json::object(),{},Presentation::Compose,&a);
        const Json req={{"base_rev",s.view.revision},{"viewport_rev",s.view.viewport},
                        {"catalog_rev",s.catalogRev},{"ops",ops}};
        return ai::execute(s,"canvas_apply",req,{},Presentation::Compose,&a);
    }
    Json apply(Json op=Json{{"kind","create"},{"node",{{"type","text"},{"text","test"}}}}){
        return batch(Json::array({op}));
    }
    void movable(){
        a.layout.direct=true;
        a.layout.movable={anchor};
    }
};

void checkPlacement(){
    using namespace ai::layout;
    demo::Workbench empty;
    ai::Assistance a;
    const Planner clean(empty,a);
    assert(clean.free==160*94 && clean.capacity==160*94/3);
    assert(clean.inside({0,6,160,94}) && !clean.inside({0,5,160,94}));
    assert(clean.inside({2,96,32,4}) && !clean.inside({2,96,32,5}));
    assert(!onGrid({2,6,32,4}) && !onGrid({3,96,32,4}));
    assert(onGrid({3,6,33,6}) && onGrid({3,93,33,6}));
    // A persistent answer window influences placement without making the
    // workspace unusable when the user stretches it edge to edge.
    a.layout.floatingPanel={41,27,78,60};
    const auto beside=Planner(empty,a).find(30,16);
    assert(beside&&!canvas::workspace::intersects(beside.box,a.layout.floatingPanel));
    a.layout.floatingPanel={0,6,160,94};
    assert(Planner(empty,a).find(30,16));
    a.layout.floatingPanel={};
    // A tall surface leaves just enough room for one strip and its gap.
    // A permanent footer reservation would make this placement impossible.
    a.layout.exclusions={{0,6,160,85}};
    const Planner belowSurface(empty,a);
    const auto strip=belowSurface.find(32,4);
    assert(strip && strip.box.y==93 && strip.box.h==6 && !belowSurface.find(32,7));
    assert(strip.box.x+strip.box.w<=77 || strip.box.x>=83);
    // When only the center gap is free the orb cannot block a placement.
    a.layout.direct=true; // 33 x 6 fits half of the remaining 37 x 12 gap.
    a.layout.exclusions={{0,6,160,82},{0,88,64,12},{101,88,59,12}};
    assert(same(Planner(empty,a).find(32,4).box,{66,90,33,6}));
    Fixture t;
    const Planner p(t.s,t.a);
    assert(p.used==4050&&p.remaining()==963&&p.nodes==16&&p.free==160*94-4050);
    assert(!p.find(40,30));
    const auto small=p.find(32,26);
    assert(small.shifts.empty()&&same(small.box,{3,39,33,27}));
    auto proposed=ai::layoutOptions(t.s,t.a);
    assert(proposed.at("nodes_left")==8&&proposed.at("options").size()<=3);
    for(auto& slot:proposed.at("options")) {
        assert(p.find(slot.at("w"),slot.at("h")));
        assert(!slot.contains("x")&&!slot.contains("y")&&!slot.contains("id"));
    }
    t.a.layout.shareGeometry=false;
    assert(ai::layoutOptions(t.s,t.a).empty());
    auto inspect=ai::execute(t.s,"canvas_inspect",Json::object(),{},Presentation::Compose,&t.a);
    for(const char* key:{"ai_nodes","occupied","options","area_left"})assert(!inspect.contains(key));
    t.a.layout.shareGeometry=true;
    t.a.layout.direct=true;
    assert(!Planner(t.s,t.a).find(40,30)); // An anchor alone grants no movement.
    t.movable();
    auto large=Planner(t.s,t.a).find(40,30);
    assert(same(large.box,{27,6,42,30})&&large.displacement==12);
    assert(large.shifts.size()==1&&!large.approval&&large.shifts.front().root==t.anchor);
    assert(same(large.shifts.front().after,{39,39,30,54}));
    t.a.layout.exclusions={{0,12,160,24},{0,12,160,24}};
    Planner masked(t.s,t.a);
    assert(masked.capacity==5600&&!masked.find(40,30));
    t.a.layout.exclusions.clear();
    t.a.layout.frozen={t.anchor};
    assert(!Planner(t.s,t.a).find(40,30));
    t.a.layout.frozen.clear();
    assert(t.s.runtime.markManual(t.anchor));
    assert(!Planner(t.s,t.a).find(40,30));
    std::puts("PASS union area, feasible private slots, stationary A and conditional B");
}

void checkRootBatch(){
    using namespace ai::layout;
    {
        Fixture f;
        const auto before=f.s.view.revision;
        auto reject=[&](Json child,const char* field){
            Json node={{"type","column"},{"children",Json::array({child})}};
            auto r=f.apply({{"kind","create"},{"node",node}});
            assert(r.at("error")=="invalid_request"&&r.at("op_index")==0&&r.at("field")==field);
            assert(!r.contains("text")&&r.dump().find("不回传")==std::string::npos);
            assert(f.s.view.revision==before);
        };
        std::string oversized;
        for(int i=0;i<18;++i)oversized+="不回传";
        reject({{"type","text"},{"text",oversized}},"text");
        reject({{"type","text"},{"text","不回传\n下一行"}},"text");
        reject({{"type","text"},{"text","不回传"},{"style","body"}},"style");
        reject({{"type","column"},{"text","不回传"}},"container");
    }
    Json ops=Json::array();
    for(int i=0;i<8;++i)
        ops.push_back({{"kind","create"},{"node",{{"type","text"},{"name","part"+std::to_string(i)},{"text","body"}}}});
    auto call=[](Json op,int revision=0){
        Json args={{"base_rev",revision},{"viewport_rev",1},{"catalog_rev",1},{"ops",Json::array({op})}};
        return Json{{"function",{{"name","canvas_apply"},{"arguments",args.dump()}}}};
    };
    auto parallel=Json::array();
    for(const auto& op:ops)parallel.push_back(call(op));
    assert(ai::combineOperations(parallel).at("ops")==ops);
    parallel.push_back(call(ops[0]));
    assert(ai::combineOperations(parallel).is_null());
    assert(ai::combineOperations(Json::array({call(ops[0]),call(ops[1],1)})).is_null());
    assert(ai::combineOperations(Json::array({call(ops[0]),call({{"kind","remove"},{"target",1}})})).is_null());
    Json patch={{"kind","patch"},{"target",42},{"set",{{"text","hello"}}}};
    Json style={{"kind","patch"},{"target",42},{"set",{{"style","strong"}}}};
    Json other=patch;
    other["target"]=43;
    auto updates=Json::array({call(patch),call(other),call(style)});
    assert(ai::combineOperations(updates).at("ops")==Json::array({patch,other,style}));
    updates.push_back(call(patch));
    assert(ai::combineOperations(updates).is_null());
    assert(ai::combineOperations(Json::array({call(patch),call(ops[0])})).is_null());
    assert(ai::combineOperations(Json::array({call(patch),call(other,1)})).is_null());
    auto small=[](cp::Node& n,int,int){
        n.box={0,0,12,8};
        return n.text=="bad"?std::string("text_overflow"):std::string{};
    };
    Fixture t;
    t.a.measure=small;
    const auto old=t.s.view;
    const auto oldRoots=t.s.aiRoots;
    const auto next=t.s.next;
    const auto receipt=t.batch(ops);
    assert(receipt.at("status")=="committed"&&receipt.at("created_roots")==8&&receipt.at("created").size()==8);
    assert(t.s.next==next+1&&t.s.view.revision==old.revision+1&&!t.history.preview);
    assert(t.a.created==8&&t.a.confirmedRoots.size()==8&&t.history.confirmedRoots==t.a.confirmedRoots);
    assert(t.a.shiftedRoots.empty()&&Planner(t.s,t.a).nodes==24);
    for(auto id:oldRoots)assert(same(t.s.view.get(id)->bounds,old.get(id)->bounds));
    for(auto id:t.a.confirmedRoots){
        const auto b=t.s.view.get(id)->bounds;
        assert(onGrid(b));
        for(const auto& other:t.s.view.root.children)if(other.id!=id)assert(!close(b,other.bounds));
    }
    auto guarded=t.s;
    auto history=t.history;
    assert(guarded.runtime.markManual(t.a.confirmedRoots.back()));
    assert(ai::undoLayout(guarded,history)=="protected"&&guarded.aiRoots==t.s.aiRoots);
    assert(guarded.runtime.revision()==t.s.view.revision);
    assert(t.apply().at("status")=="suppressed"); // No second creation in the same turn.
    assert(ai::undoLayout(t.s,t.history).empty()&&t.s.view.revision==old.revision+2);
    assert(t.history.removed&&t.s.aiRoots==oldRoots&&t.s.adaptedRoots==oldRoots);
    assert(ai::undoLayout(t.s,t.history)=="nothing_to_undo");

    Fixture limits;
    limits.a.measure=small;
    auto excessive=ops;
    excessive.push_back(ops.front());
    assert(limits.batch(excessive).at("error")=="invalid_request");
    ops.back()["node"]={{"type","column"},{"children",Json::array({{{"type","text"},{"text","child"}}})}};
    assert(limits.batch(ops).at("issue")=="node_limit");
    assert(!limits.history.undo&&limits.s.view.revision==old.revision);

    const Json pair=Json::array({ops[0],ops[1]});
    Fixture blocked;
    blocked.movable();
    blocked.a.layout.previewable={blocked.anchor};
    assert(blocked.batch(pair).at("issue")=="continuous_space"); // No shifts, even if authorized.
    assert(!blocked.history.preview&&!blocked.history.undo&&blocked.s.view.revision==old.revision);
    Fixture area;
    area.a.measure=[](cp::Node& n,int,int){n.box={0,0,32,20};return std::string{};};
    assert(area.batch(pair).at("issue")=="area_limit"&&!area.history.undo);

    Fixture fail;
    fail.a.measure=small;
    auto mixed=pair;
    fail.a.layout.editable={fail.anchor};
    const auto child=fail.s.view.get(fail.anchor)->children.front().id;
    mixed.push_back({{"kind","patch"},{"target",child},{"set",{{"text","changed"}}}});
    assert(fail.batch(mixed).at("status")=="suppressed"&&fail.s.view.get(child)->text=="test");
    auto broken=pair;
    broken.front()["node"]["text"]="bad";
    assert(fail.batch(broken).at("issue")=="text_overflow");
    assert(!fail.history.undo&&!fail.a.created&&fail.s.runtime.revision()==old.revision);
    std::puts("PASS atomic multi-root creation, private placement, limits, rollback and grouped undo");
}

void checkTransactions(){
    using namespace ai::layout;
    Fixture t;
    t.movable();
    t.a.measure=[](cp::Node& n,int pass,int){
        n.box=pass==1?cp::Box{0,0,32,26}:cp::Box{0,0,40,30};
        return std::string{};
    };
    assert(t.apply().at("layout_pass")==1);
    assert(t.s.view.revision==4&&t.a.shiftedRoots.empty());
    assert(Planner(t.s,t.a).used==4941&&t.s.view.get(t.anchor)->bounds.y==27);
    assert(ai::undoLayout(t.s,t.history).empty()&&t.s.view.revision==5);
    assert(t.s.view.root.children.size()==3&&t.history.removed);

    Fixture b;
    b.movable();
    const auto old=b.s.view;
    const auto response=b.apply();
    assert(response.at("status")=="committed"&&b.s.view.revision==4);
    assert(b.a.confirmedRoots.size()==1&&b.a.shiftedRoots==std::vector<cp::Id>{b.anchor});
    assert(!b.a.movedOnly&&Planner(b.s,b.a).used==5310);
    assert(same(b.s.view.get(b.anchor)->bounds,{39,39,30,54}));
    for(auto id:std::vector<cp::Id>{b.s.aiRoots[0],b.s.aiRoots[1],b.s.aiRoots[2]}){
        auto* n=b.s.view.get(id);
        assert(n&&n->state.at("checked").value==1&&n->generation==old.get(id)->generation);
        assert(n->contentRevision==old.get(id)->contentRevision);
        if(id!=b.anchor)assert(same(n->bounds,old.get(id)->bounds));
    }
    assert(ai::undoLayout(b.s,b.history).empty()&&b.s.view.revision==5);
    assert(Planner(b.s,b.a).used==4050&&b.s.view.get(b.anchor)->bounds.y==27);
    assert(ai::undoLayout(b.s,b.history)=="nothing_to_undo");

    Fixture missing;
    missing.movable();
    missing.a.proof=[](const auto&,const auto&,const auto&){return "missing_glyph";};
    const auto rejected=missing.apply();
    assert(rejected.at("issue")=="missing_glyph");
    assert(rejected.at("action").get<std::string>().find("ASCII")!=std::string::npos);
    assert(missing.s.view.revision==3&&!missing.history.undo);
    Fixture fail;
    fail.movable();
    int proofs=0;
    fail.a.proof=[&](const auto&,const auto&,const auto&){++proofs;return "text_overlap";};
    assert(fail.apply().at("issue")=="text_overlap"&&proofs==2);
    assert(fail.s.view.revision==3&&fail.s.view.get(fail.anchor)->bounds.y==27);
    assert(!fail.history.undo&&fail.a.confirmedRoots.empty());
    fail.a.proof=[&](const auto&,const auto&,const auto&){++fail.s.interactionSerial;return "";};
    assert(fail.apply().at("error")=="interaction_changed"&&fail.s.runtime.revision()==3);
    std::puts("PASS atomic shift, preserved state, explicit undo, proof failure and stale commit");
}

void checkConfirmation(){
    for(int path=0;path<3;++path){
        Fixture t;
        t.a.layout.direct=true;
        t.a.layout.previewable={t.anchor};
        assert(t.apply().at("issue")=="approval_required");
        assert(t.s.view.revision==3&&!t.history.undo&&t.history.preview);
        assert(ai::layoutPreview(t.history).find("(39,27) -> (39,39)")!=std::string::npos);
        if(path==0){
            assert(ai::finishLayout(t.s,t.history,false).empty());
            assert(t.apply().at("issue")!="approval_required"&&!t.history.preview);
        }else if(path==1){
            assert(t.s.runtime.pin(t.anchor,true));
            assert(ai::finishLayout(t.s,t.history,true)=="stale_layout");
            assert(t.s.runtime.inspect().root.children.size()==3);
        }else{
            assert(ai::finishLayout(t.s,t.history,true).empty());
            assert(t.history.undo&&t.s.view.revision==4&&t.history.confirmedRoots.size()==1);
            ++t.s.interactionSerial;
            assert(ai::undoLayout(t.s,t.history)=="stale_layout"&&t.s.view.revision==4);
        }
    }
    Fixture guarded;
    guarded.movable();
    auto id=guarded.s.aiRoots[1];
    Json remove={{"kind","remove"},{"target",id}};
    assert(guarded.apply(remove).at("issue")=="protected");
    guarded.a.layout.editable={id};
    assert(guarded.apply(remove).at("issue")=="protected");
    Json move={{"kind","move"},{"target",id},{"x",113},{"y",15}};
    assert(guarded.apply(move).at("issue")=="protected");
    assert(guarded.s.runtime.revision()==3);
    std::puts("PASS scoped edits, preview, refusal, stale confirmation and guarded inverse");
}

void checkRemeasure(){
    Fixture t;
    t.movable();
    ai::execute(t.s,"canvas_inspect",Json::object(),{},Presentation::Compose,&t.a);
    const Json op={{"kind","create"},{"node",{{"type","text"},{"text","test"}}}};
    const Json req={{"base_rev",t.s.view.revision},{"viewport_rev",t.s.view.viewport},
                    {"catalog_rev",t.s.catalogRev},{"ops",Json::array({op})}};
    assert(t.s.runtime.pin(t.s.aiRoots[1],true));
    auto send=[&](){return ai::execute(t.s,"canvas_apply",req,{},Presentation::Compose,&t.a);};
    assert(send().at("error")=="stale_scene");
    t.a.remeasure=true;
    assert(send().at("status")=="committed"&&t.a.remeasured);
    assert(send().at("error")=="stale_scene"&&t.s.view.revision==5);
    std::puts("PASS trusted one-shot remeasurement, stale duplicate refused");
}
} // namespace

int main(int argc,char** argv) {
    checkContract();
    checkPlacement();
    checkRootBatch();
    checkTransactions();
    checkConfirmation();
    checkRemeasure();
    const char* atlas=argc>1?argv[1]:"build/native-assets/type.bin";
    for(double unit:{8.,8.5,16.})checkMetrics(unit,atlas);
}
