#pragma once
#include "agenda_reference.hpp"
#include "civil_time.hpp"
#include "contact_inputs.hpp"
#include "service_feedback.hpp"
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <sqlite3.h>

namespace service_test {
using Json=nlohmann::json;
using std::string;
using namespace aios;
inline void contactInputs(){
    ai::ContactInputs inputs;
    string user="单位 A <a.b+lab@example.test>，另一个 B@Sample.ORG。";
    inputs.prepare(user,17);
    assert(user=="单位 A <emailRef17_1>，另一个 emailRef17_2。");
    assert(inputs.guide().find("example.test")==string::npos);
    Json request={{"action","create"},{"title","emailRef17_1"},{"data",Json::array({
        {{"kind","contact"},{"id","a"},{"value",{{"name","emailRef17_2"},{"email","emailRef17_1"}}}},
        {{"kind","memo"},{"id","b"},{"value","emailRef17_1"}}
    })}};
    auto local=request;
    assert(inputs.resolve(local)&&local.at("data")[0]["value"]["email"]=="a.b+lab@example.test");
    assert(local["title"]=="emailRef17_1"&&local["data"][0]["value"]["name"]=="emailRef17_2"&&
           local["data"][1]["value"]=="emailRef17_1"&&request.dump().find("a.b+lab")==string::npos);
    Json update={{"action","contact.update"},{"value",{{"email","emailRef17_2"}}}};
    local=update;
    assert(inputs.resolve(local)&&local["value"]["email"]=="B@Sample.ORG");
    user="emailRef18_1 test@example.net.";
    inputs.prepare(user,18);
    assert(user=="emailRef18_1 emailRef18_2."&&!inputs.resolve(update));
    for(string literal:{"https://user@example.org","mailto:me@example.org","me@example.org/path",
                         "https://user:pass@example.org/x","https://example.org/?mail=user@example.org",
                         "me@127.0.0.1","user@localhost","1.08*2.3","app/orbit/Page@1.0.0"}){
        user=literal;
        inputs.prepare(user,19);
        assert(user==literal&&inputs.empty()&&!inputs.resolve(request));
    }
    puts("PASS contact inputs: typed resolution, private email, expired aliases and URL separation");
}
struct Fixture {
    char path[64]="service-v3-XXXXXX";
    std::unique_ptr<PersonalStore> db;
    int64_t now=utc("2026-03-06T00:00");
    explicit Fixture(){
        assert(mkdtemp(path));
        boot();
    }
    ~Fixture(){db.reset();std::filesystem::remove_all(path);}
    static int64_t utc(const string& s){int64_t t;assert(civil::parse(s,false,t));return t*1000;}
    void boot(){db.reset();db=std::make_unique<PersonalStore>(path);assert(db->tick(now));}
    Json send(Json q,uid_t owner=1000){return Json::parse(db->call(owner,q.dump(),now));}
    Json call(Json q){
        auto answer=send(q);
        if(!answer.value("ok",false))std::fprintf(stderr,"unexpected: %s\n",answer.dump().c_str());
        assert(answer.value("ok",false));return answer;
    }
    Json make(const string& kind,const Json& v){
        return {{"op","create"},{"title","Test"},{"data",Json::array({Json{{"kind",kind},{"id","a"},{"value",v}}})}};
    }
    string create(const string& kind,const Json& v){return call(make(kind,v)).at("key");}
    Json state(const string& k,bool summary=false){return call({{"op",summary?"summary":"read"},{"key",k}}).at("state");}
    Json edit(const string& k,const string& action,Json value=nullptr,const string& id="a"){
        Json arg={{"op","action"},{"action",action},{"key",k},{"rev",state(k).at("rev")},{"field",id}};
        if(!value.is_null())arg["value"]=value;
        return call(arg).at("state");
    }
    Json notices(){return call({{"op","notifications"}});}
    Json due(){return call({{"op","agenda"},{"mode","due"}}).at("items");}
    Json day(const string& date,const string& zone="Asia/Tokyo"){
        return call({{"op","agenda"},{"date",date},{"zone",zone}}).at("items");
    }
};
inline void settingsCard(){
    Fixture f;
    auto call=[&](Json q,uid_t uid=1000){return Json::parse(f.db->preferences(uid,q.dump()));};
    const Json get={{"op","get"}};
    auto value=call(get);
    assert(value["ok"]&&value["rev"]==0&&!value["dark_mode"]&&value["show_grid"]&&!value["reduce_motion"]);
    assert(value.contains("network")&&value.contains("wifi")&&!value.contains("ssid")&&!value.contains("ip"));
    Json write={{"op","set"},{"rev",0},{"key","dark_mode"},{"value",true}};
    assert(call(write)["rev"]==1);
    assert(call(write)["error"]=="stale");
    assert(call(get,1010)["rev"]==0&&!call(get,1010)["dark_mode"]);
    write["rev"]=1;
    assert(call(write)["rev"]==1); // No extra revision for an unchanged value.
    for(auto bad:{"wifi","network","unknown","op","show-grid","delete","system.objects"}){
        write["key"]=bad;
        assert(!call(write)["ok"]);
    }
    write["key"]="show_grid";write["value"]="false";
    assert(!call(write)["ok"]);
    write["value"]=false;write["owner"]=1000;
    assert(!call(write)["ok"]);
    write.erase("owner");
    assert(call(write)["rev"]==2);
    write["rev"]=2;write["key"]="reduce_motion";write["value"]=true;
    assert(call(write)["rev"]==3);
    assert(!call({{"op","get"},{"extra",true}})["ok"]);
    assert(!f.send(get)["ok"]);
    const auto oid=f.create("memo","before migration");
    f.db.reset();
    // Synthesize a V3 outer frame and verify that its saved source, anchor,
    // maximized flag and business contents survive two boots.
    sqlite3* sqlite=nullptr;
    assert(sqlite3_open((string(f.path)+"/personal.sqlite3").c_str(),&sqlite)==SQLITE_OK);
    auto sql="PRAGMA user_version=3;INSERT INTO views VALUES(1000,'"+oid+
        "','{}','[122,12,34,33,true]',1,1)";
    assert(sqlite3_exec(sqlite,sql.c_str(),nullptr,nullptr,nullptr)==SQLITE_OK);
    sqlite3_close(sqlite);
    for(int n=0;n<2;++n){
        f.boot();
        auto current=call(get);
        assert(current["rev"]==3&&current["dark_mode"]&&!current["show_grid"]&&current["reduce_motion"]);
        assert(f.state(oid).dump().find("before migration")!=string::npos);
        assert(sqlite3_open((string(f.path)+"/personal.sqlite3").c_str(),&sqlite)==SQLITE_OK);
        sqlite3_stmt* query=nullptr;
        assert(sqlite3_prepare_v2(sqlite,"SELECT geometry FROM views",-1,&query,nullptr)==SQLITE_OK);
        assert(sqlite3_step(query)==SQLITE_ROW);
        assert(string(reinterpret_cast<const char*>(sqlite3_column_text(query,0)))=="[122,12,34,30,true]");
        sqlite3_finalize(query);
        sqlite3_close(sqlite);
    }
    puts("PASS settings: owner, revision, immutable hardware facts, persistence and once-only frame migration");
}
inline void dayReference(){
    Fixture f;
    personal::AgendaReference ref;
    const auto record=f.create("event",{{"start","2030-01-16T10:00"},{"end","2030-01-16T11:00"}});
    auto service=[&](const Json& packet){return f.send(packet);};
    auto now=std::chrono::steady_clock::now();
    ref.changed(7,record,f.state(record),"event","a",now);
    assert(ref.available(8)&&ref.available(10)&&!ref.available(7)&&!ref.available(11));
    assert(!ref.available(8,now+std::chrono::minutes(30)));
    Json recent={{"op","agenda"},{"mode","busy"},{"date","recent"}};
    auto local=recent;
    assert(ref.resolve(8,local,service).empty()&&local["date"]=="2030-01-16"&&local["zone"]=="Asia/Tokyo");
    assert(f.call(local)["items"][0]["start"]=="2030-01-16T10:00:00"&&local.dump().find(record)==string::npos);
    auto ny=recent;
    ny["zone"]="America/New_York";
    assert(ref.resolve(8,ny,service).empty()&&ny["date"]=="2030-01-15");
    assert(f.call(ny)["items"][0]["start"]=="2030-01-15T20:00:00");
    f.edit(record,"event.update",{{"start","2030-01-16T10:15"}});
    assert(ref.resolve(9,recent,service)=="stale_recent_day"&&recent["date"]=="recent");
    const auto another=f.create("reminder",{{"at","2030-01-17"}});
    ref.changed(10,record,f.state(record),"event","a");
    ref.changed(10,another,f.state(another),"reminder","a");
    assert(!ref.available(11)&&ref.resolve(11,recent,service)=="no_recent_day");
    ref.changed(12,another,f.state(another),"reminder","a");
    ny=recent;ny["zone"]="America/New_York";
    assert(ref.resolve(13,ny,service).empty()&&ny["date"]=="2030-01-17");
    ref.queried(14,local,f.call(local));
    auto byDate=recent;
    assert(ref.resolve(15,byDate,service).empty()&&byDate["date"]=="2030-01-16");
    ref.queried(14,ny,f.call(ny));
    assert(!ref.available(15));
    auto series=f.create("alarm",{{"at","2030-01-17T10:00"},{"repeat","weekdays"}});
    ref.changed(16,series,f.state(series),"alarm","a");
    assert(!ref.available(17));
    puts("PASS temporary day reference, cross-zone, floating date, expiry, ambiguity and stale revision");
}
inline void times(){
    Fixture f;
    auto c=f.call({{"op","clock"},{"zones",{"Asia/Tokyo","Asia/Shanghai","America/New_York","UTC"}}});
    assert(c.at("origin").at("local")=="2026-03-06T09:00:00"&&c.at("origin").at("weekday")==5);
    assert(c.at("zones").at("America/New_York").at("local")=="2026-03-05T19:00:00");
    assert(c.at("zones").at("Asia/Shanghai").at("local")=="2026-03-06T08:00:00");
    assert(f.send({{"op","clock"},{"zone","Bad/../../name"}}).at("error")=="invalid_zone");
    assert(f.send({{"op","clock"},{"at","2026-02-29T00:00"}}).at("error")=="invalid_time");
    assert(f.call({{"op","clock"},{"at","2028-02-29T00:00"}}).at("origin").at("month_days")==29);
    Json ny={{"op","clock"},{"zone","America/New_York"},{"at","2026-03-08T02:15"}};
    assert(f.send(ny).at("error")=="nonexistent_time");
    ny["at"]="2026-11-01T01:25";
    assert(f.send(ny).at("error")=="ambiguous_time");
    ny["fold"]="earlier";
    assert(f.call(ny).at("utc")=="2026-11-01T05:25:00Z");
    ny["fold"]="later";
    assert(f.call(ny).at("utc")=="2026-11-01T06:25:00Z");
    assert(f.call({{"op","clock"},{"zone","Asia/Kathmandu"},{"at","2099-12-31T23:59:59"}}).at("utc")==
           "2099-12-31T18:14:59Z");
    assert(f.send({{"op","clock"},{"zone","Australia/Lord_Howe"},{"at","2026-10-04T02:10"}})
            .at("error")=="nonexistent_time");
    assert(f.send({{"op","clock"},{"zone","Pacific/Apia"},{"at","2011-12-30T12:00"}})
            .at("error")=="nonexistent_time");
    for(auto t=civil::date(1971,1,1);t<civil::date(2100,1,1);t+=civil::day){
        int64_t check;
        assert(civil::parse(civil::iso(t,true),true,check)&&t==check);
    }
    for(const auto& z:civil::data::zones)for(auto utc:{951782400LL,1782900000LL,4080024000LL}){
        auto wall=civil::local(z,utc);
        auto instants=civil::resolve(z,wall);
        assert(instants.first==utc||instants.last==utc);
    }
    puts("PASS IANA rules, gaps, folds, leap dates and every civil day 1971-2099");
}
inline void viewData(){
    Fixture f;
    auto named=f.create("reminder",{{"at","2026-03-08"}});
    auto empty=f.create("reminder",{{"at","2026-03-08"},{"label",""}});
    assert(f.state(named)["reminders"]["a"]["label"]=="Test");
    assert(f.state(named)["reminders"]["a"]["repeat"]=="once");
    assert(f.state(empty)["reminders"]["a"]["label"]=="");
    f.edit(named,"reminder.update",{{"label","Changed"}});
    assert(f.state(named)["reminders"]["a"]["label"]=="Changed");
    auto bad=Json::parse(R"({
        "op":"stage","rev":0,"title":"Schedule","geometry":[0,6,36,30,false],
        "source":{"html":"<p>Schedule</p>"},"bindings":[["event","meeting"],["alarm","wake"]],
        "data":[{"id":"meeting","kind":"event","value":{"start":"2026-03-06T13:30","end":"2026-03-06T14:00"}},
                {"id":"wake","kind":"alarm","value":{"at":"2026-03-06 07:00"}}]})");
    f.call({{"op","begin"}});f.call(bad);
    auto failed=f.send({{"op","finish"}});
    assert(failed["error"]=="invalid_start"&&failed["index"]==0&&failed["field_index"]==1);
    assert(f.day("2026-03-06").empty()); // Valid preceding event was rolled back.
    Json refusal={{"error",failed["error"]},{"status","rejected"},{"op_index",0},{"field_index",1}};
    Json before=Json::array({Json{{"action","create"},{"title","Schedule"},{"data",bad["data"]}},nullptr});
    auto revised=before;
    revised[0]["data"][1]["value"]["at"]="2026-03-06T07:00";
    assert(personal::sameWebData(before,revised,refusal));
    revised[0]["data"][0]["value"]["end"]="2026-03-06T15:00";
    assert(!personal::sameWebData(before,revised,refusal));
    revised=before;revised[1]=before[0];
    assert(!personal::sameWebData(before,revised,refusal));
    revised=before;revised[0]=nullptr;
    assert(!personal::sameWebData(before,revised,refusal));
    Json missing={{"error","invalid_data"},{"status","rejected"},{"op_index",0},
                  {"binding_ids",Json::parse(R"([["alarm","wake"],["event","meeting"]])")}};
    assert(personal::sameWebData(revised,before,missing));
    missing["binding_ids"].erase(1);
    assert(!personal::sameWebData(revised,before,missing));
    Json batch=Json::parse(R"([
        {"action":"create","title":"Focus","data":[{"id":"t","kind":"timer","value":1500}]},
        {"action":"create","title":"Read","data":[{"id":"a","kind":"check","value":"Open"}]},null])");
    Json badShape=batch;
    badShape[0]["data"][0]["checked"]=false;
    Json retry={{"status","rejected"},{"error","invalid_data"},{"op_index",0},{"field_index",0}};
    assert(personal::sameWebData(badShape,batch,retry));
    for(auto key:{"value","kind","id"}){
        auto changed=batch;
        changed[0]["data"][0][key]="unexpected";
        assert(!personal::sameWebData(badShape,changed,retry));
    }
    revised=batch;revised[1]["data"][0]["value"]="Something else";
    assert(!personal::sameWebData(badShape,revised,retry));
    revised=batch;revised[0]["title"]="A new record";
    assert(!personal::sameWebData(badShape,revised,retry));
    revised=batch;revised[0]["data"]=batch[0]["data"][0];
    assert(personal::sameWebData(revised,batch,retry));
    revised=batch;revised[0]["data"][0].erase("value");
    assert(personal::sameWebData(revised,batch,retry));
    retry["committed"]=true;
    assert(!personal::sameWebData(badShape,batch,retry));
    auto vacant=Json::array({nullptr,nullptr,nullptr});
    Json requested=Json::parse(R"({"error":"invalid_data","status":"rejected","op_index":0,
        "data_required":[{"op_index":0,"binding_ids":[["timer","t"]]},
                         {"op_index":1,"binding_ids":[["check","a"]]}]})");
    assert(personal::sameWebData(vacant,batch,requested));
    revised=batch;revised[2]=batch[1];
    assert(!personal::sameWebData(vacant,revised,requested));
    revised=batch;revised[1]["data"][0]["id"]="different";
    assert(!personal::sameWebData(vacant,revised,requested));
    puts("PASS typed view data rollback, exact correction scope and schedule naming");
}
inline void busyTimes(){
    Fixture f;
    Json day={{"op","agenda"},{"mode","busy"},{"date","2026-03-06"},{"limit",1}};
    f.create("event",{{"label","secret"},{"start","2026-03-06T12:30"},{"end","2026-03-06T14:00"}});
    f.create("event",{{"start","2026-03-06T09:00"},{"end","2026-03-06T10:00"}});
    f.create("event",{{"start","2026-03-06T10:00"},{"end","2026-03-06T12:31"}});
    f.create("event",{{"start","2026-03-05T17:00"},{"end","2026-03-05T23:00"},{"repeat","daily"}});
    f.create("reminder",{{"at","2026-03-06T15:00"}});
    f.create("alarm",{{"at","2026-03-06T16:00"}});
    auto a=f.call(day);
    auto interval=a.at("items").front();
    assert(a["more"]&&interval.size()==4&&interval["start"]=="2026-03-06T09:00:00"&&
           interval["end"]=="2026-03-06T14:00:00"&&interval["start_utc"]=="2026-03-06T00:00:00Z");
    assert(a.dump().find("secret")==string::npos&&!interval.contains("key")&&!interval.contains("title"));
    assert(f.send(day,1001)["items"].empty());
    day["offset"]=1;
    auto b=f.call(day);
    assert(!b["more"].get<bool>()&&b["items"].front()["start"]=="2026-03-06T17:00:00");
    // A floating all-day interval spans 23 hours on this spring-forward day.
    Fixture g;
    g.create("event",{{"start","2026-03-07"},{"end","2026-03-10"},{"all_day",true}});
    Json ny={{"op","agenda"},{"mode","busy"},{"zone","America/New_York"},{"date","2026-03-08"}};
    auto spring=g.call(ny)["items"].front();
    assert(spring["start_utc"]=="2026-03-08T05:00:00Z"&&spring["end_utc"]=="2026-03-09T04:00:00Z");
    g.create("event",{{"start","2026-11-01"},{"end","2026-11-02"},{"all_day",true}});
    ny["date"]="2026-11-01";
    auto fall=g.call(ny)["items"].front();
    assert(fall["start_utc"]=="2026-11-01T04:00:00Z"&&fall["end_utc"]=="2026-11-02T05:00:00Z");
    puts("PASS private busy intervals, merging before pagination, date clipping and 23/25 hour days");
}
inline void months(){
    Fixture f;
    f.create("event",{{"label","private name"},{"start","2026-02-28T21:00"},{"end","2026-03-02T00:00"}});
    f.create("event",{{"start","2026-03-31"},{"end","2026-04-02"},{"all_day",true}});
    auto task=f.create("reminder",{{"at","2026-03-06T10:00"},{"repeat","weekdays"},{"until","2026-03-09"}});
    f.create("alarm",{{"at","2026-03-06T11:00"},{"enabled",false}});
    f.create("alarm",{{"at","2026-03-07T02:30"},{"repeat","daily"},{"zone","America/New_York"}});
    f.create("reminder",{{"at","2026-03-15"},{"done",true}});
    Json daily={{"op","agenda"},{"date","2026-03-06"}};
    Json month={{"op","agenda"},{"mode","month"},{"date","2026-03-12"}};
    auto grid=f.call(month);
    assert(grid["date"]=="2026-03-01"&&grid["weekday"]==7&&grid["today"]=="2026-03-06");
    auto& days=grid.at("days");
    assert(days.size()==31&&days[30]["day"]==31&&days[30]["events"]==1&&days[0]["events"]==1);
    assert(days[1]["events"]==0&&days[5]["alarms"]==0&&days[5]["pending"]==1&&days[8]["pending"]==1);
    assert(days[6]["alarms"]==1&&days[7]["alarms"]==0&&days[8]["alarms"]==1&&days[14]["pending"]==0);
    assert(!grid.contains("items")&&grid.dump().find("private")==string::npos&&grid.dump().find(task)==string::npos);
    assert(f.send(month,1001)["days"][5]["pending"]==0);
    f.edit(task,"reminder.set",true);
    auto after=f.call(month).at("days");
    assert(after[5]["pending"]==0&&after[8]["pending"]==1);
    for(const auto& d:after){
        auto n=d.at("day").get<int>();
        auto entries=f.day(string("2026-03-")+(n<10?"0":"")+std::to_string(n));
        int events=0,pending=0,alarms=0;
        for(const auto& e:entries){
            if(e["kind"]=="event")++events;
            if(e["kind"]=="alarm")++alarms;
            if(e["kind"]=="reminder"&&!e["done"].get<bool>())++pending;
        }
        assert(d["events"]==events&&d["alarms"]==alarms&&d["pending"]==pending);
    }
    personal::AgendaReference ref;
    ref.queried(1,daily,f.call(daily));
    assert(ref.available(2));
    ref.queried(2,month,grid);
    assert(!ref.available(3));
    for(auto param:{"offset","days","limit"}){
        auto invalid=month;invalid[param]=1;
        assert(f.send(invalid)["error"]=="invalid_query");
    }
    month["date"]="2026-04-15";
    month["zone"]="America/New_York";
    assert(f.call(month)["days"][0]["events"]==1);
    Json desktop={{"op","inbox"},{"month",true},{"day","2024-03-31"},{"shift",-1},{"offset",0}};
    auto leap=f.call(desktop);
    assert(leap["date"]=="2024-02-01"&&leap["days"].size()==29);
    desktop["day"]="2024-01-01";
    assert(f.call(desktop)["date"]=="2023-12-01");
    desktop["day"]="1971-01-01";
    assert(f.send(desktop)["error"]=="invalid_date");
    desktop["day"]="2099-12-31";desktop["shift"]=12;
    assert(f.send(desktop)["error"]=="invalid_date");
    desktop["shift"]=0;
    assert(f.call(desktop)["days"].size()==31);
    desktop["shift"]=2;
    assert(f.send(desktop)["error"]=="invalid_query");
    puts("PASS monthly counts vs each day, private records, recurrence, midnight, DST and leap years");
}
inline void dates(){
    Fixture f;
    auto event=f.create("event",{{"start","2026-03-06T09:15"},{"end","2026-03-06T10:00"},{"lead_minutes",5},
        {"label","private name"},{"repeat","weekdays"},{"until","2026-03-09"}});
    auto rem=f.create("reminder",{{"at","2026-03-06T09:40"},{"label","secret inbox text"}});
    auto noTime=f.create("reminder",{{"label","undated"}});
    auto all=f.create("event",{{"all_day",true},{"start","2026-03-06"},{"end","2026-03-08"}});
    assert(f.state(event,true).dump().find("private")==string::npos&&f.state(rem,true).dump().find("secret")==string::npos);
    auto list=f.day("2026-03-06");
    assert(list.size()==3&&list[0]["key"]==all&&list[1]["key"]==event&&list[2]["key"]==rem);
    // The trusted day sheet shows private labels. A model agenda or a
    // different user cannot read them, even with an identical filter.
    Json desktop={{"op","inbox"},{"day","today"},{"shift",0},{"offset",0}};
    auto today=f.call(desktop);
    assert(today["date"]=="2026-03-06"&&today["weekday"]==5&&today["items"].size()==3);
    assert(today["items"][1]["label"]=="private name"&&today["items"][2]["label"]=="secret inbox text");
    assert(list.dump().find("secret inbox text")==string::npos&&list.dump().find("private name")==string::npos);
    assert(f.send(desktop,1001).at("items").empty());
    desktop["shift"]=1;
    assert(f.call(desktop)["items"].size()==1&&f.call(desktop)["date"]=="2026-03-07");
    desktop["day"]="2028-02-28";
    assert(f.call(desktop)["date"]=="2028-02-29");
    desktop["day"]="2099-12-31";
    assert(f.send(desktop)["error"]=="invalid_date");
    desktop["day"]="1971-01-01";desktop["shift"]=-1;
    assert(f.send(desktop)["error"]=="invalid_date");
    desktop["day"]="2026-03-07";
    assert(f.call(desktop)["items"][2]["key"]==rem);
    desktop["shift"]=2;
    assert(f.send(desktop)["error"]=="invalid_query");
    assert(f.send({{"op","agenda"},{"day","today"},{"shift",0}}).at("error")=="invalid_query");
    assert(f.day("2026-03-07").size()==1&&f.day("2026-03-08").empty());
    assert(f.day("2026-03-09").size()==1&&f.day("2026-03-10").empty());
    assert(f.day("2026-03-05","America/New_York").size()==2);
    assert(f.day("2026-03-06","America/New_York").front()["key"]==all);
    assert(f.send({{"op","agenda"},{"days",43}}).at("error")=="invalid_query");
    assert(f.send({{"op","agenda"},{"zone","Unknown"}}).at("error")=="invalid_zone");
    assert(f.send({{"op","agenda"},{"mode","due"},{"date","2026-01-01"}}).at("error")=="invalid_mode");
    assert(f.send({{"op","agenda"}},1001).at("items").empty());
    f.edit(rem,"reminder.set",true);
    assert(f.day("2026-03-06")[2]["done"]==true);
    desktop["shift"]=-1;
    assert(f.call(desktop)["items"][2]["done"]==true);
    f.edit(rem,"reminder.set",false);
    f.edit(noTime,"reminder.update",{{"at","2026-03-06T11:00"}});
    assert(f.day("2026-03-06").size()==4);
    f.edit(event,"event.update",{{"start","2026-03-06T09:20"}});
    assert(f.state(event)["events"]["a"]["label"]=="private name");
    Json page={{"op","agenda"},{"date","2026-03-06"},{"days",4},{"limit",2}};
    assert(f.call(page)["more"]==true);page["offset"]=2;
    auto p=f.call(page);
    assert(p["items"].size()==2&&p["items"][0]["key"]==rem&&p["more"]==true);
    page["offset"]=4;assert(f.call(page)["more"]==false);
    assert(f.send(f.make("event",{{"start","2026-03-06T01:00"},{"end","2026-03-06T01:00"}}))["error"]=="invalid_end");
    assert(f.send(f.make("alarm",{{"at","2026-03-08T02:30"},{"zone","America/New_York"}}))["error"]=="nonexistent_time");
    assert(f.send(f.make("alarm",{{"at","2026-11-01T01:30"},{"zone","America/New_York"}}))["error"]=="ambiguous_time");
    f.create("alarm",{{"at","2026-03-07T08:00"},{"zone","America/New_York"},{"repeat","daily"}});
    auto before=f.day("2026-03-07","UTC"),after=f.day("2026-03-08","UTC");
    assert(before.back()["start"]=="2026-03-07T13:00:00"&&after.back()["start"]=="2026-03-08T12:00:00");
    auto monthly=f.create("event",{{"start","2026-01-31T21:00"},{"end","2026-02-01T01:00"},{"repeat","monthly"}});
    assert(f.day("2026-02-28").empty()&&f.day("2026-02-01")[0]["key"]==monthly);
    // Both the New York alarm and this event occur at 21:00 in Tokyo.
    // Neither identity is ordered by its random object key.
    auto last=f.day("2026-03-31");
    assert(last.size()==2&&last[0]["start"]==last[1]["start"]&&
           (last[0]["key"]==monthly||last[1]["key"]==monthly));
    assert(f.call({{"op","agenda"},{"date","2026-01-31"},{"days",2}})["items"].size()==1);
    puts("PASS calendar intervals, civil dates, linked reminders, recurrence, range pagination and DST");
}
inline void recurringTasks(){
    Fixture f;
    auto r=f.create("reminder",{{"at","2026-03-06T09:01"},{"repeat","weekdays"},{"until","2026-03-09"}});
    assert(f.day("2026-03-06")[0]["current"]==true&&f.day("2026-03-09")[0]["current"]==false);
    f.now+=60001;
    assert(f.notices()["signals"]==1);
    f.now+=3*86400000;
    f.boot();
    // While overdue there is still one outstanding reminder, not three.
    assert(f.due().size()==1&&f.notices()["signals"]==0);
    auto first=f.edit(r,"reminder.set",true)["reminders"]["a"];
    assert(!first["done"].get<bool>()&&first["at"]=="2026-03-09T09:01:00"&&first["overdue"]==true);
    assert(f.due().size()==1&&f.due()[0]["quiet"]==true&&f.day("2026-03-06")[0]["done"]==true);
    f.boot();
    assert(f.day("2026-03-09")[0]["current"]==true&&f.state(r)["reminders"]["a"]["completed_through"]=="2026-03-06");
    assert(f.edit(r,"reminder.set",true)["reminders"]["a"]["done"]==true&&f.due().empty());
    assert(f.send({{"op","action"},{"key",r},{"rev",3},{"field","a"},{"action","reminder.set"},{"value",true}})
            ["error"]=="series_complete");
    f.edit(r,"reminder.set",false);
    assert(f.day("2026-03-09")[0]["done"]==false&&f.day("2026-03-06")[0]["done"]==true);
    assert(f.send(f.make("reminder",{{"repeat","daily"}}))["error"]=="invalid_repeat");
    auto onlyDay=f.create("reminder",{{"at","2026-03-10"}});
    f.now=Fixture::utc("2026-03-09T15:00");
    assert(f.notices()["signals"]==0&&f.due()[0]["key"]==onlyDay&&f.due()[0]["quiet"]==true);
    assert(f.day("2026-03-10","America/New_York")[0]["all_day"]==true);
    auto all=f.call({{"op","agenda"},{"date","2026-03-01"},{"days",42},{"offset",1000000}});
    assert(all["items"].empty()&&all["more"]==false);
    puts("PASS recurring reminders advance and undo one occurrence, quiet dates and durable progress");
}
inline void upgrade(){
    Fixture f;
    auto timer=f.create("timer",5);
    auto memo=f.create("memo","durable");
    f.db.reset();
    // Isolate the original v2 tables in a disposable data directory.
    sqlite3* db=nullptr;
    assert(sqlite3_open((string(f.path)+"/personal.sqlite3").c_str(),&db)==SQLITE_OK);
    assert(sqlite3_exec(db,"DROP VIEW field_index; DROP TABLE drawing_steps; DROP TABLE drawings; "
                        "DROP TABLE notices; DROP TABLE pending; DROP TABLE laps; "
                        "DROP TABLE watches; DROP TABLE entries; DROP TABLE contacts; DROP TABLE completed_reminders; "
                        "DROP TABLE schedules; PRAGMA user_version=2;",nullptr,nullptr,nullptr)==SQLITE_OK);
    assert(sqlite3_close(db)==SQLITE_OK);
    f.now+=6000;
    f.boot();
    assert(f.notices()["signals"]==0&&f.due().size()==1&&f.due()[0]["key"]==timer);
    assert(f.state(memo)["memos"]["a"]=="durable");
    f.edit(timer,"notice.dismiss",f.due()[0]["fire_ms"]);
    f.boot();
    assert(f.due().empty());
    puts("PASS v2 upgrade preserves text, imports timed deadlines just once and catches up silently");
}
inline void missedBacklog(){
    // Cross both scheduler batch limits (64 fields, 16 firings per field).
    // The test clock advances without a running desktop or clock service.
    Fixture f;
    constexpr int fields=70,missed=35;
    constexpr int64_t period=86400000;
    auto alarm=f.make("alarm",{{"at","2026-03-06T09:01"},{"repeat","daily"}});
    const auto entry=alarm["data"][0];
    for(int series=0;series<2;++series){
        auto& data=alarm["data"];
        data=Json::array();
        for(int i=0;i<fields/2;++i){
            data.push_back(entry);
            data.back()["id"]="alarm"+std::to_string(i);
        }
        f.call(alarm);
    }
    const auto first=f.now+60000;
    f.now=first+period*(missed-1)+1;
    f.boot();
    for(int pass=0;pass<8;++pass){
        auto status=f.notices();
        assert(status["signals"]==0&&status["count"].get<int>()<=fields*missed);
        if(pass==0)f.boot(); // Persist and resume a partially drained queue.
    }
    assert(f.notices()["count"]==fields*missed);
    assert(f.send({{"op","notifications"}},1001)["count"]==0);
    std::map<int64_t,std::set<string>> seen;
    int offset=0;
    while(true){
        auto page=f.call({{"op","agenda"},{"mode","due"},{"limit",32},{"offset",offset}});
        for(const auto& item:page.at("items")){
            const auto when=item["fire_ms"].get<int64_t>();
            assert(item["quiet"]==true&&when==first+(missed-1-offset/fields)*period);
            assert(seen[when].insert(item["key"].get<string>()+":"+item["field"].get<string>()).second);
            ++offset;
        }
        if(!page["more"].get<bool>())break;
        assert(page["items"].size()==32);
    }
    assert(offset==fields*missed&&seen.size()==missed);
    f.boot();
    assert(f.notices()["signals"]==0&&f.notices()["count"]==fields*missed);
    f.now=first+period*missed;
    int signals=0;
    for(int pass=0;pass<3;++pass)signals+=f.notices()["signals"].get<int>();
    assert(signals==fields&&f.notices()["signals"]==0&&f.notices()["count"]==fields*(missed+1));
    puts("PASS 2450 quiet notices, restart during catch-up, full paging and 70 new signals once");
}
inline void notifications(){
    Fixture f;
    const auto start=f.now;
    const auto timer=f.create("timer",2);
    auto alarm=f.create("alarm",{{"at","2026-03-06T09:00:03"},{"repeat","daily"}});
    auto rem=f.create("reminder",{{"at","2026-03-06T09:01"}});
    auto event=f.create("event",{{"start","2026-03-06T09:04"},{"end","2026-03-06T09:10"},{"lead_minutes",1}});
    assert(f.notices()["count"]==0);
    f.now+=2000;
    assert(f.db->tick(f.now)&&f.notices()["signals"]==1&&f.notices()["signals"]==0);
    assert(f.due()[0]["key"]==timer);
    f.now+=1000;
    assert(f.notices()["signals"]==1&&f.due()[0]["key"]==alarm);
    auto first=f.due()[0];
    f.edit(alarm,"notice.snooze",first.at("fire_ms"));
    assert(f.due().size()==1);
    f.now+=60000;
    f.boot(); // no user interface running during the missed deadline
    assert(f.notices()["signals"]==0&&f.due().size()==2&&f.due()[0]["quiet"]==true);
    assert(f.state(rem,true)["reminders"]["a"]["overdue"]==true);
    f.edit(rem,"reminder.set",true);
    assert(f.due().size()==1);
    f.now=start+180000;
    assert(f.notices()["signals"]==1&&f.due()[0]["key"]==event);
    f.now=start+543000;
    assert(f.notices()["signals"]==1&&f.due()[0]["key"]==alarm);
    f.edit(alarm,"notice.dismiss",first.at("fire_ms"));
    assert(f.due().size()==2);
    f.now=start+1000;assert(f.notices()["signals"]==0);
    f.now=start+550000;assert(f.notices()["signals"]==0);
    f.now=start+2*86400000+4000;
    f.boot();
    assert(f.notices()["signals"]==0&&f.due().size()==4);
    f.edit(alarm,"alarm.set",false);
    f.now+=86400000;
    assert(f.notices()["signals"]==0&&f.due().size()==2);
    f.edit(timer,"timer.reset");
    assert(f.due().size()==1);
    auto ticket=f.call({{"op","request_delete"},{"key",event},{"rev",1}}).at("challenge");
    f.call({{"op","confirm_delete"},{"key",event},{"challenge",ticket}});
    assert(f.due().empty());
    puts("PASS timer, snooze, early event, reminder completion, reboot catch-up, repeat and no duplicate signals");
}
inline void records(){
    Fixture f;
    auto data=Json::parse(R"([
        {"id":"friend","kind":"contact","value":{"name":"secret person","phone":"secret phone",
         "email":"secret@example.test","birthday":"1960-02-29"}},
        {"id":"entry","kind":"journal","value":{"date":"2026-03-06","body":"secret entry"}},
        {"id":"text","kind":"document","value":"secret doc"},
        {"id":"price","kind":"calculator","value":"82391*3"},
        {"id":"lap","kind":"stopwatch","value":true}
    ])");
    auto row=f.call({{"op","create"},{"title","Private"},{"data",data}});
    auto key=row.at("key").get<string>();
    auto state=f.state(key);
    assert(state.at("contacts").at("friend").at("name")=="secret person");
    assert(state.at("calculators").at("price").at("result")=="247173");
    assert(state.at("documents").at("text").at("body")=="secret doc");
    auto summary=f.state(key,true).dump();
    for(auto privateValue:{"82391","247173","secret","1960","example.test"})
        assert(summary.find(privateValue)==string::npos);
    assert(f.call({{"op","list"},{"query","RIVA"}})["items"].size()==1);
    assert(f.call({{"op","list"},{"query","secret"}})["items"].empty());
    assert(f.call({{"op","list"},{"query","%"}})["items"].empty());
    assert(f.call({{"op","search"},{"query","example.test"}})["items"][0]["kinds"]["contact"]==1);
    assert(f.call({{"op","search"},{"query","secret doc"}})["items"].size()==1);
    assert(f.call({{"op","search"},{"query","secret"},{"kind","event"}})["items"].empty());
    assert(f.send({{"op","search"},{"query","secret"}},1001)["items"].empty());
    assert(f.send({{"op","inspect"},{"key",key}},1001)["error"]=="not_found");
    assert(f.call({{"op","search"},{"query","_%"}})["items"].empty());
    assert(f.send({{"op","search"},{"query",string(97,'a')}})["error"]=="invalid_filter");
    for(auto kind:{"contact","journal","document","calculator","stopwatch"}){
        auto list=f.call({{"op","list"},{"kind",kind}});
        assert(list["items"].size()==1&&list["items"][0]["key"]==key);
    }
    assert(f.send({{"op","read"},{"key",key}},1001)["error"]=="not_found");
    Json duplicate={{"op","add"},{"key",key},{"rev",1},{"data",Json::parse(
       R"([{"id":"fresh","kind":"counter","value":0},{"id":"friend","kind":"memo","value":"duplicate"}])")}};
    assert(f.send(duplicate)["error"]=="duplicate_field"&&f.state(key)==state);
    f.edit(key,"contact.update",{{"phone","secret edit"}},"friend");
    assert(f.send(duplicate)["error"]=="stale_object");
    f.edit(key,"journal.append","\nmore","entry");
    f.edit(key,"document.set","secret edited","text");
    f.edit(key,"calculator.set","3*","price");
    assert(f.state(key)["calculators"]["price"]["error"]=="invalid_expression");
    f.edit(key,"calculator.set","2+3","price");
    f.now+=1240;f.edit(key,"stopwatch.lap",nullptr,"lap");
    f.now+=300;f.edit(key,"stopwatch.pause",nullptr,"lap");
    f.now+=5000;f.boot();
    auto after=f.state(key);
    assert(after["contacts"]["friend"]["phone"]=="secret edit"&&after["contacts"]["friend"]["name"]=="secret person");
    assert(after["journals"]["entry"]["body"]=="secret entry\nmore");
    assert(after["documents"]["text"]["body"]=="secret edited");
    assert(after["calculators"]["price"]["result"]=="5");
    assert(after["stopwatches"]["lap"]["elapsed_ms"]==1540&&after["stopwatches"]["lap"]["laps_ms"][0]==1240);
    assert(after["stopwatches"]["lap"]["lap_durations_ms"]==Json::array({1240}));
    assert(after["stopwatches"]["lap"]["lap_count"]==1);
    assert(after["stopwatches"]["lap"]["state"]=="paused");
    f.edit(key,"stopwatch.start",nullptr,"lap");
    f.now+=10000;f.boot();
    assert(f.state(key)["stopwatches"]["lap"]["elapsed_ms"]==11540);
    assert(f.state(key)["stopwatches"]["lap"]["state"]=="running");
    f.edit(key,"stopwatch.lap",nullptr,"lap");
    f.now+=321;
    f.edit(key,"stopwatch.lap",nullptr,"lap");
    f.now-=800;
    f.boot();
    auto watch=f.state(key)["stopwatches"]["lap"];
    assert(watch["lap_count"]==3&&watch["elapsed_ms"]==11861);
    assert(watch["laps_ms"]==Json::array({1240,11540,11861}));
    assert(watch["lap_durations_ms"]==Json::array({1240,10300,321}));
    f.now+=800;
    f.edit(key,"stopwatch.reset",nullptr,"lap");
    assert(f.state(key)["stopwatches"]["lap"]["laps_ms"].empty());
    assert(f.state(key)["stopwatches"]["lap"]["lap_durations_ms"].empty());
    assert(f.state(key)["stopwatches"]["lap"]["lap_count"]==0);
    assert(f.state(key)["stopwatches"]["lap"]["state"]=="idle");
    assert(f.send(f.make("contact",{{"birthday","1900-02-29"}}))["error"]=="invalid_birthday");
    assert(f.send(f.make("contact",{{"email","ok"},{"command","test"}}))["error"]=="invalid_contact");
    assert(f.send(f.make("journal",{{"date","2026-11-31"},{"body","test"}}))["error"]=="invalid_date");
    assert(f.send(f.make("alarm",{{"at",1}}))["error"]=="invalid_schedule");
    assert(f.send(f.make("stopwatch",0))["error"]=="invalid_running");
    assert(f.send({{"op","action"},{"action","alarm.set"},{"key",key},{"field","friend"},
       {"rev",f.state(key)["rev"]},{"value",true}})["error"]=="invalid_action");
    puts("PASS contact patches, private journal and document edits, calculator projection, laps, isolation and rollback");
}
inline void drawing(){
    Fixture f;
    // Recreate a v4 data volume, including the old field_index view.
    // CREATE VIEW IF NOT EXISTS alone would silently leave drawings uneditable.
    const auto memo=f.create("memo","still here"),watch=f.create("stopwatch",false);
    const auto beforeMemo=f.state(memo),beforeWatch=f.state(watch);
    f.db.reset();
    sqlite3* old=nullptr;
    assert(sqlite3_open((string(f.path)+"/personal.sqlite3").c_str(),&old)==SQLITE_OK);
    assert(sqlite3_exec(old,"DROP VIEW field_index; DROP TABLE drawing_steps; DROP TABLE drawings; "
        "CREATE VIEW field_index AS SELECT owner,oid,field,kind FROM properties "
        "UNION ALL SELECT owner,oid,field,kind FROM schedules "
        "UNION ALL SELECT owner,oid,field,'contact' FROM contacts "
        "UNION ALL SELECT owner,oid,field,kind FROM entries "
        "UNION ALL SELECT owner,oid,field,'stopwatch' FROM watches; "
        "PRAGMA user_version=4;",nullptr,nullptr,nullptr)==SQLITE_OK);
    assert(sqlite3_close(old)==SQLITE_OK);
    f.boot();
    assert(f.state(memo)==beforeMemo&&f.state(watch)==beforeWatch);
    Json pen={{"tool","pen"},{"color","#1256AB"},{"w",14000},{"h",10000},{"width",32},
              {"xy",Json::array({0,100,14000,10000})}};
    assert(f.send(f.make("drawing",pen))["error"]=="invalid_drawing");
    const auto k=f.create("drawing","");
    for(auto action:personal::drawingEdits)assert(!personal::knownAction(action));
    auto cursor=[&](){return f.state(k).at("drawings").at("a").at("surface");};
    auto page=[&](int from){
        return Json{{"op","drawing.page"},{"key",k},{"field","a"},{"rev",f.state(k).at("rev")},{"from",from}};
    };
    auto invalid=[&](const Json& v){
        auto prev=f.state(k);
        auto r=f.send({{"op","action"},{"action","drawing.stroke"},{"key",k},{"field","a"},{"rev",prev.at("rev")},{"value",v}});
        assert(r.at("error")=="invalid_stroke"&&f.state(k)==prev);
    };
    const Json bad={{"tool","fill"},{"color","red"},{"width",0},{"w",13999},{"h","10000"},
        {"event","input"},{"xy",Json::array({1,2,3})}};
    for(const auto& [name,value]:bad.items()){
        auto x=pen;x[name]=value;invalid(x);
    }
    auto stale=page(0);
    const auto draw=f.edit(k,"drawing.stroke",pen);
    assert(f.send(stale)["error"]=="stale_object"&&f.send(page(0),1001)["ok"]==false);
    assert(draw.at("drawings").at("a").at("surface").at("cursor")==1&&f.state(k,true)["drawings"]["a"]==true);
    assert(draw.dump().find("#1256AB")==string::npos&&f.call(page(0))["items"][0]==pen);
    auto erase=pen;erase["tool"]="eraser";
    f.edit(k,"drawing.stroke",erase);f.edit(k,"drawing.clear");
    assert(cursor()["base"]==3&&f.send(page(0))["ok"]==false);
    f.boot();f.edit(k,"drawing.undo");
    assert(f.call(page(1))["items"][0]==erase);
    f.edit(k,"drawing.undo");
    assert(cursor()["cursor"]==1&&f.send(page(1))["ok"]==false);
    f.edit(k,"drawing.redo");
    assert(cursor()["cursor"]==2&&cursor()["tail"]==3);
    f.edit(k,"drawing.stroke",pen);
    assert(cursor()["branch"]==1&&cursor()["base"]==0&&f.call(page(2))["items"][0]==pen);
    assert(f.send({{"op","action"},{"key",k},{"action","drawing.redo"},{"rev",f.state(k).at("rev")},
                   {"field","a"}})["error"]=="nothing_to_redo");
    // Larger than the entire object projection. Pages survive a cold boot.
    Json longPath=pen;
    for(int n=0;n<2046;++n){longPath["xy"].push_back(10000+n);longPath["xy"].push_back(9000-n);}
    f.edit(k,"drawing.stroke",longPath);f.edit(k,"drawing.stroke",longPath);
    longPath["xy"].push_back(1);longPath["xy"].push_back(2);invalid(longPath);
    f.boot();
    assert(cursor()["cursor"]==5&&f.call(page(3))["items"].size()==1&&f.call(page(4))["items"].size()==1);
    assert(f.state(k).dump().size()<512);
    assert(f.state(memo)==beforeMemo&&f.state(watch)==beforeWatch);
    const auto challenge=f.call({{"op","request_delete"},{"key",k},{"rev",f.state(k).at("rev")}}).at("challenge");
    f.call({{"op","confirm_delete"},{"key",k},{"challenge",challenge}});
    assert(f.send(stale)["ok"]==false);
    f.db.reset();
    sqlite3* db=nullptr;
    assert(sqlite3_open_v2((string(f.path)+"/personal.sqlite3").c_str(),&db,SQLITE_OPEN_READONLY,nullptr)==SQLITE_OK);
    {
        sqlite3_stmt* s=nullptr;
        assert(sqlite3_prepare_v2(db,"SELECT count(*) FROM drawing_steps",-1,&s,nullptr)==SQLITE_OK);
        assert(sqlite3_step(s)==SQLITE_ROW&&sqlite3_column_int64(s,0)==0);
        sqlite3_finalize(s);
    }
    assert(sqlite3_close(db)==SQLITE_OK);
    puts("PASS v4 upgrade, local-only drawing bindings, bounded history pages, undo/redo/clear, restart and deletion");
}
inline void keypad(){
    Fixture f;
    const auto q=f.create("calculator","");
    auto press=[&](const string& key){return f.edit(q,"calculator.press",key).at("calculators").at("a");};
    auto invalid=[&](const string& key){
        auto prev=f.state(q);
        auto rejected=f.send({{"op","action"},{"action","calculator.press"},{"field","a"},
                              {"key",q},{"rev",prev.at("rev")},{"value",key}});
        assert(!rejected.at("ok").get<bool>()&&f.state(q)==prev);
    };
    for(auto key:{"1","2","+","3","*","4"})press(key);
    assert(press("=")["expression"]=="24");
    f.boot();
    assert(press("3")["expression"]=="3"); // Begin afresh after '=' survived reboot.
    assert(press("sign")["result"]=="-3");
    assert(press("square")["result"]=="9");
    press("=");f.boot();press("/");press("0");
    invalid("=");
    assert(f.state(q)["calculators"]["a"]["error"]=="division_by_zero");
    press("backspace");press("3");assert(press("=")["expression"]=="3");
    press("clear");press(".");invalid(".");press("5");press("+");
    press("(");press("1");press("0");press("0");press("%");press(")");
    assert(press("=")["result"]=="1.5");
    press("clear");press("9");assert(press("sqrt")["result"]=="3");
    press("clear");press("2");press("*");press("-");press("3");
    assert(press("=")["result"]=="-6");
    f.edit(q,"calculator.set","25");assert(press("6")["expression"]=="256");
    f.edit(q,"calculator.set","3秒");assert(press("backspace")["result"]=="3");
    invalid("55");invalid("8/2");invalid("paste");invalid("erase");invalid("");
    f.edit(q,"calculator.set",string(256,'3'));invalid("5");
    assert(f.state(q,true)["calculators"]["a"]==true);
    puts("PASS keypad keys, restart after equals, invalid buttons, math recovery and privacy");
}
inline void utilities(){
    Fixture f;
    personal::Activity cpu;
    cpu.observe(500,80,100);
    assert(!cpu.window);
    cpu.observe(1500,130,300);
    assert(cpu.window==1000&&cpu.percent==25);
    cpu.observe(2500,1,3);
    assert(!cpu.window);
    auto number=[&](string expression){return f.call({{"op","calculate"},{"expression",expression}}).at("result").get<double>();};
    assert(number(" 12 + 3 * (2+4)") == 30 && number("-3^2")==-9 && number("2^3^2")==512);
    assert(number("sqrt(81)+100*20%+2e-2")==29.02);
    assert(std::abs(number("sin(pi/2)-ln(e)"))<1e-12);
    const auto op="calculate";
    for(auto invalid:{"1/0","sqrt(-2)","exp(9999)","1e9999","123 456","2**3","0x42","ls","1;2","nan","()","1/","1e+"})
        assert(f.send({{"op",op},{"expression",invalid}})["ok"]==false);
    assert(f.send({{"op",op},{"expression",string(100,'-')+"1"}})["error"]=="expression_depth");
    auto convert=[&](string x,string a,string b){return f.send({{"op",op},{"expression",x},{"from",a},{"to",b}});};
    assert(convert("32","F","C")["display"]=="0");
    assert(convert("2.5","km","m")["result"]==2500);
    assert(convert("1","GiB","MiB")["result"]==1024);
    assert(convert("1","h","min")["result"]==60);
    assert(convert("-1","K","F")["error"]=="below_absolute_zero");
    assert(convert("1","kg","L")["error"]=="incompatible_units");
    assert(convert("5","USD","JPY")["error"]=="unknown_unit");
    assert(f.send({{"op","device"},{"path","/proc"}})["error"]=="invalid_arguments");
#ifdef __linux__
    auto info=f.call({{"op","device"}});
    assert(info["ram_bytes"]>0&&info["cpus"]>0&&info.contains("data_bytes")&&!info.contains("hostname"));
#endif
    puts("PASS bounded calculations, conversions, aggregate guest resource readings and malformed arguments");
}
} // namespace service_test
