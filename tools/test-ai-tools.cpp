#include "ai_tools.hpp"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace {
using ai::Json;
using demo::Workbench;

void check(bool ok, const char* expression, int line) {
    if (!ok) {
        std::fprintf(stderr, "AI tool test failed at line %d: %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

Json read(Workbench& s, const std::string& tool) {
    return ai::execute(s, tool, Json::object(), "09:41");
}

Json versions(const Workbench& s) {
    return {{"base_rev", s.view.revision}, {"viewport_rev", s.view.viewport}};
}

Json run(Workbench& s, const Json& args) {
    return ai::execute(s, "canvas_apply", args, "09:41");
}

Json preset(Workbench& s, const std::string& name) {
    auto args = versions(s);
    args["preset"] = name;
    return run(s, args);
}

Json batch(Workbench& s, const Json& ops) {
    auto args = versions(s);
    args["ops"] = ops.is_array() ? ops : Json::array({ops});
    return run(s, args);
}

Json create(const Json& node) { return {{"kind", "create"}, {"node", node}}; }

Json patch(cp::Id target, const Json& attrs) {
    return {{"kind", "patch"}, {"target", target}, {"set", attrs}};
}

Json removeOp(cp::Id target) { return {{"kind", "remove"}, {"target", target}}; }

Json note() {
    return Json::parse(R"({"name":"note","type":"column","x":8,"y":15,"w":64,"h":18,
        "pad":2,"gap":1,"children":[{"name":"caption","type":"title","text":"AIOS","w":-1,"h":5},
        {"type":"label","text":"Hello","w":-1,"h":4}]})", nullptr, false);
}

void checkCatalog() {
    Workbench s;
    auto list = ai::tools();
    CHECK(list.is_array() && list.size() == 4);
    for (auto& tool : list) {
        CHECK(tool["type"] == "function");
        auto& f = tool["function"];
        CHECK(f["parameters"]["type"] == "object");
        CHECK(f["parameters"]["additionalProperties"] == false);
        CHECK(ai::systemPrompt().find(f["name"].get<std::string>()) != std::string::npos);
    }
    auto discovery = read(s, "canvas_discover");
    CHECK(discovery["scene_rev"] == 0 && discovery["viewport_rev"] == 1);
    CHECK(discovery["workspace"]["y"] == 6 && discovery["workspace"]["h"] == 94);
    auto time = read(s, "system_time");
    CHECK(time["jst"] == "09:41" && time["timezone"] == "Asia/Tokyo");
    CHECK(read(s, "system_poweroff")["error"] == "unknown_tool");
    CHECK(ai::execute(s, "canvas_inspect", {{"private", true}}, "09:41")["status"] == "rejected");
    CHECK(ai::execute(s, "system_time", Json::object(), "")["error"] == "unavailable");
    CHECK(s.view.revision == 0);
}

void checkWorkspaceEdges() {
    Workbench s;
    auto full = note();
    full["y"] = 6;
    full["h"] = 94;
    const auto out = batch(s, create(full));
    CHECK(out.at("status") == "committed");
    const auto id = out.at("created").at("note").get<cp::Id>();
    CHECK(s.view.get(id)->bounds.y == 6 && s.view.get(id)->bounds.h == 94);
    CHECK(batch(s, patch(id, {{"h", 95}}))["status"] == "rejected");
    CHECK(batch(s, patch(id, {{"h", 14}}))["status"] == "committed");
    Json move = {{"kind", "move"}, {"target", id}, {"x", 8}, {"y", 86}};
    CHECK(batch(s, move)["status"] == "committed");
    move["y"] = 87;
    CHECK(batch(s, move)["error"] == "layout_unsatisfied");
    CHECK(s.view.revision == 3 && s.view.get(id)->bounds.y == 86);
}

void checkExpandedWorkspace(cp::Box area) {
    Workbench s(area);
    const auto mode=ai::Presentation::Compose;
    const auto limits="x=0.."+std::to_string(area.w-1)+" y=6.."+std::to_string(area.h-1);
    const auto orb="("+std::to_string(area.w/2)+","+std::to_string(area.h-5)+")";
    for(const auto& prompt:{ai::systemPrompt(mode,area),ai::adaptivePrompt({},area)}){
        CHECK(prompt.find(limits)!=std::string::npos && prompt.find(orb)!=std::string::npos);
    }
    Json draft,op;
    for(const auto& tool:ai::tools(mode,area)){
        const auto& fn=tool.at("function");
        const auto& schema=fn.at("parameters").at("properties");
        if(fn.at("name")=="canvas_inspect")draft=schema.at("draft");
        if(fn.at("name")=="canvas_apply")op=schema.at("ops").at("items").at("properties");
    }
    CHECK(op.at("x").at("maximum")==area.w-1 && op.at("y").at("maximum")==area.h-1);
    for(const auto& spec:{draft,op.at("node"),op.at("set")}){
        const auto& props=spec.at("properties");
        CHECK(props.at("x").at("maximum")==area.w-1 && props.at("y").at("maximum")==area.h-1);
        CHECK(props.at("w").at("maximum")==area.w && props.at("h").at("maximum")==area.h-6);
    }
    const Json workspace={{"x",0},{"y",6},{"w",area.w},{"h",area.h-6}};
    CHECK(read(s,"canvas_discover").at("workspace")==workspace);
    CHECK(read(s,"canvas_inspect").at("workspace")==workspace);
    auto full=note();
    full.update(workspace);
    // Draft parsing must use the same extents as apply. Keep the proposed
    // dimensions intact so this checks parsing independently of typography.
    ai::Assistance a;
    a.measure=[](cp::Node&,int,int){return std::string{};};
    auto inspect=ai::execute(s,"canvas_inspect",{{"draft",full}},"",mode,&a);
    CHECK(inspect.at("draft_fit").at("measured_vu")==Json::array({area.w,area.h-6}));
    CHECK(!inspect.at("draft_fit").at("fits").get<bool>() && s.view.revision==0);
    auto result=batch(s,create(full));
    CHECK(result.at("status")=="committed");
    auto id=result.at("created").at("note").get<cp::Id>();
    CHECK(batch(s,patch(id,{{"h",area.h-5}})).at("status")=="rejected");
    CHECK(batch(s,patch(id,{{"w",area.w+1}})).at("status")=="rejected");
    CHECK(batch(s,patch(id,{{"w",16},{"h",14}})).at("status")=="committed");
    Json move={{"kind","move"},{"target",id},{"x",area.w-16},{"y",area.h-14}};
    CHECK(batch(s,move).at("status")=="committed");
    CHECK(s.view.get(id)->bounds.x==area.w-16 && s.view.get(id)->bounds.y==area.h-14);
    CHECK(batch(s,patch(id,{{"x",area.w-15}})).at("status")=="rejected");
    move["y"]=area.h-13;
    CHECK(batch(s,move).at("status")=="rejected");
    move["y"]=5;
    CHECK(batch(s,move).at("status")=="rejected");
    CHECK(s.view.revision==3);
    auto before=versions(s);
    before["ops"]=Json::array({removeOp(id)});
    CHECK(s.runtime.resize({0,0,area.w+1,area.h+1}));
    CHECK(run(s,before).at("error")=="stale_viewport" && s.view.get(id));
}

void checkDrawing() {
    Workbench s;
    auto out = batch(s, {create(note())});
    CHECK(out["status"] == "committed" && out["scene_rev"] == 1 && out["viewport_rev"] == 1);
    const auto id = out["created"]["note"].get<cp::Id>();
    const auto title = out["created"]["caption"].get<cp::Id>();
    CHECK(s.view.get(title)->type == "text" && s.view.get(title)->style == "heading");
    CHECK(s.view.get(title)->bounds.x == 10 && s.view.get(title)->bounds.y == 17);
    CHECK(s.view.get(id)->children[1].type == "text" && s.view.get(id)->children[1].bounds.y == 23);
    auto snapshot = read(s, "canvas_inspect");
    CHECK(snapshot["ai_nodes"].size() == 3 && snapshot["occupied"].empty());
    CHECK(snapshot.dump().find("Hello") == std::string::npos);
    auto revise = patch(title, {{"text", u8"\u4f60\u597d"}, {"style", "strong"}});
    Json move = {{"kind", "move"}, {"target", id}, {"x", 23}, {"y", 39}};
    CHECK(batch(s, {revise, move})["scene_rev"] == 2);
    CHECK(s.view.get(title)->text == u8"\u4f60\u597d" && s.view.get(title)->style == "strong");
    CHECK(s.view.get(id)->bounds.x == 23 && s.view.get(id)->bounds.y == 39);
    CHECK(batch(s, {revise})["status"] == "unchanged");
    Json bad = move;
    bad["y"] = 5;
    CHECK(batch(s, {patch(title, {{"text", "hidden"}}), bad})["error"] == "layout_unsatisfied");
    CHECK(s.view.revision == 2 && s.view.get(title)->text == u8"\u4f60\u597d");
    CHECK(batch(s, {removeOp(id)})["status"] == "committed");
    CHECK(!s.view.get(title) && s.aiRoots.empty());
    CHECK(batch(s, {removeOp(id)})["status"] == "rejected");
}

void checkAuthority() {
    Workbench s;
    CHECK(preset(s, "clock")["status"] == "committed");
    const auto alarm = s.view.find("alarm")->id;
    const auto clock = s.view.find("clock")->id;
    const auto before = s.view.revision;
    CHECK(preset(s, "clock")["status"] == "unchanged");
    CHECK(batch(s, {create(note()), patch(alarm, {{"text", "grant"}})})["status"] == "rejected");
    CHECK(batch(s, {removeOp(clock)})["status"] == "rejected");
    CHECK(batch(s, {{{"kind", "clear"}}})["status"] == "rejected");
    auto hostile = create(note());
    hostile["target"] = clock;
    CHECK(batch(s, {hostile})["status"] == "rejected");
    CHECK(s.view.revision == before && s.view.get(alarm)->action == "alarm");
    const auto summary = read(s, "canvas_inspect").dump();
    CHECK(summary.find("alarm") == std::string::npos && summary.find("time.jst") == std::string::npos);
    auto cover = note();
    cover["x"] = 96;
    CHECK(batch(s, {create(cover)})["status"] == "suppressed");
    CHECK(!s.view.find("ai.note"));
    auto created = batch(s, {create(note())});
    CHECK(created["status"] == "committed");
    const auto id = created["created"]["note"].get<cp::Id>();
    const auto child = created["created"]["caption"].get<cp::Id>();
    CHECK(s.runtime.pin(id, true));
    read(s, "canvas_inspect");
    CHECK(batch(s, {patch(child, {{"text", "gone"}})})["status"] == "rejected");
    CHECK(read(s, "canvas_inspect")["ai_nodes"].empty());
    CHECK(s.view.get(id)->pinned && s.view.get(child)->text == "AIOS");
    CHECK(preset(s, "latency")["error"] == "invalid_request");
}

void checkPresets() {
    Workbench s;
    CHECK(preset(s, "clock")["status"] == "committed");
    auto before = versions(s);
    before["preset"] = "clock";
    CHECK(read(s, "canvas_discover")["presets"] == Json::array({"clock", "explorer"}));
    for (const char* name : {"latency", "detail", "what_if"})
        CHECK(preset(s, name)["error"] == "invalid_request");
    CHECK(s.close("clock"));
    CHECK(run(s, before)["error"] == "stale_scene");
    s.runtime.busy(1);
    CHECK(preset(s, "clock")["error"] == "busy");
    s.runtime.busy(0);
    s.runtime.suppress(true);
    CHECK(preset(s, "clock")["status"] == "suppressed");
    s.runtime.suppress(false);
    s.runtime.turn(s.turn + 1);
    CHECK(preset(s, "clock")["error"] == "cancelled");
    s.cancel();
    CHECK(preset(s, "clock")["status"] == "committed");
    CHECK(s.toggleQuiet() && s.quiet);
    CHECK(batch(s, {create(note())})["status"] == "suppressed");
}

void checkPresentation() {
    using ai::Presentation;
    Workbench s;
    const auto display = ai::presentation(s, "show me the time");
    CHECK(display == Presentation::Clock);
    CHECK(ai::presentation(s, "Please display the current time!") == display);
    CHECK(ai::presentation(s, "请显示东京时钟") == display);
    CHECK(!demo::requestsClock("show me the timer"));
    CHECK(!demo::requestsClock("show me the time in New York"));
    CHECK(ai::presentation(s, "what time is it?") == Presentation::Automatic);
    CHECK(ai::presentation(s, "compare pipes and queues") == Presentation::PreferView);
    CHECK(ai::presentation(s, "为什么新版预览慢了？") == Presentation::PreferView);
    for (auto text : {"show me the time, text only", "不要显示时间", "只用文字比较", "don't show clock",
                      "不要 UI，对比 A 和 B", "compare A vs B without charts"})
        CHECK(ai::presentation(s, text) == Presentation::TextOnly);
    auto show = [&](Presentation mode, const char* presetName) {
        auto args = versions(s);
        args["preset"] = presetName;
        return ai::execute(s, "canvas_apply", args, "09:41", mode)["status"];
    };
    CHECK(show(Presentation::TextOnly, "clock") == "suppressed");
    auto meta = ai::execute(s, "canvas_inspect", Json::object(), "", Presentation::TextOnly);
    CHECK(meta["drawing"] == "text_only" && !meta.contains("ai_nodes") && !meta.contains("occupied"));
    CHECK(s.clear());
    CHECK(preset(s, "clock")["status"] == "suppressed");
    CHECK(ai::presentation(s, "show me the time") == display);
    CHECK(ai::execute(s, "canvas_inspect", Json::object(), "", display)["drawing"] == "clock_only");
    CHECK(show(display, "latency") == "suppressed");
    auto ops = versions(s);
    ops["ops"] = Json::array({create(note())});
    CHECK(ai::execute(s, "canvas_apply", ops, "", display)["status"] == "suppressed");
    CHECK(show(display, "clock") == "committed");
    CHECK(show(display, "clock") == "unchanged");
    CHECK(s.dismissed && s.runtime.suppressed() && !s.view.find("analysis"));
    CHECK(s.toggleQuiet() && s.quiet);
    CHECK(ai::presentation(s, "show me the time") == Presentation::TextOnly);
    CHECK(show(display, "clock") == "suppressed");
}

void checkExplorer() {
    Workbench s;
    auto card = [&](const char* title) {
        auto args = versions(s);
        args["preset"] = "explorer";
        args["title"] = title;
        args["items"] = Json::array({{{"label", "Pipes"}, {"detail", "A byte stream"}},
                                     {{"label", "Shared memory"}, {"detail", "Shared pages"}}});
        return args;
    };
    auto args = card("IPC");
    for (const auto& invalid : {"action", "command", "target", "path"}) {
        auto bad = args;
        bad["items"][0][invalid] = "system.poweroff";
        CHECK(run(s, bad)["error"] == "invalid_request");
    }
    auto bad = args;
    bad["items"][0]["detail"] = std::string(181, 'a');
    CHECK(run(s, bad)["error"] == "invalid_request");
    bad = args;
    bad["items"][1]["label"] = "Pipes";
    CHECK(run(s, bad)["error"] == "invalid_request");
    bad["items"].erase(1);
    CHECK(run(s, bad)["error"] == "invalid_request");
    bad = args;
    bad["preset"] = "clock";
    CHECK(run(s, bad)["error"] == "invalid_request" && s.view.revision == 0);
    CHECK(run(s, args)["status"] == "committed");
    const auto id = s.view.find("explorer")->id;
    CHECK(!s.selectExplorer(2) && s.selectExplorer(1));
    CHECK(s.view.find("explorerBody1")->visible && !s.view.find("explorerBody0")->visible);
    CHECK(run(s, card("IPC"))["status"] == "unchanged" && s.explorerIndex == 1);
    auto snapshot = read(s, "canvas_inspect");
    CHECK(snapshot["explorer_index"] == 1 && snapshot["ai_nodes"].empty());
    CHECK(snapshot.dump().find("Pipes") == std::string::npos);
    CHECK(snapshot.dump().find("Shared pages") == std::string::npos);
    CHECK(batch(s, {removeOp(id)})["status"] == "rejected");
    CHECK(preset(s, "latency")["error"] == "invalid_request");
    CHECK(preset(s, "clock")["status"] == "committed");
    CHECK(s.move(id, 8, 18));
    CHECK(run(s, card("Options"))["status"] == "committed");
    CHECK(s.explorerIndex == 0 && s.view.get(id)->bounds.y == 18);
    CHECK(s.runtime.pin(id, true));
    CHECK(run(s, card("Pinned"))["error"] == "stale_scene");
    CHECK(run(s, card("Pinned"))["status"] == "suppressed");
    CHECK(s.runtime.pin(id, false));
    read(s, "canvas_inspect");
    CHECK(s.close("explorer") && !s.view.find("explorer"));
    CHECK(s.view.find("clock") && batch(s, {create(note())})["status"] == "committed");
    CHECK(run(s, card("Occupied"))["status"] == "suppressed");
}

void checkLimits() {
    Workbench s;
    for (auto attr : {"action", "data", "id", "pinned", "trusted", "url", "path", "command"}) {
        auto n = note();
        n["children"][1][attr] = "system.poweroff";
        CHECK(batch(s, {create(n)})["status"] == "rejected");
    }
    for (auto type : {"button", "switch", "slider", "bars", "external", "script"}) {
        auto n = note();
        n["children"][1]["type"] = type;
        CHECK(batch(s, {create(n)})["status"] == "rejected");
    }
    for (auto text : Json::array({"", "ok\nbad", "\x1b[0m", std::string("a\0b", 3),
                                 std::string(161, 'x'), "\xed\xa0\x80", false, 7})) {
        auto n = note();
        n["children"][0]["text"] = std::move(text);
        CHECK(batch(s, {create(n)})["status"] == "rejected");
    }
    auto nested = note();
    for (int i = 0; i < 6; ++i) nested = {{"type", "group"}, {"children", Json::array({nested})}};
    CHECK(batch(s, {create(nested)})["status"] == "rejected");
    auto oversized = note();
    for (int i = 0; i < 25; ++i) oversized["children"].push_back({{"type", "rule"}});
    CHECK(batch(s, {create(oversized)})["status"] == "rejected");
    Json many = Json::array();
    for (int i = 0; i < 9; ++i) many.push_back(create(note()));
    CHECK(batch(s, many)["status"] == "rejected");
    auto args = versions(s);
    args["ops"] = Json::array({create(note())});
    args["preset"] = "latency";
    CHECK(run(s, args)["status"] == "rejected");
    args.erase("ops");
    args["assist"] = false;
    CHECK(run(s, args)["status"] == "rejected");
    args.erase("assist");
    args["viewport_rev"] = 2;
    CHECK(run(s, args)["error"] == "stale_viewport");
    args["base_rev"] = false;
    CHECK(run(s, args)["error"] == "invalid_request");
    CHECK(s.view.revision == 0 && s.aiRoots.empty());
}
} // namespace

int main() {
    checkCatalog();
    checkWorkspaceEdges();
    checkExpandedWorkspace({0,0,233,100});
    checkExpandedWorkspace({0,0,160,143});
    checkDrawing();
    checkAuthority();
    checkPresets();
    checkPresentation();
    checkExplorer();
    checkLimits();
    std::puts("PASS AI tools: discovery, layout, presets, ownership, policy and malformed input");
}
