#pragma once
// Domain values accepted by the local service. No DOM, model, display,
// session or database handles are part of these types.
#include "text.hpp"
#include "service_types.hpp"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace aios::personal {
using std::string;
using Json=nlohmann::json;
constexpr size_t maxFields=64;
constexpr size_t maxMemos=4;
constexpr size_t memoBytes=4096;
constexpr size_t labelBytes=512;
constexpr int64_t maxSeconds=86400;
constexpr int64_t countLimit=999999;

struct Memo { string body; };
struct Check { string label; bool checked; };
struct Timer { int64_t seconds; };
struct Counter { int64_t initial; };
struct Field {
    string id;
    std::variant<Memo,Check,Timer,Counter,Schedule,Contact,Journal,Document,Stopwatch,Calculator,Drawing> value;
    const char* kind()const{
        if(std::holds_alternative<Memo>(value))return "memo";
        if(std::holds_alternative<Check>(value))return "check";
        if(std::holds_alternative<Timer>(value))return "timer";
        if(const auto* s=std::get_if<Schedule>(&value))return s->kind.c_str();
        if(std::holds_alternative<Contact>(value))return "contact";
        if(std::holds_alternative<Journal>(value))return "journal";
        if(std::holds_alternative<Document>(value))return "document";
        if(std::holds_alternative<Stopwatch>(value))return "stopwatch";
        if(std::holds_alternative<Calculator>(value))return "calculator";
        if(std::holds_alternative<Drawing>(value))return "drawing";
        return "counter";
    }
};
using Definition=std::vector<Field>;

inline bool integer(const Json& n,int64_t lo,int64_t hi){
    if(!n.is_number_integer()||(n.is_number_unsigned()&&n.get<uint64_t>()>uint64_t(hi)))return false;
    return n.get<int64_t>()>=lo&&n.get<int64_t>()<=hi;
}
inline bool validField(const string& id){
    return !id.empty()&&id.size()<=32&&id.find_first_not_of(
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-")==id.npos;
}
inline bool memoText(const Json& value){
    if(!value.is_string())return false;
    std::string_view rest(value.get_ref<const string&>());
    if(rest.size()>memoBytes)return false;
    while(!rest.empty()){
        const auto last=rest.find_first_of("\n\r\t");
        if(!valid_text(rest.substr(0,last)))return false;
        if(last==rest.npos)break;
        rest.remove_prefix(last+1);
    }
    return true;
}
inline bool labelText(const Json& value){
    return value.is_string()&&value.get_ref<const string&>().size()<=labelBytes&&
           valid_text(value.get_ref<const string&>());
}
inline bool only(const Json& value,std::initializer_list<std::string_view> names){
    if(!value.is_object())return false;
    for(auto it=value.begin();it!=value.end();++it)
        if(std::find(names.begin(),names.end(),it.key())==names.end())return false;
    return true;
}
inline bool strings(const Json& value,std::initializer_list<std::string_view> names){
    for(auto name:names)if(value.contains(name)&&!labelText(value.at(name)))return false;
    return true;
}
// Parse patches into a typed copy. Calendar and time-zone semantics are
// checked by the system time service before installation in the database.
inline string scheduleFields(const Json& v,Schedule& s){
    if(!v.is_object()||v.empty())return "invalid_schedule";
    if(s.kind=="event"){
        if(!only(v,{"label","start","end","all_day","zone","repeat","until","fold","lead_minutes"}))
            return "invalid_event";
    }else if(s.kind=="alarm"){
        if(!only(v,{"label","at","zone","repeat","until","fold","enabled"}))return "invalid_alarm";
    }else if(!only(v,{"label","at","zone","fold","done","repeat","until"}))return "invalid_reminder";
    if(!strings(v,{"label","start","end","at","zone","repeat","until","fold"}))return "invalid_schedule";
    for(auto k:{"all_day","enabled","done"})if(v.contains(k)&&!v.at(k).is_boolean())return "invalid_value";
    if(v.contains("lead_minutes")&&!integer(v.at("lead_minutes"),-1,10080))return "invalid_lead";
    s.label=v.value("label",s.label);
    s.start=v.value(s.kind=="event"?"start":"at",s.start);
    s.end=v.value("end",s.end);
    s.zone=v.value("zone",s.zone);
    s.repeat=v.value("repeat",s.repeat);
    s.until=v.value("until",s.until);
    s.fold=v.value("fold",s.fold);
    s.allDay=v.value("all_day",s.allDay);
    s.done=v.value("done",s.done);
    s.enabled=v.value("enabled",s.enabled);
    if(s.kind=="reminder")s.allDay=s.start.size()==10;
    s.lead=v.value("lead_minutes",s.lead);
    if(s.kind!="reminder"&&s.start.empty())return "missing_start";
    if(s.start.empty()&&(s.repeat!="once"||!s.until.empty()))return "invalid_repeat";
    if(s.kind=="event"&&s.end.empty())return "missing_end";
    if(s.fold!=""&&s.fold!="earlier"&&s.fold!="later")return "invalid_fold";
    if(s.repeat!="once"&&s.repeat!="daily"&&s.repeat!="weekdays"&&s.repeat!="weekly"&&
       s.repeat!="monthly"&&s.repeat!="yearly")return "invalid_repeat";
    return {};
}
inline bool contactFields(const Json& v,Contact& c){
    if(v.empty()||!only(v,{"name","phone","email","organization","address","birthday"})||
       !strings(v,{"name","phone","email","organization","address","birthday"}))return false;
    c.name=v.value("name",c.name);c.phone=v.value("phone",c.phone);
    c.email=v.value("email",c.email);c.organization=v.value("organization",c.organization);
    c.address=v.value("address",c.address);c.birthday=v.value("birthday",c.birthday);
    return true;
}
inline bool expressionText(const Json& v){
    return labelText(v)&&v.get_ref<const string&>().size()<=256;
}
// Decoding is all or nothing. The supplied order is the business order.
// Renderers only refer to the resulting fields, never supply these values.
inline string decode(const Json& data,Definition& out,int* badField=nullptr){
    if(!data.is_array()||data.empty()||data.size()>maxFields)return "invalid_data";
    Definition draft;
    std::set<string> ids;
    size_t memos=0;
    for(const auto& entry:data){
        if(badField)*badField=int(draft.size());
        if(!entry.is_object()||!entry.contains("id")||!entry.at("id").is_string()||
           !entry.contains("kind")||!entry.contains("value"))return "invalid_data";
        const auto id=entry.at("id").get<string>();
        if(!validField(id)||!ids.insert(id).second)return "invalid_field";
        const auto& kind=entry.at("kind");
        const auto& value=entry.at("value");
        if(kind=="check"){
            if(!labelText(value))return "invalid_label";
            const bool has=entry.contains("checked");
            if(entry.size()!=(has?4u:3u)||(has&&!entry.at("checked").is_boolean()))return "invalid_data";
            draft.push_back({id,Check{value.get<string>(),entry.value("checked",false)}});
        }else if(entry.size()!=3)return "invalid_data";
        else if(kind=="timer"){
            if(!integer(value,1,maxSeconds))return "invalid_seconds";
            draft.push_back({id,Timer{value.get<int64_t>()}});
        }else if(kind=="counter"){
            if(!integer(value,-countLimit,countLimit))return "invalid_value";
            draft.push_back({id,Counter{value.get<int64_t>()}});
        }else if(kind=="memo"){
            if(!memoText(value))return "invalid_memo";
            if(++memos>maxMemos)return "invalid_field_limit";
            draft.push_back({id,Memo{value.get<string>()}});
        }else if(kind=="event"||kind=="alarm"||kind=="reminder"){
            Schedule s;s.kind=kind.get<string>();
            if(auto error=scheduleFields(value,s);!error.empty())return error;
            draft.push_back({id,std::move(s)});
        }else if(kind=="contact"){
            Contact c;
            if(!contactFields(value,c))return "invalid_contact";
            draft.push_back({id,std::move(c)});
        }else if(kind=="journal"){
            if(!only(value,{"date","body"})||!value.contains("date")||!labelText(value.at("date"))||
               !value.contains("body")||!memoText(value.at("body")))return "invalid_journal";
            draft.push_back({id,Journal{value.at("date").get<string>(),value.at("body").get<string>()}});
        }else if(kind=="document"){
            if(!memoText(value))return "invalid_document";
            draft.push_back({id,Document{value.get<string>()}});
        }else if(kind=="stopwatch"){
            if(!value.is_boolean())return "invalid_running";
            draft.push_back({id,Stopwatch{value.get<bool>()}});
        }else if(kind=="drawing"){
            if(value!="")return "invalid_drawing";
            draft.push_back({id,Drawing{}});
        }else if(kind=="calculator"){
            if(!expressionText(value))return "invalid_expression";
            draft.push_back({id,Calculator{value.get<string>()}});
        }else return "invalid_kind";
    }
    out=std::move(draft);
    if(badField)*badField=-1;
    return {};
}
} // namespace aios::personal
