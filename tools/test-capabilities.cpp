// In-memory catalog snapshots. No storage, network or application sessions.
#include "agent_turn.hpp"
#include "capability_registry.hpp"
#include "web_card_tools.hpp"
#include "settings_tools.hpp"
#include "controls.hpp"

#include <cstdio>
#include <cstdlib>

namespace {
using ai::CapabilityRegistry;
using ai::Json;
using std::string;

#define CHECK(test) do { if (!(test)) { std::fprintf(stderr, "Capability test failed at line %d: %s\n", \
    __LINE__, #test); std::exit(1); } } while (false)

// Verify that the inference backend sees the same schemas as MCP discovery.
Json schemas(const CapabilityRegistry& catalog) {
    const auto functions = catalog.functions();
    CHECK(functions.size() == catalog.list().size());
    Json out = Json::object();
    size_t index = 0;
    for (const auto& tool : catalog.list()) {
        const auto& entry = functions.at(index++);
        const auto& fn = entry.at("function");
        CHECK(entry.at("type") == "function" && fn.at("name") == tool.at("name"));
        CHECK(fn.at("description") == tool.at("description"));
        CHECK(fn.at("parameters") == tool.at("inputSchema"));
        const auto& name = fn.at("name").get_ref<const string&>();
        const bool read = name == "system_time" || name == "system_status" || name == "aios_retrieve" ||
                          name == "system_clock" || name == "system_agenda" || name == "system_device" ||
                          name == "system_calculate" || name == "system_settings_read" ||
                          name == "canvas_discover" || name == "canvas_inspect" ||
                          name == "system_objects_list" || name == "canvas_web_inspect";
        CHECK(tool.at("annotations").at("readOnlyHint") == read);
        out[name] = fn.at("parameters");
    }
    CHECK(out.size() == functions.size());
    return out;
}

Json describe() {
    demo::Workbench board;
    ai::Assistance assist;
    const auto& limits = board.runtime.discover();
    const auto empty = Json::object();
    const auto mode = ai::Presentation::Compose;
    auto run = [&](const string& name, const Json& args) {
        return ai::execute(board, name, args, "09:41", mode, &assist);
    };
    Json examples = {{"protocolVersion",aios::mcp::protocolVersion}};
    CapabilityRegistry local;
    CHECK(local.attach("system.local",ai::localCapabilities(),run));
    auto queries=schemas(local);
    CHECK(queries.size()==4&&queries.contains("system_clock")&&queries.contains("system_agenda")&&
          queries.contains("system_device")&&queries.contains("system_calculate"));
    CHECK(queries.at("system_clock").at("properties").contains("fold"));
    CHECK(queries.at("system_device").at("properties").empty());
    examples["system.local"]={{"tools",local.list()}};

    CapabilityRegistry settings;
    CHECK(settings.attach("system.settings",ai::settingsCapabilities(),run));
    const auto prefs = schemas(settings);
    CHECK(prefs.size()==2 && prefs.contains("system_settings_read") && prefs.contains("system_settings_show"));
    Json keys = Json::array();
    for(const auto& opt:aios::settings::catalog)keys.push_back(opt.key);
    for(auto fn:{"system_settings_read","system_settings_show"}){
        const auto& schema=prefs.at(fn);
        const auto& fields=schema.at("properties");
        const auto& options=fields.at("items");
        CHECK(schema.at("additionalProperties")==false && options.at("uniqueItems")==true);
        CHECK(options.at("items").at("enum")==keys && options.at("maxItems")==keys.size());
        CHECK(!fields.contains("value") && !fields.contains("set") && !fields.contains("revision"));
        if(string(fn)=="system_settings_show"){
            CHECK(fields.size()==3 && fields.contains("at"));
            CHECK(fields.at("action").at("enum")==Json::array({"show","close","move"}));
        }else CHECK(fields.size()==1);
    }
    examples["system.settings"]={{"tools",settings.list()}};

    CapabilityRegistry runtime;
    CHECK(runtime.attach("system.runtime", ai::runtimeCapabilities(true,true), run));
    const auto full = schemas(runtime);
    CHECK(full.size() == 3 && full.contains("system_time") &&
          full.contains("system_status") && full.contains("aios_retrieve"));
    examples["system.runtime"] = {{"storage",true},{"lookup",true},{"tools",runtime.list()}};
    // An app with a conflicting name cannot add even its non-conflicting entries.
    CHECK(!runtime.attach("app.orbit", Json::array({ai::navigationCapability("literal"),
                                                   runtime.list().front()}), run));
    CHECK(runtime.invoke("orbit_open", empty).at("error") == "unknown_tool");
    CHECK(runtime.invoke("system_time", empty) ==
          Json({{"status","ok"},{"jst","09:41"},{"timezone","Asia/Tokyo"}}));
    CHECK(runtime.invoke("system_time", {{"extra",true}}).at("error") == "invalid_request");
    for (bool storage : {false,true}) for (bool lookup : {false,true}) {
        runtime = {};
        CHECK(runtime.attach("system.runtime", ai::runtimeCapabilities(storage,lookup), run));
        const auto current = schemas(runtime);
        CHECK(current.contains("system_time") && current.contains("system_status") == storage &&
              current.contains("aios_retrieve") == lookup);
        if (!storage) CHECK(runtime.invoke("system_status", empty).at("error") == "unknown_tool");
        if (!lookup) CHECK(runtime.invoke("aios_retrieve", empty).at("error") == "unknown_tool");
    }

    CapabilityRegistry canvas;
    auto& snapshots = examples["system.canvas"];
    CHECK(canvas.attach("system.canvas",
        ai::canvasCapabilities(limits.area, Json::array(), limits.maxOps, assist.inspected), run));
    const auto initial = schemas(canvas);
    CHECK(initial.size() == 2 && initial.contains("canvas_discover"));
    CHECK(!initial.at("canvas_inspect").at("properties").at("plan").at("properties").contains("targets"));
    snapshots["empty"] = {{"inspected",false},{"tools",canvas.list()}};
    CHECK(canvas.invoke("canvas_discover", empty).at("workspace").at("y") == 6);
    CHECK(canvas.invoke("canvas_inspect", empty).at("drawing") == "available" && assist.inspected);
    CHECK(canvas.invoke("canvas_apply", empty).at("error") == "unknown_tool");

    // Submit two explicitly sized roots to the native transaction engine.
    // This checks commit and stale replay, without claiming pixel verification.
    CapabilityRegistry writable;
    CHECK(writable.attach("system.canvas",
        ai::canvasCapabilities(limits.area, Json::array(), limits.maxOps, assist.inspected),
        [&](const string& name, const Json& args) { return ai::execute(board,name,args,{},mode); }));
    auto node = Json::parse(R"({"type":"column","x":8,"y":15,"w":30,"h":12,"pad":2,
        "children":[{"type":"label","text":"Sample","w":-1,"h":4}]})");
    Json first = {{"kind","create"},{"node",node}};
    auto second = first;
    second["node"]["x"] = 54;
    const Json create = {{"base_rev",board.view.revision},{"viewport_rev",board.view.viewport},
                         {"catalog_rev",board.catalogRev},{"ops",Json::array({first,second})}};
    CHECK(writable.invoke("canvas_apply", create).at("status") == "committed");
    CHECK(writable.invoke("canvas_apply", create).at("error") == "stale_scene");
    CHECK(board.aiRoots.size() == 2 && board.view.revision == 1);

    // The draft has fixed VU dimensions. Preserve them during preflight.
    assist.measure = [](cp::Node&,int,int){ return string{}; };
    CHECK(canvas.invoke("canvas_inspect", {{"draft",node}}).at("draft_fit").at("fits") == true);
    CHECK(board.view.revision == 1);
    ai::AgentTurn turn;
    turn.rounds = 1;
    auto refs = Json::array();
    for (auto id : board.aiRoots) refs.push_back(turn.offer(board.turn,*board.view.get(id)));
    const Json app={{"ref","w7_1"},{"title","Orbit"},{"role","browser"},{"state","visible"},
                    {"actions",{"close","minimize","maximize","move","resize"}},
                    {"dismissible",true},{"bounds",{2,12,117,72}}};
    auto tools = ai::canvasCapabilities(limits.area, refs, limits.maxOps, assist.inspected, app);
    const auto layout = ai::parseArguments(orbit::sceneParameters('A'));
    CHECK(layout.is_object());
    tools.push_back(ai::layoutCapability(layout));
    canvas = {};
    CHECK(canvas.attach("system.canvas", std::move(tools), run));
    const auto active = schemas(canvas);
    CHECK(active.size() == 6 && active.contains("canvas_apply") && active.at("canvas_layout") == layout);
    const auto& targets = active.at("canvas_dismiss").at("properties").at("targets");
    auto dismissible=refs;
    dismissible.push_back(app.at("ref"));
    CHECK(targets.at("items").at("enum") == dismissible && targets.at("maxItems") == refs.size());
    const auto& edits=active.at("canvas_inspect").at("properties").at("plan").at("properties").at("targets");
    CHECK(edits.at("items").at("enum") == refs);
    const auto& window=active.at("canvas_window").at("properties");
    CHECK(window.at("action").at("enum")==app.at("actions"));
    CHECK(window.at("target").at("enum")==Json::array({app.at("ref")}));
    CHECK(!window.contains("confirmed")&&!active.at("canvas_window").at("additionalProperties").get<bool>());
    snapshots["inspected_with_orbit_A"] = {{"inspected",true},{"refs",refs},{"app",app},{"tools",canvas.list()}};
    CapabilityRegistry alone;
    CHECK(alone.attach("system.canvas",ai::canvasCapabilities(limits.area,Json::array(),limits.maxOps,false,app),run));
    CHECK(schemas(alone).contains("canvas_dismiss")&&schemas(alone).contains("canvas_window"));
    CapabilityRegistry onlyWeb;
    auto webRefs=Json::array({"wc7_1","wc7_2"});
    CHECK(onlyWeb.attach("system.canvas",
        ai::canvasCapabilities(limits.area,Json::array(),limits.maxOps,false,nullptr,webRefs),run));
    const auto justWeb=schemas(onlyWeb);
    const auto& webTargets=justWeb.at("canvas_dismiss").at("properties").at("targets");
    CHECK(webTargets.at("items").at("enum")==webRefs&&webTargets.at("maxItems")==2);
    CHECK(!justWeb.contains("canvas_window")&&
          !justWeb.at("canvas_inspect").at("properties").at("plan").at("properties").contains("targets"));
    for(bool renderer:{false,true}){
        const auto presented=renderer?webRefs:Json::array();
        CapabilityRegistry objects;
        CHECK(objects.attach("system.personal",ai::personalCapabilities(presented,renderer),run));
        const auto catalog=schemas(objects);
        CHECK(catalog.size()==2&&catalog.contains("system_object_apply"));
        CHECK(catalog.at("system_objects_list").at("properties").contains("target")==renderer);
        const auto& fields=catalog.at("system_object_apply").at("properties");
        for(auto kind:aios::personal::kinds){
            const auto& kinds=fields.at("kind").at("enum");
            CHECK(std::find(kinds.begin(),kinds.end(),kind)!=kinds.end());
        }
        const auto& actions=fields.at("action").at("enum");
        CHECK((std::find(actions.begin(),actions.end(),"open")!=actions.end())==renderer);
        CHECK(std::find(actions.begin(),actions.end(),"add")!=actions.end());
        CHECK(actions.size()==std::size(aios::personal::actions)+(renderer?4:3));
        for(auto action:aios::personal::actions)
            CHECK(std::count(actions.begin(),actions.end(),action)==1);
        CHECK(std::find(actions.begin(),actions.end(),"confirm_delete")==actions.end());
        CHECK(!fields.contains("key")&&!fields.contains("challenge"));
        if(renderer){
            auto cards=Json::array();
            ai::webCardCapabilities(cards,presented,true);
            CHECK(objects.attach("system.canvas",std::move(cards),run));
            const auto withUI=schemas(objects);
            const auto& op=withUI.at("canvas_web_apply").at("properties").at("ops").at("items").at("properties");
            CHECK(!op.contains("initial")&&op.at("data")==fields.at("data"));
            for(const auto* key:{"elements","append","changes"}){
                const auto& node=op.at(key).at("items").at("properties");
                CHECK(!node.contains("seconds")&&!node.contains("checked"));
            }
        }
    }

    // These are independent alternatives, never a combined navigation grant.
    for (const auto* scope : {"literal","homepage"}) {
        CapabilityRegistry navigation;
        CHECK(navigation.attach("app.orbit", Json::array({ai::navigationCapability(scope)}), run));
        const auto params = schemas(navigation).at("orbit_open");
        CHECK(params.at("additionalProperties") == false);
        if (string(scope) == "literal") CHECK(params.at("properties").empty());
        else CHECK(params.at("required") == Json::array({"site","hostname"}));
        examples["app.orbit"].push_back({{"scope",scope},{"tools",navigation.list()}});
    }
    return examples;
}
} // namespace

int main(int argc, char** argv) {
    const auto examples = describe();
    if (argc == 2 && string(argv[1]) == "--describe") std::puts(examples.dump(2).c_str());
    else std::puts("PASS MCP capability snapshots, tool schemas, grants and native Canvas transactions");
}
