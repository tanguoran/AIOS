#pragma once
#include <chrono>
#include <cstdint>
#include <cstdio>

namespace aios::personal {
// One aggregate for the guest. Sample independently of language-model
// requests and share it between views. Never enumerate processes or users.
struct Activity {
    int64_t sampled=-1,window=0;
    uint64_t work=0,total=0;
    double percent=0;
    void observe(int64_t now,uint64_t busy,uint64_t ticks){
        window=0;
        if(sampled>=0&&total&&now>sampled&&ticks>total&&busy>=work&&busy-work<=ticks-total){
            window=now-sampled;
            percent=double(((busy-work)*1000+(ticks-total)/2)/(ticks-total))/10;
        }
        sampled=now;work=busy;total=ticks;
    }
    void sample(){
#ifdef __linux__
        using namespace std::chrono;
        const auto now=duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
        if(sampled>=0&&now-sampled<1000)return;
        auto* file=std::fopen("/proc/stat","r");
        if(!file){sampled=now;window=0;total=work=0;return;}
        unsigned long long user,nice,system,idle,wait,irq,softirq,steal;
        int read=std::fscanf(file,"cpu %llu %llu %llu %llu %llu %llu %llu %llu",
                             &user,&nice,&system,&idle,&wait,&irq,&softirq,&steal);
        std::fclose(file);
        if(read!=8){sampled=now;window=0;total=work=0;return;}
        // guest and guest_nice are already included in user and nice.
        uint64_t active=user+nice+system+irq+softirq;
        observe(now,active,active+idle+wait+steal);
#endif
    }
};
} // namespace aios::personal
