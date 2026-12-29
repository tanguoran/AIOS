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
    if((issue=="invalid_drawing"&&kind=="drawing")||(issue=="invalid_seconds"&&kind=="timer")||(issue=="invalid_running"&&kind=="stopwatch")||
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
// The proposed write is pinned before rendering. An invalid envelope can
// still be repaired without giving the model a second choice of payload.
inline bool sameWebShape(const Json& old,const Json& next,const Json& refusal){
    if(old.value("action","")!="create"||!old.contains("data")||!next.contains("data"))return false;
    auto pinned=old;
    auto& rows=pinned.at("data");
    const auto& out=next.at("data");
    if(!out.is_array())return false;
    if(rows.is_object()){
        // A singleton field submitted without the required array.
        if(!rows.contains("kind")||!rows.contains("id"))return false;
        rows=Json::array({rows});
        return pinned==next;
    }
    size_t n=refusal.value("field_index",rows.size());
    if(!rows.is_array()||rows.size()!=out.size()||n>=rows.size())return false;
    auto& row=rows[n];
    if(!row.is_object()||!row.contains("id")||!row.contains("kind")||
       !row.at("id").is_string()||!row.at("kind").is_string()||!out[n].is_object())return false;
    // No changes to the field's identity, siblings, saved order or valid
    // values. Only a missing value, an invalid check flag or surplus keys
    // in the diagnosed row can be fixed. Decode the result again as usual.
    if(!row.contains("value")){
        if(row.size()!=2||!out[n].contains("value"))return false;
        row["value"]=out[n].at("value");
    }
    const bool check=row.at("kind")=="check";
    for(auto it=row.begin();it!=row.end();){
        if(it.key()=="id"||it.key()=="kind"||it.key()=="value"||(check&&it.key()=="checked"))++it;
        else it=row.erase(it);
    }
    if(check&&row.contains("checked")&&!row.at("checked").is_boolean()){
        if(out[n].contains("checked")&&out[n].at("checked").is_boolean())row["checked"]=out[n].at("checked");
        else row.erase("checked");
    }
    return pinned==next;
}
inline bool matchesMissingBindings(const Json& next,const Json& refusal,size_t i){
    if(!next.is_object()||next.value("action","")!="create"||!next.contains("data")||
       !next.at("data").is_array())return false;
    Json expected;
    if(refusal.contains("data_required")){
        for(const auto& op:refusal.at("data_required")){
            if(op.at("op_index")==i)expected=op.at("binding_ids");
        }
    }else if(refusal.contains("op_index")&&refusal.at("op_index")==i&&refusal.contains("binding_ids"))
        expected=refusal.at("binding_ids");
    if(!expected.is_array()||expected.empty()||expected.size()!=next.at("data").size())return false;
    auto ids=Json::array();
    for(const auto& item:next.at("data")){
        if(!item.contains("kind")||!item.contains("id"))return false;
        ids.push_back({item.at("kind"),item.at("id")});
    }
    std::sort(ids.begin(),ids.end());std::sort(expected.begin(),expected.end());
    return ids==expected;
}
// A rejected UI batch may be redrawn. It is not authority to silently
// rewrite the record going into another card, or to add a service write
// to a previously independent illustration.
inline bool sameWebData(const Json& before,const Json& after,const Json& refusal){
    if(before.is_null()||before==after)return true;
    if(!before.is_array()||!after.is_array()||before.size()!=after.size()||
       !refusal.is_object()||refusal.value("status","")!="rejected"||refusal.value("committed",false))
        return false;
    const auto index=refusal.value("op_index",before.size());
    const auto error=refusal.value("error","");
    for(size_t i=0;i<before.size();++i){
        if(before[i]==after[i])continue;
        // Bind only what the validated views requested before rollback.
        if(before[i].is_null()&&error=="invalid_data"&&matchesMissingBindings(after[i],refusal,i))continue;
        if(i!=index||!before[i].is_object())return false;
        if(error=="invalid_data"&&after[i].is_null()&&before[i].contains("data")&&
           before[i].at("data")==Json::array())continue; // No write was proposed.
        if(!after[i].is_object())return false;
        if(error=="invalid_data"&&sameWebShape(before[i],after[i],refusal))continue;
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
