#include "prefab.hpp"

#include <cstdio>
#include <cstdlib>

namespace {
using Json = nlohmann::json;
using cp::Prefabs;
using std::string;

void check(bool ok, const char* expression, int line) {
    if (!ok) {
        std::fprintf(stderr, "Prefab test failed at line %d: %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

Json fixture(const char* data) {
    auto j = Json::parse(data, nullptr, false);
    CHECK(!j.is_discarded());
    return j;
}

void ports() {
    Prefabs catalog;
    string e;
    auto spec = fixture(R"([{"name":"Toggle","props":{"caption":{"type":"string"}},
        "inputs":{"checked":"bool"},"events":["changed"],
        "slots":{"footer":{"types":["button"],"required":true}},
        "tree":{"type":"group","w":48,"h":16,"children":[
          {"type":"switch","x":0,"y":0,"w":32,"h":7,"text":{"prop":"caption"},
           "bindings":{"value":{"input":"checked"}},"events":{"changeRequested":{"event":"changed"}}},
          {"type":"slot","name":"footer"}]}}])");
    auto root = fixture(R"({"type":"window","x":8,"y":15,"w":48,"h":16,"state":{"flag":true},
        "children":[{"type":"prefab","name":"ctl","ref":"local/Toggle",
        "props":{"caption":"Seconds"},"bindings":{"checked":"state.flag"},
        "events":{"changed":{"route":"local","target":"flag","map":"value"}},
        "slots":{"footer":{"type":"button","x":0,"y":8,"w":14,"h":7,"text":"Reset",
        "events":{"activate":{"route":"local","target":"flag","map":"reset"}}}}}]})");
    auto invalid = spec;
    invalid[0]["inputs"]["checked"] = "number";
    CHECK(!catalog.define(invalid, e));
    CHECK(catalog.define(spec, e));
    CHECK(!catalog.used("local/Toggle"));
    CHECK(!catalog.define(spec, e) && e == "id_conflict");
    CHECK(catalog.discover()[0]["ref"] == "local/Toggle");
    CHECK(!catalog.discover()[0].contains("tree"));
    const auto instance = root["children"][0];
    for (auto key : {"events", "bindings", "slots", "props"}) {
        auto missing = instance;
        missing.erase(key);
        auto before = missing;
        CHECK(!catalog.expand(missing, e) && missing == before);
    }
    auto malformed = instance;
    malformed["slots"]["footer"]["type"] = "group";
    CHECK(!catalog.expand(malformed, e) && e == "slot_mismatch");
    malformed = instance;
    malformed["props"]["caption"] = false;
    CHECK(!catalog.expand(malformed, e) && e == "type_mismatch");
    malformed = instance;
    malformed["events"]["changed"]["route"] = "intent";
    CHECK(!catalog.expand(malformed, e) && e == "denied");
    CHECK(!catalog.used("local/Toggle"));
    CHECK(catalog.expand(root, e) && catalog.used("local/Toggle"));
    auto& ctl = root["children"][0];
    CHECK(ctl["_prefab"] == "local/Toggle" && ctl["type"] == "group" && ctl["name"] == "ctl");
    CHECK(ctl["children"][0]["text"] == "Seconds");
    CHECK(ctl["children"][0]["bindings"]["value"] == "state.flag");
    CHECK(ctl["children"][0]["events"]["changeRequested"]["target"] == "flag");
    CHECK(ctl["children"][1]["events"]["activate"]["map"] == "reset");
    CHECK(!catalog.expand(root, e));
}

void isolation() {
    Prefabs catalog;
    string e;
    auto def = fixture(R"([{"name":"Pair","state":{"on":true},
        "tree":{"type":"group","children":[
        {"type":"switch","text":"Label","bindings":{"value":"state.on"},
        "events":{"changeRequested":{"route":"local","target":"on","map":"value"}}}]}}])");
    CHECK(catalog.define(def, e));
    auto node = fixture(R"({"type":"row","state":{"on":false},"children":[
        {"type":"prefab","ref":"local/Pair"},{"type":"prefab","ref":"local/Pair"}]})");
    CHECK(catalog.expand(node, e));
    auto& kids = node["children"];
    auto key1 = kids[0]["state"].begin().key(), key2 = kids[1]["state"].begin().key();
    CHECK(key1 != key2 && key1 != "on" && key2 != "on");
    CHECK(kids[0]["children"][0]["events"]["changeRequested"]["target"] == key1);
    CHECK(kids[1]["children"][0]["bindings"]["value"] == "state." + key2);
    for (const char* data : {R"({"type":"switch","bindings":{"value":"state._pf1"}})",
             R"({"type":"text","_prefab":"local/Pair"})", R"({"type":"window","state":{"_pf1":true}})",
             R"({"type":"button","events":{"activate":{"target":"_pf2"}}})"}) {
        auto j = fixture(data);
        CHECK(!catalog.expand(j, e));
    }
    def[0]["name"] = "Spoof";
    def[0].erase("state");
    CHECK(!catalog.define(def, e));
    auto leak = fixture(R"({"type":"row","state":{"on":true},
            "children":[{"type":"prefab","ref":"local/Spoof"}]})");
    CHECK(!catalog.expand(leak, e) && e == "missing_dependency");
    def[0]["tree"]["state"] = {{"on", "private"}};
    CHECK(!catalog.define(def, e));
}

void dependencyLimits() {
    Prefabs catalog;
    string e;
    auto cycle = fixture(R"([{"name":"First","tree":{"type":"prefab","ref":"local/Second"}},
                      {"name":"Second","tree":{"type":"prefab","ref":"local/First"}}])");
    CHECK(!catalog.define(cycle, e) && e == "prefab_cycle");
    auto dependency = fixture(R"([{"name":"Badge","tree":{"type":"text","text":"OK"}},
                   {"name":"Pane","tree":{"type":"prefab","ref":"local/Missing"}}])");
    CHECK(!catalog.define(dependency, e) && e == "missing_dependency");
    CHECK(catalog.discover().empty());
    dependency[1]["tree"]["ref"] = "local/Badge";
    CHECK(catalog.define(dependency, e));
    auto node = fixture(R"({"type":"prefab","ref":"local/Pane"})");
    CHECK(catalog.expand(node, e) && catalog.used("local/Badge") && catalog.used("local/Pane"));
    CHECK(node["_prefab"] == "local/Pane" && node["text"] == "OK");
    auto tree = fixture(R"({"type":"column","children":[]})");
    for (int i = 0; i < 24; ++i) tree["children"].push_back({{"type","text"},{"text","Hello"}});
    CHECK(catalog.define(Json::array({{{"name", "Many"}, {"tree", tree}}}), e));
    for (auto& child : tree["children"]) child = {{"type", "prefab"}, {"ref", "local/Many"}};
    auto before = tree;
    CHECK(!catalog.expand(tree, e) && e == "limit_exceeded" && before == tree);
    CHECK(!catalog.used("local/Many"));
}

void providers() {
    Prefabs catalog;
    string e;
    auto system = fixture(R"([{"name":"Separator","version":"1.0.0","tree":{"type":"rule"}}])");
    CHECK(!catalog.install("system/other", system, e));
    CHECK(catalog.install("system/aios", system, e));
    auto divider = fixture(R"({"type":"prefab","ref":"system/aios/Separator@1.0.0"})");
    CHECK(catalog.expand(divider, e) && divider["type"] == "rule");
    auto timeline = fixture(R"([{"name":"Day","version":"1.0.1","tree":{"type":"text","text":"Day"}}])");
    auto bubble = fixture(R"([{"name":"Message","version":"1.0.0","props":{"body":{"type":"string"},
        "width":{"type":"integer","min":20,"max":32,"default":28}},
        "tree":{"type":"text","text":{"prop":"body"},"w":{"prop":"width"}}}])");
    CHECK(!catalog.define(bubble, e));
    CHECK(!catalog.install("app/bubble/admin", bubble, e));
    CHECK(!catalog.install("user/local", bubble, e));
    CHECK(catalog.install("app/bubble", bubble, e));
    CHECK(catalog.install("app/timeline", timeline, e));
    CHECK(!catalog.install("app/bubble", bubble, e) && e == "id_conflict");
    auto composition = fixture(R"([{"name":"Meeting","props":{"msg":{"type":"string","default":"SENSITIVE"}},
         "tree":{"type":"row","children":[
         {"type":"prefab","ref":"app/bubble/Message@1.0.0","props":{"body":{"prop":"msg"}}},
         {"type":"prefab","ref":"app/timeline/Day@1.0.1"},
         {"type":"text","text":"PRIVATE","name":"PrivateAlias"}]}}])");
    CHECK(catalog.define(composition, e));
    CHECK(catalog.discover().dump().find("SENSITIVE") == string::npos);
    auto instance = fixture(R"({"type":"prefab","ref":"local/Meeting","props":{"msg":"PERSON_A"}})");
    CHECK(catalog.expand(instance, e));
    CHECK(instance["children"][0]["text"] == "PERSON_A");
    CHECK(instance["children"][0]["w"] == 28 && instance["children"][1]["text"] == "Day");
    auto bad = fixture(R"({"type":"prefab","ref":"app/bubble/Message@1.0.0","props":{"body":"x","width":19}})");
    CHECK(!catalog.expand(bad, e) && e == "type_mismatch");
    Json saved;
    CHECK(catalog.exportUser("local/Meeting", "Layout", "1.0.0", saved, e));
    string bytes = saved.dump();
    for (const auto* secret : {"local/", "PRIVATE", "SENSITIVE", "PERSON_A", "PrivateAlias"})
        CHECK(bytes.find(secret) == string::npos);
    Prefabs fresh;
    CHECK(!fresh.restoreUser("user/me", saved, e) && e == "missing_dependency");
    CHECK(fresh.install("app/bubble", bubble, e));
    timeline[0]["version"] = "1.0.2";
    CHECK(fresh.install("app/timeline", timeline, e));
    CHECK(!fresh.restoreUser("user/me", saved, e) && e == "missing_dependency");
    timeline[0]["version"] = "1.0.1";
    CHECK(fresh.install("app/timeline", timeline, e));
    auto injected = saved;
    injected["tree"]["children"][2]["text"] = "PRIVATE";
    CHECK(!fresh.restoreUser("user/me", injected, e));
    injected["props"] = 1;
    CHECK(!fresh.restoreUser("user/me", injected, e));
    CHECK(fresh.restoreUser("user/me", fixture(bytes.c_str()), e));
    auto view = fixture(R"({"type":"prefab","ref":"user/me/Layout@1.0.0"})");
    CHECK(!fresh.expand(view, e));
    view["props"] = {{"msg","PERSON_B"},{"caption1","Label"}};
    CHECK(fresh.expand(view, e));
    CHECK(view["children"][0]["text"] == "PERSON_B" && view["children"][2]["text"] == "Label");
}
} // namespace

int main() {
    ports();
    isolation();
    dependencyLimits();
    providers();
    std::puts("PASS prefab contracts, slots, scope, versioned providers, budgets and sanitized rebind");
}
