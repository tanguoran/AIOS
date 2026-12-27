#pragma once
#include "composition.hpp"
#include "desktop_client.hpp"
#include "protocol_scenes.hpp"
#include "workspace.hpp"

namespace canvas::desktop {
using Json=nlohmann::json;
using std::string;
using cp::Node;
namespace comp=cp::composition;

// Save the resolved representation, not the model's requests. A template
// may no longer exist at boot. No tool call or input is replayed.
inline Json graphic(const cp::Mark& m){
    Json out={{"type",m.type},{"opacity",m.opacity},{"pivot",{m.px,m.py}},{"rotation",m.rotation}};
    if(!m.key.empty())out["key"]=m.key;
    bool line=m.type=="line",circle=m.type=="circle",rect=m.type=="rect";
    out[circle?"cx":line?"x1":"x"]=m.x;
    out[circle?"cy":line?"y1":"y"]=m.y;
    if(!line)out["fill"]=m.fill;
    if(line||circle||rect){
        out["stroke"]=m.stroke;
        out["width"]=m.width;
    }
    if(line){out["x2"]=m.x2;out["y2"]=m.y2;}
    if(circle||m.type=="point")out["r"]=m.r;
    if(rect){out["w"]=m.w;out["h"]=m.h;out["radius"]=m.radius;}
    if(m.type=="text"){out["text"]=m.text;out["size"]=m.size;out["align"]=m.align;}
    return out;
}
inline Json encode(const Node& n){
    const auto b=n.box;
    Json out={{"type",n.type},{"box",{b.x,b.y,b.w,b.h}},{"pad",n.pad},{"gap",n.gap},
              {"visible",n.visible},{"internal",n.internal},{"title",n.publicTitle}};
    if(!n.name.empty())out["name"]=n.name;
    if(!n.text.empty())out["text"]=n.text;
    if(!n.style.empty())out["style"]=n.style;
    if(!n.prefab.empty())out["prefab"]=n.prefab;
    for(const auto& m:n.marks)out["marks"].push_back(graphic(m));
    if(n.type=="slider")out["range"]={n.minimum,n.maximum,n.step};
    for(const auto& [key,s]:n.state)out["state"][key]={s.boolean,s.initial,s.value};
    if(!n.bindings.empty())out["bindings"]=n.bindings;
    if(!n.eventTarget.empty())out["local"]={n.eventTarget,n.eventMap};
    for(const auto& child:n.children)out["children"].push_back(encode(child));
    return out;
}
inline Json capture(const demo::Workbench& s){
    auto items=Json::array();
    for(auto& n:s.view.root.children){
        auto has=[&](const auto& set){return std::find(set.begin(),set.end(),n.id)!=set.end();};
        items.push_back({{"node",encode(n)},{"manual",s.runtime.manual(n.id)},{"pin",n.pinned},
                         {"ai",has(s.aiRoots)},{"adaptive",has(s.adaptedRoots)},
                         {"size",{n.bounds.w,n.bounds.h}}});
    }
    return items;
}
inline bool ints(const Json& list,size_t count,int low,int high){
    if(!list.is_array()||list.size()!=count)return false;
    for(const auto& v:list)
        if(!v.is_number_integer()||v<low||v>high)return false;
    return true;
}
inline bool flags(const Json& obj,std::initializer_list<const char*> keys){
    for(auto k:keys)if(!obj.contains(k)||!obj.at(k).is_boolean())return false;
    return true;
}
struct Reader {
    unsigned serial=0,nodes=0;
    // Runtime-local names are freshly scoped. An old "1:1.x" and the first
    // new model turn's "1:1.x" must not share a slider or toggle.
    bool read(const Json& j,Node& n,comp::Names names={},unsigned depth=1,string builtin={}){
        if(!j.is_object()||depth>16||++nodes>512||
           !flags(j,{"visible","internal","title"})||!j.contains("box")||
           !ints(j.at("box"),4,-65536,65536))return false;
        ++serial;
        for(auto key:{"pad","gap"})
            if(!j.contains(key)||!j.at(key).is_number_integer()||j.at(key)<0||j.at(key)>65536)return false;
        const auto& b=j.at("box");
        n.box={b[0].get<int>(),b[1].get<int>(),b[2].get<int>(),b[3].get<int>()};
        n.pad=j.at("pad").get<int>();n.gap=j.at("gap").get<int>();
        n.visible=j.at("visible").get<bool>();n.internal=j.at("internal").get<bool>();
        n.publicTitle=j.at("title").get<bool>();
        n.name=comp::str(j,"name");n.type=comp::str(j,"type");n.text=comp::str(j,"text");
        n.style=comp::str(j,"style");n.prefab=comp::str(j,"prefab");
        if(n.name.size()>128||n.prefab.size()>128||!aios::valid_text(n.prefab)||n.text.size()>65536)return false;
        // Only the fixed legacy local controls can have application ports.
        // Arbitrary action/data strings are never serialized or imported.
        if(depth==1&&(n.name=="clock"||n.name=="explorer"))builtin=n.name;
        if(builtin=="clock"){
            if(n.name=="time"&&n.type=="text")n.data="time.jst";
            if(n.name=="alarm"&&n.type=="switch"){n.data="alarm.workday";n.action="alarm";}
            if(n.name=="settings"&&n.type=="button")n.action="settings";
        }
        if(builtin=="explorer"&&n.type=="button"){
            if(n.name=="explorerClose")n.action="closeExplorer";
            for(int i=0;i<4;++i)if(n.name=="explorerTab"+std::to_string(i))n.action="browse"+std::to_string(i);
        }
        if(j.contains("marks")&&!comp::graphics(j.at("marks"),n))return false;
        if(n.type=="slider"){
            if(!j.contains("range"))return false;
            const auto& r=j.at("range");
            if(!r.is_array()||r.size()!=3||!comp::scalar(r[0],n.minimum,-10000,10000)||
               !comp::scalar(r[1],n.maximum,-10000,10000)||
               !comp::scalar(r[2],n.step,.001,10000)||n.step>n.maximum-n.minimum)return false;
        }
        if(j.contains("state")){
            const auto& table=j.at("state");
            if(!table.is_object()||table.size()>16)return false;
            for(auto& [key,a]:table.items()){
                const auto dot=key.find('.');
                if(dot==string::npos||key.size()>64||!comp::name(key.substr(dot+1))||
                   !a.is_array()||a.size()!=3||!a[0].is_boolean())return false;
                auto alias="r"+std::to_string(serial)+key.substr(dot);
                if(!names.emplace(key,alias).second||n.state.count(alias))return false;
                auto& slot=n.state[alias];
                slot.boolean=a[0].get<bool>();
                if(!comp::scalar(a[1],slot.initial,-10000,10000)||
                   !comp::scalar(a[2],slot.value,-10000,10000))return false;
                if(slot.boolean&&((slot.initial!=0&&slot.initial!=1)||(slot.value!=0&&slot.value!=1)))return false;
            }
        }
        if(j.contains("bindings")){
            const auto& links=j.at("bindings");
            if(!links.is_object()||links.size()>258)return false;
            for(const auto& [port,value]:links.items()){
                if(port.size()>44||!aios::valid_text(port)||!value.is_string())return false;
                auto source=value.get<string>();
                if(names.count(source))source=names.at(source);
                else if(source!="timeA.hms"&&source!="timeA.hour"&&source!="timeA.minute"&&
                        source!="timeA.second")return false;
                n.bindings.emplace(port,source);
            }
        }
        if(j.contains("local")){
            const auto& ev=j.at("local");
            if(!ev.is_array()||ev.size()!=2||!ev[0].is_string()||!ev[1].is_string())return false;
            auto target=ev[0].get<string>();
            if(!names.count(target))return false;
            n.eventTarget=names.at(target);
            n.eventMap=ev[1].get<string>();
        }
        if(j.contains("children")){
            const auto& children=j.at("children");
            if(!children.is_array()||children.size()>512)return false;
            for(auto& child:children)if(!read(child,n.children.emplace_back(),names,depth+1,builtin))return false;
        }
        return true;
    }
};

// Clamp a translated root to the usable area. When a change in aspect ratio
// makes a whole axis too large, fit the layout, keeping fill/auto semantics.
inline void fit(Node& n,double sx,double sy){
    auto scaled=[](int value,double s){return value>0?std::max(1,int(std::floor(value*s))):value;};
    auto& b=n.box;
    b.x=int(std::floor(b.x*sx));b.y=int(std::floor(b.y*sy));
    b.w=scaled(b.w,sx);b.h=scaled(b.h,sy);
    n.pad=int(std::floor(n.pad*std::min(sx,sy)));
    n.gap=int(std::floor(n.gap*(n.type=="row"?sx:sy)));
    for(auto& child:n.children)fit(child,sx,sy);
}
inline size_t restore(demo::Workbench& s,const Json& items){
    if(!items.is_array()||items.size()>s.runtime.discover().maxNodes)return 0;
    const auto area=workspace::usable(s.runtime.discover().area);
    std::vector<Node> roots;
    std::vector<size_t> indices;
    for(size_t i=0;i<items.size();++i){
        const auto& item=items[i];
        if(!flags(item,{"manual","pin","ai","adaptive"})||!item.contains("node")||
           !item.contains("size")||!ints(item.at("size"),2,0,65536))continue;
        Node n;
        Reader reader;
        reader.serial=unsigned(i)*1024;
        if(!reader.read(item.at("node"),n))continue;
        auto& size=item.at("size");
        const int w=std::max(n.box.w,size[0].get<int>()),h=std::max(n.box.h,size[1].get<int>());
        const int x=n.box.x,y=n.box.y;
        if(w>area.w||h>area.h)fit(n,std::min(1.,double(area.w)/std::max(1,w)),
                                         std::min(1.,double(area.h)/std::max(1,h)));
        n.box.x=std::clamp(x,area.x,area.x+std::max(0,area.w-w));
        n.box.y=std::clamp(y,area.y,area.y+std::max(0,area.h-h));
        n.pinned=item.at("pin").get<bool>();
        indices.push_back(i);
        roots.push_back(std::move(n));
    }
    const auto ids=s.runtime.restore(std::move(roots));
    size_t count=0;
    for(size_t i=0;i<ids.size();++i)if(auto id=ids[i]){
        const auto& item=items[indices[i]];
        if(item.at("manual")==true)s.runtime.markManual(id);
        if(item.at("ai")==true)s.aiRoots.push_back(id);
        if(item.at("adaptive")==true)s.adaptedRoots.push_back(id);
        ++count;
    }
    s.restored();
    return count;
}

class Native {
    DesktopSlot slot{"native"};
    cp::Id revision=0,interaction=0;
    bool enabled=false;
public:
    void open(demo::Workbench& s){
        auto items=slot.open();
        auto loaded=restore(s,items);
        if(!items.empty())std::fprintf(stderr,"DESKTOP native restored=%zu skipped=%zu\n",loaded,items.size()-loaded);
        revision=s.view.revision;
        interaction=s.interactionSerial;
        enabled=true;
    }
    void presented(const demo::Workbench& s){
        if(!enabled||s.runtime.captured()||
           (revision==s.view.revision&&interaction==s.interactionSerial))return;
        if(!slot.save(capture(s))){
            std::fprintf(stderr,"DESKTOP native write_failed\n");
            return;
        }
        revision=s.view.revision;
        interaction=s.interactionSerial;
    }
};
} // namespace canvas::desktop
