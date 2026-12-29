#pragma once
#include "calculator.hpp"
#include "service_agenda.hpp"
#include "service_drawing.hpp"

namespace aios::personal::sql {
inline bool birthdayValid(const string& date){
    if(date.empty())return true;
    if(date.size()!=10||date[4]!='-'||date[7]!='-')return false;
    int year=0;
    for(int i=0;i<4;++i){
        if(date[i]<'0'||date[i]>'9')return false;
        year=year*10+date[i]-'0';
    }
    if(year<1)return false;
    // Birth dates are civil only. They may predate the UTC transition table.
    int64_t unused;
    return civil::parse((civil::leap(year)?"2000":"2001")+date.substr(4),true,unused);
}
inline string saveContact(sqlite3* db,uid_t uid,const string& key,const string& id,const Contact& c){
    if(!birthdayValid(c.birthday))return "invalid_birthday";
    Statement q(db,"INSERT INTO contacts VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9) ON CONFLICT(owner,oid,field) "
                   "DO UPDATE SET name=?4,phone=?5,email=?6,organization=?7,address=?8,birthday=?9");
    return q.object(uid,key).put(3,id).put(4,c.name).put(5,c.phone).put(6,c.email).put(7,c.organization)
        .put(8,c.address).put(9,c.birthday).done()?"":"storage";
}
inline string insertRecord(sqlite3* db,uid_t uid,const string& key,const Field& f,Millis now){
    if(auto s=std::get_if<Schedule>(&f.value))return saveRule(db,uid,key,f.id,*s,now);
    if(auto p=std::get_if<Contact>(&f.value))return saveContact(db,uid,key,f.id,*p);
    if(std::holds_alternative<Drawing>(f.value)){
        Statement q(db,"INSERT INTO drawings(owner,oid,field) VALUES(?1,?2,?3)");
        return q.object(uid,key).put(3,f.id).done()?"":"storage";
    }
    if(auto p=std::get_if<Stopwatch>(&f.value)){
        Statement q(db,"INSERT INTO watches VALUES(?1,?2,?3,0,CASE WHEN ?4 THEN ?5 END)");
        return q.object(uid,key).put(3,f.id).put(4,p->running).put(5,now).done()?"":"storage";
    }
    string date,body;
    if(auto journal=std::get_if<Journal>(&f.value)){
        int64_t unused;
        if(!civil::parse(journal->date,true,unused))return "invalid_date";
        date=journal->date;body=journal->body;
    }else if(auto doc=std::get_if<Document>(&f.value))body=doc->body;
    else if(auto calc=std::get_if<Calculator>(&f.value))body=calc->expression;
    else return "invalid_kind";
    Statement q(db,"INSERT INTO entries VALUES(?1,?2,?3,?4,?5,?6)");
    return q.object(uid,key).put(3,f.id).put(4,string(f.kind())).put(5,date).put(6,body).done()?"":"storage";
}
inline Millis elapsed(Statement& q,Millis now){
    return q.num(0)+(q.isNull(1)?0:std::max<Millis>(0,now-q.num(1)));
}
inline string watchAction(sqlite3* db,uid_t uid,const string& key,const string& id,
                          const string& action,Millis now){
    Statement q(db,"SELECT elapsed_ms,since_ms FROM watches WHERE owner=?1 AND oid=?2 AND field=?3");
    if(q.object(uid,key).put(3,id).step()!=SQLITE_ROW)return "not_found";
    auto ms=elapsed(q,now);
    bool running=!q.isNull(1);
    if(action=="stopwatch.start")running=true;
    else if(action=="stopwatch.pause")running=false;
    else if(action=="stopwatch.reset"){
        ms=0;running=false;
        Statement clear(db,"DELETE FROM laps WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!clear.object(uid,key).put(3,id).done())return "storage";
    }else if(action=="stopwatch.lap"){
        if(!running)return "not_running";
        Statement lap(db,"INSERT INTO laps SELECT ?1,?2,?3,count(*)+1,?4 FROM laps "
            "WHERE owner=?1 AND oid=?2 AND field=?3 HAVING count(*)<32");
        if(!lap.object(uid,key).put(3,id).put(4,ms).done())return "storage";
        if(!sqlite3_changes(db))return "lap_limit";
        // Keep the completed split as the new elapsed-time floor, even if
        // wall time goes backwards before the next observation or restart.
    }else return "invalid_action";
    Statement update(db,"UPDATE watches SET elapsed_ms=?4,since_ms=CASE WHEN ?5 THEN ?6 END "
                        "WHERE owner=?1 AND oid=?2 AND field=?3");
    return update.object(uid,key).put(3,id).put(4,ms).put(5,running).put(6,now).done()?"":"storage";
}
inline string editRecord(sqlite3* db,uid_t uid,const string& key,const string& id,const string& kind,
                         const string& action,const Json& op,Millis now){
    if(kind=="drawing")return drawingAction(db,uid,key,id,action,op);
    if(kind=="stopwatch")return op.contains("value")?"invalid_value":watchAction(db,uid,key,id,action,now);
    if(!op.contains("value"))return "invalid_value";
    const auto& value=op.at("value");
    if(scheduled(kind))return changeRule(db,uid,key,id,kind,action,value,now);
    if(kind=="contact"){
        if(action!="contact.update")return "invalid_action";
        Statement q(db,"SELECT name,phone,email,organization,address,birthday FROM contacts "
                       "WHERE owner=?1 AND oid=?2 AND field=?3");
        if(q.object(uid,key).put(3,id).step()!=SQLITE_ROW)return "not_found";
        Contact c{q.text(0),q.text(1),q.text(2),q.text(3),q.text(4),q.text(5)};
        if(!contactFields(value,c))return "invalid_contact";
        return saveContact(db,uid,key,id,c);
    }
    const bool press=kind=="calculator"&&action=="calculator.press";
    if(!press&&action!=kind+".set"&&(action!=kind+".append"||kind=="calculator"))return "invalid_action";
    if(kind=="calculator"?!expressionText(value):!memoText(value))return "invalid_value";
    Statement q(db,"SELECT body FROM entries WHERE owner=?1 AND oid=?2 AND field=?3 AND kind=?4");
    if(q.object(uid,key).put(3,id).put(4,kind).step()!=SQLITE_ROW)return "not_found";
    auto body=action==kind+".set"?string{}:q.text(0);
    if(kind=="calculator"){
        bool total=false;
        if(press){
            Statement prior(db,"SELECT EXISTS(SELECT 1 FROM calculator_totals WHERE owner=?1 AND oid=?2 AND field=?3)");
            if(prior.object(uid,key).put(3,id).step()!=SQLITE_ROW)return "storage";
            total=prior.num(0)!=0;
            if(auto issue=math::press(body,total,value.get_ref<const string&>());!issue.empty())return issue;
        }else body=value.get<string>();
        Statement latch(db,total?"INSERT OR IGNORE INTO calculator_totals VALUES(?1,?2,?3)":
                                 "DELETE FROM calculator_totals WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!latch.object(uid,key).put(3,id).done())return "storage";
    }else body+=value.get_ref<const string&>();
    if(body.size()>memoBytes)return "invalid_value";
    Statement w(db,"UPDATE entries SET body=?4 WHERE owner=?1 AND oid=?2 AND field=?3");
    return w.object(uid,key).put(3,id).put(4,body).done()?"":"storage";
}
inline bool projectRecords(sqlite3* db,uid_t uid,const string& key,Millis now,bool summary,Json& out){
    // Summary is a separate projection. Never send free text, contact
    // properties, diary bodies or typed expressions to model tools.
    if(!projectDrawings(db,uid,key,summary,out))return false;
    int rc;
    Statement schedule(db,"SELECT kind,label,start_text,end_text,zone,recurrence,last_day,fold,lead,all_day,enabled,"
                          "done,field FROM schedules WHERE owner=?1 AND oid=?2");
    schedule.object(uid,key);
    while((rc=schedule.step())==SQLITE_ROW){
        CalendarRule rule;
        if(!readRule(schedule,rule)||!progress(db,uid,key,schedule.text(12),rule))return false;
        out[group(rule.source.kind)][schedule.text(12)]=rule.state(now,summary);
    }
    if(rc!=SQLITE_DONE)return false;
    Statement contacts(db,"SELECT field,name,phone,email,organization,address,birthday FROM contacts "
                          "WHERE owner=?1 AND oid=?2");
    contacts.object(uid,key);
    while((rc=contacts.step())==SQLITE_ROW){
        Json card=true;
        if(!summary)card={{"name",contacts.text(1)},{"phone",contacts.text(2)},{"email",contacts.text(3)},
             {"organization",contacts.text(4)},{"address",contacts.text(5)},{"birthday",contacts.text(6)}};
        out["contacts"][contacts.text(0)]=std::move(card);
    }
    if(rc!=SQLITE_DONE)return false;
    Statement entries(db,"SELECT field,kind,entry_day,body FROM entries WHERE owner=?1 AND oid=?2");
    entries.object(uid,key);
    while((rc=entries.step())==SQLITE_ROW){
        auto id=entries.text(0),kind=entries.text(1);
        Json value=true;
        if(kind=="journal")value={{"date",entries.text(2)}};
        if(!summary){
            if(kind=="calculator"){
                const auto expression=entries.text(3);
                double number;
                const auto error=math::Parser(expression).evaluate(number);
                value={{"expression",expression},{"result",error.empty()?math::format(number):""},
                       {"error",expression.empty()?"":error}};
            }else if(kind=="journal")value["body"]=entries.text(3);
            else value={{"body",entries.text(3)}};
        }
        out[group(kind)][id]=std::move(value);
    }
    if(rc!=SQLITE_DONE)return false;
    Statement watches(db,"SELECT elapsed_ms,since_ms,field FROM watches WHERE owner=?1 AND oid=?2");
    watches.object(uid,key);
    while((rc=watches.step())==SQLITE_ROW){
        const auto id=watches.text(2);
        Json times=Json::array(),durations=Json::array();
        Millis previous=0;
        Statement laps(db,"SELECT elapsed_ms FROM laps WHERE owner=?1 AND oid=?2 AND field=?3 ORDER BY position");
        laps.object(uid,key).put(3,id);
        while((rc=laps.step())==SQLITE_ROW){
            const Millis split=std::max<Millis>(previous,laps.num(0));
            durations.push_back(split-previous);
            times.push_back(split);
            previous=split;
        }
        if(rc!=SQLITE_DONE)return false;
        const auto ms=std::max(previous,elapsed(watches,now));
        const bool running=!watches.isNull(1);
        const auto phase=running?"running":(ms||!times.empty())?"paused":"idle";
        out["stopwatches"][id]={{"elapsed_ms",ms},{"running",running},{"state",phase},
                                {"lap_count",times.size()},{"laps_ms",std::move(times)},
                                {"lap_durations_ms",std::move(durations)}};
    }
    return rc==SQLITE_DONE;
}
} // namespace aios::personal::sql
