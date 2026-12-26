#pragma once
#include "schedule.hpp"
#include "personal_sql.hpp"
#include <array>
#include <map>
#include <vector>

namespace aios::personal::sql {
inline int64_t dayFloor(int64_t t){return t/civil::day*civil::day;}
inline bool readRule(Statement& q,CalendarRule& rule){
    Schedule s;
    s.kind=q.text(0);s.label=q.text(1);s.start=q.text(2);s.end=q.text(3);s.zone=q.text(4);
    s.repeat=q.text(5);s.until=q.text(6);s.fold=q.text(7);s.lead=int(q.num(8));
    s.allDay=q.num(9);s.enabled=q.num(10);s.done=q.num(11);
    return rule.validate(s).empty();
}
inline bool progress(sqlite3* db,uid_t uid,const string& key,const string& id,CalendarRule& rule){
    if(!rule.recurringTask())return true;
    Statement q(db,"SELECT max(civil_day) FROM completed_reminders WHERE owner=?1 AND oid=?2 AND field=?3");
    if(q.object(uid,key).put(3,id).step()!=SQLITE_ROW)return false;
    rule.through=q.isNull(0)?-1:q.num(0);
    return true;
}
inline bool getRule(sqlite3* db,uid_t uid,const string& key,const string& id,CalendarRule& rule){
    Statement q(db,"SELECT kind,label,start_text,end_text,zone,recurrence,last_day,fold,lead,all_day,enabled,done "
                   "FROM schedules WHERE owner=?1 AND oid=?2 AND field=?3");
    return q.object(uid,key).put(3,id).step()==SQLITE_ROW&&readRule(q,rule)&&progress(db,uid,key,id,rule);
}
inline bool setPending(sqlite3* db,uid_t uid,const string& key,const string& id,
                       const string& kind,Millis fire,Millis now){
    if(fire<0){
        Statement q(db,"DELETE FROM pending WHERE owner=?1 AND oid=?2 AND field=?3");
        return q.object(uid,key).put(3,id).done();
    }
    Statement q(db,"INSERT INTO pending VALUES(?1,?2,?3,?4,?5,?6) ON CONFLICT(owner,oid,field) "
                   "DO UPDATE SET fire_ms=excluded.fire_ms,installed_ms=excluded.installed_ms");
    return q.object(uid,key).put(3,id).put(4,kind).put(5,fire).put(6,now).done();
}
inline bool clearDue(sqlite3* db,uid_t uid,const string& key,const string& id){
    Statement q(db,"DELETE FROM notices WHERE owner=?1 AND oid=?2 AND field=?3");
    return q.object(uid,key).put(3,id).done();
}
inline string saveRule(sqlite3* db,uid_t uid,const string& key,const string& id,
                       const Schedule& s,Millis now,bool reschedule=true){
    CalendarRule rule;
    if(auto issue=rule.validate(s);!issue.empty())return issue;
    Statement q(db,"INSERT INTO schedules VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15) "
        "ON CONFLICT(owner,oid,field) DO UPDATE SET label=?5,start_text=?6,end_text=?7,zone=?8,recurrence=?9,"
        "last_day=?10,fold=?11,lead=?12,all_day=?13,enabled=?14,done=?15 WHERE kind=?4");
    if(!q.object(uid,key).put(3,id).put(4,s.kind).put(5,s.label).put(6,s.start).put(7,s.end).put(8,s.zone)
        .put(9,s.repeat).put(10,s.until).put(11,s.fold).put(12,s.lead).put(13,s.allDay)
        .put(14,s.enabled).put(15,s.done).done()||sqlite3_changes(db)!=1)return "storage";
    if(!reschedule)return {};
    // Tasks stay outstanding until completed. Repeating alarms/events
    // start at the next occurrence after installation.
    if(!progress(db,uid,key,id,rule))return "storage";
    Millis fire=rule.nextFire(s.repeat=="once"||rule.recurringTask()?0:now-1);
    if(!clearDue(db,uid,key,id)||!setPending(db,uid,key,id,s.kind,fire,now))return "storage";
    return {};
}
inline string changeRule(sqlite3* db,uid_t uid,const string& key,const string& id,const string& kind,
                         const string& action,const Json& value,Millis now){
    CalendarRule old;
    if(!getRule(db,uid,key,id,old)||kind!=old.source.kind)return "not_found";
    Schedule s=old.source;
    if((kind=="reminder"||kind=="alarm")&&action==kind+".set"&&!value.is_boolean())return "invalid_value";
    if(action==kind+".update"){
        if(auto error=scheduleFields(value,s);!error.empty())return error;
        if(kind=="reminder"&&s.repeat!="once"&&value.contains("done"))return "use_reminder_set";
    }else if(action=="reminder.set"&&old.recurringTask()&&value.is_boolean()){
        // Revision was checked by the enclosing transaction. Each check
        // advances just the first uncompleted day. Undo reopens the last.
        if(value.get<bool>()){
            Occurrence row;
            if(!old.currentTask(row))return "series_complete";
            Statement q(db,"INSERT INTO completed_reminders VALUES(?1,?2,?3,?4,?5)");
            if(!q.object(uid,key).put(3,id).put(4,row.day).put(5,now).done())return "storage";
        }else{
            if(old.through<0)return "no_completed_occurrence";
            Statement q(db,"DELETE FROM completed_reminders WHERE owner=?1 AND oid=?2 AND field=?3 AND civil_day=?4");
            if(!q.object(uid,key).put(3,id).put(4,old.through).done()||sqlite3_changes(db)!=1)return "storage";
        }
        return saveRule(db,uid,key,id,s,now);
    }else if(action=="reminder.set"&&kind=="reminder"&&value.is_boolean())s.done=value.get<bool>();
    else if(action=="alarm.set"&&kind=="alarm"&&value.is_boolean())s.enabled=value.get<bool>();
    else return "invalid_action";
    auto previous=old.source;
    previous.label=s.label;
    CalendarRule before,after;
    if(auto error=after.validate(s);!error.empty())return error;
    if(!before.validate(previous).empty())return "storage";
    return saveRule(db,uid,key,id,s,now,before.state(now,true)!=after.state(now,true));
}
// A single Core event loop owns this queue. Inserting the notice and
// advancing its cursor commit together, including after loss of power.
inline bool collectDue(sqlite3* db,Millis now,Millis started){
    struct Due {uid_t uid;string key,id,kind;Millis fire,installed;};
    std::vector<Due> due;
    {
        Statement q(db,"SELECT owner,oid,field,kind,fire_ms,installed_ms FROM pending "
                       "WHERE fire_ms<=?1 ORDER BY fire_ms LIMIT 64");
        q.put(1,now);
        int rc;
        while((rc=q.step())==SQLITE_ROW)
            due.push_back({uid_t(q.num(0)),q.text(1),q.text(2),q.text(3),q.num(4),q.num(5)});
        if(rc!=SQLITE_DONE)return false;
    }
    if(due.empty())return true;
    Transaction tx(db);
    if(!tx.active)return false;
    for(const auto& d:due){
        CalendarRule rule;
        if(d.kind!="timer"&&!getRule(db,d.uid,d.key,d.id,rule))return false;
        auto fire=d.fire;
        // Bound work on one pass, but keep the next overdue occurrence in
        // the durable queue. A long offline interval never floods the UI.
        for(int i=0;i<16&&fire>=0&&fire<=now;++i){
            bool quiet=fire<=started||fire<=d.installed||(d.kind=="reminder"&&rule.source.allDay);
            Statement q(db,"INSERT OR IGNORE INTO notices VALUES(?1,?2,?3,?4,?5,?5,?6,?7,0)");
            if(!q.object(d.uid,d.key).put(3,d.id).put(4,d.kind).put(5,fire).put(6,quiet).put(7,!quiet).done())return false;
            fire=d.kind=="timer"?-1:rule.nextFire(fire);
        }
        if(!setPending(db,d.uid,d.key,d.id,d.kind,fire,d.installed))return false;
    }
    return tx.finish();
}
inline string noticeAction(sqlite3* db,uid_t uid,const string& key,const string& id,
                           const string& action,const Json& value,Millis now){
    if(!integer(value,1,INT64_MAX))return "invalid_notice";
    bool snooze=action=="notice.snooze";
    if(!snooze&&action!="notice.dismiss")return "invalid_action";
    Statement q(db,"UPDATE notices SET dismissed=?5,ping=?6,visible_ms=CASE WHEN ?6 THEN ?7 ELSE visible_ms END,"
        "silent=0 WHERE owner=?1 AND oid=?2 AND field=?3 AND fire_ms=?4 AND dismissed=0 AND visible_ms<=?8");
    if(!q.object(uid,key).put(3,id).put(4,value.get<Millis>()).put(5,!snooze)
        .put(6,snooze).put(7,now+9*60000).put(8,now).done())return "storage";
    return sqlite3_changes(db)==1?"":"stale_notice";
}
// A desktop only claims signals from this boot. A missed signal is still
// visible in the inbox and can be dismissed manually. Reading it has no side effect.
inline Json notifications(sqlite3* db,uid_t uid,Millis now,Millis started){
    Statement q(db,"SELECT count(*),sum(ping AND visible_ms>?3) FROM notices WHERE owner=?1 "
                   "AND dismissed=0 AND visible_ms<=?2");
    if(q.put(1,uid).put(2,now).put(3,started).step()!=SQLITE_ROW)return {{"ok",false},{"error","storage"}};
    const auto count=q.num(0),signals=q.num(1);
    if(signals){
        Statement mark(db,"UPDATE notices SET ping=0 WHERE owner=?1 AND ping=1 AND visible_ms<=?2");
        if(!mark.put(1,uid).put(2,now).done())return {{"ok",false},{"error","storage"}};
    }
    return {{"ok",true},{"count",count},{"signals",signals}};
}
inline Json dueList(sqlite3* db,uid_t uid,Millis now,Millis started,const civil::Zone& zone,int offset,int page){
    Statement q(db,"SELECT o.oid,o.title,o.revision,n.field,n.kind,n.fire_ms,n.visible_ms,n.silent "
        "FROM notices n JOIN objects o ON o.owner=n.owner AND o.oid=n.oid WHERE n.owner=?1 AND n.dismissed=0 "
        "AND n.visible_ms<=?2 ORDER BY n.visible_ms DESC,n.oid,n.field,n.fire_ms LIMIT ?3 OFFSET ?4");
    q.put(1,uid).put(2,now).put(3,page+1).put(4,offset);
    Json items=Json::array();
    int rc;
    while((rc=q.step())==SQLITE_ROW&&int(items.size())<page){
        auto when=q.num(6);
        items.push_back({{"key",q.text(0)},{"title",q.text(1)},{"rev",q.num(2)},{"field",q.text(3)},
                         {"kind",q.text(4)},{"fire_ms",q.num(5)},{"at",civil::iso(civil::local(zone,when/1000))},
                         {"quiet",q.num(7)!=0||when<=started}});
    }
    if(rc!=SQLITE_DONE&&rc!=SQLITE_ROW)return {{"ok",false},{"error","storage"}};
    return {{"ok",true},{"zone",zone.name},{"items",std::move(items)},{"more",rc==SQLITE_ROW}};
}
// Range projection shares the reminder ID and revision. Never create
// shadow events. Keep only the requested page while walking daily series.
// Free/busy is a projection over event intervals, never a list of personal
// records. Merge before pagination, including touching intervals so a page
// boundary cannot produce an apparent opening or leak the number of events.
struct BusyTimes {
    std::map<int64_t,int64_t> spans;
    void occupy(int64_t begin,int64_t end){
        if(begin>=end)return;
        auto it=spans.lower_bound(begin);
        if(it!=spans.begin()&&std::prev(it)->second>=begin)--it;
        while(it!=spans.end()&&it->first<=end){
            begin=std::min(begin,it->first);
            end=std::max(end,it->second);
            it=spans.erase(it);
        }
        spans.emplace_hint(it,begin,end);
    }
    Json page(const civil::Zone& zone,int64_t day,int64_t finish,int offset,int count)const{
        Json items=Json::array();
        auto it=spans.begin();
        for(;it!=spans.end()&&offset>0;--offset)++it;
        for(;it!=spans.end()&&count>0;--count,++it){
            const auto [start,end]=*it;
            items.push_back({{"start",civil::iso(civil::local(zone,start))},
                {"end",civil::iso(civil::local(zone,end))},{"start_utc",civil::iso(start)+"Z"},
                {"end_utc",civil::iso(end)+"Z"}});
        }
        return {{"ok",true},{"mode","busy"},{"zone",zone.name},{"date",civil::iso(day,true)},
                {"end_exclusive",civil::iso(finish,true)},{"items",std::move(items)},{"more",it!=spans.end()}};
    }
};
// One traversal for the whole visible month. Repeated occurrences contribute
// independently. A multi-day event occupies each touched day exactly once.
// Midnight in the reader's zone need not be 24 hours after the previous one.
struct MonthCounts {
    struct Day { int events=0,pending=0,alarms=0; };
    std::array<Day,31> counts{};
    std::array<int64_t,32> utc{};
    int64_t first=0;
    int length=0;
    void init(const civil::Zone& zone,int64_t date){
        const auto parts=civil::parts(date);
        first=civil::date(parts.year,parts.month,1);
        length=civil::length(parts.year,parts.month);
        for(int i=0;i<=length;++i)utc[i]=civil::boundary(zone,first+i*civil::day);
    }
    void add(const CalendarRule& rule,const Occurrence& row,int64_t start,int64_t end){
        const auto& s=rule.source;
        if(s.kind=="reminder"&&(s.done||row.day<=rule.through))return;
        if(s.kind!="event")end=start+1;
        for(int i=0;i<length;++i){
            const auto low=s.allDay?first+i*civil::day:utc[i];
            const auto high=s.allDay?low+civil::day:utc[i+1];
            if(start>=high||end<=low||high<=low)continue;
            auto& day=counts[i];
            if(s.kind=="event")++day.events;
            else if(s.kind=="reminder")++day.pending;
            else ++day.alarms;
        }
    }
    Json result(const civil::Zone& zone,Millis now)const{
        Json days=Json::array();
        for(int i=0;i<length;++i){
            const auto& c=counts[i];
            days.push_back({{"day",i+1},{"events",c.events},{"pending",c.pending},{"alarms",c.alarms}});
        }
        return {{"ok",true},{"mode","month"},{"zone",zone.name},{"date",civil::iso(first,true)},
                {"today",civil::iso(civil::local(zone,now/1000),true)},{"weekday",civil::weekday(first)},
                {"days",std::move(days)}};
    }
};
inline Json agenda(sqlite3* db,uid_t uid,const Json& args,Millis now,Millis started){
    if(!only(args,{"op","mode","date","days","offset","zone","limit"})||
       !strings(args,{"mode","zone","date"})||
       (args.contains("offset")&&!integer(args.at("offset"),0,1000000))||
       (args.contains("limit")&&!integer(args.at("limit"),1,32))||
       (args.contains("days")&&!integer(args.at("days"),1,42)))return {{"ok",false},{"error","invalid_query"}};
    auto* zone=civil::zone(args.value("zone",string(civil::home)));
    if(!zone)return {{"ok",false},{"error","invalid_zone"}};
    int offset=args.value("offset",0),page=args.value("limit",24);
    auto mode=args.value("mode","calendar");
    if(mode=="due"&&!args.contains("date")&&!args.contains("days"))
        return dueList(db,uid,now,started,*zone,offset,page);
    const bool busy=mode=="busy",monthly=mode=="month";
    if(mode!="calendar"&&!busy&&!monthly)return {{"ok",false},{"error","invalid_mode"}};
    if(monthly&&(args.contains("days")||args.contains("offset")||args.contains("limit")))
        return {{"ok",false},{"error","invalid_query"}};
    auto day=dayFloor(civil::local(*zone,now/1000));
    if(args.contains("date")&&!civil::parse(args.at("date").get_ref<const string&>(),true,day))
        return {{"ok",false},{"error","invalid_date"}};
    if(day<civil::date(1971,1,1)||day>=civil::date(2100,1,1))return {{"ok",false},{"error","invalid_date"}};
    MonthCounts month;
    if(monthly){month.init(*zone,day);day=month.first;}
    auto finish=day+(monthly?month.length:args.value("days",1))*civil::day;
    if(finish>civil::date(2100,1,1))return {{"ok",false},{"error","invalid_date"}};
    auto low=civil::boundary(*zone,day),high=civil::boundary(*zone,finish);
    if(low<0||high<=low)return {{"ok",false},{"error","nonexistent_date"}};
    // Expand each rule once over the requested interval, including events
    // already in progress at the left edge. Keep only numeric sort keys in
    // a bounded heap. Load titles and object identities only for this page.
    using Candidate=std::array<int64_t,4>; // display day, UTC priority, rowid, occurrence day
    const size_t keep=size_t(offset+page+1);
    std::vector<Candidate> found;
    BusyTimes occupied;
    Statement scan(db,"SELECT kind,'',start_text,end_text,zone,recurrence,last_day,fold,"
                      "lead,all_day,enabled,done,rowid,oid,field FROM schedules "
                      "WHERE owner=?1 AND start_text<>'' AND enabled=1 AND (?2=0 OR kind='event')");
    scan.put(1,uid).put(2,busy);
    int rc;
    while((rc=scan.step())==SQLITE_ROW){
        CalendarRule rule;
        if(!readRule(scan,rule))return {{"ok",false},{"error","corrupt"}};
        if(monthly&&rule.recurringTask()&&!progress(db,uid,scan.text(13),scan.text(14),rule))
            return {{"ok",false},{"error","storage"}};
        const auto& s=rule.source;
        const auto duration=rule.end-rule.start;
        rule.visit(dayFloor(day-duration)-2*civil::day,finish+2*civil::day,[&](const Occurrence& row){
            auto start=s.allDay?row.day:row.start,end=s.allDay?row.day+duration:row.end;
            auto a=s.allDay?day:low,b=s.allDay?finish:high;
            if(start>=b||(start<a&&end<=a))return true;
            if(monthly){month.add(rule,row,start,end);return true;}
            if(busy){
                // All-day events float with the reader's date. Midnight
                // boundaries can be 23 or 25 hours apart across DST changes.
                start=std::max(a,start);end=std::min(b,end);
                occupied.occupy(s.allDay?civil::boundary(*zone,start):start,
                                s.allDay?civil::boundary(*zone,end):end);
                return true;
            }
            auto shown=s.allDay?row.day:dayFloor(civil::local(*zone,start));
            Candidate item={std::max(day,shown),s.allDay?0:row.start,scan.num(12),row.day};
            if(found.size()==keep){
                if(item>=found.front())return true;
                std::pop_heap(found.begin(),found.end());
                found.pop_back();
            }
            found.push_back(item);
            std::push_heap(found.begin(),found.end());
            return true;
        });
    }
    if(rc!=SQLITE_DONE)return {{"ok",false},{"error","storage"}};
    if(monthly)return month.result(*zone,now);
    if(busy)return occupied.page(*zone,day,finish,offset,page);
    std::sort_heap(found.begin(),found.end());
    Json items=Json::array();
    for(size_t i=size_t(offset);i<found.size()&&int(items.size())<page;++i){
        Statement q(db,"SELECT s.kind,s.label,s.start_text,s.end_text,s.zone,s.recurrence,s.last_day,s.fold,"
            "s.lead,s.all_day,s.enabled,s.done,s.oid,s.field,o.title,o.revision "
            "FROM schedules s JOIN objects o ON o.owner=s.owner AND o.oid=s.oid "
            "WHERE s.owner=?1 AND s.rowid=?2");
        CalendarRule rule;
        Occurrence row;
        if(q.put(1,uid).put(2,found[i][2]).step()!=SQLITE_ROW||!readRule(q,rule)||
           !progress(db,uid,q.text(12),q.text(13),rule)||!rule.make(found[i][3],row))
            return {{"ok",false},{"error","storage"}};
        const auto& s=rule.source;
        Json entry={{"key",q.text(12)},{"field",q.text(13)},{"title",q.text(14)},{"rev",q.num(15)},
                    {"kind",s.kind},{"source_zone",s.zone},{"all_day",s.allDay},
                    {"start",civil::iso(s.allDay?row.day:civil::local(*zone,row.start),s.allDay)}};
        if(!s.allDay)entry["start_utc"]=civil::iso(row.start)+"Z";
        if(s.kind=="event")entry["end"]=civil::iso(s.allDay?row.day+rule.end-rule.start:
                                                   civil::local(*zone,row.end),s.allDay);
        if(s.kind=="reminder"){
            Occurrence current;
            entry["done"]=s.done||row.day<=rule.through;
            entry["current"]=!s.done&&rule.currentTask(current)&&current.day==row.day;
            if(rule.recurringTask())entry["repeat"]=s.repeat;
        }
        items.push_back(std::move(entry));
    }
    return {{"ok",true},{"zone",zone->name},{"date",civil::iso(day,true)},{"end_exclusive",civil::iso(finish,true)},
            {"weekday",civil::weekday(day)},{"items",std::move(items)},{"more",found.size()==keep}};
}
} // namespace aios::personal::sql
