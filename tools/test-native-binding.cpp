#include "native_instance.hpp"

#include <cassert>
#include <cstdio>

namespace {
using namespace canvas;
using namespace canvas::native;
constexpr scene::Viewport minimum{640,384};

// A gallery edits captions. A separate counter exposes only two commands.
Catalog catalog() {
    Catalog c;
    auto port=[&](Id owner, Id id, Role role, Symbol icon=Symbol::None) -> Port& {
        Item item;
        item.id=id;
        item.role=role;
        item.icon=icon;
        c.ports.push_back({owner,item,true,{}});
        return c.ports.back();
    };
    port("gallery","photo",Role::Surface);
    port("gallery","caption",Role::Input);
    port("gallery","save",Role::Button,Symbol::Check).item.source="caption";
    port("gallery","revert",Role::Button,Symbol::ArrowLeft).exposed=false;
    port("counter","add",Role::Button,Symbol::Plus);
    port("counter","reset",Role::Button,Symbol::Refresh);
    c.conditions={{"counting","paused"},{"paused","counting"}};
    c.prefabs.push_back({"Caption@1.0.0","photo",{{"caption"},{"save"},{"revert"}},{},"caption",{}});
    c.prefabs.push_back({"Picture@1.0.0","photo",{},{},{},{}});
    return c;
}

const Json layout=parseDeclaration(R"({
  "version":"0.3","width":800,"height":480,"background":"ink","nodes":[
    {"type":"group","x":20,"y":20,"w":480,"h":72,"children":[
      {"type":"text_input","bind":"caption","x":6,"y":12,"w":280,"h":48},
      {"type":"button","bind":"save","x":300,"y":12,"w":64,"h":48}]},
    {"type":"surface","bind":"photo","x":20,"y":104,"w":760,"h":356},
    {"type":"button","bind":"add","overlay":true,"visible_when":"counting",
      "x":700,"y":124,"w":56,"h":56,"style":{"shape":"round","tone":"teal","variant":"filled"}},
    {"type":"button","bind":"reset","overlay":true,"visible_when":"paused",
      "x":700,"y":124,"w":56,"h":56,"style":{"shape":"round","tone":"rose","variant":"filled"}},
    {"type":"panel","x":12,"y":12,"w":500,"h":84},
    {"type":"ellipse","x":720,"y":32,"w":48,"h":48,"style":{"tone":"amber","variant":"filled"}},
    {"type":"text","text":"Gallery","font":20,"x":520,"y":20,"w":180,"h":64},
    {"type":"line","x":12,"y":98,"w":776,"h":2,"style":{"tone":"blue"}}]})");

Json mixed() {
    auto doc=layout;
    doc["nodes"][0]={{"type","prefab"},{"ref","Caption@1.0.0"},{"variant","compact"},
                     {"x",20},{"y",20},{"w",480},{"h",72}};
    return doc;
}

void permissions() {
    Catalog c=catalog();
    Plan plan;
    assert(compile(c,Access::Bind,layout,minimum,plan).empty());
    const auto before=plan.declaration;
    auto reject=[&](Json doc, const char* reason, Access access=Access::Bind) {
        assert(compile(c,access,doc,minimum,plan)==reason);
        assert(plan.declaration==before); // The installed plan survives each rejection.
    };
    assert(c.contract(Access::Bind).find("revert")==std::string::npos);
    assert(c.parameters(Access::Prefab).dump().find("\"bind\"")==std::string::npos);
    assert(parseDeclaration(R"({"version":"0.3","version":"0.3"})").is_null());
    reject(layout,"private_prefab",Access::Prefab);
    reject(mixed(),"private_prefab",Access::Prefab);
    auto doc=layout;
    doc["nodes"][2]["bind"]="revert";
    reject(doc,"invalid_binding");
    doc=layout;
    doc["nodes"][2]["source"]="caption";
    reject(doc,"invalid_node");
    doc=layout;
    doc["nodes"][2].erase("overlay");
    reject(doc,"node_overlap");
    doc=layout;
    doc["nodes"][3]["visible_when"]="unknown";
    reject(doc,"invalid_condition");
    doc=layout;
    doc["nodes"][0]["children"][0]["value"]="preseeded";
    reject(doc,"invalid_node");
    doc=layout;
    doc["nodes"][0]["children"][0]["w"]=480;
    reject(doc,"invalid_geometry");
    doc=layout;
    doc["nodes"][0]["children"].erase(0);
    reject(doc,"missing_input");
    doc=mixed();
    doc["nodes"][0]["style"]={{"tone","teal"}};
    reject(doc,"invalid_prefab_shape");
    assert(repairable("invalid_prefab_shape")&&!repairable("private_prefab"));
    doc=mixed();
    doc["nodes"][0]["source"]="caption";
    reject(doc,"private_prefab");
    doc=mixed();
    doc["nodes"][2]["bind"]="save";
    reject(doc,"duplicate_route");
    // A malformed provider catalog cannot delegate another owner's editor
    // even through an otherwise valid, prebound component.
    for (auto& port:c.ports) if (port.item.id=="add") port.item.source="caption";
    reject(layout,"invalid_binding");
    reject(mixed(),"invalid_binding");
}

void providerRows() {
    auto c=catalog();
    c.prefabs.push_back({"Tools@2.0.0","photo",{},{}, "caption","Gallery tools",
        {{"airy","Caption editor",{40,10,6,6},"teal",
          {{"caption"},{"save",{},{"teal","round","filled"}},{"revert"}}}}});
    assert(c.parameters(Access::Prefab).dump().find("airy")!=std::string::npos);
    assert(c.contract(Access::Prefab).find("airy")!=std::string::npos);
    assert(c.contract(Access::Prefab).find("revert")==std::string::npos);
    auto doc=Json{{"version","0.3"},{"ref","Tools@2.0.0"},{"variant","airy"}};
    Plan plan;
    assert(compile(c,Access::Prefab,doc,minimum,plan).empty());
    assert(plan.declaration==doc.dump());
    Instance view;
    view.resize(1280,768);
    assert(view.install(c,plan,{}));
    const auto save=view.view.find("save");
    assert(save && save->subtle && save->scale>1. && save->style.tone=="teal");
    assert(save->box.h>40 && save->style.variant=="filled" && save->source=="caption");
    assert(view.bounds("photo").y>52 && view.bounds("caption").w>=180);
    Instance collapsed;
    collapsed.installExternal(compactInputRow(300,44,c.port("caption")->item,c.port("save")->item));
    assert(collapsed.bounds("caption").x==dragHandleWidth && collapsed.bounds("caption").w>=180);
    assert(collapsed.bounds("save").h>=32);
    assert(compactInputRow(300,44,c.port("caption")->item,c.port("add")->item).empty());
    const auto previous=plan.declaration;
    doc["variant"]="normal";
    assert(compile(c,Access::Prefab,doc,minimum,plan)=="invalid_variant" && plan.declaration==previous);
    doc["variant"]="airy";
    doc["bind"]="revert";
    assert(compile(c,Access::Prefab,doc,minimum,plan)=="private_prefab" && plan.declaration==previous);
}

void exercise() {
    const auto c=catalog();
    Plan plan;
    Instance instance;
    auto& ui=instance.interaction;
    auto& view=instance.view;
    std::string caption=u8"x\u732b";
    int saves=0, count=0, commands=0, blurs=0;
    std::vector<Input> events;
    view.shortcuts={{18,2,"caption"}};
    view.typeToFocus="caption";
    Flags flags={"counting"};
    Raster screen(840,510);
    assert(screen.openType("build/native-assets/type.bin"));
    Rect bounds{13,9,800,480};
    int resizes=0;
    instance.resized=[&](const Id& id,int w,int h) {
        assert(id=="photo" && w>0 && h>0 && !instance.hasFrame(id));
        ++resizes;
    };
    auto box=[&](const Id& id){ assert(view.find(id)); return view.find(id)->box; };
    auto draw=[&] {
        auto area=box("photo");
        std::vector<RGB> pixels(size_t(area.w)*area.h,saves ? 0x2f6086 : 0x147368);
        instance.frame("photo",pixels.data(),area.w,area.h);
        std::fill(pixels.begin(),pixels.end(),0); // The published frame owns a copy.
        instance.draw(screen,bounds);
    };
    auto sample=[&](int x,int y){return screen.pixels[(y+bounds.y)*screen.W+x+bounds.x];};
    auto project=[&] {
        assert(instance.install(c,plan,flags));
        instance.resize(bounds.w,bounds.h);
        draw();
    };
    auto install=[&](const Json& doc, Access access=Access::Bind) {
        assert(compile(c,access,doc,minimum,plan).empty());
        project();
    };
    auto press=[&](int key,int mods=0) {
        instance.input({Input::KeyDown,0,0,key,mods});
        instance.input({Input::KeyUp,0,0,key,mods});
    };
    auto click=[&](int x,int y) {
        instance.input({Input::Down,x,y});
        instance.input({Input::Up,x,y});
    };
    auto tap=[&](Rect b){click(b.cx(),b.cy());};
    ui.forward=[&](const Id& id,const Input& event) {
        assert(id=="photo");
        events.push_back(event);
    };
    ui.blur=[&](const Id& id){assert(id=="caption"); ++blurs;};
    ui.activate=[&](const Id& id) {
        ++commands;
        if (id=="add") ++count;
        else if (id=="reset") count=0;
        else if (id=="revert") caption="original";
        else {
            assert(id=="caption" || id=="save");
            caption=view.editors.at("caption").draft;
            ++saves;
        }
        // Providers may synchronously invalidate the entire projected list.
        view.items=plan.project(c,bounds.w,bounds.h,flags);
        draw();
    };

    install(layout);
    auto& editor=view.editors.at("caption");
    editor.draft=caption;
    editor.limit=4;
    draw();
    assert(resizes==1 && instance.hasFrame("photo"));
    assert(box("caption").x==26 && box("caption").y==32);
    assert(!view.find("reset") && !view.find("revert"));
    const auto add=box("add");
    assert(sample(add.x,add.y)==0x147368 && sample(add.cx(),add.cy())!=0x147368);
    assert(sample(744,56)!=sample(790,56) && sample(540,98)!=sample(540,96));
    click(add.x,add.y); // A transparent corner reaches the underlying surface.
    assert(events.back().type==Input::Up && events.back().x==680 && events.back().y==20);
    press(15);
    assert(events.back().type==Input::KeyUp && events.back().value==15);
    instance.input({Input::KeyDown,0,0,30});
    press(64);
    instance.input({Input::KeyDown,0,0,30,8});
    instance.input({Input::KeyUp,0,0,30});
    assert(editor.draft==caption); // No cross-focus repeat or orphan release.
    assert(view.focus=="caption" && events.back().type==Input::Focus && !events.back().value);
    press(107); // End, Left, Delete remove exactly one UTF-8 character.
    press(105);
    assert(editor.caret==1);
    press(111);
    press(30,1);
    assert(editor.draft=="xA" && editor.revision==3);
    press(15);
    assert(view.focus=="save" && !blurs && !commands);
    instance.input({Input::KeyDown,0,0,28});
    instance.input({Input::KeyDown,0,0,28,8});
    instance.input({Input::KeyUp,0,0,28});
    assert(commands==1 && saves==1 && caption=="xA" && sample(30,114)==0x2f6086);
    tap(add);
    assert(count==1 && commands==2 && blurs==1);
    instance.input({Input::Down,add.cx(),add.cy()});
    instance.input({Input::Move,add.x,add.y});
    instance.input({Input::Up,add.cx(),add.cy()});
    assert(commands==2);
    instance.input({Input::Down,add.cx(),add.cy()});
    flags={"paused"};
    instance.observe(flags);
    assert(resizes==1 && instance.hasFrame("photo"));
    instance.input({Input::Up,add.cx(),add.cy()});
    assert(!view.find("add") && view.find("reset") && commands==2 && count==1);
    tap(box("reset"));
    assert(!count && commands==3);

    press(18,2); // Local editor shortcut selects all.
    assert(editor.anchor==0 && editor.caret==2);
    bounds.w=701;
    bounds.h=433;
    install(mixed());
    assert(resizes==2);
    assert(view.focus=="caption" && editor.anchor==0 && editor.caret==2 && commands==3);
    assert(view.find("revert") && view.find("reset") && box("caption").h==32);
    const auto y=box("caption").cy();
    instance.input({Input::Down,editor.stops.front(),y});
    instance.input({Input::Move,editor.stops.back(),y});
    instance.input({Input::Up,editor.stops.back(),y});
    assert(editor.anchor==0 && editor.caret==2 && commands==3);
    for (int i=0;i<5;++i) press(48);
    assert(editor.overflow && editor.draft=="bbbb");
    press(28);
    tap(box("save"));
    assert(commands==3); // An overlong draft cannot submit a valid prefix.
    press(18,2);
    press(46);
    press(28);
    assert(!editor.overflow && caption=="c" && commands==4);

    // A retained but unprojected editor must not be consumed via its button.
    auto hidden=layout;
    hidden["nodes"][0]["children"][0]["visible_when"]="counting";
    flags={"counting"};
    install(hidden);
    assert(view.focus=="caption");
    const auto before=blurs;
    instance.observe({"paused"});
    assert(!view.find("caption") && view.focus.empty() && blurs==before+1);
    tap(box("save"));
    assert(commands==4);
    instance.observe(flags);
    assert(view.find("caption") && view.editors.at("caption").draft=="c");
    auto preset=mixed();
    preset["nodes"][1]={{"type","prefab"},{"ref","Picture@1.0.0"},{"x",20},{"y",104},{"w",760},{"h",356}};
    preset["nodes"].erase(3);
    preset["nodes"].erase(2);
    install(preset,Access::Prefab);
    assert(view.find("photo") && view.find("revert") && !view.find("reset") && commands==4);
    install({{"version","0.3"},{"ref","Caption@1.0.0"},{"variant","normal"}},Access::Prefab);
    assert(plan.docked && commands==4);
    tap(box("revert"));
    assert(caption=="original" && commands==5);
    project();
    press(28,8);
    assert(commands==5);
    auto area=box("photo");
    instance.input({Input::Down,area.cx(),area.cy()});
    instance.frame("photo",nullptr,0,0);
    instance.input({Input::Up,area.cx(),area.cy()});
    assert(!instance.hasFrame("photo") && view.focus.empty() && events.size()>=2);
    assert(events[events.size()-2].type==Input::Cancel && events.back().type==Input::Focus &&
           !events.back().value && commands==5);
}

void lifetime() {
    auto gallery=catalog(), archive=catalog();
    for (auto& port:archive.ports) if (port.owner=="gallery") port.owner="archive";
    const Flags state={"counting"};
    auto bind=[&](const Catalog& owner,const Json& doc){
        Plan plan;
        assert(compile(owner,Access::Bind,doc,minimum,plan).empty());
        return plan;
    };
    auto original=bind(gallery,layout);
    auto other=bind(archive,layout);
    auto flow=bind(gallery,mixed());
    auto picture=layout;
    picture["nodes"]=Json::array({layout.at("nodes").at(1)});
    const auto pictureOnly=bind(gallery,picture);
    Instance host;
    auto& view=host.view;
    host.resize(800,480);
    assert(host.install(gallery,original,state));
    int activations=0, blurs=0;
    host.interaction.activate=[&](const Id&){++activations;};
    host.interaction.blur=[&](const Id& id){assert(id=="caption");++blurs;};
    auto publish=[&]{
        auto& editor=view.editors.at("caption");
        editor.draft="unsent";
        editor.edited=true;
        editor.revision=7;
        editor.submitted=6;
        const auto b=host.bounds("photo");
        std::vector<RGB> pixels(size_t(b.w)*b.h,0x8caebe);
        view.surfaces.at("photo").title="Private frame";
        host.frame("photo",pixels.data(),b.w,b.h);
        assert(host.hasFrame("photo"));
    };
    auto clean=[&]{
        const auto& editor=view.editors.at("caption");
        assert(editor.draft.empty() && editor.revision==1 && !editor.submitted && !editor.edited);
        assert(view.surfaces.at("photo").title.empty() && !host.hasFrame("photo"));
        assert(view.focus.empty() && view.held.empty() && view.hover.empty() && !activations);
    };
    publish();
    host.interaction.focus(view,"caption");
    assert(!host.install(archive,original,state)); // Wrong authority never replaces the current plan.
    assert(original.project(archive,800,480,state).empty() && flow.project(archive,800,480,state).empty());
    assert(view.focus=="caption" && host.hasFrame("photo") && view.editors.at("caption").draft=="unsent");
    assert(host.install(gallery,flow,state)); // Same input, now inside a prebound flow.
    assert(view.focus=="caption" && !blurs && view.editors.at("caption").draft=="unsent");
    assert(host.install(gallery,pictureOnly,state));
    assert(!view.find("caption") && !view.editors.count("caption") && view.focus.empty() && blurs==1);
    assert(host.hasFrame("photo")); // This unchanged surface remains bound.
    assert(host.install(gallery,original,state) && view.editors.at("caption").draft.empty());

    // Equal aliases and dimensions cannot transfer a draft, frame or pending click.
    publish();
    const auto save=host.bounds("save");
    host.input({Input::Down,save.cx(),save.cy()});
    assert(view.held=="save" && host.install(archive,other,state));
    clean();
    host.input({Input::Up,save.cx(),save.cy()});
    assert(!activations);
    publish();
    auto projected=view.items;
    host.installExternal(projected);
    clean();
    publish();
    host.installExternal(projected);
    assert(host.hasFrame("photo") && view.editors.at("caption").draft=="unsent");
    assert(host.install(gallery,original,state));
    clean();

    // The same catalog can lose grants in place. Stale releases and repeated
    // observations must not resurrect any of its state.
    publish();
    host.input({Input::Down,save.cx(),save.cy()});
    ++gallery.generation;
    assert(!host.hasFrame("photo") && !host.bounds("save").w);
    assert(!host.input({Input::Up,save.cx(),save.cy()}));
    assert(!host.install(gallery,original,state) && flow.project(gallery,800,480,state).empty());
    assert(view.items.empty() && view.editors.empty() && view.surfaces.empty() && !activations);
    assert(host.install(gallery,bind(gallery,layout),state));
    clean();
    publish();
    ++gallery.generation;
    host.observe(state);
    assert(view.items.empty() && view.editors.empty() && view.surfaces.empty());
    host.frame("photo",nullptr,0,0);
    assert(!host.hasFrame("photo") && !activations);

}
} // namespace

int main() {
    permissions();
    providerRows();
    exercise();
    lifetime();
    std::puts("Native gallery and counter: ownership, composition, input, pixels, reflow and revocation passed.");
}
