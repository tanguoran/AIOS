#pragma once

#include "viewport_scene.hpp"
#include <nlohmann/json.hpp>

namespace canvas::scene {
inline bool integer(const nlohmann::json& item, const char* key, int min, int max, int& out) {
    const auto it = item.find(key);
    if (it == item.end() || !it->is_number_integer()) return false;
    // Check the complete JSON integer before narrowing it or adding extents.
    if (!it->is_number_unsigned() && it->get<int64_t>() < 0) return false;
    const auto value = it->get<uint64_t>();
    if (value < uint64_t(min) || value > uint64_t(max)) return false;
    out = int(value);
    return true;
}

using Json=nlohmann::json;
inline const Json tones={"neutral","blue","teal","amber","rose","ink"};
inline const Json shapes={"soft","round","square"};
inline const Json variants={"filled","outline"};
inline const Json displays={"icon","label"};

inline bool choice(const Json& obj,const char* key,const Json& options,std::string& value){
    auto it=obj.find(key);
    if(it==obj.end())return true;
    if(!it->is_string()||std::find(options.begin(),options.end(),*it)==options.end())return false;
    value=it->get<std::string>();
    return true;
}

inline bool style(const Json& s,Kind kind,Style& value){
    if(!s.is_object()||kind==Kind::Surface)return false;
    for(auto it=s.begin();it!=s.end();++it){
        const auto& k=it.key();
        if(k!="tone"&&k!="shape"&&k!="variant"&&!(k=="display"&&kind==Kind::Button))return false;
    }
    return choice(s,"tone",tones,value.tone)&&choice(s,"shape",shapes,value.shape)&&
           choice(s,"variant",variants,value.variant)&&choice(s,"display",displays,value.display);
}

struct Scene {
    Viewport viewport;
    std::string background="neutral";
    std::vector<Node> nodes;
};

inline Json parameters(const Json& ports,size_t maxItems){
    auto option=[](const Json& values){return Json{{"type","string"},{"enum",values}};};
    const Json styleSchema={{"type","object"},{"additionalProperties",false},{"properties",{
        {"tone",option(tones)},{"shape",option(shapes)},{"variant",option(variants)},{"display",option(displays)}
    }}};
    Json props={{"type",option({"surface","text_input","button","panel"})},
                {"bind",option(ports)},{"style",styleSchema}};
    for(auto key:{"x","y","w","h"})
        props[key]={{"type","integer"},{"minimum",key[0]=='x'||key[0]=='y'?0:1},{"maximum",4096}};
    Json node={{"type","object"},{"required",{"type","x","y","w","h"}},
               {"additionalProperties",false},{"properties",std::move(props)}};
    const Json extent={{"type","integer"},{"minimum",1},{"maximum",4096}};
    return {{"type","object"},{"required",{"version"}},{"additionalProperties",false},{"properties",{
        {"version",option({"0.3"})},{"width",extent},{"height",extent},{"background",option(tones)},
        {"nodes",{{"type","array"},{"minItems",1},{"maxItems",maxItems},{"items",std::move(node)}}}
    }}};
}

// Validate a new scene away from the displayed one. Never resolve action
// names, grant credentials or handle application data in geometry code.
inline std::string compileViewport(const Json& decl,Limits limits,Scene& result){
    Scene next;
    auto& v=next.viewport;
    if(!decl.is_object()||!decl.contains("version")||decl.at("version")!="0.3"||
       !decl.contains("nodes")||decl.size()!=4+decl.count("background")||
       !integer(decl,"width",1,4096,v.width)||!integer(decl,"height",1,4096,v.height))
        return "invalid_scene";
    if(!choice(decl,"background",tones,next.background))return "invalid_style";
    const auto& items=decl.at("nodes");
    if(!items.is_array()||items.empty()||items.size()>limits.nodes)return "invalid_nodes";
    for(const auto& item:items){
        if(!item.is_object()||!item.contains("type"))return "invalid_node";
        Node n{};
        const auto& type=item.at("type");
        if(type=="surface")n.kind=Kind::Surface;
        else if(type=="text_input")n.kind=Kind::TextInput;
        else if(type=="button")n.kind=Kind::Button;
        else if(type=="panel")n.kind=Kind::Panel;
        else return "invalid_type";
        const bool panel=n.kind==Kind::Panel;
        if(!panel){
            if(!item.contains("bind")||!item.at("bind").is_string())return "invalid_binding";
            n.binding=item.at("bind").get<std::string>();
            if(n.binding.empty()||n.binding.size()>64)return "invalid_binding";
        }
        if(item.size()!=(panel?5u:6u)+item.count("style"))return "invalid_node";
        if(item.contains("style")&&!style(item.at("style"),n.kind,n.style))return "invalid_style";
        auto& b=n.box;
        if(!integer(item,"x",0,v.width,b.x)||!integer(item,"y",0,v.height,b.y)||
           !integer(item,"w",1,v.width-b.x,b.w)||!integer(item,"h",1,v.height-b.y,b.h))
            return "invalid_geometry";
        if(!panel)for(const auto& prior:next.nodes)
            if(prior.kind!=Kind::Panel&&intersects(prior.box,b))return "node_overlap";
        next.nodes.push_back(std::move(n));
    }
    result=std::move(next);
    return {};
}

// Require usable hit regions even in the smallest supported host window.
// The provider specifies its buffer minimum. Controls share system minima.
inline std::string validateProjection(const Scene& scene,Limits limits,int width,int height){
    for(const auto& n:scene.nodes){
        // Floor each span independently. Rounded edges can shrink by one
        // pixel even when the host grows between two adjacent widths.
        const auto& v=scene.viewport;
        if(v.width<=0||v.height<=0)return "invalid_geometry";
        auto fits=[&](int w,int h){
            return int64_t(n.box.w)*width>=int64_t(w)*v.width&&
                   int64_t(n.box.h)*height>=int64_t(h)*v.height;
        };
        if(n.kind==Kind::Panel)continue;
        if(n.kind==Kind::Surface){
            if(!fits(limits.surfaceWidth,limits.surfaceHeight))return "surface_too_small";
        }else{
            int minW=n.kind==Kind::TextInput?180:n.style.display=="label"?104:32;
            if(!fits(minW,32))return "control_too_small";
        }
    }
    return {};
}
} // namespace canvas::scene
