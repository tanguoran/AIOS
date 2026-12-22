#include "native_binding.hpp"
#include "viewport_compile.hpp"

namespace canvas::native {
const Port* Catalog::port(const Id& alias) const {
    for(const auto& p:ports)if(p.item.id==alias)return &p;
    return nullptr;
}
const Prefab* Catalog::prefab(const Id& ref) const {
    for(const auto& p:prefabs)if(p.ref==ref)return &p;
    return nullptr;
}

Json parseDeclaration(const std::string& bytes){
    if(bytes.empty()||bytes.size()>4096||bytes.find('\0')!=std::string::npos||
       std::count(bytes.begin(),bytes.end(),'{')>40||std::count(bytes.begin(),bytes.end(),'[')>14)return {};
    bool duplicate=false;
    std::vector<std::set<std::string>> keys;
    auto value=Json::parse(bytes,[&](int,Json::parse_event_t event,Json& v){
        using E=Json::parse_event_t;
        if(event==E::object_start)keys.emplace_back();
        else if(event==E::key&&!keys.empty()&&!keys.back().insert(v.get<std::string>()).second)duplicate=true;
        else if(event==E::object_end&&!keys.empty())keys.pop_back();
        return true;
    },false);
    return duplicate||!value.is_object()?Json{}:value;
}

namespace {
using Kind=scene::Kind;
std::string token(const Json& j,const char* key){
    auto it=j.find(key);
    return it!=j.end()&&it->is_string()?it->get<std::string>():std::string{};
}
const char* typeName(Role r){
    return r==Role::Surface?"surface":r==Role::Input?"text_input":"button";
}
constexpr auto variants="normal or compact";
bool hasOnly(const Json& j,std::initializer_list<std::string_view> keys){
    for(auto i=j.begin();i!=j.end();++i)
        if(std::find(keys.begin(),keys.end(),i.key())==keys.end())return false;
    return true;
}
bool visible(const Id& condition,const Flags& flags){
    return condition.empty()||flags.count(condition);
}
bool exclusive(const Catalog& catalog,const Id& a,const Id& b){
    const auto it=catalog.conditions.find(a);
    return !a.empty()&&!b.empty()&&it!=catalog.conditions.end()&&it->second==b;
}
}

Json Catalog::parameters(Access access) const {
    auto aliases=Json::array(),refs=Json::array(),full=Json::array(),states=Json::array();
    if(access==Access::Bind)for(const auto& port:ports)
        if(port.exposed)aliases.push_back(port.item.id);
    for(const auto& prefab:prefabs){
        refs.push_back(prefab.ref);
        if(!prefab.content.empty()&&!prefab.slots.empty())full.push_back(prefab.ref);
    }
    if(access==Access::Bind)for(const auto& state:conditions)states.push_back(state.first);
    auto schema=scene::parameters(aliases,limits.nodes);
    auto& fields=schema["properties"];
    auto& node=fields["nodes"]["items"];
    auto& props=node["properties"];
    auto& types=props["type"]["enum"];
    if(aliases.empty()){
        props.erase("bind");
        types=Json::array({"panel"});
    }else props["overlay"]={{"type","boolean"}};
    if(!states.empty())props["visible_when"]={{"type","string"},{"enum",states}};
    if(!refs.empty()){
        props["ref"]={{"type","string"},{"enum",refs}};
        props["variant"]={{"type","string"},{"enum",{"compact","normal"}}};
        if(!full.empty()){
            fields["ref"]={{"type","string"},{"enum",full}};
            fields["variant"]=props["variant"];
        }
        types.push_back("prefab");
    }
    for(auto t:{"text","line","ellipse"})types.push_back(t);
    props["text"]={{"type","string"},{"minLength",1},{"maxLength",48}};
    props["font"]={{"type","integer"},{"minimum",12},{"maximum",32}};
    // A single local group level keeps the tool description non-recursive.
    auto child=node;
    types.push_back("group");
    props["children"]={{"type","array"},{"minItems",1},{"maxItems",limits.nodes},{"items",std::move(child)}};
    return schema;
}

std::string Catalog::hint(scene::Viewport v,scene::Viewport floor) const {
    if(v.width<=0||v.height<=0||floor.width<=0||floor.height<=0)return {};
    auto minimum=[](int units,int pixels,int minimumPx){
        return std::to_string((units*minimumPx+pixels-1)/pixels);
    };
    return " Current content viewport (local VU): width="+std::to_string(v.width)+
        ", height="+std::to_string(v.height)+". Use those design dimensions. To remain usable on resize, "
        "minimum width x height in this grid: surface "+minimum(v.width,floor.width,limits.surfaceWidth)+"x"+minimum(v.height,floor.height,limits.surfaceHeight)+
        ", controls "+minimum(v.width,floor.width,32)+"x"+minimum(v.height,floor.height,32)+
        ", input width "+minimum(v.width,floor.width,180)+", label button width "+minimum(v.width,floor.width,104)+
        ", normal flow "+minimum(v.width,floor.width,400)+"x"+minimum(v.height,floor.height,56)+
        ", compact flow "+minimum(v.width,floor.width,400)+"x"+minimum(v.height,floor.height,48)+
        ". Check every edge and every pair of rectangles before submitting. Keep JSON under 4096 bytes.";
}

std::string Catalog::contract(Access access) const {
    std::string s="Canvas 0.3. Choose a scene with version \"0.3\", integer width,height, optional background "
        "and nodes (at most "+std::to_string(limits.nodes)+" total including groups). Each node has type and integer "
        "x,y,w,h in the local viewport. Keep sizes positive and within bounds. A group has children relative "
        "to its top left, one level. Decorations behind surfaces and controls: panel, ellipse, line or text "
        "(text field up to 48 UTF-8 bytes, optional font 12..32). Keep decorations away from controls for readability. "
        "Optional style on controls and decorations: tone=neutral|blue|teal|amber|rose|ink, shape=soft|round|square, "
        "variant=filled|outline, buttons also display=icon|label. Background uses a tone. Use each binding once. "
        "No values for live inputs, scripts, URLs, action names or unlisted keys. ";
    if(access==Access::Bind){
        s+="Bind authorized ports using type and bind. Include the content surface. All controls optional. ";
        for(const auto& p:ports)if(p.exposed){
            s+=std::string(typeName(p.item.role))+" bind="+p.item.id+" "+p.description;
            if(!p.item.source.empty())s+=" needs "+p.item.source;
            s+=". ";
        }
        s+="For EACH floating button or input use overlay=true. Reserve separate space outside the surface "
           "for prefab rows. Do not style the surface. Focus follows control order. ";
        if(!conditions.empty()){
            s+="Optional visible_when on controls or decorations. Allowed local state names:";
            for(auto& c:conditions)s+=" "+c.first;
            s+=". Bound nodes must not overlap except overlays on content and mutually exclusive pairs. ";
            for(const auto& pair:conditions)if(!pair.second.empty()&&pair.first<pair.second)
                s+="Two buttons may share one box when one has visible_when=\""+pair.first+
                    "\" and the other visible_when=\""+pair.second+"\". ";
        }
    }else s+="Only prebound components and decorations. Never set bind, internal events or input sources. ";
    if(!prefabs.empty()){
        s+="Prefab nodes have ONLY type, ref, optional variant ("+std::string(variants)+") and x,y,w,h. "
           "No style or events on a prefab. Use a separate decoration for accents. ";
        for(const auto& p:prefabs){
            s+=p.ref+" "+p.description+". ";
            if(access==Access::Bind&&!p.slots.empty()){
                s+="Includes these bindings, do not repeat them elsewhere:";
                for(const auto& slot:p.slots){
                    const auto exposed=port(slot.id);
                    if(exposed&&exposed->exposed)s+=" "+slot.id;
                }
                s+=". ";
            }
            if(!p.slots.empty()&&!p.content.empty())
                s+="Or use exactly {\"version\":\"0.3\",\"ref\":\""+p.ref+
                    "\",\"variant\":\"compact\"} for a complete preset (normal also available). ";
        }
    }
    return s;
}

namespace {
std::string validatePorts(const Catalog& c,const Plan& plan){
    std::set<Id> ids;
    auto add=[&](const Id& id){
        return !c.port(id)?"invalid_binding":!ids.insert(id).second?"duplicate_route":"";
    };
    for(const auto& layer:plan.layers){
        if(!layer.item.id.empty())if(const char *why=add(layer.item.id);*why)return why;
        for(const auto& slot:layer.slots){
            if(auto why=add(slot.id);*why)return why;
            if(!slot.when.empty()&&!c.conditions.count(slot.when))return "invalid_condition";
        }
    }
    if(!plan.emptyAction.empty())if(auto why=add(plan.emptyAction);*why)return why;
    for(auto& id:ids){
        auto& dest=*c.port(id);
        if(dest.item.source.empty())continue;
        auto src=c.port(dest.item.source);
        if(!src||!ids.count(dest.item.source))return "missing_input";
        if(dest.owner!=src->owner||src->item.role!=Role::Input||dest.item.role!=Role::Button)
            return "invalid_binding";
    }
    return {};
}
Layer flow(const Prefab& definition,bool compact){
    Layer layer;
    layer.slots=definition.slots;
    layer.stretch=definition.stretch;
    layer.compact=compact;
    layer.item.skin=Skin::Classic;
    return layer;
}

struct Compiler {
    const Catalog& catalog;
    Access access;
    scene::Viewport minimum;
    Plan next;
    Json* diagnostic;
    size_t count=0;
    std::vector<std::string> paths{};
    std::string parse(const Json& nodes,Rect parent,bool inner,const std::string& prefix="nodes"){
        size_t index=0;
        if(!nodes.is_array()||nodes.empty())return "invalid_nodes";
        for(const auto& node:nodes){
            const auto path=prefix+"["+std::to_string(index++)+"]";
            if(diagnostic)*diagnostic={{"at",path},{"parent_wh",{parent.w,parent.h}}};
            if(++count>catalog.limits.nodes)return "invalid_nodes";
            if(!node.is_object())return "invalid_node";
            Layer layer;
            auto& item=layer.item;
            auto& box=item.box;
            if(!scene::integer(node,"x",0,parent.w,box.x)||!scene::integer(node,"y",0,parent.h,box.y)||
               !scene::integer(node,"w",1,parent.w-box.x,box.w)||!scene::integer(node,"h",1,parent.h-box.y,box.h))
                return "invalid_geometry";
            box.x+=parent.x;
            box.y+=parent.y;
            const auto type=token(node,"type");
            if(type=="group"){
                if(inner||node.size()!=6||!node.contains("children"))return "invalid_group";
                auto error=parse(node.at("children"),box,true,path+".children");
                if(!error.empty())return error;
                continue;
            }
            if(type=="prefab"){
                auto p=catalog.prefab(token(node,"ref"));
                if(!p||!hasOnly(node,{"type","x","y","w","h","ref","variant","style","overlay"}))return "private_prefab";
                if(node.contains("style")||node.contains("overlay"))return "invalid_prefab_shape";
                auto variant=token(node,"variant");
                if(node.contains("variant")&&variant!="compact"&&variant!="normal")return "invalid_variant";
                auto area=box;
                if(!p->slots.empty()){
                    layer=flow(*p,variant=="compact");
                    item.box=area;
                }else{
                    auto port=catalog.port(p->content);
                    if(!port)return "invalid_binding";
                    item=port->item;
                    item.box=area;
                }
            }else{
                auto error=readItem(node,type,layer);
                if(!error.empty())return error;
            }
            auto error=check(layer);
            if(!error.empty())return error;
            paths.push_back(path);
            next.layers.push_back(std::move(layer));
        }
        return {};
    }
    std::string readItem(const Json& node,const std::string& type,Layer& layer){
        auto& i=layer.item;
        const auto bound=type=="button"||type=="surface"||type=="text_input";
        if(bound){
            if(access!=Access::Bind)return "private_prefab";
            auto p=catalog.port(token(node,"bind"));
            if(!p||!p->exposed||type!=typeName(p->item.role))return "invalid_binding";
            auto box=i.box;
            i=p->item;
            i.box=box;
            if(!hasOnly(node,{"type","x","y","w","h","bind","style","overlay","visible_when"}))
                return "invalid_node";
            if(node.contains("overlay")){
                if(!node.at("overlay").is_boolean())return "invalid_style";
                layer.overlay=node.at("overlay").get<bool>();
                if(i.role==Role::Surface&&layer.overlay)return "invalid_style";
            }
        }else{
            if(type=="panel")i.role=Role::Panel;
            else if(type=="ellipse")i.role=Role::Ellipse;
            else if(type=="line")i.role=Role::Line;
            else if(type=="text"){
                i.role=Role::Text;
                i.label=token(node,"text");
                if(i.label.empty()||i.label.size()>48||std::any_of(i.label.begin(),i.label.end(),
                    [](unsigned char c){return c<32||c==127;}))return "invalid_text";
                if(node.contains("font")&&!scene::integer(node,"font",12,32,i.font))return "invalid_text";
            }else return "invalid_type";
            if(!hasOnly(node,{"type","x","y","w","h","text","font","style","visible_when"})||
               (i.role!=Role::Text&&(node.contains("text")||node.contains("font"))))return "invalid_node";
        }
        if(node.contains("visible_when")){
            layer.when=token(node,"visible_when");
            if(access!=Access::Bind||i.role==Role::Surface||!catalog.conditions.count(layer.when))
                return "invalid_condition";
        }
        auto kind=i.role==Role::Surface?Kind::Surface:i.role==Role::Button?Kind::Button:
                  i.role==Role::Input?Kind::TextInput:Kind::Panel;
        if(node.contains("style")&&!scene::style(node.at("style"),kind,i.style))return "invalid_style";
        return {};
    }

    std::string check(const Layer& n){
        const auto& i=n.item;
        const bool bound=!i.id.empty()||!n.slots.empty();
        if(!bound)return {};
        for(const auto& a:next.layers){
            if(a.item.id.empty()&&a.slots.empty())continue;
            if((i.role==Role::Surface&&a.overlay)||(n.overlay&&a.item.role==Role::Surface))continue;
            if(!exclusive(catalog,a.when,n.when)&&scene::intersects(a.item.box,i.box)){
                if(diagnostic){
                    const Rect b=a.item.box;
                    (*diagnostic)["conflicts_with"]=paths[size_t(&a-next.layers.data())];
                    (*diagnostic)["conflict_xywh"]={b.x,b.y,b.w,b.h};
                    (*diagnostic)["proposed_xywh"]={i.box.x,i.box.y,i.box.w,i.box.h};
                }
                return "node_overlap";
            }
        }
        auto sizeCheck=[&](int px,int py,const char* code)->std::string{
            auto units=[](int required,int extent,int total){
                return (int64_t(required)*extent+total-1)/total;
            };
            auto minW=units(px,next.grid.width,minimum.width);
            auto minH=units(py,next.grid.height,minimum.height);
            if(i.box.w>=minW&&i.box.h>=minH)return {};
            if(diagnostic)(*diagnostic)["minimum_wh"]={minW,minH};
            return code;
        };
        if(!n.slots.empty()){
            // Reserve space for every independently visible slot. A pair
            // with exclusive predicates consumes at most a single cell.
            int cells=0;
            std::set<Id> states;
            for(const auto& slot:n.slots){
                const auto it=catalog.conditions.find(slot.when);
                if(it==catalog.conditions.end()||!states.count(it->second))++cells;
                states.insert(slot.when);
            }
            const int size=n.compact?32:40;
            return sizeCheck(16+(cells-1)*(size+8)+180,size+16,"control_too_small");
        }
        if(i.role==Role::Surface)
            return sizeCheck(catalog.limits.surfaceWidth,catalog.limits.surfaceHeight,"surface_too_small");
        return sizeCheck(i.role==Role::Input?180:i.style.display=="label"?104:32,32,"control_too_small");
    }
};
} // namespace

std::string expand(const Catalog& c,const Prefab& p,bool compact,Dock dock,Plan& out){
    const auto content=c.port(p.content);
    if(!content||p.slots.empty())return "private_prefab";
    Plan next;
    next.authority=&c;
    next.generation=c.generation;
    next.docked=true;
    next.edge=dock;
    next.emptyAction=p.emptyAction;
    Layer surface;
    surface.item=content->item;
    next.layers.push_back(surface);
    next.layers.push_back(flow(p,compact));
    auto error=validatePorts(c,next);
    if(error.empty())out=std::move(next);
    return error;
}

std::string compile(const Catalog& catalog,Access access,const Json& doc,scene::Viewport minimum,Plan& out,Json* diagnostic){
    if(diagnostic)*diagnostic=nullptr;
    if(minimum.width<=0||minimum.height<=0)return "invalid_geometry";
    if(!doc.is_object()||token(doc,"version")!="0.3")return "invalid_scene";
    if(doc.contains("ref")){
        const auto p=catalog.prefab(token(doc,"ref"));
        if(!p||p->slots.empty()||p->content.empty()||
           !hasOnly(doc,{"version","ref","variant","width","height","background","style"}))
            return "private_prefab";
        if(doc.size()!=3||!doc.contains("variant")){
            if(diagnostic)*diagnostic={{"rule","Full preset keys: version, ref, variant. For mixed scenes use prefab only as a node."}};
            return "invalid_prefab_shape";
        }
        const auto variant=token(doc,"variant");
        if(variant!="normal"&&variant!="compact")return "invalid_variant";
        return expand(catalog,*p,variant=="compact",Dock::Top,out);
    }
    Compiler parser{catalog,access,minimum,{},diagnostic};
    auto& plan=parser.next;
    plan.authority=&catalog;
    plan.generation=catalog.generation;
    if(!doc.contains("nodes")||!hasOnly(doc,{"version","width","height","background","nodes"}))
        return "invalid_scene";
    if(!scene::integer(doc,"width",1,4096,plan.grid.width)||!scene::integer(doc,"height",1,4096,plan.grid.height))
        return "invalid_geometry";
    if(!scene::choice(doc,"background",scene::tones,plan.background))return "invalid_style";
    auto error=parser.parse(doc.at("nodes"),{0,0,plan.grid.width,plan.grid.height},false);
    if(error.empty()){
        if(diagnostic)*diagnostic=nullptr;
        error=validatePorts(catalog,plan);
    }
    if(diagnostic&&error=="invalid_style")
        (*diagnostic)["rule"]="No surface styling. Use style only on buttons, text_input or decorations. Only buttons accept display.";
    if(diagnostic&&error=="invalid_prefab_shape")
        (*diagnostic)["rule"]="Prefab node keys: type, ref, variant, x, y, w, h. Place it outside the surface.";
    if(!error.empty())return error;
    plan.declaration=doc.dump();
    out=std::move(plan);
    return {};
}

bool repairable(const std::string& error){
    return error=="invalid_prefab_shape"||error=="invalid_variant"||error=="invalid_geometry"||
           error=="node_overlap"||error=="invalid_style"||
           error=="surface_too_small"||error=="control_too_small"||error=="invalid_nodes"||
           error=="missing_surface"||error=="duplicate_route"||error=="missing_input"||
           error=="invalid_type"||error=="invalid_binding"||error=="invalid_group"||
           error=="invalid_text"||error=="invalid_condition"||error=="unchanged";
}

std::vector<Item> Plan::project(const Catalog& catalog,int width,int height,const Flags& flags) const {
    std::vector<Item> out;
    if(!validFor(catalog)||width<=0||height<=0)return out;
    const bool vertical=edge==Dock::Left||edge==Dock::Right;
    const bool end=edge==Dock::Right||edge==Dock::Bottom;
    Rect content{0,0,width,height},bar{};
    if(docked){
        if(width<(vertical?512:400)||height<(vertical?320:240))return out;
        const int strip=vertical?216:(layers.back().compact||width<544?48:56);
        if(vertical){
            bar={end?width-strip:0,0,strip,height};
            content={end?0:strip,0,width-strip,height};
        }else{
            bar={0,end?height-strip:0,width,strip};
            content={0,end?0:strip,width,height-strip};
        }
    }
    // Decorations, then content, then input. Reverse hit testing uses this
    // same list, so a transparent corner can pass through to a surface.
    for(int depth=0;depth<3;++depth)for(const auto& layer:layers){
        auto i=layer.item;
        if((!layer.slots.empty()?2:i.id.empty()?0:i.role==Role::Surface?1:2)!=depth||
           !visible(layer.when,flags))continue;
        auto box=docked?content:grid.project(i.box,width,height);
        if(layer.slots.empty()){
            i.box=box;
            out.push_back(std::move(i));
            continue;
        }
        if(docked)box=bar;
        i.box=box;
        out.push_back(i);
        const int size=layer.compact||(width<544&&!vertical)?32:40;
        int cells=0;
        for(const auto& slot:layer.slots)if(visible(slot.when,flags))++cells;
        const int stretch=box.w-16-(cells-1)*(size+8);
        int x=box.x+8,y=vertical?box.y+8:box.cy()-size/2;
        for(const auto& slot:layer.slots){
            if(!visible(slot.when,flags))continue;
            const auto port=catalog.port(slot.id);
            if(!port)return {};
            auto part=port->item;
            part.skin=Skin::Classic;
            part.vertical=vertical;
            int span=vertical?box.w-16:slot.id==layer.stretch?stretch:size;
            part.box={x,y,span,size};
            out.push_back(std::move(part));
            if(vertical)y+=size+8;else x+=span+8;
        }
    }
    if(!emptyAction.empty()&&flags.count("empty")){
        const auto port=catalog.port(emptyAction);
        if(!port)return {};
        auto button=port->item;
        button.skin=Skin::Classic;
        button.box={content.cx()-88,content.cy()+44,176,40};
        out.push_back(std::move(button));
    }
    return out;
}
} // namespace canvas::native
