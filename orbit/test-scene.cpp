#include "test-layout.hpp"
#include "controls.hpp"
#include "scene.hpp"
#include <cassert>
#include <cstdio>

namespace {
using namespace orbit;
using Json = nlohmann::json;

// A second provider uses the same geometry without exposing Orbit ports.
void independentViewport() {
    namespace scene = canvas::scene;
    constexpr scene::Limits limits{4,420,240};
    auto doc = Json::parse(R"({"version":"0.3","width":700,"height":480,"nodes":[
        {"type":"surface","bind":"lens.preview","x":0,"y":0,"w":420,"h":480},
        {"type":"panel","x":420,"y":0,"w":280,"h":480,"style":{"tone":"ink"}},
        {"type":"button","bind":"lens.focus","x":420,"y":80,"w":130,"h":48},
        {"type":"text_input","bind":"lens.tag","x":420,"y":200,"w":260,"h":44}
    ]})");
    scene::Scene lens;
    assert(scene::compileViewport(doc,limits,lens).empty() && lens.nodes.size()==4);
    assert(scene::validateProjection(lens,limits,700,480).empty());
    assert(scene::validateProjection(lens,limits,699,480)=="surface_too_small");
    const auto preview=lens.viewport.project(lens.nodes[0].box,983,617);
    const auto panel=lens.viewport.project(lens.nodes[1].box,983,617);
    assert(preview.w==590 && preview.h==617 && panel.x==preview.w && panel.x+panel.w==983);
    assert(lens.nodes[1].binding.empty() && lens.nodes[1].style.tone=="ink");
    Controls plan;
    std::string error;
    assert(!compileControls('A',doc.dump(),plan,error) && error=="invalid_binding");
    // A failed replacement must leave the previously compiled scene usable.
    doc["nodes"][3]["x"]=419;
    assert(scene::compileViewport(doc,limits,lens)=="node_overlap");
    assert(lens.nodes.size()==4 && lens.nodes.back().box.x==420 && lens.nodes.back().binding=="lens.tag");
}

constexpr char localUI[] = R"({"version":"0.3","width":700,"height":480,"background":"ink","nodes":[
    {"type":"button","bind":"tabA.go","x":0,"y":0,"w":104,"h":32,
     "style":{"display":"label","tone":"blue","variant":"filled","shape":"round"}},
    {"type":"panel","x":0,"y":0,"w":700,"h":480,
     "style":{"tone":"teal","shape":"square","variant":"filled"}},
    {"type":"surface","bind":"tabA.page","x":0,"y":32,"w":668,"h":448},
    {"type":"text_input","bind":"tabA.address","x":104,"y":0,"w":180,"h":32,
     "style":{"tone":"amber","shape":"soft"}},
    {"type":"button","bind":"tabA.back","x":668,"y":448,"w":32,"h":32},
    {"type":"panel","x":0,"y":0,"w":700,"h":32,"style":{"tone":"rose"}}
]})";
constexpr char versioned[] = R"({"version":"0.3","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"})";

void localViewport() {
    Controls plan;
    std::string error;
    assert(compileControls('A',localUI,plan,error) && plan.custom && !plan.free && !plan.prefab);
    assert(!compileControls('A',localUI,plan,error,{700,422}) && error=="control_too_small");
    assert(plan.plan.background=="ink" && plan.plan.grid.width==700 && plan.plan.grid.height==480);
    assert(Json::parse(plan.declaration)==Json::parse(localUI));
    assert(plan.order==std::vector<Part>({Part::Go,Part::Address,Part::Back}));
    const auto& go=plan.plan.layers[0].item.style;
    assert(go.display=="label" && go.tone=="blue" && go.variant=="filled" && go.radius({0,0,104,32})==16);
    assert(plan.plan.layers[3].item.style.radius({0,0,180,32})==10);
    assert(plan.plan.layers.size()==6 && plan.plan.layers[1].item.style.radius({0,0,700,480})==0);
    assert(plan.plan.layers[1].item.style.tone=="teal" && plan.plan.layers.back().item.style.tone=="rose");
    // Adjacent painted edges and input regions agree at fractional scales.
    for (auto [w,h] : {std::pair{700,480},std::pair{931,553},std::pair{1347,877}}) {
        const auto layout=placeControls(plan,w,h,false);
        const auto input=layout[Part::Address], back=layout[Part::Back], page=layout[Part::Page];
        assert(input.x==layout[Part::Go].w && page.y==input.h && page.y+page.h==h);
        assert(back.x==page.w && back.x+back.w==w && back.y+back.h==h);
        assert(layout.panels.size()==2 && layout.panels.front().w==w && layout.panels.back().h==page.y);
        assert(layout.hit(input.x-1,input.cy())==Part::Go && layout.hit(input.x,input.cy())==Part::Address);
        assert(layout.hit(page.w-1,back.cy())==Part::Page && layout.hit(page.w,back.cy())==Part::Back);
        assert(layout.hit(w-1,0)==Part::None && layout.hit(w,h-1)==Part::None);
    }
    // A full-bleed surface needs neither controls nor a reserved bar.
    auto page=Json::parse(localUI);
    page["nodes"]=Json::array({page["nodes"][2]});
    page["nodes"][0].update({{"y",0},{"w",700},{"h",480}});
    assert(compileControls('A',page.dump(),plan,error));
    assert(plan.custom && plan.order.empty() && plan.plan.layers.size()==1);
    auto layout=placeControls(plan,913,567,true);
    assert(!layout.bar.h && layout.hit(0,0)==Part::Page && layout.hit(912,566)==Part::Page);
    assert(!layout[Part::Address].w && !layout[Part::Go].w);

    const auto mixed=R"({"version":"0.3","width":700,"height":480,"nodes":[
        {"type":"prefab","ref":"app/orbit/AddressField@1.0.0","x":0,"y":0,"w":700,"h":56},
        {"type":"surface","bind":"tabA.page","x":0,"y":56,"w":700,"h":424},
        {"type":"button","bind":"tabA.back","overlay":true,"x":8,"y":70,"w":48,"h":48}
    ]})";
    assert(compileControls('A',mixed,plan,error));
    layout=placeControls(plan,700,480,false);
    assert(layout[Part::Address].w>=180&&layout[Part::Go].w&&layout.hit(30,90)==Part::Back);
    assert(!compileControls('B',mixed,plan,error)&&error=="private_prefab");
    for (const auto& variant : {"compact","normal"}) {
        auto prefab=Json::parse(versioned);
        prefab["variant"]=variant;
        assert(compileControls('A',prefab.dump(),plan,error));
        assert(plan.prefab && !plan.custom && !plan.free && plan.compact==(prefab["variant"]=="compact"));
        assert(Json::parse(plan.declaration)==prefab);
        assert(placeControls(plan,700,480,false)[Part::Address].w>=180);
    }
}

void navigationVariants() {
    constexpr auto ref="app/orbit/NavigationBar@2.0.0";
    Controls plan;
    std::string error;
    assert(compileControls('C',"",plan,error) && plan.declaration.empty());
    assert(compileControls('B',R"({"tab":"tabA","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"})",
                           plan,error) && plan.declaration.empty());
    assert(!compileControls('B',R"({"tab":"tabA","ref":"app/orbit/NavigationBar@2.0.0","variant":"compact"})",
                            plan,error));
    for(char mode : {'A','B'}){
        const auto schema=Json::parse(sceneParameters(mode))["properties"];
        const auto& refs=schema["ref"]["enum"];
        assert(std::find(refs.begin(),refs.end(),ref)!=refs.end());
        if(mode=='B')assert(schema.dump().find("tabA.")==std::string::npos);
        for(auto [w,h]:{std::pair{700,480},std::pair{928,528},std::pair{1237,723},std::pair{1856,1056}}){
            int height=0;
            for(const std::string variant : {"daily","compact","reading"}){
                const Json doc={{"version","0.3"},{"ref",ref},{"variant",variant}};
                assert(compileControls(mode,doc.dump(),plan,error));
                assert(plan.prefab && Json::parse(plan.declaration)==doc);
                const auto idle=placeControls(plan,w,h,false), busy=placeControls(plan,w,h,true);
                const auto page=idle[Part::Page];
                assert(page.h>height && page.h+page.y==h && page.w==w);
                height=page.h;
                assert(!idle[Part::Stop].w && !busy[Part::Reload].w);
                assert(idle[Part::Reload].x==busy[Part::Stop].x && idle[Part::Reload].w==busy[Part::Stop].w);
                assert(idle[Part::Address].w>=180 && idle[Part::Address].x==busy[Part::Address].x);
                assert(bool(idle[Part::Go].w)==(variant!="reading"));
                assert(bool(idle[Part::Forward].w)==(variant!="reading"));
                for(auto part : plan.order){
                    auto r=(part==Part::Stop?busy:idle)[part];
                    assert(r.w>=32 && r.h>=(w==1856?64:32));
                    assert(r.x>=0 && r.x+r.w<=w && r.y>=0 && r.y+r.h<=page.y);
                    assert((part==Part::Stop?busy:idle).hit(r.cx(),r.cy())==part);
                }
                auto bad=doc;
                bad["variant"]="normal"; // Only the older definition offers normal.
                assert(!compileControls(mode,bad.dump(),plan,error) && error=="invalid_variant");
                bad=doc;
                bad["style"]={{"tone","rose"}};
                assert(!compileControls(mode,bad.dump(),plan,error) && plan.declaration==doc.dump());
            }
        }
        auto embedded=Json::parse(R"({"version":"0.3","width":700,"height":480,"nodes":[
            {"type":"prefab","ref":"app/orbit/Page@1.0.0","x":0,"y":0,"w":700,"h":422},
            {"type":"prefab","ref":"app/orbit/NavigationBar@2.0.0","x":0,"y":422,"w":700,"h":58}
        ]})");
        assert(compileControls(mode,embedded.dump(),plan,error));
        const auto row=placeControls(plan,700,480,false);
        assert(row[Part::Address].y>=422 && row[Part::Address].h==42);
        embedded["nodes"][1]["h"]=57;
        assert(!compileControls(mode,embedded.dump(),plan,error) && error=="control_too_small");
        embedded["nodes"][1]["variant"]="reading";
        assert(compileControls(mode,embedded.dump(),plan,error));
        embedded["nodes"][1]["bind"]="tabA.page";
        assert(!compileControls(mode,embedded.dump(),plan,error) && error=="private_prefab");
    }
}

void invalidLocalViewport() {
    Controls plan;
    std::string error;
    assert(compileControls('A',localUI,plan,error));
    const auto original=plan.declaration;
    Json diagnostic;
    auto small=Json::parse(localUI);
    small["nodes"][0]["w"]=60;
    assert(!compileControls('A',small.dump(),plan,error,{700,480},&diagnostic));
    assert(error=="control_too_small"&&diagnostic.at("at")=="nodes[0]"&&
           diagnostic.at("minimum_wh")==Json::array({104,32})&&plan.declaration==original);
    auto reject=[&](const std::string& bytes,char mode='A'){
        assert(!compileControls(mode,bytes,plan,error) && !error.empty());
        assert(plan.custom && !plan.free && !plan.prefab && plan.declaration==original);
        assert(plan.plan.layers.size()==6 && plan.plan.layers[0].item.style.display=="label");
        assert(placeControls(plan,700,480,false).hit(684,464)==Part::Back);
    };
    for (char mode : {'B','S','C'}) {
        reject(localUI,mode);
        if(mode!='B')reject(versioned,mode);
        else{
            Controls prebound;
            assert(compileControls('B',versioned,prebound,error)&&prebound.prefab&&prebound.compact);
        }
    }
    const auto doc=Json::parse(localUI);
    auto change=[&](int i,const char* key,const Json& value){
        auto next=doc;
        (i<0 ? next : next["nodes"][i])[key]=value;
        reject(next.dump());
    };
    change(-1,"width",4097);
    change(-1,"height",480.0);
    change(-1,"version","0.2");
    change(-1,"background","#fff");
    change(-1,"open","targetA");
    change(0,"w",103);
    change(0,"h",31);
    change(0,"bind","tabA.address");
    change(0,"bind","tabB.go");
    change(0,"action","Web.Navigate");
    change(0,"style",{{"display","script"}});
    change(0,"style",{{"label","Submit"}});
    change(1,"bind","tabA.back");
    change(1,"style",{{"shape","pill"}});
    change(1,"style",{{"variant","glass"}});
    change(1,"style",{{"display","icon"}});
    change(2,"style",{{"tone","blue"}});
    change(2,"url","https://example.org/");
    change(2,"w",319);
    change(2,"h",179);
    change(3,"value","draft");
    change(3,"style",{{"display","label"}});
    change(3,"w",179);
    change(3,"x",103);
    change(4,"bind","tabA.go");
    change(4,"w",31);
    change(4,"style",{{"tone","unknown"}});
    // Rounding two edges can shrink a control even when enlarging the window.
    const canvas::scene::Viewport viewport{110,60};
    constexpr canvas::Rect narrow{15,0,5,5};
    assert(viewport.project(narrow,700,480).w==32 && viewport.project(narrow,701,480).w==31);
    reject(R"({"version":"0.3","width":110,"height":60,"nodes":[
        {"type":"button","bind":"tabA.back","x":15,"y":0,"w":5,"h":5},
        {"type":"surface","bind":"tabA.page","x":0,"y":5,"w":110,"h":55}]})");
    assert(error=="control_too_small");
    for (int i : {2,3}) {
        auto next=doc;
        next["nodes"].erase(i);
        reject(next.dump());
    }
    auto next=doc;
    while(next["nodes"].size()<13)next["nodes"].push_back(doc["nodes"][1]);
    reject(next.dump());
    auto repeated=std::string(localUI);
    repeated.insert(repeated.find("\"display\""),R"("\u0064isplay":"icon",)");
    reject(repeated);
    reject(std::string(localUI).insert(1,R"("width":700,)"));
    reject(std::string(versioned).insert(1,R"("events":{},)"));
    reject(std::string(versioned).insert(1,R"("variant":"normal",)"));
    auto prefab=Json::parse(versioned);
    prefab["ref"]="app/orbit/NavigationBar@3.0.0";
    reject(prefab.dump());
}

// Host parser fixtures. No fixture is linked into a guest or sent to a model.
constexpr char declaration[] = R"({"version":"0.3","nodes":[
    {"type":"button","bind":"tabA.go","x":144,"y":6,"w":5,"h":5},
    {"type":"surface","bind":"tabA.page","x":15,"y":15,"w":130,"h":70},
    {"type":"button","bind":"tabA.back","x":8,"y":20,"w":6,"h":6},
    {"type":"button","bind":"tabA.forward","x":8,"y":28,"w":6,"h":6},
    {"type":"text_input","bind":"tabA.address","x":40,"y":6,"w":100,"h":8},
    {"type":"button","bind":"tabA.reload","x":150,"y":95,"w":5,"h":5},
    {"type":"button","bind":"tabA.stop","x":155,"y":95,"w":5,"h":5}
]})";

void valid() {
    Controls plan;
    std::string error;
    const auto doc = Json::parse(declaration);
    auto accept = [&](const Json& nodes) {
        const Json root = {{"version","0.3"},{"nodes",nodes}};
        assert(compileControls('S',root.dump(),plan,error));
        assert(error.empty() && plan.free && plan.order.size()+1 == nodes.size());
    };
    const auto& nodes = doc.at("nodes");
    accept(nodes);
    assert(plan.order.front() == Part::Go && plan.order.back() == Part::Stop);
    auto rect = [&](Part p) { return plan.boxes[static_cast<size_t>(p)]; };
    assert(rect(Part::Page).x == 15 && rect(Part::Page).w == 130);
    assert(rect(Part::Address).y == 6 && rect(Part::Address).h == 8);
    assert(rect(Part::Back).x == 8 && rect(Part::Forward).y == 28);
    assert(rect(Part::Stop).x == 155 && rect(Part::Stop).y == 95);
    assert(!placeControls(plan,1280,800,false)[Part::Page].w);
    // Touching a shell hit box is allowed, and the page may extend underneath it.
    auto button = nodes[5];
    button["x"] = 64;
    accept(Json::array({button,nodes[1],nodes[4]}));
    assert(rect(Part::Reload).w && !rect(Part::Go).w && !rect(Part::Stop).w);
    button["x"] = 83;
    accept(Json::array({nodes[1],button}));
    auto page = nodes[1];
    page.update({{"x",0},{"y",6},{"w",160},{"h",94}});
    accept(Json::array({page}));
    assert(plan.order.empty() && !rect(Part::Reload).w);
    assert(compileControls('C',"",plan,error) && !plan.free && !rect(Part::Page).w);
}

void invalid() {
    Controls plan;
    std::string error;
    assert(compileControls('S',declaration,plan,error));
    const auto saved = plan;
    auto reject = [&](const std::string& bytes) {
        assert(!compileControls('S',bytes,plan,error) && !error.empty());
        assert(plan.free && plan.order == saved.order);
        for (size_t i = 0; i < plan.boxes.size(); ++i) {
            const auto a = plan.boxes[i], b = saved.boxes[i];
            assert(a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h);
        }
    };
    const auto doc = Json::parse(declaration);
    auto change = [&](int node, const char* key, const Json& value) {
        auto copy = doc;
        copy["nodes"][node][key] = value;
        reject(copy.dump());
    };
    change(0,"x",UINT64_MAX);
    change(0,"x",INT64_MIN);
    change(0,"x",144.0);
    change(0,"x","144");
    change(0,"w",true);
    change(0,"y",5);
    change(0,"w",4);
    change(0,"h",4);
    change(1,"w",71);
    change(1,"h",47);
    change(4,"w",29);
    change(5,"x",65);  // One VU of the Dock launcher's hit box.
    change(5,"x",76);  // One VU of the orb's hit box.
    change(6,"x",156);
    change(6,"y",96);
    change(2,"x",9);   // Flush against the window, missing the gap.
    change(3,"y",25);  // Two controls overlap.
    change(4,"y",20);  // Input inside the surface.
    change(4,"type","button");
    change(0,"bind","tabA.page");
    change(2,"bind","tabB.back");
    change(3,"bind","tabA.back");
    change(3,"bind","https://example.com");
    change(2,"script","run");
    change(2,"value","draft");
    auto missing = doc;
    missing["nodes"].erase(4);
    reject(missing.dump()); // Go without its draft.
    missing = doc;
    missing["nodes"].erase(1);
    reject(missing.dump());
    auto bad = doc;
    bad["version"] = "0.2";
    reject(bad.dump());
    bad = doc;
    bad["layout"] = "top";
    reject(bad.dump());
    bad = doc;
    bad["nodes"].push_back(doc["nodes"][2]);
    reject(bad.dump());
    reject(R"({"version":"0.3","nodes":[]})");
    reject(R"({"version":"0.3","nodes":{}})");
    reject(std::string(declaration).insert(1,R"("version":"0.3",)"));
    std::string repeated = declaration;
    repeated.insert(repeated.find("\"x\""),R"("\u0078":144,)");
    reject(repeated);
    reject(std::string(declaration)+std::string(4097,' '));
    assert(!compileControls('A',declaration,plan,error));
    assert(!compileControls('B',declaration,plan,error));
}
} // namespace

int main() {
    independentViewport();
    localViewport();
    navigationVariants();
    invalidLocalViewport();
    valid();
    invalid();
    std::puts("PASS portable viewport, Orbit 0.3 and prefab layouts, external controls, hit testing and rollback");
}
