#pragma once
// One interpretation of civil dates for all AIOS services. No process-global
// TZ, locale, environment, network or WebKit dependency. UTC seconds on input
// and output, local seconds only while performing Gregorian calendar math.
#include "zone_table.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>

namespace aios::civil {
using std::string;
using std::string_view;
using Zone=data::Zone;
inline constexpr const char* home="Asia/Tokyo";
inline constexpr int64_t day=86400;
inline constexpr int64_t limit=4133980800LL; // 2101-01-01 UTC, one year of guard data
inline const Zone* zone(string_view id){
    auto z=std::lower_bound(std::begin(data::zones),std::end(data::zones),id,
        [](const Zone& z,string_view key){return z.name<key;});
    return z!=std::end(data::zones)&&id==z->name?z:nullptr;
}
inline int offset(const Zone& z,int64_t utc){
    const auto* start=data::changes+z.index;
    auto* end=std::upper_bound(start,start+z.count,utc,[](int64_t t,const data::Change& c){return t<c.utc;});
    return (end==start?start:end-1)->offset;
}
inline int64_t local(const Zone& z,int64_t utc){return utc+offset(z,utc);}
inline bool leap(int y){return y%4==0&&(y%100!=0||y%400==0);}
inline int length(int y,int m){
    constexpr int months[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    return months[m]+int(m==2&&leap(y));
}
inline int before(int y){
    auto leapDays=[](int last){return last/4-last/100+last/400;};
    return 365*(y-1970)+leapDays(y-1)-leapDays(1969);
}
inline int64_t date(int y,int m,int d){
    int n=before(y)+d-1;
    for(int i=1;i<m;++i)n+=length(y,i);
    return n*day;
}
struct Parts { int year,month,dom; };
inline Parts parts(int64_t wall){
    int days=int(wall/day);
    int y=1970+days/365;
    if(before(y)>days)--y;
    int m=1;
    days-=before(y);
    while(m<12&&days>=length(y,m)){days-=length(y,m);++m;}
    return {y,m,days+1};
}
inline int weekday(int64_t wall){return int((wall/day+3)%7)+1;} // Monday=1
inline string iso(int64_t wall,bool dateOnly=false){
    if(wall<0||wall>=limit+day)return {};
    const auto p=parts(wall);
    char out[48];
    std::snprintf(out,sizeof(out),"%04d-%02d-%02dT%02d:%02d:%02d",p.year,p.month,p.dom,
                  int(wall/3600%24),int(wall/60%60),int(wall%60));
    return string(out,dateOnly?10u:19u);
}
inline bool parse(string_view s,bool dateOnly,int64_t& wall){
    if(dateOnly?s.size()!=10:(s.size()!=16&&s.size()!=19))return false;
    if(s[4]!='-'||s[7]!='-'||(!dateOnly&&(s[10]!='T'||s[13]!=':'||(s.size()==19&&s[16]!=':'))))
        return false;
    auto read=[&](size_t i,int digits=2){
        int n=0;
        while(digits--){char c=s[i++];if(c<'0'||c>'9')return -1;n=10*n+c-'0';}
        return n;
    };
    int y=read(0,4),m=read(5),d=read(8);
    if(y<1971||y>2099||m<1||m>12||d<1||d>length(y,m))return false;
    int h=dateOnly?0:read(11),mi=dateOnly?0:read(14),sec=s.size()==19?read(17):0;
    if(h<0||h>=24||mi<0||mi>=60||sec<0||sec>=60)return false;
    wall=date(y,m,d)+h*3600+mi*60+sec;
    return true;
}
struct Instants {
    int64_t first=-1,last=-1;
    bool gap()const{return first<0;}
    bool fold()const{return first!=last;}
    int64_t pick(bool later)const{return later?last:first;}
};
// Solve UTC + offset(UTC) = local. Enumerating adjacent transition intervals
// handles half-hour DST, historical second offsets and skipped civil dates.
inline Instants resolve(const Zone& z,int64_t wall){
    Instants result;
    const auto* begin=data::changes+z.index;
    const auto* end=begin+z.count;
    auto* it=std::upper_bound(begin,end,wall-day,[](int64_t t,const data::Change& c){return t<c.utc;});
    if(it!=begin)--it;
    for(;it!=end&&it->utc<=wall+day;++it){
        auto utc=wall-it->offset;
        if(utc<it->utc||utc>=limit||(it+1!=end&&utc>=(it+1)->utc))continue;
        if(result.gap())result.first=utc;
        result.last=utc;
    }
    return result;
}
// A calendar range starts at the first instant with that date. Midnight
// skipped by a zone change does not silently shift an appointment.
inline int64_t boundary(const Zone& z,int64_t midnight){
    auto t=resolve(z,midnight);
    if(!t.gap())return t.first;
    const auto* begin=data::changes+z.index;
    for(auto it=begin+1;it!=begin+z.count;++it){
        if(int64_t(it->utc)+(it-1)->offset<=midnight&&int64_t(it->utc)+it->offset>=midnight)
            return it->utc;
    }
    return -1;
}
} // namespace aios::civil
