#include "ai_tools.hpp"
#include "protocol_ui.hpp"
#include "prefab.hpp"
#include "workspace.hpp"
#include "desktop_canvas.hpp"
#include <cassert>
#include <fstream>
#include <iostream>

namespace {
using ai::Json;
using demo::UI;
Json plan(){
    std::ifstream data("tools/analog.json");
    assert(data);
    std::string raw((std::istreambuf_iterator<char>(data)),{});
    assert(raw.find("\"preset\"")==std::string::npos);
    auto args=ai::parseArguments(raw);
    assert(args.is_object());
    return args;
}
Json submit02(UI& ui,const Json& in){
    return ai::execute(ui.model,"canvas_apply",in,"03:15",ai::Presentation::Compose);
}
Json op(UI& ui,const Json& item){
    return submit02(ui,{{"ops",Json::array({item})},{"catalog_rev",ui.model.catalogRev},
                     {"base_rev",ui.model.view.revision},{"viewport_rev",ui.model.view.viewport}});
}
void dial(int u){
    UI ui(160*u,100*u);ui.cloud=true;
    // Geometry and event tests run before any guest assets are built.
    // test-render covers glyphs with the real atlas at both scales.
    auto& s=ui.model;
    assert(ai::presentation(s,"Show me an analog clock with a second hand")==ai::Presentation::Compose);
    assert(ai::tools(ai::Presentation::Compose).dump().find("\"preset\"")==std::string::npos);
    assert(submit02(ui,{{"base_rev",0},{"viewport_rev",1},{"preset","clock"}})["status"]=="rejected");
    auto input=plan();
    const auto submit=submit02(ui,input);
    if(submit["status"]!="committed")std::cerr<<submit<<std::endl;
    assert(submit["status"]=="committed"&&submit["catalog_rev"]==2);
    assert(submit["created"].size()==1&&!s.view.find("clock"));
    auto snapshot=ai::execute(s,"canvas_inspect",Json::object(),"");
    assert(snapshot["ai_nodes"].size()==1&&snapshot["ai_nodes"][0]["type"]=="prefab");
    auto root=s.view.find("ai.dial");
    assert(root&&root->children.size()==4&&root->children[0].marks.size()==70);
    auto id=root->id, control=root->children[2].id, reset=root->children[3].id;
    assert(op(ui,{{"kind","remove"},{"target",control}})["status"]=="rejected");
    assert(op(ui,{{"kind","create"},{"target",id},{"node",{{"type","text"},{"text","bad"}}}})["status"]=="rejected");
    assert(submit02(ui,input)["error"]=="stale_catalog");
    auto second=input["ops"][0];
    second["node"]["x"]=65;
    second["node"]["name"]="another";
    assert(op(ui,second)["status"]=="committed");
    ui.secondsOfDay=3*3600+15*60+30;
    ui.draw();
    assert(s.view.find("ai.dial")->bounds.x==9&&s.view.find("ai.another")->bounds.x==66);
    const auto at=[&](int x,int y){return ui.pixels[(ui.top+y*u)*ui.W+ui.left+x*u];};
    // At :30 the red hand must cross six o'clock. The angles include fractional minutes.
    assert(at(33,47)==0xe04455&&at(90,47)==0xe04455&&ui.liveSeconds);
    assert(ui.hit(ui.left+16*u,ui.top+69*u).target==control&&ui.activate(control));
    ui.draw();
    assert(at(33,47)!=0xe04455&&at(90,47)==0xe04455);
    {
        // Rebuild without the original definitions, action log or IDs.
        UI fresh(160*u,100*u);
        fresh.cloud=true;
        auto records=canvas::desktop::capture(s);
        auto wire=Json{{"v",1},{"items",records}}.dump(-1,' ',true);
        auto saved=aios::desktop::decode(wire,false);
        assert(!saved.is_null()&&saved.at("items")==records);
        assert(canvas::desktop::restore(fresh.model,records)==2);
        assert(fresh.model.aiRoots.size()==2&&fresh.model.next==1);
        fresh.secondsOfDay=ui.secondsOfDay;
        fresh.draw();
        auto red=[&](int x){return fresh.pixels[(fresh.top+47*u)*fresh.W+fresh.left+x*u]==0xe04455;};
        assert(!red(33)&&red(90)&&fresh.liveSeconds);
        auto toggle=fresh.hit(fresh.left+16*u,fresh.top+69*u).target;
        assert(toggle&&fresh.activate(toggle));
        fresh.draw();
        assert(red(33)&&red(90));
        // An old, unsnapped desktop must keep its manual state and
        // embedded button coordinates when the new grid shrinks by 1 VU.
        auto old=records;
        old[0]["node"]["box"]={0,6,160,94};
        old[0]["size"]={160,94};
        old[0]["manual"]=true;
        old[1]["node"]["box"]={109,35,48,64};
        demo::Workbench smaller({0,0,159,99},true);
        assert(canvas::desktop::restore(smaller,old)==2);
        const auto* full=smaller.view.find("ai.dial");
        const auto* edge=smaller.view.find("ai.another");
        assert(full&&full->bounds.x==0&&full->bounds.y==6&&full->bounds.w==159&&full->bounds.h==93);
        assert(smaller.runtime.manual(full->id)&&edge&&edge->bounds.x==108&&edge->bounds.y==33);
        assert(edge->bounds.w==48&&edge->bounds.h==66&&edge->children.at(2).box.x==4);
        // Malformed local events or graphics must not drop a healthy peer.
        records[0]["node"]["children"][0]["marks"][0]["type"]="unsupported";
        demo::Workbench clean;
        assert(canvas::desktop::restore(clean,records)==1&&clean.view.find("ai.another"));
        assert(!clean.view.find("ai.dial")&&clean.aiRoots.size()==1);
    }
    ui.secondsOfDay+=15;
    ui.draw();
    assert(at(23,38)!=0xe04455&&at(80,38)==0xe04455);
    assert(ui.activate(reset));
    ui.draw();
    assert(at(23,38)==0xe04455&&s.view.revision==2);
    assert(s.move(id,17,21));
    assert(!ui.activate(control)); // stale hit
    {
        demo::Workbench moved;
        assert(canvas::desktop::restore(moved,canvas::desktop::capture(s))==2);
        const auto* dial=moved.view.find("ai.dial");
        assert(dial&&dial->bounds.x==18&&dial->bounds.y==21&&moved.runtime.manual(dial->id));
    }
    ui.draw();
    assert(ui.hit(ui.left+25*u,ui.top+75*u).target==control);
    assert(op(ui,{{"kind","remove"},{"target",id}})["status"]=="committed");
    assert(!s.localEvent(control,0));
    assert(op(ui,input["ops"][0])["status"]=="committed");
    ui.draw();
    assert(at(23,38)==0xe04455&&s.view.find("ai.dial")->id>id);
}
void invalid(){
    UI ui(1280,800);
    auto& s=ui.model;
    const int lastY=ui.model.runtime.discover().area.h-plan()["definitions"][0]["tree"]["h"].get<int>();
    {
        UI edge(1280,800);
        auto args=plan();
        args["ops"][0]["node"]["y"]=lastY;
        assert(submit02(edge,args)["status"]=="committed");
    }
    assert(ai::parseArguments(R"({"a":2,"a":3})").is_null());
    assert(ai::parseArguments(std::string(65,'[')).is_null());
    for(int test=0;test<11;test++){
        auto args=plan();
        auto& children=args["definitions"][0]["tree"]["children"];
        auto& face=children[0];
        switch(test){
        case 0:face["marks"][0]["radius"]=50;break;
        case 1:face["marks"][3]["stroke"]="url";break;
        case 2:face["marks"][2]["key"]="second";break;
        case 3:face["bindings"]["mark/hour/rotation"]="state.showSeconds";break;
        case 4:children[2]["events"]["changeRequested"]["route"]="intent";break;
        case 5:children[2]["bindings"]["value"]="state.unknown";break;
        case 6:face["bindings"]["mark/second/../visible"]="state.showSeconds";break;
        case 7:args["ops"][0]["node"]["y"]=lastY+1;break;
        case 8:args["requires"]={"script"};break;
        case 9:args["ops"].push_back({{"kind","remove"},{"target",88}});break;
        case 10:args["ops"][0]["node"]["_prefab"]="forged";break;
        }
        assert(submit02(ui,args)["status"]=="rejected");
        assert(!s.prefabs&&s.catalogRev==1&&s.view.revision==0&&s.view.root.children.empty());
    }
    auto plain=plan();
    plain["ops"][0]["node"]=plain["definitions"][0]["tree"];
    plain.erase("definitions");
    auto& n=plain["ops"][0]["node"];n["x"]=8;n["y"]=15;
    assert(submit02(ui,plain)["status"]=="committed");
    assert(s.view.find("ai.face")&&s.view.find("ai.face")->prefab.empty());
    auto id=s.view.find("ai.face")->id;
    Json edit={{"kind","unbind"},{"target",id},{"port","mark/second/visible"}};
    assert(op(ui,edit)["status"]=="committed");
    edit["kind"]="bind";edit["binding"]="state.showSeconds";
    assert(op(ui,edit)["status"]=="committed");
    Json patch={{"kind","patch"},{"target",id},{"set",{{"marks",n["children"][0]["marks"]}}}};
    patch["set"]["marks"][68]["stroke"]="green";
    assert(op(ui,patch)["status"]=="committed");
    assert(s.view.get(id)->marks[68].stroke=="green");
    patch["set"]["marks"].erase(68);
    assert(op(ui,patch)["status"]=="rejected");
}
}
void documentedExample(){
    std::ifstream doc("docs/canvas-0.2-runtime.md");
    std::string markdown((std::istreambuf_iterator<char>(doc)),{});
    auto start=markdown.find("```json\n");
    assert(start!=std::string::npos);
    start+=8;
    auto end=markdown.find("\n```", start);
    assert(end!=std::string::npos);
    UI ui(1280,800);ui.cloud=true;
    auto request=ai::parseArguments(markdown.substr(start,end-start));
    assert(submit02(ui,request)["status"]=="committed");
    ui.draw();
    auto center=ui.pixels[(ui.top+172)*ui.W+ui.left+200];
    auto button=ui.hit(ui.left+200,ui.top+248).target;
    assert(button&&ui.activate(button));
    ui.draw();
    assert(ui.pixels[(ui.top+172)*ui.W+ui.left+200]!=center);
    assert(ui.activate(button));
    ui.draw();
    assert(ui.pixels[(ui.top+172)*ui.W+ui.left+200]==center);
}
int main(){
    documentedExample();
    invalid();dial(8);dial(16);
    std::ifstream data("out/host/dial.json");
    auto request=ai::parseArguments(std::string((std::istreambuf_iterator<char>(data)),{}));
    UI ui(1280,800);ui.cloud=true;
    auto result=submit02(ui,request);
    assert(result["status"]=="committed"&&result["created"].size()==5);
    assert(result["definitions_created"]==Json::array({"local/Toggle"}));
    auto inspection=ai::execute(ui.model,"canvas_inspect",Json::object(),"");
    const auto& nodes=inspection["ai_nodes"];
    assert(nodes.size()==5&&nodes[0]["type"]=="window"&&nodes[1]["mark_count"]==70);
    assert(nodes[2]["type"]=="text"&&nodes[3]["ref"]=="local/Toggle"&&nodes[4]["type"]=="button");
    auto node=ui.model.view.find("ai.seconds");
    assert(node&&node->prefab=="local/Toggle"&&ui.model.view.find("ai.face")->marks.size()==70);
    const auto target=node->id;
    ui.secondsOfDay=30;
    auto red=[&](){return ui.pixels[(ui.top+47*8)*ui.W+ui.left+81*8]==0xe04455;};
    ui.draw();
    assert(red());
    assert(ui.hit(ui.left+64*8,ui.top+69*8).target==target&&ui.activate(target));
    assert(!ui.model.localValue(ui.model.view.get(target)->eventTarget));
    ui.draw();
    assert(!red());
    assert(ui.activate(ui.hit(ui.left+94*8,ui.top+69*8).target));
    ui.draw();
    assert(red()&&ui.model.view.revision==1);
    std::puts("PASS 0.2: raw marks, local ports, two isolated instances, 8/16 px, rollback and visibility");
}
