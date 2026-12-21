#include "controls.hpp"
#include "scene.hpp"
#include <cassert>
#include <cstdio>

namespace {
using namespace orbit;
using Json = nlohmann::json;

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
    // No compulsory toolbar, action pair, Back or Go. Touching the orb's
    // bounding box is allowed, and the page may extend underneath it.
    auto button = nodes[5];
    button["x"] = 72;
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
    change(5,"x",73);  // One VU of the orb's hit box.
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
    valid();
    invalid();
    std::puts("PASS Canvas scene exterior controls, arbitrary positions, typed bindings and rollback");
}
