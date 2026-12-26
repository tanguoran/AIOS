#pragma once
#include "service_types.hpp"
#include <chrono>
#include <nlohmann/json.hpp>
#include <utility>

namespace aios::personal {
// A short-lived hint for "that day". A write keeps only its local identity,
// never a copy of a tool call, title, or user-entered content. The model must
// explicitly request date=recent before Core resolves the reference.
class AgendaReference {
    using Json=nlohmann::json;
    using Clock=std::chrono::steady_clock;
    using string=std::string;
    Clock::time_point expires{};
    uint64_t source=0;
    string key,collection,id,date,zone;
    int64_t revision=0;
    bool fromWrite=false;

    void begin(uint64_t turn,Clock::time_point now,bool write){
        *this={};
        source=turn;
        fromWrite=write;
        expires=now+std::chrono::minutes(30);
    }
public:
    bool available(uint64_t turn,Clock::time_point now=Clock::now())const{
        return source&&turn>source&&turn-source<=3&&now<expires&&(!key.empty()||!date.empty());
    }
    // A multi-record write or recurring series has no single implied day.
    // A final mutation supersedes any planning lookup in that same turn.
    void changed(uint64_t turn,const string& oid,const Json& state,const string& kind,const string& field,
                 Clock::time_point now=Clock::now()){
        if(!turn||!scheduled(kind))return;
        const bool multiple=source==turn&&fromWrite;
        begin(turn,now,true);
        if(multiple||oid.empty()||!state.contains("rev"))return;
        auto name=group(kind);
        if(!state.contains(name)||!state.at(name).contains(field))return;
        const auto& item=state.at(name).at(field);
        if(item.value("repeat","once")!="once"||
           !item.contains(kind=="event"?"start":"at"))return;
        key=oid;revision=state.at("rev").get<int64_t>();
        collection=std::move(name);id=field;
    }
    void queried(uint64_t turn,const Json& args,const Json& result,Clock::time_point now=Clock::now()){
        if(!turn||!args.contains("date")||args.value("date","")=="recent"||!result.contains("date")||
           args.value("offset",0)||args.value("mode","")=="due"||(source==turn&&fromWrite))return;
        bool multi=source==turn&&(date!=result.at("date")||zone!=result.at("zone"));
        begin(turn,now,false);
        if(multi||args.value("days",1)!=1||args.value("mode","")=="month")return;
        date=result.at("date").get<string>();zone=result.at("zone").get<string>();
    }
    // Read the current authorized summary, recheck its revision and use
    // the system clock service for any conversion across civil days.
    template<class Service>
    string resolve(uint64_t turn,Json& packet,Service service)const{
        if(!available(turn))return "no_recent_day";
        if(packet.contains("zone")&&!packet.at("zone").is_string())return "invalid_zone";
        if(key.empty()){
            packet["date"]=date;
            if(!packet.contains("zone"))packet["zone"]=zone;
            return {};
        }
        const auto record=service(Json{{"op","summary"},{"key",key}});
        if(!record.value("ok",false)||!record.contains("state"))return "stale_recent_day";
        const auto& state=record.at("state");
        if(state.value("rev",int64_t{0})!=revision||!state.contains(collection)||
           !state.at(collection).contains(id))return "stale_recent_day";
        const auto& item=state.at(collection).at(id);
        auto local=item.value(collection=="events"?"start":"at","");
        auto src=item.value("zone","");
        if(local.size()<10||src.empty())return "stale_recent_day";
        if(!packet.contains("zone"))packet["zone"]=src;
        auto target=packet.at("zone").get<string>();
        if(!item.value("all_day",false)&&src!=target){
            Json request={{"op","clock"},{"zone",src},{"at",local},{"zones",Json::array({target})}};
            if(item.contains("fold"))request["fold"]=item.at("fold");
            auto value=service(request);
            if(!value.value("ok",false))return value.value("error","invalid_zone");
            local=value.at("zones").at(target).at("local").template get<string>();
        }
        packet["date"]=local.substr(0,10);
        return {};
    }
};
} // namespace aios::personal
