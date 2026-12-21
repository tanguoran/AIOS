#pragma once
// Compile declarative bindings to instance-scoped names. Nothing here evaluates code.
#include "protocol.hpp"
#include "text.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <set>
#include <string_view>

namespace cp::composition {
using Json=nlohmann::json;
using Names=std::map<string,string>;
inline const Json colors={"ink","muted","paper","accent","red","green","blue","orange","white","black","none"};
inline const Json features={"graphics","controls","bindings","local_events","prefab","transient_defs"};
inline const Json types={"column","row","window","group","text","title","label","rule",
                         "graphic","button","switch","slider","prefab"};
inline const Json operations={"create","patch","move","remove","bind","unbind"};

inline bool member(const Json& set,const string& key){
    return std::find(set.begin(),set.end(),key)!=set.end();
}
inline bool keys(const Json& obj,std::initializer_list<std::string_view> fields){
    if(!obj.is_object())return false;
    for(auto it=obj.begin();it!=obj.end();++it)
        if(std::find(fields.begin(),fields.end(),it.key())==fields.end())return false;
    return true;
}
inline bool name(const string& k){
    return !k.empty()&&k.size()<=24&&
        k.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==string::npos;
}
inline string str(const Json& obj,const char* k,const string& def={}){
    auto i=obj.find(k);
    if(i==obj.end())return def;
    return i->is_string()?i->get<string>():string{};
}
inline bool scalar(const Json& j,double& v,double low=-320,double high=320){
    if(!j.is_number())return false;
    v=j.get<double>();
    return std::isfinite(v)&&v>=low&&v<=high;
}
inline bool real(const Json& j,const char* k,double& v,double low=-320,double high=320,bool optional=false){
    auto i=j.find(k);
    return i==j.end()?optional:scalar(*i,v,low,high);
}
inline bool mark(const Json& j,Mark& m){
    m.type=str(j,"type");m.key=str(j,"key");
    const bool point=m.type=="point",circle=m.type=="circle",line=m.type=="line",
               rect=m.type=="rect",text=m.type=="text";
    if(!(point||circle||line||rect||text)||(j.contains("key")&&!name(m.key)))return false;
    for(auto it=j.begin();it!=j.end();++it){
        auto& k=it.key();
        if(k=="key"||k=="type"||k=="opacity"||k=="pivot"||k=="rotation"||
           (k=="fill"&&!line)||((k=="stroke"||k=="width")&&(line||circle||rect))||
           ((k=="x"||k=="y")&&(rect||point||text))||
           ((k=="cx"||k=="cy")&&circle)||(k=="r"&&(circle||point))||
           ((k=="x1"||k=="y1"||k=="x2"||k=="y2")&&line)||
           ((k=="radius"||k=="w"||k=="h")&&rect)||
           ((k=="text"||k=="align"||k=="size")&&text))continue;
        return false;
    }
    m.fill=str(j,"fill",line||j.contains("stroke")?"none":"ink");
    m.stroke=str(j,"stroke",line?"ink":"none");
    if(!member(colors,m.fill)||!member(colors,m.stroke)||(m.fill=="none"&&m.stroke=="none")||
       !real(j,"opacity",m.opacity,0,1,true)||!real(j,"width",m.width,.04,16,true)||
       !real(j,"rotation",m.rotation,-36000,36000,true))return false;
    if(!real(j,circle?"cx":line?"x1":"x",m.x)||!real(j,circle?"cy":line?"y1":"y",m.y))return false;
    m.px=m.x;m.py=m.y;
    if(j.contains("pivot")){
        auto& p=j.at("pivot");
        if(!p.is_array()||p.size()!=2||!scalar(p[0],m.px)||!scalar(p[1],m.py))return false;
    }
    if(point||circle)return real(j,"r",m.r,.04,160);
    if(line)return real(j,"x2",m.x2)&&real(j,"y2",m.y2)&&(m.x!=m.x2||m.y!=m.y2);
    if(rect)return real(j,"w",m.w,.04,320)&&real(j,"h",m.h,.04,320)&&
               real(j,"radius",m.radius,0,std::min(m.w,m.h)*.5,true);
    m.align=str(j,"align","left");m.text=str(j,"text");
    return !m.text.empty()&&m.text.size()<=160&&aios::valid_text(m.text)&&
           (m.align=="left"||m.align=="right"||m.align=="center")&&real(j,"size",m.size,.5,12,true);
}
inline bool graphics(const Json& marks,Node& n){
    if(!marks.is_array()||marks.empty()||marks.size()>128)return false;
    std::set<string> seen;
    for(auto& j:marks){
        auto& m=n.marks.emplace_back();
        if(!mark(j,m)||(!m.key.empty()&&!seen.insert(m.key).second))return false;
    }
    return true;
}
inline bool state(const Json& j,Node& n,const string& scope,Names& names){
    if(!j.is_object()||j.empty()||j.size()>16)return false;
    for(auto it=j.begin();it!=j.end();++it){
        if(!name(it.key()))return false;
        auto key=scope+"."+it.key();
        auto& slot=n.state[key];
        slot.boolean=it->is_boolean();
        if(slot.boolean)slot.initial=it->get<bool>();
        else if(!scalar(*it,slot.initial,-10000,10000))return false;
        slot.value=slot.initial;
        names[it.key()]=key;
    }
    return true;
}
inline bool bind(const string& port,const Json& source,const Names& names,Node& n){
    if(!source.is_string()||port.size()>44||!aios::valid_text(port))return false;
    auto src=source.get<string>();
    if(src.rfind("state.",0)==0){
        auto entry=names.find(src.substr(6));
        if(entry==names.end())return false;
        src=entry->second;
    }else if(src!="timeA.hour"&&src!="timeA.minute"&&src!="timeA.second"&&src!="timeA.hms")return false;
    n.bindings[port]=src;
    return true;
}
inline const char* eventName(const string& type){
    return type=="button"?"activate":type=="switch"?"changeRequested":type=="slider"?"commitRequested":"";
}
inline bool event(const string& key,const Json& spec,const Names& names,Node& n){
    if(key.empty()||key!=eventName(n.type)||!keys(spec,{"route","target","map"})||
       str(spec,"route")!="local")return false;
    auto slot=names.find(str(spec,"target"));
    if(slot==names.end())return false;
    n.eventTarget=slot->second;
    n.eventMap=str(spec,"map",n.type=="button"?"toggle":"value");
    return !n.eventMap.empty();
}
inline bool compile(const Json& src,Node& n,const Names& names){
    bool button=n.type=="button",slider=n.type=="slider",control=button||slider||n.type=="switch";
    if(src.contains("bindings")){
        const auto& in=src.at("bindings");
        if(!in.is_object()||in.size()>258)return false;
        for(auto i=in.begin();i!=in.end();++i)if(!bind(i.key(),*i,names,n))return false;
    }
    if(slider){
        if(!real(src,"min",n.minimum,-10000,10000)||!real(src,"max",n.maximum,-10000,10000)||
           !real(src,"step",n.step,.001,10000)||n.maximum<=n.minimum||n.step>n.maximum-n.minimum)return false;
    }else if(src.contains("min")||src.contains("max")||src.contains("step"))return false;
    if(n.type=="graphic"){
        if(n.box.w<=0||n.box.h<=0||!src.contains("marks")||!graphics(src.at("marks"),n))return false;
    }else if(src.contains("marks"))return false;
    if(control){
        auto events=src.find("events");
        if(n.text.empty()||events==src.end()||!events->is_object()||events->size()!=1||
           !event(events->begin().key(),*events->begin(),names,n))return false;
    }else if(src.contains("events"))return false;
    return true;
}
} // namespace cp::composition
