#pragma once
#include "canvas_core.hpp"
#include "file_blocks.hpp"
#include "folder_view.hpp"
#include <nlohmann/json.hpp>
#include <atomic>
#include <cerrno>
#include <pthread.h>
#include <unistd.h>

namespace demo::downloads {
// A completed, unlinked file has its own lifetime. No web process or URL is
// involved in publication. Never block painting or the file picker on a copy.
class Import {
    using Json=nlohmann::json;
    using string=std::string;
    enum Step { Writing, Abort, Publishing, Finished };
    std::atomic<Step> step{Writing};
    pthread_t worker{};
    bool started=false;
    int fd;
    uint64_t length;
    string original;
    std::vector<folder::Entry> path;
    canvas::CoreClient core;

    static string field(const Json& j,const char* key){
        auto it=j.find(key);
        return it!=j.end()&&it->is_string()?it->get<string>():string{};
    }
    Json call(const Json& q,int attach=-1){
        auto r=Json::parse(core.files(q.dump(-1,' ',true),attach),nullptr,false);
        return r.is_object()?r:Json{{"error","unavailable"}};
    }
    string run(){
        if(path.empty()||fd<0)return "unavailable";
        const auto& target=path.back().id;
        if(step==Abort)return "cancelled";
        auto begin=call({{"op","write.begin"},{"parent_ref",target},{"name",original},
                         {"bytes",length},{"on_conflict","keep_both"}});
        const auto stream=field(begin,"stream_ref"),op=field(begin,"operation_ref");
        if(field(begin,"status")!="ok"||stream.empty()||op.empty()){
            auto code=field(begin,"error");return code.empty()?"unavailable":code;
        }
        auto discard=[&](string code){
            call({{"op","write.abort"},{"stream_ref",stream}});
            return code;
        };
        // The stream pins the ancestor edges. Check the picker's snapshot
        // *after* pinning so a rename between two IPCs cannot redirect a save.
        auto dir=call({{"op","folder.ancestors"},{"node_ref",target}});
        if(field(dir,"status")!="ok"||!dir.contains("path")||dir["path"].size()!=path.size())
            return discard("stale_target");
        for(size_t i=0;i<path.size();++i)
            if(field(dir["path"][i],"node_ref")!=path[i].id||field(dir["path"][i],"name")!=path[i].name)
                return discard("stale_target");
        size_t chunk=std::min<size_t>(aios::files::block_limit,begin.value("max_block",0u));
        string bytes(std::min<uint64_t>(chunk,length),'\0');
        if(!chunk)return discard("transfer");
        for(uint64_t offset=0;offset<length;){
            if(step==Abort)return discard("cancelled");
            ssize_t n;
            do n=pread(fd,bytes.data(),std::min<uint64_t>(chunk,length-offset),off_t(offset));
            while(n<0&&errno==EINTR);
            if(n<=0)return discard("transfer");
            aios::files::Upload block(std::string_view(bytes.data(),n));
            if(block.fd<0)return discard("transfer");
            auto sent=call({{"op","write.block"},{"stream_ref",stream},{"offset",offset},{"length",n}},block.fd);
            offset+=n;
            if(field(sent,"status")!="ok"||sent.value("received",uint64_t(0))!=offset){
                auto why=field(sent,"error");return discard(why.empty()?"transfer":why);
            }
            copied.store(offset,std::memory_order_relaxed);
        }
        Step expected=Writing;
        if(!step.compare_exchange_strong(expected,Publishing))return discard("cancelled");
        auto outcome=call({{"op","write.commit"},{"stream_ref",stream}});
        if(field(outcome,"status")=="rejected"){
            auto code=field(outcome,"error");return code.empty()?"transfer":code;
        }
        if(field(outcome,"status")!="committed")
            outcome=call({{"op","operation.status"},{"operation_ref",op}});
        if(field(outcome,"status")!="committed"||field(outcome,"operation_ref")!=op||
           !outcome.contains("items")||!outcome["items"].is_array()||outcome["items"].size()!=1)
            return "unknown";
        auto& saved=outcome["items"][0];
        node=field(saved,"node_ref");
        name=field(saved,"name");
        if(node.empty()||name.empty()||saved.value("content_rev",0)!=1)return "unknown";
        return {};
    }
public:
    std::atomic<uint64_t> copied{0};
    string error,node,name; // Read on the UI thread only after done().
    Import(int file,uint64_t count,const string& proposed,const std::vector<folder::Entry>& dest)
        :fd(file),length(count),original(proposed),path(dest){}
    ~Import(){cancel();if(started)pthread_join(worker,nullptr);if(fd>=0)close(fd);}
    bool start(){
        pthread_attr_t attr;
        if(pthread_attr_init(&attr))return false;
        auto rc=pthread_attr_setstacksize(&attr,1024*1024);
        if(!rc)rc=pthread_create(&worker,&attr,[](void* arg)->void*{
            auto& job=*static_cast<Import*>(arg);
            job.error=job.run();
            close(job.fd);job.fd=-1;
            job.step.store(Finished,std::memory_order_release);
            return nullptr;
        },this);
        pthread_attr_destroy(&attr);
        started=!rc;
        return started;
    }
    bool done()const{return step.load(std::memory_order_acquire)==Finished;}
    bool cancel(){
        Step expected=Writing;
        return step.compare_exchange_strong(expected,Abort);
    }
};
} // namespace demo::downloads
