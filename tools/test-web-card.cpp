#include "web_card.hpp"
#include "core.hpp"
#include "desktop_format.hpp"
#include <sqlite3.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>

using namespace canvas::web;

static void documentTests(){
    const auto input = Json::parse(R"({
        "op":"create","title":"Guide","resizable":true,"viewportVU":{"w":32,"h":46},
        "style":{"accent":"#124ACC"},
        "elements":[
            {"kind":"column","id":"main"},
            {"kind":"heading","id":"h","parent":"main","text":"Steps"},
            {"kind":"check","id":"one","parent":"main","text":"Wash"},
            {"kind":"check","id":"two","parent":"main","text":"Mix","style":{"weight":500}},
            {"kind":"input","id":"memo","text":"Note"},
            {"kind":"button","id":"save","bind":"progress.save"},
            {"kind":"countdown","id":"clock","seconds":75},
            {"kind":"row","id":"controls"},
            {"kind":"button","id":"start","parent":"controls","bind":"timer.toggle","target":"clock"},
            {"kind":"button","id":"reset","parent":"controls","bind":"timer.reset","target":"clock"}
        ]
    })");
    Document d;
    assert(d.create(input).empty());
    assert(d.time && d.resizable() && d.saveButton=="save" && !d.spec.contains("viewportVU"));
    assert(!d.spec["elements"][2].contains("text")&&!d.spec["elements"][6].contains("seconds"));
    assert(d.fields==Json::parse(R"([["check","one"],["check","two"],["timer","clock"]])"));
    Document imported;
    imported.spec=input;
    for(auto key:{"op","viewportVU"})imported.spec.erase(key);
    assert(imported.validate(true).empty());
    assert(imported.fields==Json::parse(R"([["check","one","Wash"],["check","two","Mix"],["timer","clock",75]])"));
    Document references;
    assert(references.create(d.spec).empty()&&references.fields==d.fields);
    auto count=Json::parse(R"({"title":"Count","elements":[{"kind":"counter","id":"n","value":7}]})");
    Document counter;
    assert(counter.create(count).empty()&&!counter.spec["elements"][0].contains("value"));
    assert(counter.patch(Json::parse(R"({"changes":[{"id":"n","value":0}]})"))=="object_field_change");
    assert(d.canWrite("timer.reset","clock")&&!d.canWrite("timer.reset","one"));
    assert(d.canWrite("check.set","two")&&!d.canWrite("check.rename","two"));
    assert(d.validChecks(Json::array({"two","one"})));
    assert(!d.validChecks(Json::array({"one","one"})));
    assert(!d.validChecks(Json::array({"memo"})));
    assert(!d.validChecks(Json::array({false})));
    const auto stable=d.spec;
    auto bad=[&](const char* patch,const char* issue){
        assert(d.patch(Json::parse(patch))==issue);
        assert(d.spec==stable && d.time && d.checks.size()==2);
    };
    bad(R"({"changes":[{"id":"h","text":"A"},{"id":"missing","text":"B"}]})","unknown_element");
    bad(R"({"changes":[{"id":"one","text":"A"}]})","object_field_change");
    bad(R"({"changes":[{"id":"clock","seconds":42}]})","object_field_change");
    bad(R"({"changes":[{"id":"memo","value":"read me"}]})","invalid_value");
    bad(R"json({"changes":[{"id":"one","style":{"background":"url(x)"}}]})json","invalid_style");
    bad(R"({"changes":[{"id":"save","text":"OK"}]})","invalid_save");
    bad(R"({"changes":[{"id":"save","target":"other"}]})","invalid_save");
    bad(R"({"changes":[{"id":"start","bind":"network.open"}]})","invalid_binding");
    bad(R"({"changes":[{"id":"start","target":"memo"}]})","invalid_binding_target");
    bad(R"({"remove":["clock"]})","invalid_binding_target");
    bad(R"({"remove":["main"]})","invalid_parent");
    bad(R"({"remove":["one","two"]})","invalid_save");
    bad(R"({"remove":["one"],"append":[{"kind":"text","id":"one","text":"x"}]})","duplicate_element");
    bad(R"({"append":[{"kind":"text","id":"bad","text":"x","onclick":"run"}]})","invalid_element_field");
    bad(R"({"append":[{"kind":"column","id":"empty"}]})","empty_group");
    bad(R"({"append":[null]})","invalid_element_field");
    bad(R"({"changes":[{"id":"one","kind":"input"}]})","invalid_changes");
    bad(R"({"title":"Guide"})","unchanged");
    bad(R"({"style":{"fontSize":18446744073709551615}})","invalid_style");
    assert(d.patch(Json::parse(R"({"title":"新版","changes":[
        {"id":"two","style":{"fontSize":21}},{"id":"clock","style":{"fontSize":42}}],
        "remove":["reset"],"append":[{"kind":"text","id":"extra","text":"<x>"}]})")).empty());
    const auto& nodes=d.spec.at("elements");
    assert(nodes[3].at("style").at("weight")==500 && nodes[3].at("style").at("fontSize")==21);
    assert(nodes.back().at("text")=="<x>" && d.validChecks(Json::array({"one"})));
    assert(!d.canWrite("timer.reset","clock")&&d.canWrite("timer.toggle","clock"));
    assert(!identifier("") && !identifier("../one") && !line("\t",20));
    assert(!number(Json(std::numeric_limits<uint64_t>::max()),-1,500));
    assert(!number(Json(true),0,1) && !number(Json(1.3),0,2));
    assert(!style({{"color","#f0zz12"}}) && style({{"background","#aFc"}}));
    auto tooLong=input;
    for(int i=0;i<28;++i)tooLong["elements"].push_back({
        {"kind","text"},{"id","text"+std::to_string(i)},{"text",string(480,'x')}});
    assert(Document{}.create(tooLong)=="document_limit");
    puts("PASS declarative edits, stable IDs, permission and type errors");
}

static void markupTests(){
    const Json create={{"op","create"},{"title","练习"},
        {"html","<h2>甲</h2>\n<label><input type='checkbox' id='a'>甲</label>"},
        {"css","h2{\n\tcolor:red\n}"},{"resizable",true}};
    Document d;
    assert(d.create(create).empty()&&d.html()&&!d.compiled&&!d.validChecks(Json::array()));
    const auto bindings=Json::parse(R"({"event":"bindings","version":9,"checks":["a"],
        "actions":["progress.save","input"],"fields":[["check","a"]],"time":false})");
    auto invalid=[&](const Json& changes){
        auto bad=bindings;
        bad.update(changes);
        assert(!d.acceptBindings(bad)&&!d.compiled);
    };
    invalid({{"actions",Json::array({"network.open"})}});
    invalid({{"actions",Json::array({"timer.reset"})}});
    invalid({{"checks",Json::array()}});
    invalid({{"checks",Json::array({"a","a"})}});
    invalid({{"checks",Json::array({"bad id"})}});
    invalid({{"actions",Json::array({"input","input"})}});
    invalid({{"actions",Json::array({"check.rename"})}});
    invalid({{"actions",Json::array({"check.rename"})},{"rename",Json::array({"b"})}});
    invalid({{"rename",Json::array({"a"})}});
    auto import=bindings;
    import["fields"][0].push_back("甲");
    invalid(import);  // A normal renderer cannot supply a business value.
    auto previous=d;
    assert(previous.acceptBindings(import,true));
    auto pad=d;
    auto pen=Json::parse(R"({"event":"bindings","version":9,"checks":[],"time":false,
        "fields":[["drawing","p"]],"reads":[["drawing.surface","p"]],
        "actions":["drawing.stroke","drawing.eraser","drawing.undo"],
        "routes":[["drawing.stroke","p"],["drawing.eraser","p"],["drawing.undo","p"]]})");
    assert(pad.acceptBindings(pen)&&pad.canWrite("drawing.stroke","p")&&pad.canWrite("drawing.undo","p"));
    assert(!pad.canWrite("drawing.pen","p")&&!pad.canWrite("drawing.eraser","p")&&
           !pad.canWrite("drawing.clear","p")&&!pad.canWrite("drawing.stroke","other"));
    auto missing=pen;missing["routes"].erase(0);missing["actions"].erase(0);invalid(missing);
    auto crossed=pen;crossed["fields"][0][0]="document";invalid(crossed);
    auto leaked=pen;leaked["reads"][0][0]="drawing.steps";invalid(leaked);
    auto keypad=d;
    auto keys=Json::parse(R"({"event":"bindings","version":9,"checks":[],"time":false,
        "fields":[["calculator","a"],["calculator","b"]],
        "reads":[["calculator.expression","a"],["calculator.result","b"]],
        "actions":["calculator.press"],
        "routes":[["calculator.press","a","+"],["calculator.press","a","2"],["calculator.press","b","="]]})");
    assert(keypad.acceptBindings(keys)&&keypad.canWrite("calculator.press","a","2")&&
           keypad.canWrite("calculator.press","a","+")&&keypad.canWrite("calculator.press","b","="));
    assert(!keypad.canWrite("calculator.press","a","=")&&!keypad.canWrite("calculator.press","a")&&
           !keypad.canWrite("calculator.press","b","2")&&!keypad.canWrite("calculator.set","a"));
    for(auto key:{"","12","save","calculator.set","1+1"}){
        auto bad=keys;bad["routes"][0][2]=key;invalid(bad);
    }
    auto badKey=keys;badKey["routes"][1].erase(2);invalid(badKey);
    badKey=keys;badKey["reads"][0][0]="calculator.error";invalid(badKey);
    auto service=d;
    auto routes=Json::parse(R"({"event":"bindings","version":9,"checks":[],
        "fields":[["contact","c"],["reminder","r"],["stopwatch","s"]],
        "reads":[["contact.name","c"],["reminder.done","r"],["stopwatch.elapsed_ms","s"],["stopwatch.lap_count","s"]],
        "actions":["contact.name","reminder.set","stopwatch.lap"],
        "routes":[["contact.name","c"],["reminder.set","r"],["stopwatch.lap","s"]],
        "time":true,"zones":["Asia/Tokyo"],"device":true})");
    assert(service.acceptBindings(routes)&&service.canWrite("contact.name","c")&&
           service.canWrite("reminder.set","r")&&service.canWrite("stopwatch.lap","s"));
    assert(!service.canWrite("contact.phone","c")&&!service.canWrite("reminder.set","c")&&
           !service.canWrite("stopwatch.start","s")&&!service.canWrite("contact.update","c"));
    auto projected=service.project(Json::parse(R"({"contacts":{"c":{"name":"first","phone":"no"}},
        "reminders":{"r":{"done":false,"label":"no"},"other":{"done":true}},
        "stopwatches":{"s":{"elapsed_ms":42,"lap_count":1,"laps_ms":[10],"lap_durations_ms":[10]}}})"));
    assert(projected==Json::parse(R"({"contacts":{"c":{"name":"first"}},"reminders":{"r":{"done":false}},
        "stopwatches":{"s":{"elapsed_ms":42,"lap_count":1}}})"));
    auto splits=d;
    auto splitRoutes=routes;
    splitRoutes["reads"].push_back(Json::array({"stopwatch.lap_durations_ms","s"}));
    assert(splits.acceptBindings(splitRoutes));
    auto splitState=splits.project(Json::parse(R"({"stopwatches":{"s":{"elapsed_ms":60,"lap_count":2,
        "laps_ms":[10,42],"lap_durations_ms":[10,32]}}})"));
    assert(splitState.at("stopwatches").at("s").at("lap_durations_ms")==Json::array({10,32}));
    assert(!splitState.at("stopwatches").at("s").contains("laps_ms"));
    for(const auto& changes:Json::parse(R"([
        {"reads":[["contact.phone","c"],["reminder.done","r"],["stopwatch.elapsed_ms","s"]]},
        {"time":false},{"device":"true"},{"zones":["UTC","UTC"]},{"zones":[1]},
        {"fields":[["contact","c"],["alarm","r"],["stopwatch","s"]]},
        {"routes":[["contact.name","r"],["reminder.set","r"],["stopwatch.lap","s"]]},
        {"reads":[["contact.name","c"],["reminder.done","r"],["stopwatch.bogus","s"]]}
    ])")){
        auto corrupt=routes;
        corrupt.update(changes);
        invalid(corrupt);
    }
    puts("PASS isolated service projections and exact editor, toggle and action bindings");
    const auto state=Json::parse(R"({"memos":{"secret":"offline"},"checks":{"a":true,"b":false},
        "labels":{"a":"甲","b":"private"},"rev":2,"timers":{"t":{"remaining":10}}})");
    assert(d.project(state)==Json::object());
    auto editable=d;
    auto valid=bindings;
    valid["actions"].push_back("check.rename");
    valid["rename"]=Json::array({"a"});
    assert(editable.acceptBindings(valid)&&editable.labelEditors.count("a"));
    assert(editable.canWrite("check.rename","a")&&!editable.canWrite("memo.set","a"));
    auto dual=d;
    auto dualPlan=Json::parse(R"({"event":"bindings","version":9,"checks":[],
        "actions":["timer.toggle","timer.reset"],"fields":[["timer","left"],["timer","right"]],
        "time":true,"routes":[["timer.toggle","left"],["timer.reset","right"]]})");
    assert(dual.acceptBindings(dualPlan));
    assert(dual.canWrite("timer.toggle","left")&&!dual.canWrite("timer.reset","left"));
    assert(dual.canWrite("timer.reset","right")&&!dual.canWrite("timer.toggle","right"));
    dualPlan["routes"][0][1]="other";
    invalid(dualPlan);
    dualPlan.erase("routes");
    invalid(dualPlan);
    invalid({{"draft","must not cross"}});
    assert(d.acceptBindings(bindings)&&!d.acceptBindings(bindings));
    assert(d.project(state)==Json::parse(R"({"checks":{"a":true},"labels":{"a":"甲"}})"));
    assert(d.gestures.count("check")&&d.validChecks(Json::array({"a"}))&&!d.validChecks(Json::array({"b"})));
    auto before=d.spec;
    assert(d.patch(Json::parse(R"({"edits":[{"find":"甲","replace":"乙"}]})"))=="invalid_match");
    assert(d.patch(Json::parse(R"({"edits":[{"find":"<h2>","replace":"<p>"},{"find":"z","replace":""}]})"))=="invalid_match");
    assert(d.patch({{"html",false}})=="invalid_html");
    assert(d.patch({{"edits",Json::array()}})=="invalid_edits");
    assert(d.patch({{"html","<p>x</p>"},{"edits",Json::array()}})=="invalid_patch");
    assert(d.patch({{"changes",Json::array()}})=="invalid_patch");
    assert(d.patch({{"css",""},{"append_css","b{}"}})=="invalid_patch");
    assert(d.patch({{"css",string(maxDocument,'x')}})=="document_limit");
    assert(d.spec==before&&d.compiled);
    assert(d.patch(Json::parse(R"({"edits":[{"find":"<h2>甲","replace":"<h2>乙"},
        {"find":"乙","replace":"丙"}],"append_css":"label{display:grid}"})")).empty());
    assert(!d.compiled&&d.spec.at("html").get<string>().find("<h2>丙</h2>")==0&&
           d.spec.at("css").get<string>().find("\nlabel{display:grid}")!=string::npos);
    assert(d.acceptBindings(bindings));
    auto mixed=create;
    mixed["elements"]=Json::array();
    assert(Document{}.create(mixed)=="invalid_mixed_format");
    assert(!sourceText(string("a\0b",3))&&!sourceText(" \r\n",true));
    puts("PASS HTML envelope, exact edits, source size and typed binding receipts");
}

static void geometryTests(){
    for(auto size:std::vector<std::pair<int,int>>{{1280,800},{1600,900},{1024,768},{2560,1080}}){
        auto area=canvas::workspace::usable(canvas::workspace::extent(size.first,size.second));
        std::vector<cp::Box> occupied={{2,12,117,72},{area.w/2-3,area.h+area.y-8,6,6}};
        for(int j=0;j<capacity;++j){
            auto gap=largest(area,occupied);
            if(!gap.w)break;
            assert(clear(gap,area,occupied));
            assert(viewport({{"w",gap.w},{"h",gap.h-bar}},area));
            auto real=place(gap.w,gap.h,area,occupied);
            assert(real.w && clear(real,area,occupied));
            auto small=place(minWidth,minHeight+bar,area,occupied);
            assert(small.w && clear(small,area,occupied));
            occupied.push_back(small);
        }
        assert(bar==0&&viewport({{"w",area.w},{"h",area.h}},area));
        assert(!viewport({{"w",area.w},{"h",area.h+1}},area));
        assert(!point({0,5},area) && point({0,6},area));
        assert(!place(minWidth,minHeight+bar,area,{area}).w && !largest(area,{area}).w);
    }
    puts("PASS exact usable viewport and automatic placement in four aspect ratios");
}

static void serviceTests(){
    char path[]="service-database-XXXXXX";
    assert(mkdtemp(path));
    string a;
    const auto data=Json::parse(R"({
        "op":"stage","title":"Work","rev":0,
        "source":{"html":"<p>Work</p>","title":"Work"},"geometry":[0,6,36,43,false],
        "bindings":[["timer","t"],["memo","m"],["check","step"],["counter","n"],["check","alpha"]],
        "data":[{"kind":"timer","id":"t","value":120},{"kind":"memo","id":"m","value":""},
                {"kind":"check","id":"step","value":"复核"},{"kind":"counter","id":"n","value":1},
                {"kind":"check","id":"alpha","value":"Later"}]
    })");
    int64_t now=1700000000000;
    auto svc=std::make_unique<aios::PersonalStore>(path);
    auto cmd=[&](Json arg){return Json::parse(svc->call(1000,arg.dump(),now));};
    auto read=[&](){return cmd({{"op","read"},{"key",a}}).at("state");};
    auto commit=[&](const Json& item){
        assert(cmd({{"op","begin"}}).at("ok")==true&&cmd(item).at("ok")==true);
        return cmd({{"op","finish"}});
    };
    auto change=[&](string id,string action,Json val=nullptr){
        Json op={{"op","action"},{"key",a},{"rev",read().at("rev")},{"field",id},{"action",action}};
        if(!val.is_null())op["value"]=val;
        return cmd(op);
    };
    auto seeded=data;
    seeded["key"]="0123456789abcdef01234567";
    assert(commit(seeded).at("error")=="stale_object");
    seeded=data;seeded.erase("data");
    assert(commit(seeded).at("error")=="invalid_data");
    seeded=data;seeded["bindings"].erase(0);
    assert(commit(seeded).at("error")=="invalid_bindings");
    assert(cmd({{"op","list"}}).at("items").empty());
    auto created=commit(data);
    assert(created.at("ok")==true);
    a=created.at("keys")[0].get<string>();
    assert(a.size()==24);
    auto order=[&](){return cmd({{"op","summary"},{"key",a}}).at("state").at("check_order");};
    assert(order()==Json::array({"step","alpha"}));
    assert(read()["labels"]["step"]=="复核");
    assert(read()["timers"]["t"]["remaining"]==120);
    now-=30000;
    assert(read()["timers"]["t"]["remaining"]==120);
    now+=30000;
    auto invalid=data;invalid.erase("data");invalid["key"]=a;
    invalid["source"]["title"]="New view";invalid["rev"]=1;
    auto conflict=data;
    conflict["data"][0]["value"]=0;
    cmd({{"op","begin"}});cmd(invalid);cmd(conflict);
    assert(cmd({{"op","finish"}}).at("error")=="invalid_seconds");
    assert(cmd({{"op","load"},{"key",a}}).at("source")==data.at("source"));
    assert(cmd({{"op","list"}}).at("items").size()==1);
    assert(Json::parse(svc->call(1004,Json{{"op","read"},{"key",a}}.dump(),now)).at("error")=="not_found");
    string note="私有\none's -- note";
    assert(change("m","memo.set",note).at("ok")==true);
    assert(change("step","check.set",true).at("ok")==true);
    assert(change("step","check.rename","私有标签").at("ok")==true);
    assert(change("step","check.rename","line\nbreak").at("error")=="invalid_label");
    assert(change("step","check.rename",string(513,'x')).at("error")=="invalid_label");
    assert(change("m","check.rename","wrong").at("error")=="invalid_action");
    assert(change("n","counter.increment").at("ok")==true);
    assert(cmd({{"op","summary"},{"key",a}}).dump().find("私有")==string::npos);
    assert(!cmd({{"op","summary"},{"key",a}}).at("state").contains("labels"));
    assert(cmd({{"op","action"},{"key",a},{"rev",1},{"field","m"},{"action","memo.set"},{"value","old"}})
           .at("error")=="stale_object");
    const auto untouched=read();
    auto edited=data;edited.erase("data");edited["key"]=a;
    edited["rev"]=read().at("rev");
    edited["bindings"].erase(1);
    std::swap(edited["bindings"][1],edited["bindings"][3]);
    assert(commit(edited).at("ok")==true);
    assert(order()==Json::array({"step","alpha"})&&read()==untouched);
    auto bad=edited;
    bad["bindings"][0]={"memo","t"};
    assert(commit(bad).at("error")=="invalid_binding_type");
    bad=edited;bad["bindings"].push_back({"timer","duplicate"});
    assert(commit(bad).at("error")=="invalid_binding_field");
    bad=edited;bad["bindings"][0]={"timer","t",1};
    assert(commit(bad).at("error")=="invalid_bindings");
    bad=edited;bad["data"]=data.at("data");
    assert(commit(bad).at("error")=="invalid_data"&&read()==untouched);
    bad=edited;bad["initial"]={{"m","overwritten"}};
    assert(commit(bad).at("error")=="invalid_data"&&read()==untouched);
    assert(change("m","memo.append",string(4096,'a')).at("error")=="invalid_memo");
    assert(read()["memos"]["m"]==note);
    assert(cmd({{"op","close"},{"key",a}}).at("ok")==true);
    assert(cmd({{"op","resume"}}).at("items").empty());
    now+=45250;
    svc.reset();
    // Reproduce a v1 database on this temporary disk. Opening it must
    // preserve data, hidden state and insertion order, without the old UI.
    sqlite3* old=nullptr;
    assert(sqlite3_open_v2((string(path)+"/personal.sqlite3").c_str(),&old,SQLITE_OPEN_READWRITE,nullptr)==SQLITE_OK);
    assert(sqlite3_exec(old,"DROP INDEX property_position;ALTER TABLE properties DROP COLUMN ordinal;"
                            "PRAGMA user_version=1;",nullptr,nullptr,nullptr)==SQLITE_OK);
    assert(sqlite3_close(old)==SQLITE_OK);
    svc=std::make_unique<aios::PersonalStore>(path);
    assert(order()==Json::array({"step","alpha"})&&cmd({{"op","resume"}}).at("items").empty());
    auto state=read();
    assert(state["timers"]["t"]["remaining"]==75&&state["memos"]["m"]==note);
    assert(state["checks"]["step"]==true&&state["labels"]["step"]=="私有标签"&&state["counters"]["n"]==2);
    assert(change("t","timer.pause").at("ok")==true);
    now+=360000;svc.reset();svc=std::make_unique<aios::PersonalStore>(path);
    assert(read()["timers"]["t"]["remaining"]==75&&read()["timers"]["t"]["state"]=="paused");
    assert(change("t","timer.start").at("ok")==true);
    now+=74751;
    assert(read()["timers"]["t"]["state"]=="elapsed");
    assert(change("t","timer.set",600).at("ok")==true);
    assert(read()["timers"]["t"]["remaining"]==600);
    auto request=[&](){return cmd({{"op","request_delete"},{"key",a},{"rev",read().at("rev")}}).at("challenge");};
    auto confirm=[&](Json ticket){return cmd({{"op","confirm_delete"},{"key",a},{"challenge",ticket}});};
    auto ticket=request();
    assert(confirm("forged").at("error")=="denied");
    change("m","memo.append","!");
    assert(confirm(ticket).at("error")=="stale_object"&&read()["memos"]["m"]==note+"!");
    ticket=request();
    assert(cmd({{"op","cancel_delete"},{"key",a},{"challenge",ticket}}).at("ok")==true);
    assert(confirm(ticket).at("error")=="denied");
    ticket=request();now+=61000;
    assert(confirm(ticket).at("error")=="stale_object");
    ticket=request();svc.reset();svc=std::make_unique<aios::PersonalStore>(path);
    assert(confirm(ticket).at("error")=="denied");
    auto fresh=request();
    assert(confirm(fresh).at("ok")==true&&confirm(fresh).at("error")=="not_found");
    assert(cmd({{"op","list"}}).at("items").empty());
    Json create={{"op","create"},{"title","Independent"},
                 {"data",Json::array({Json{{"kind","memo"},{"id","body"},{"value",note}}})}};
    auto direct=cmd(create);
    assert(direct.at("state").at("memos").at("body")==note);
    const auto b=direct.at("key").get<string>();
    create["key"]=b;
    assert(cmd(create).at("error")=="invalid_data");
    assert(cmd({{"op","load"},{"key",b}}).at("error")=="no_view");
    assert(cmd({{"op","list"},{"kind","memo"}}).at("items").size()==1);
    assert(cmd({{"op","list"},{"kind","check"}}).at("items").empty());
    Json add={{"op","add"},{"key",b},{"rev",1},{"data",Json::array({
        Json{{"kind","check"},{"id","b"},{"value","Bring tickets"},{"checked",true}},
        Json{{"kind","timer"},{"id","t"},{"value",120}}})}};
    auto amended=cmd(add);
    assert(amended.at("state").at("rev")==2&&amended["state"]["checks"]["b"]==true);
    assert(cmd(add).at("error")=="stale_object");
    add["rev"]=2;add["data"][0]["id"]="other";
    assert(cmd(add).at("error")=="duplicate_field");
    assert(cmd({{"op","read"},{"key",b}}).at("state")==amended.at("state"));
    assert(cmd({{"op","load"},{"key",b}}).at("error")=="no_view");
    // Every individual label is valid but JSON escaping can exhaust the
    // cross-process snapshot budget. The last write must roll back.
    auto large=data;
    large["data"]=large["bindings"]=Json::array();
    for(int i=0;i<60;++i){
        auto id="c"+std::to_string(i);
        large["bindings"].push_back({"check",id});
        large["data"].push_back({{"kind","check"},{"id",id},{"value",""}});
    }
    auto freshSet=commit(large);
    assert(freshSet.at("ok")==true);
    a=freshSet.at("keys")[0].get<string>();
    assert(a!=b&&confirm(fresh).at("error")=="denied");
    bool limited=false;
    for(int i=0;i<60&&!limited;++i){
        const auto before=read();
        auto result=change("c"+std::to_string(i),"check.rename",string(512,'"'));
        if(!result.at("ok").get<bool>()){
            assert(result.at("error")=="object_limit"&&before==read());
            limited=true;
        }
    }
    assert(limited&&cmd({{"op","load"},{"key",a}}).at("ok")==true);
    svc.reset();
    std::filesystem::remove_all(path);
    puts("PASS SQLite ownership, atomic batch, memo, checks, hidden and rebooted timers, confirmation");
}

static void desktopTests(){
    char path[]="desktop-snapshot-XXXXXX";
    assert(mkdtemp(path));
    constexpr auto size=aios::desktop::chunk;
    const string original=R"({"items":[],"v":1})";
    const string large=Json{{"items",Json::array({string(size+37,'z')})},{"v",1}}.dump();
    const string answer=R"({"items":[{"auto":false,"h":66,"w":90,"x":53,"y":18}],"v":1})";
    auto preference=[](const string& doc){
        return "write answer 0 "+std::to_string(doc.size())+" "+doc;
    };
    auto part=[&](const string& data,size_t offset=0){
        return "write native "+std::to_string(offset)+" "+std::to_string(data.size())+" "+data.substr(offset,size);
    };
    {
        aios::PersonalStore store(path);
        assert(store.desktop(1000,"read web 0")=="empty");
        assert(store.desktop(1000,part(original))=="saved");
        assert(store.desktop(1000,"read answer 0")=="empty");
        assert(store.desktop(1000,preference(answer))=="saved");
        auto repeated=answer;
        repeated.insert(repeated.find("\"x\""),R"("x":"private",)");
        assert(store.desktop(1000,preference(repeated))=="saved");
        assert(store.desktop(1000,"read answer 0")=="done "+answer);
        auto extra=Json::parse(answer);
        extra["items"][0]["prompt"]="private";
        assert(store.desktop(1000,preference(extra.dump()))=="invalid");
        assert(store.desktop(1000,preference(string(513,'a')))=="invalid");
        assert(store.desktop(1000,"read answer 1")=="invalid");
        assert(store.desktop(1001,"read answer 0")=="empty");
        assert(store.desktop(1000,"read dock 0")=="empty");
        assert(store.desktop(1000,part(large))=="more");
        assert(store.desktop(1001,part(large,size))=="stale");
        assert(store.desktop(1000,"read native 0")=="done "+original);
        // Simulate a shutdown during a multi-packet update.
    }
    {
        aios::PersonalStore store(path);
        assert(store.desktop(1000,"read answer 0")=="done "+answer);
        assert(store.desktop(1000,part(large,size))=="stale");
        assert(store.desktop(1000,"read native 0")=="done "+original);
        assert(store.desktop(1000,part(R"({"items":[],"v":2})"))=="invalid");
        assert(store.desktop(1000,part(string(55,'[')+string(55,']')))=="invalid");
        assert(store.desktop(1000,"write native 0 4194305 z")=="invalid");
        assert(store.desktop(1000,"write native 0 12 bad")=="invalid");
        assert(store.desktop(1000,"read ../ 0")=="invalid");
        assert(store.desktop(1000,"read native 0")=="done "+original);
        assert(store.desktop(1000,part(large))=="more");
        assert(store.desktop(1000,part(large,size))=="saved");
    }
    {
        aios::PersonalStore store(path);
        assert(store.desktop(1000,"read native 0")=="more "+large.substr(0,size));
        assert(store.desktop(1000,"read native "+std::to_string(size))=="done "+large.substr(size));
        assert(store.desktop(1000,"read web 0")=="empty");
        assert(store.desktop(1001,"read native 0")=="empty");
    }
    std::filesystem::remove_all(path);
    puts("PASS desktop owner, slots, limits, atomic replacement and interrupted upload");
}

static void progressTests(){
    // Only this temporary store is used. Nothing invokes init or an app.
    char path[]="widget-object-XXXXXX";
    assert(mkdtemp(path));
    const string a="0123456789abcdef01234567", b="abcdef0123456789abcdef01";
    auto data=Json{{"checked",{"one","two"}},{"sample",string(2500,'a')},{"document",Json::object()}}.dump();
    {
        aios::Core core(true,path);
        aios::Session canvas{1000,false,true},card{1004,false,false},other{1000,false,false};
        auto action=[&](const string& op){return core.dispatch(canvas,"2 widget.progress "+op,0).reply;};
        for(auto* peer:{&card,&other}){
            assert(core.dispatch(*peer,"2 widget.progress list",0).reply=="ERR 2 denied\n");
            assert(core.dispatch(*peer,"2 system.desktop read web 0",0).reply=="ERR 2 denied\n");
            assert(core.dispatch(*peer,"2 system.desktop read answer 0",0).reply=="ERR 2 denied\n");
            assert(core.dispatch(*peer,"2 system.objects {\"op\":\"list\"}",0).reply=="ERR 2 denied\n");
            assert(core.dispatch(*peer,"2 system.settings {\"op\":\"get\"}",0).reply=="ERR 2 denied\n");
        }
        assert(core.dispatch(canvas,"2 system.desktop read web 0",0).reply=="OK 2 empty\n");
        const auto settings=core.dispatch(canvas,"2 system.settings {\"op\":\"get\"}",0).reply;
        assert(settings.rfind("OK 2 ",0)==0&&Json::parse(settings.substr(5)).at("dark_mode")==false);
        assert(action("bind 0 1 "+a)=="OK 2 bound\n");
        assert(action("bind 1 1 "+a)=="ERR 2 conflict\n");
        assert(action("bind 1 1 "+b)=="OK 2 bound\n");
        assert(action("bind 10 1 "+a)=="ERR 2 invalid\n");
        assert(action("save 0 1 1 "+data)=="OK 2 saved\n");
        assert(action("save 0 1 1 {}")=="ERR 2 denied\n");
        assert(action("save 0 1 0 {}")=="ERR 2 denied\n");
        assert(action("revoke 0 1")=="OK 2 revoked\n");
        assert(action("save 0 1 2 {}")=="ERR 2 stale\n");
        assert(action("bind 0 1 "+a)=="ERR 2 stale\n");
        assert(action("bind 0 2 "+a)=="OK 2 bound\n");
        assert(action("revoke 0 1")=="ERR 2 stale\n");
        assert(action("load "+a)=="OK 2 "+data+"\n");
        assert(action("load "+b).rfind("ERR",0)==0);
        assert(action("save 0 2 1 {}")=="OK 2 saved\n");
        assert(action("save 0 2 2 "+data)=="OK 2 saved\n");
    }
    {
        aios::Core core(true,path);
        aios::Session canvas{1000,false,true};
        assert(core.dispatch(canvas,"2 widget.progress load "+a,0).reply=="OK 2 "+data+"\n");
        assert(core.dispatch(canvas,"2 widget.progress save 0 2 3 {}",0).reply=="ERR 2 stale\n");
        auto call=[&](Json args){
            auto wire=core.dispatch(canvas,"2 system.objects "+args.dump(),0).reply;
            assert(wire.rfind("OK 2 ",0)==0);
            return Json::parse(wire.substr(5));
        };
        call({{"op","begin"}});
        call({{"op","stage"},{"key",a},{"rev",0},{"title","Imported"},
              {"bindings",Json::array({Json::array({"check","one"})})},
              {"data",Json::array({Json{{"kind","check"},{"id","one"},{"value","Label"},{"checked",true}}})},
              {"legacy",true},{"source",Json::object()},{"geometry",{0,6,40,12,false}}});
        assert(call({{"op","finish"}}).at("ok")==true);
        assert(call({{"op","read"},{"key",a}}).at("state").at("checks").at("one")==true);
        const auto ticket=call({{"op","request_delete"},{"key",a},{"rev",1}}).at("challenge");
        assert(call({{"op","confirm_delete"},{"key",a},{"challenge",ticket}}).at("ok")==true);
        assert(core.dispatch(canvas,"2 widget.progress load "+a,0).reply=="ERR 2 not_found\n");
    }
    std::filesystem::remove_all(path);
    puts("PASS user store, lease expiry, replay rejection and read-back across Core restart");
}

#include "test-services.hpp"

int main(){
    documentTests();
    markupTests();
    geometryTests();
    desktopTests();
    progressTests();
    serviceTests();
    service_test::contactInputs();
    service_test::dayReference();
    service_test::times();
    service_test::dates();
    service_test::months();
    service_test::viewData();
    service_test::busyTimes();
    service_test::recurringTasks();
    service_test::upgrade();
    service_test::notifications();
    service_test::missedBacklog();
    service_test::records();
    service_test::keypad();
    service_test::drawing();
    service_test::settingsCard();
    service_test::utilities();
}
