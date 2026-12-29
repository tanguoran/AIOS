#pragma once
// Versioned local display records. The authenticated Canvas runtime is the
// only client. No path, executable, session grant or object write is accepted.
#include <nlohmann/json.hpp>
#include <string_view>
#include "linux_catalog.h"

namespace aios::desktop {
using Json=nlohmann::json;
inline constexpr size_t chunk=40*1024, limit=4*1024*1024;
inline Json decode(std::string_view data,bool web){
    if(data.empty()||data.size()>limit)return nullptr;
    // On the line protocol every non-ASCII character is JSON-escaped. Bound
    // nesting before parsing a record from an older or damaged volume.
    unsigned depth=0;
    bool quote=false,escape=false;
    for(unsigned char c:data){
        if(c<32||c>126)return nullptr;
        if(escape){escape=false;continue;}
        if(quote&&c=='\\'){escape=true;continue;}
        if(c=='"'){quote=!quote;continue;}
        if(quote)continue;
        if((c=='{'||c=='[')&&++depth>48)return nullptr;
        if(c=='}'||c==']'){if(!depth)return nullptr;--depth;}
    }
    if(depth||quote)return nullptr;
    auto doc=Json::parse(data,nullptr,false);
    if(!doc.is_object()||doc.size()!=2||!doc.contains("v")||doc.at("v")!=1||
       !doc.contains("items")||!doc.at("items").is_array()||
       doc.at("items").size()>(web?10u:512u))return nullptr;
    return doc;
}
// The conversation is never part of a desktop checkpoint. Reject unknown
// fields on read as well as write, even when loading an older object disk.
inline constexpr int answerMinWidth=48,answerMinHeight=34;
inline bool answerValid(const Json& doc){
    if(!doc.is_object()||!doc.contains("items")||!doc.at("items").is_array()||
       doc.at("items").size()!=1)return false;
    const auto& item=doc.at("items")[0];
    if(!item.is_object()||item.size()!=5||!item.contains("auto")||!item.at("auto").is_boolean())return false;
    for(const auto* k:{"x","y","w","h"})
        if(!item.contains(k)||!item.at(k).is_number_integer()||item.at(k)<0||item.at(k)>16384)return false;
    return item.at("y")>=6&&item.at("w")>=answerMinWidth&&item.at("h")>=answerMinHeight;
}
// Dock preferences are data only. Never persist arbitrary executable names,
// window handles, account names, titles or activation requests.
inline bool dockValid(const Json& doc){
    if(!doc.is_object()||!doc.contains("items")||!doc.at("items").is_array()||
       doc.at("items").size()!=1)return false;
    const auto& item=doc.at("items")[0];
    if(!item.is_object()||item.size()!=2||!item.contains("pins")||!item.at("pins").is_array()||
       item.at("pins").size()>1+GUI_COUNT||!item.contains("auto")||!item.at("auto").is_boolean())return false;
    unsigned used=0;
    for(auto& a:item.at("pins")){
        unsigned bit=a=="orbit"?1:0;
        for(unsigned i=0;i<GUI_COUNT;++i)if(a==gui_apps[i].key)bit=2u<<i;
        if(!bit||(used&bit))return false;
        used|=bit;
    }
    return true;
}
} // namespace aios::desktop
