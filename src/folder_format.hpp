#pragma once
// Local desktop wire format. It has no path, file contents, click handlers,
// grants, model-visible tokens, cursors, selection or uncommitted editor text.
#include "desktop_format.hpp"
#include "text.hpp"

namespace aios::desktop {
constexpr size_t folderLimit=32*1024;
inline bool foldersValid(const Json& doc){
    if(!doc.is_object()||!doc.contains("items")||!doc.at("items").is_array()||
       doc.at("items").size()>8)return false;
    auto bounded=[](const Json& j,int lo,int hi){
        return j.is_number_integer()&&j>=lo&&j<=hi;
    };
    for(const auto& row:doc.at("items")){
        if(!row.is_object()||row.size()!=16)return false;
        for(auto key:{"root","dir","anchor"}){
            if(!row.contains(key)||!row.at(key).is_string())return false;
            const auto& value=row.at(key).get_ref<const std::string&>();
            if(value.empty()&&std::string_view(key)=="anchor")continue;
            if(value.size()!=32||value.find_first_not_of("0123456789abcdef")!=value.npos)return false;
        }
        for(auto key:{"max","min","icons","tree","deep","desc","fav"})
            if(!row.contains(key)||!row.at(key).is_boolean())return false;
        if(!row.contains("rect")||!row.contains("type")||!row.contains("sort")||
           !row.contains("when")||!row.contains("size")||!row.contains("query"))return false;
        const auto& rect=row.at("rect");
        if(!rect.is_array()||rect.size()!=4||!bounded(rect[0],0,16384)||!bounded(rect[1],6,16384)||
           !bounded(rect[2],60,16384)||!bounded(rect[3],48,16384)||
           !bounded(row.at("type"),0,9)||!bounded(row.at("sort"),0,3)||
           !bounded(row.at("when"),0,3)||!bounded(row.at("size"),0,3)||
           (row.at("type")==1&&row.at("size")!=0))return false;
        const auto& query=row.at("query");
        if(!query.is_array()||query.size()!=2)return false;
        for(int i=0;i<2;++i){
            if(!query[i].is_string())return false;
            const auto& field=query[i].get_ref<const std::string&>();
            if(field.size()>(i?40u:160u)||!valid_text(field))return false;
        }
    }
    return true;
}
} // namespace aios::desktop
