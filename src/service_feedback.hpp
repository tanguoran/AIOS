#pragma once
#include "personal_data.hpp"

namespace aios::personal {
// Derive the only mutable slot from the Core's refusal. All other values,
// the target, the operation and the full batch order must compare equal.
// This shape lives only in the in-flight agent turn, never on disk.
inline Json correctionScope(Json args,const Json& refusal){
    if(!args.is_object()||!args.contains("action")||!args.at("action").is_string()||
       !refusal.is_object()||refusal.value("status","")!="rejected")return nullptr;
    const auto action=args.at("action").get<string>();
    const auto issue=refusal.value("error","");
    Json* row=&args;
    string kind;
    if(action=="create"||action=="add"){
        if(args.contains("data")){
            auto& data=args.at("data");
            const int index=refusal.value("field_index",-1);
            if(!data.is_array()||index<0||size_t(index)>=data.size())return nullptr;
            row=&data.at(index);
        }
        if(!row->is_object()||!row->contains("kind")||!row->at("kind").is_string())return nullptr;
        kind=row->at("kind").get<string>();
    }else if(action=="timer.set"||action=="reminder.set"||action=="check.set"||
             action=="alarm.set"||action=="reminder.update"||action=="alarm.update"||
             action=="event.update"||action=="contact.update")
        kind=action.substr(0,action.find('.'));
    else return nullptr;
    if(!row->contains("value"))return nullptr;
    if(issue=="unexpected_edit_fields"&&action!="create"&&action!="add"){
        // Removing extraneous keys cannot change any part of the edit.
        return {{"action",action},{"object_ref",args.value("object_ref",Json(nullptr))},
                {"field",args.value("field",Json(nullptr))},{"value",row->at("value")}};
    }
    auto& value=row->at("value");
    if((issue=="invalid_seconds"&&kind=="timer")||(issue=="invalid_running"&&kind=="stopwatch")||
       (issue=="invalid_value"&&(kind=="counter"||action=="check.set"||
        action=="reminder.set"||action=="alarm.set"))){
        value=nullptr;
        return args;
    }
    if(!value.is_object())return nullptr;
    const char* slot=nullptr;
    if(kind=="contact"&&issue=="invalid_birthday")slot="birthday";
    if(kind=="journal"&&issue=="invalid_date")slot="date";
    if(scheduled(kind)){
        if(issue=="invalid_start")slot=kind=="event"?"start":"at";
        if(issue=="invalid_end")slot="end";
        if(issue=="invalid_zone")slot="zone";
        if(issue=="invalid_repeat")slot="repeat";
        if(issue=="invalid_until")slot="until";
        if(issue=="invalid_lead")slot="lead_minutes";
        if(issue=="invalid_value")slot=kind=="event"?"all_day":kind=="alarm"?"enabled":"done";
    }
    if(!slot||!value.contains(slot))return nullptr;
    value.at(slot)=nullptr;
    return args;
}
// A rejected UI batch may be redrawn. It is not authority to silently
// rewrite the record going into another card, or to add a service write
// to a previously independent illustration.
inline bool sameWebData(const Json& before,const Json& after,const Json& refusal){
    if(before.is_null()||before==after)return true;
    if(!before.is_array()||!after.is_array()||before.size()!=after.size()||
       !refusal.is_object()||refusal.value("status","")!="rejected")return false;
    const auto index=refusal.value("op_index",before.size());
    for(size_t i=0;i<before.size();++i){
        if(before[i]==after[i])continue;
        if(i!=index)return false;
        const auto error=refusal.value("error","");
        // A real persistent control with missing initial data can request
        // exactly those fields. Core rechecks the binding set on install.
        if(before[i].is_null()&&error=="invalid_data"&&refusal.contains("binding_ids")&&
           !refusal.at("binding_ids").empty()&&after[i].is_object()&&after[i].contains("data")){
            auto ids=Json::array();
            for(const auto& item:after[i].at("data")){
                if(!item.is_object()||!item.contains("kind")||!item.contains("id"))return false;
                ids.push_back({item.at("kind"),item.at("id")});
            }
            auto pinned=refusal.at("binding_ids");
            std::sort(ids.begin(),ids.end());std::sort(pinned.begin(),pinned.end());
            if(ids==pinned)continue;
            return false;
        }
        if(!before[i].is_object()||!after[i].is_object())return false;
        if(error=="invalid_title"&&before[i].at("data")==after[i].at("data"))continue;
        auto pinned=correctionScope(before[i],refusal);
        if(pinned.is_null()||correctionScope(after[i],refusal)!=pinned)return false;
    }
    return true;
}
inline void explainTimeIssue(Json& reply){
    const auto issue=reply.value("error","");
    if(issue=="ambiguous_time")
        reply["next"]="Two instants match. Ask which occurrence the user intends before choosing fold earlier or later.";
    if(issue=="nonexistent_time")
        reply["next"]="The specified local time does not exist. Ask for a valid time. Do not silently move it.";
}
} // namespace aios::personal
