#include "controls.hpp"
#include "scene.hpp"

namespace orbit {
namespace {
using namespace canvas::native;
constexpr char navigation[]="app/orbit/NavigationBar@1.0.0";
constexpr char document[]="app/orbit/Page@1.0.0";
const std::array<Id,10> ids={"","tabA.back","tabA.forward","tabA.reload","tabA.stop","tabA.home",
                              "tabA.address","tabA.go","tabA.page","tabA.start"};

Catalog describe(){
    Catalog c;
    auto add=[&](Part part,Role role,Symbol icon,const char* label,const char* help,bool exposed=true){
        Item i;
        i.id=portId(part);
        i.role=role;
        i.label=label;
        i.icon=icon;
        c.ports.push_back({"tabA",i,exposed,help});
        return &c.ports.back().item;
    };
    add(Part::Page,Role::Surface,Symbol::None,"","Live page");
    add(Part::Address,Role::Input,Symbol::Globe,"","Address field, Enter submits");
    add(Part::Back,Role::Button,Symbol::ArrowLeft,"Back","Back");
    add(Part::Forward,Role::Button,Symbol::ArrowRight,"Forward","Forward");
    add(Part::Reload,Role::Button,Symbol::Refresh,"Reload","Reload");
    add(Part::Stop,Role::Button,Symbol::Cross,"Stop loading","Stop");
    auto go=add(Part::Go,Role::Button,Symbol::ArrowRight,"Go to address","Submit");
    go->source=portId(Part::Address);
    go->primary=true;
    add(Part::Home,Role::Button,Symbol::House,"Home","",false);
    add(Part::Start,Role::Button,Symbol::ArrowRight,"Open local site","",false)->primary=true;
    c.conditions={{"busy","idle"},{"idle","busy"},{"canBack",""},{"canForward",""}};
    c.prefabs={
        {navigation,portId(Part::Page),
         {{portId(Part::Back)},{portId(Part::Forward)},{portId(Part::Reload),"idle"},
          {portId(Part::Stop),"busy"},{portId(Part::Address)},{portId(Part::Go)}},
         {},portId(Part::Address),"Navigation controls only when embedded. Use at least 400x56 pixels"},
        {"app/orbit/AddressField@1.0.0",{},{{portId(Part::Address)},{portId(Part::Go)}},
         {},portId(Part::Address),"Embedded address and submit only. Can combine with independent navigation buttons in free binding mode"},
        {document,portId(Part::Page),{},{},{},"Page surface for embedded composition"}
    };
    // The preset declares existing ports and presentation tokens. Canvas
    // resolves visibility, sizing, projected input regions and actual pixels.
    const Slot back{portId(Part::Back),{},{"ink","round"}};
    const Slot forward{portId(Part::Forward),{},{"ink","round"}};
    const Slot reload{portId(Part::Reload),"idle",{"ink","round"}};
    const Slot stop{portId(Part::Stop),"busy",{"rose","round"}};
    const Slot address{portId(Part::Address),{},{"blue","round"}};
    const Slot goButton{portId(Part::Go),{},{"blue","round","filled"}};
    c.prefabs.push_back({"app/orbit/NavigationBar@2.0.0",portId(Part::Page),{},{},portId(Part::Address),
        "Preferred responsive navigation. Full preset includes the page. Only embedded rows need a separate page",
        {
            {"daily","comfortable full controls",{42,12,8,6},"blue",
             {back,forward,reload,stop,address,goButton}},
            {"compact","denser full controls",{36,8,5,4},"neutral",
             {back,forward,reload,stop,{portId(Part::Address),{},{"teal","soft"}},
              {portId(Part::Go),{},{"teal","soft","filled"}}}},
            {"reading","most space for reading, Enter to submit",{32,8,3,4},"amber",
             {back,{portId(Part::Address),{},{"amber","round","filled"}},reload,stop}}
        }});
    return c;
}

std::string field(const Json& obj,const char* key){
    auto it=obj.find(key);
    return it!=obj.end()&&it->is_string()?it->get<std::string>():"";
}

} // namespace

const canvas::native::Catalog& catalog(){
    static const auto value=describe();
    return value;
}
const std::string& portId(Part part){return ids[size_t(part)];}
Part resolve(const std::string& id){
    const auto it=std::find(ids.begin(),ids.end(),id);
    return it==ids.end()?Part::None:Part(it-ids.begin());
}
std::string sceneParameters(char mode){
    auto params=catalog().parameters(mode=='B'?Access::Prefab:Access::Bind);
    if(mode=='S'){
        // Absolute desktop experiment. Only project ports supported by the
        // external compositor. Do not advertise window-local layouts here.
        auto& fields=params["properties"];
        for(const auto* key:{"width","height","background","ref","variant"})fields.erase(key);
        params["required"]={"version","nodes"};
        auto& nodes=fields["nodes"];
        nodes["maxItems"]=7;
        auto& node=nodes["items"];
        node["required"].push_back("bind");
        auto& props=node["properties"];
        for(const auto* key:{"style","text","font","children","ref","variant","overlay","visible_when"})
            props.erase(key);
        props["type"]["enum"]={"surface","text_input","button"};
    }
    return params.dump();
}
std::string schema(char mode,canvas::scene::Viewport desktop){
    const auto prompt=canvas::workspace::prompt(desktop.width,desktop.height);
    const auto launcher=canvas::workspace::launcher(desktop.width,desktop.height);
    if (mode == 'S')
        return R"(Compose an independent Canvas scene. The ui object has ONLY "version":"0.3" and "nodes": an array. Each node has exactly six keys: type, bind, x, y, w, h. Choose absolute integer VU boxes including all borders. Require x>=0, y>=6, x+w<=)"+std::to_string(desktop.width)+", y+h<="+std::to_string(desktop.height)+R"(.
One surface with bind="tabA.page" (window including title, minimum 72x48). Optional text_input with bind="tabA.address" (minimum 30x5, Enter submits). Optional button nodes (minimum 5x5), each bound via bind to one of tabA.go, tabA.back, tabA.forward, tabA.reload, tabA.stop. tabA.go submits tabA.address and requires that input. Use each binding at most once.
Place the controls anywhere OUTSIDE the surface with at least 1 VU gap to it. No overlaps. Keep controls clear of the input orb x=[)"+
            std::to_string(prompt.x)+","+std::to_string(prompt.x+prompt.w)+") and Dock launcher x=["+
            std::to_string(launcher.x)+","+std::to_string(launcher.x+launcher.w)+"), both y=["+
            std::to_string(prompt.y)+","+std::to_string(prompt.y+prompt.h)+R"(). Check all sums. No extra fields, URLs, text or scripts.)";

    if(mode!='A'&&mode!='B')return {};
    return catalog().contract(mode=='B'?Access::Prefab:Access::Bind);
}

bool compileControls(char mode,const std::string& bytes,Controls& plan,std::string& error,
                     canvas::scene::Viewport minimum,Json* diagnostic,canvas::scene::Viewport desktop){
    Controls next;
    error.clear();
    const auto reject=[&](const char* why){error=why;return false;};
    auto decl=parseDeclaration(bytes);
    if(mode=='C'){
        if(!bytes.empty())return reject("private_mode");
        auto standalone=catalog().prefabs.front();
        standalone.slots.insert(standalone.slots.begin()+4,Slot{portId(Part::Home)});
        standalone.emptyAction=portId(Part::Start);
        error=expand(catalog(),standalone,false,Dock::Top,next.plan);
    }else if(!decl.is_object())return reject("invalid_declaration");
    else if(mode=='S'){
        std::vector<canvas::scene::Node> nodes;
        error=canvas::scene::compile(decl,{7,72,48},nodes,desktop);
        if(!error.empty())return false;
        next.free=true;
        next.declaration=decl.dump();
        for(const auto& node:nodes){
            auto p=catalog().port(node.binding);
            auto role=node.kind==canvas::scene::Kind::Surface?Role::Surface:
                      node.kind==canvas::scene::Kind::TextInput?Role::Input:Role::Button;
            if(!p||!p->exposed||role!=p->item.role)return reject("invalid_binding");
            const auto part=resolve(node.binding);
            if(next.boxes[size_t(part)].w)return reject("duplicate_route");
            next.boxes[size_t(part)]=node.box;
            if(part!=Part::Page)next.order.push_back(part);
        }
        if(!next.boxes[size_t(Part::Page)].w)return reject("missing_surface");
        if(next.boxes[size_t(Part::Go)].w&&!next.boxes[size_t(Part::Address)].w)return reject("missing_input");
    }else if(mode!='A'&&mode!='B')return reject("invalid_mode");
    else{
        const bool legacy=!decl.contains("version");
        if(legacy){
            if(mode!='B')return reject("invalid_scene");
            if(decl.size()!=3||field(decl,"tab")!="tabA"||field(decl,"ref")!=navigation)return reject("private_prefab");
            decl.erase("tab");
            decl["version"]="0.3";
        }
        error=canvas::native::compile(catalog(),mode=='A'?Access::Bind:Access::Prefab,decl,minimum,next.plan,diagnostic);
        if(!error.empty())return false;
        if(legacy)next.plan.declaration.clear();
        next.custom=!next.plan.docked;
        next.prefab=next.plan.docked;
        next.compact=field(decl,"variant")=="compact";
    }
    if(!error.empty())return false;
    if(!next.free){
        next.declaration=next.plan.declaration;
        bool surface=false;
        for(const auto& l:next.plan.layers){
            const auto part=resolve(l.item.id);
            if(part==Part::Page)surface=true;
            if(part!=Part::None&&part!=Part::Page)next.order.push_back(part);
            for(const auto& slot:l.slots)next.order.push_back(resolve(slot.id));
        }
        if(!surface)return reject("missing_surface");
    }
    plan=std::move(next);
    return true;
}
} // namespace orbit
