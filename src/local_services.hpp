#pragma once
#include "civil_time.hpp"
#include "personal_data.hpp"
#include <cstdio>
#include <sys/statvfs.h>
#ifdef __linux__
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace aios::personal {
inline Json clockSample(const civil::Zone& z,int64_t utc){
    auto wall=civil::local(z,utc);
    auto day=civil::parts(wall);
    Json sample={{"zone",z.name},{"local",civil::iso(wall)},{"offset_seconds",wall-utc},
                 {"weekday",civil::weekday(wall)},{"month_days",civil::length(day.year,day.month)},
                 {"month_starts_on",civil::weekday(civil::date(day.year,day.month,1))}};
    auto candidates=civil::resolve(z,wall);
    if(candidates.fold())sample["fold"]=utc==candidates.first?"earlier":"later";
    return sample;
}
inline Json clockQuery(const Json& args,int64_t nowMs){
    if(!only(args,{"op","zone","at","fold","zones"})||!strings(args,{"zone","at","fold"})||
       (args.contains("fold")&&(!args.contains("at")||(args.at("fold")!="earlier"&&args.at("fold")!="later"))))
        return {{"ok",false},{"error","invalid_time"}};
    const auto* base=civil::zone(args.value("zone",string(civil::home)));
    if(!base)return {{"ok",false},{"error","invalid_zone"}};
    auto utc=nowMs/1000;
    if(args.contains("at")){
        int64_t wall;
        if(!civil::parse(args.at("at").get_ref<const string&>(),false,wall))
            return {{"ok",false},{"error","invalid_time"}};
        auto times=civil::resolve(*base,wall);
        if(times.gap())return {{"ok",false},{"error","nonexistent_time"}};
        if(times.fold()&&!args.contains("fold"))
            return {{"ok",false},{"error","ambiguous_time"},{"choices",{"earlier","later"}}};
        utc=times.pick(args.value("fold","")=="later");
    }
    if(utc<civil::day||utc>=civil::limit-civil::day)return {{"ok",false},{"error","clock_range"}};
    Json out={{"ok",true},{"utc",civil::iso(utc)+"Z"},{"unix",utc},{"origin",clockSample(*base,utc)}};
    if(args.contains("zones")){
        const auto& zones=args.at("zones");
        if(!zones.is_array()||zones.size()>32)return {{"ok",false},{"error","invalid_zones"}};
        out["zones"]=Json::object();
        for(const auto& item:zones){
            if(!item.is_string())return {{"ok",false},{"error","invalid_zone"}};
            const auto& name=item.get_ref<const string&>();
            const auto* z=civil::zone(name);
            if(!z)return {{"ok",false},{"error","invalid_zone"}};
            out["zones"][name]=clockSample(*z,utc);
        }
    }
    return out;
}
// Guest-only aggregates. There is no path, process, hostname, identifier,
// command line, environment, network address or per-file query parameter.
inline Json deviceSample(const string& directory){
#ifdef __linux__
    struct utsname identity{};
    struct sysinfo info{};
    if(uname(&identity)||sysinfo(&info))return {{"ok",false},{"error","unavailable"}};
    auto memory=[&](unsigned long amount){return uint64_t(amount)*info.mem_unit;};
    Json out={{"ok",true},{"os","AIOS"},{"kernel",identity.release},{"architecture",identity.machine},
              {"cpus",sysconf(_SC_NPROCESSORS_ONLN)},{"uptime_seconds",info.uptime},
              {"ram_bytes",memory(info.totalram)},{"free_bytes",memory(info.freeram)},
              {"load_1m",info.loads[0]/65536.},{"load_5m",info.loads[1]/65536.},
              {"load_15m",info.loads[2]/65536.}};
    if(auto* f=std::fopen("/proc/meminfo","r")){
        char line[128];
        unsigned long long kb;
        while(std::fgets(line,sizeof(line),f)){
            if(std::sscanf(line,"MemAvailable: %llu kB",&kb)==1){out["available_bytes"]=kb*1024;break;}
        }
        std::fclose(f);
    }
    struct statvfs fs{};
    if(!directory.empty()&&!statvfs(directory.c_str(),&fs)){
        out["data_bytes"]=uint64_t(fs.f_blocks)*fs.f_frsize;
        out["data_available_bytes"]=uint64_t(fs.f_bavail)*fs.f_frsize;
    }
    return out;
#else
    (void)directory;
    return {{"ok",false},{"error","unavailable"}};
#endif
}
} // namespace aios::personal
