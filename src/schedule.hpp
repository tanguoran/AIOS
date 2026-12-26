#pragma once
#include "civil_time.hpp"
#include "personal_data.hpp"

namespace aios::personal {
struct Occurrence {
    int64_t day=0,start=0,end=0; // Original civil day and absolute UTC interval, in seconds.
};
struct CalendarRule {
    Schedule source;
    const civil::Zone* zone=nullptr;
    int64_t start=-1,end=-1,until=-1;
    int64_t through=-1; // Completed prefix of a recurring reminder series.
    bool recurringTask()const{return source.kind=="reminder"&&source.repeat!="once";}
    int64_t firstDay()const{return start/civil::day*civil::day;}
    bool timed()const{return start>=0;}
    bool active()const{return timed()&&source.enabled&&!source.done;}
    bool notifies()const{return active()&&(source.kind!="event"||source.lead>=0);}
    int64_t lead()const{return int64_t(std::max(source.lead,0))*60;}
    string validate(const Schedule& input){
        *this=CalendarRule();
        source=input;
        zone=civil::zone(source.zone);
        if(!zone)return "invalid_zone";
        if(recurringTask()&&source.done)return "use_reminder_set";
        if(source.start.empty())return source.kind=="reminder"?"":"missing_start";
        if(!civil::parse(source.start,source.allDay,start))return "invalid_start";
        if(source.kind=="event"){
            if(!civil::parse(source.end,source.allDay,end)||end<=start||end-start>366*civil::day)
                return "invalid_end";
        }else end=start;
        if(!source.until.empty()&&(source.repeat=="once"||!civil::parse(source.until,true,until)||until<firstDay()))
            return "invalid_until";
        if(!source.allDay){
            for(auto t:{start,end}){
                auto candidates=civil::resolve(*zone,t);
                if(candidates.gap())return "nonexistent_time";
                if(candidates.fold()&&source.fold.empty())return "ambiguous_time";
            }
        }
        Occurrence occurrence;
        if(!make(firstDay(),occurrence))return "invalid_interval";
        if(source.repeat=="weekdays"&&until>=0){
            auto w=civil::weekday(start);
            if(w>5&&firstDay()+(8-w)*civil::day>until)return "invalid_until";
        }
        return {};
    }
    bool matches(int64_t day)const{
        if(!timed()||day<firstDay()||(until>=0&&day>until)||day>=civil::date(2100,1,1))return false;
        const auto& repeat=source.repeat;
        if(repeat=="once")return day==firstDay();
        if(repeat=="daily")return true;
        if(repeat=="weekdays")return civil::weekday(day)<=5;
        if(repeat=="weekly")return (day-firstDay())%(7*civil::day)==0;
        auto first=civil::parts(firstDay()),current=civil::parts(day);
        return current.dom==first.dom&&(repeat=="monthly"||current.month==first.month);
    }
    bool make(int64_t day,Occurrence& out)const{
        auto shift=day-firstDay();
        auto toUtc=[&](int64_t wall){
            return source.allDay?civil::boundary(*zone,wall):civil::resolve(*zone,wall).pick(source.fold=="later");
        };
        out={day,toUtc(start+shift),toUtc(end+shift)};
        return out.start>=0&&out.end>=out.start&&(source.kind!="event"||out.end>out.start);
    }
    template<class Visitor>
    void visit(int64_t fromDay,int64_t throughDay,Visitor visitor)const{
        if(!timed())return;
        throughDay=std::min(throughDay,civil::date(2100,1,1)-civil::day);
        if(until>=0)throughDay=std::min(throughDay,until);
        if(source.repeat=="once")throughDay=std::min(throughDay,firstDay());
        for(auto day=std::max(fromDay,firstDay());day<=throughDay;day+=civil::day){
            Occurrence row;
            // Invalid recurrences, e.g. 31 February or a DST gap, are skipped.
            if(matches(day)&&make(day,row)&&!visitor(row))return;
        }
    }
    bool currentTask(Occurrence& row)const{
        bool found=false;
        visit(through<0?firstDay():through+civil::day,civil::date(2100,1,1),[&](const Occurrence& item){
            row=item;
            found=true;
            return false;
        });
        return found;
    }
    // Seek from the current local day, never replay a series from its origin.
    int64_t nextFire(int64_t afterMs)const{
        if(!notifies())return -1;
        if(recurringTask()){
            Occurrence current;
            return currentTask(current)&&current.start*1000>afterMs?current.start*1000:-1;
        }
        int64_t when=civil::local(*zone,afterMs/1000+lead());
        int64_t day=std::max(firstDay(),(when/civil::day-1)*civil::day);
        int64_t next=-1;
        visit(day,civil::date(2100,1,1),[&](const Occurrence& row){
            int64_t t=(row.start-lead())*1000;
            if(t<=afterMs)return true;
            next=t;
            return false;
        });
        return next;
    }
    Json state(int64_t now,bool summary)const{
        Json out={{"zone",source.zone}};
        if(!summary)out["label"]=source.label;
        if(!source.fold.empty())out["fold"]=source.fold;
        if(source.kind=="event"){
            out["start"]=source.start;out["end"]=source.end;
            out["all_day"]=source.allDay;out["lead_minutes"]=source.lead;
        }else{
            if(timed())out["at"]=source.start;
            if(source.kind=="alarm")out["enabled"]=source.enabled;
            else{
                Occurrence row;
                bool pending=timed()&&currentTask(row);
                out["done"]=source.done||(recurringTask()&&!pending);
                out["all_day"]=source.allDay;
                out["overdue"]=active()&&pending&&row.start*1000<=now;
                if(recurringTask()){
                    out["first_at"]=source.start;
                    if(through>=0)out["completed_through"]=civil::iso(through,true);
                    if(pending||through>=0)out["at"]=civil::iso((pending?row.day:through)+start-firstDay(),source.allDay);
                }
            }
        }
        out["repeat"]=source.repeat;
        if(!source.until.empty())out["until"]=source.until;
        return out;
    }
};
} // namespace aios::personal
