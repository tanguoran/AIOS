// All catalog I/O, including paging and ancestor resolution, stays off the
// input/render thread. This client has no disk paths or SQLite connection.
#include "folder_jobs.hpp"
#include "canvas_core.hpp"
#include <nlohmann/json.hpp>
#include <map>
#include <utility>

namespace demo::folder {
namespace {
using Json=nlohmann::json;
string text(const Json& v,const char* key){
    auto it=v.find(key);
    return it!=v.end()&&it->is_string()?it->get<string>():string{};
}
Entry entry(const Json& row){
    Entry e;
    e.id=text(row,"node_ref"); e.name=text(row,"name");
    e.folder=text(row,"kind")=="folder"; e.parent=text(row,"parent_ref");
    e.bytes=row.value("bytes",int64_t(0)); e.modified=row.value("modified",int64_t(0));
    e.content=row.value("content_rev",int64_t(0));
    e.revision=row.value("node_rev",int64_t(0)); e.favorite=row.value("favorite",false);
    if(row.contains("tags"))for(auto& t:row.at("tags"))if(t.is_string())e.tags.push_back(t.get<string>());
    return e;
}
Json parameters(const Job& job,const string& dir){
    const auto& q=job.at;
    const auto& f=q.filter;
    Json filter=Json::object();
    if(!job.showHidden)filter["include_hidden"]=false;
    if(!f.name.empty())filter["name"]=f.name;
    if(!f.tag.empty())filter["tags"]=Json::array({f.tag});
    if(f.favorite)filter["favorite"]=true;
    if(f.period)filter["modified_from"]=job.since;
    if(f.size==1)filter["bytes_max"]=999999;
    if(f.size==2){filter["bytes_min"]=1000000;filter["bytes_max"]=9999999;}
    if(f.size==3)filter["bytes_min"]=10000000;
    switch(f.kind){
        case 1:filter["kind"]="folder";break;
        case 2:filter["kind"]="file";break;
        case 3:filter["extensions"]={"pdf"};break;
        case 4:filter["extensions"]={"jpg","jpeg","png","webp","heic","gif","bmp","svg","tif","tiff","avif"};break;
        case 5:filter["extensions"]={"txt","md","csv","log","json","xml","html","yaml","rst","toml"};break;
        case 6:filter["extensions"]={"pdf","doc","docx","ppt","pptx","xls","xlsx","odt","ods","odp","rtf"};break;
        case 7:filter["extensions"]={"mp3","m4a","wav","aac","flac","ogg","opus"};break;
        case 8:filter["extensions"]={"mp4","mov","webm","avi","mkv","m4v"};break;
        case 9:filter["extensions"]={"zip","7z","rar","gz","tar","xz","bz2"};break;
    }
    Json out={{"op",q.deep?"query.search":"folder.list"},{"folder_ref",dir},
              {"sort",fields[q.sort]},{"order",q.descending?"desc":"asc"},{"limit",job.limit}};
    if(q.deep){
        out["scope"]="subtree";
        if(filter.empty())filter["modified_from"]=0;
    }
    if(!filter.empty())out["filter"]=std::move(filter);
    return out;
}

class Client {
    canvas::CoreClient core;
    Result& out;
    Job& j;
    Json send(const Json& q){
        auto raw=core.files(q.dump(-1,' ',true));
        auto r=Json::parse(raw,nullptr,false);
        return r.is_object()?r:Json{{"error","unavailable"}};
    }
    bool expect(const Json& r,const char* status="ok"){
        if(text(r,"status")==status)return true;
        out.error=text(r,"error");
        if(out.error.empty())out.error="unavailable";
        return false;
    }
    bool consistent(const Json& r){
        if(!expect(r))return false;
        if(r.value("seq",int64_t(0))==out.seq)return true;
        out.error="stale_cursor";
        return false;
    }
    void change(){
        if(out.readOnly){out.error="read_only";return;}
        if(!j.expectedPath.empty()){
            auto dir=send({{"op","folder.ancestors"},{"node_ref",j.at.dir}});
            if(!consistent(dir))return;
            const auto& path=dir.at("path");
            if(path.size()!=j.expectedPath.size()){out.error="stale_target";return;}
            for(size_t i=0;i<path.size();++i)
                if(text(path[i],"node_ref")!=j.expectedPath[i].id||text(path[i],"name")!=j.expectedPath[i].name){
                    out.error="stale_target";return;
                }
        }
        Json a;
        if(j.work==Work::NewFolder||j.work==Work::NewFile){
            a={{"op",j.work==Work::NewFolder?"mkdir":"create_text"},
               {"name",j.value},{"parent_ref",j.at.dir}};
            if(j.work==Work::NewFile)a["text"]="";
        }else{
            auto s=send({{"op","node.stat"},{"node_ref",j.target}});
            if(!consistent(s))return;
            if(s["node"].value("node_rev",int64_t(-1))!=j.revision){
                out.error="stale_target";return;
            }
            a["node_ref"]=j.target;
            if(j.work==Work::Rename){a["op"]="rename";a["name"]=j.value;}
            else if(j.work==Work::Favorite){a["op"]="favorite";a["enabled"]=j.toggle;}
            else if(j.work==Work::Tag){a["op"]="tag";a["tag"]=j.value;a["present"]=j.toggle;}
            else{out.error="invalid";return;}
        }
        auto plan=send({{"op","change.plan"},{"actions",Json::array({a})}});
        if(!expect(plan,"planned"))return;
        const auto operation=text(plan,"operation_ref");
        if(plan.value("requires_confirmation",true)||operation.empty()||text(plan,"plan_ref").empty()){
            out.error="denied";return;
        }
        // A target may change in another card between checking and planning.
        // Check the sequence *after* planning. apply itself compares again.
        auto state=send({{"op","changes.resume"},{"since",out.seq}});
        if(!expect(state)||state.value("refresh",true)){
            send({{"op","operation.cancel"},{"operation_ref",operation}});
            out.error="stale_target";return;
        }
        auto r=send({{"op","change.apply"},{"plan_ref",plan.at("plan_ref")}});
        if(text(r,"status")=="rejected"){expect(r);return;}
        if(text(r,"status")!="committed")
            r=send({{"op","operation.status"},{"operation_ref",operation}});
        if(text(r,"status")!="committed"||text(r,"operation_ref")!=operation||
           !r.contains("items")||!r["items"].is_array()||r["items"].size()!=1){
            out.error="unknown";return;
        }
        out.seq=r.value("seq",int64_t(0));
        out.changed=text(r["items"][0],"node_ref");
        if(out.changed.empty()||(!j.target.empty()&&out.changed!=j.target))out.error="unknown";
    }
    // Only fetch the next level of explicitly expanded branches. Bound the
    // auxiliary tree independently of the main paged collection.
    void children(const string& parent,int depth){
        if(depth>12||out.branches.size()>=96||!out.error.empty())return;
        auto kids=send({{"op","folder.list"},{"folder_ref",parent},{"filter",{{"kind","folder"},{"include_hidden",j.showHidden}}},{"limit",24}});
        if(!consistent(kids))return;
        for(const auto& row:kids.at("items")){
            auto id=text(row,"node_ref");
            bool open=std::find(j.expanded.begin(),j.expanded.end(),id)!=j.expanded.end();
            out.branches.push_back({id,text(row,"name"),depth,open,false});
            if(open)children(id,depth+1);
            if(out.branches.size()>=96||!out.error.empty())break;
        }
        if(out.branches.size()<96&&kids.value("more",false))out.branches.push_back({parent,"查看全部",depth,false,true});
    }
    bool relative(Entry& item,std::map<string,string>& names){
        if(auto it=names.find(item.parent);it!=names.end()){
            item.path=it->second;return true;
        }
        auto meta=send({{"op","folder.ancestors"},{"node_ref",item.parent}});
        if(!consistent(meta))return false;
        bool inside=false;
        string path;
        for(auto& seg:meta.at("path")){
            if(text(seg,"node_ref")==out.dir)inside=true;
            if(inside){
                if(!path.empty())path+=" / ";
                path+=text(seg,"name");
            }
        }
        if(!inside){out.error="stale_target";return false;}
        item.path=names[item.parent]=path;
        return true;
    }
    void list(){
        auto q=parameters(j,out.dir);
        auto dir=send({{"op","folder.ancestors"},{"node_ref",out.dir}});
        if(!consistent(dir))return;
        if(text(dir.at("node"),"kind")!="folder"){out.error="not_folder";return;}
        for(auto& crumb:dir.at("path"))out.path.push_back(entry(crumb));
        if(out.path.empty()||out.path.front().id!=out.root){out.error="wrong_volume";return;}
        if(!j.cursor.empty())q["cursor"]=j.cursor;
        else if(!j.at.anchor.empty())q["anchor_ref"]=j.at.anchor;
        auto page=send(q);
        if(text(page,"error")=="stale_cursor"&&!j.pageFirst.empty()&&j.revision==out.seq){
            // A long pause (or other cards browsing a large tree) can evict
            // a cursor. Renew once, inside the same scope and revision. Never
            // advance if the old boundaries can't be reproduced exactly.
            q.erase("cursor");
            q["anchor_ref"]=j.pageFirst;
            auto current=send(q);
            if(!consistent(current))return;
            const auto& rows=current.at("items");
            auto token=text(current,j.pagingBack?"previous_cursor":"cursor");
            if(rows.empty()||text(rows.front(),"node_ref")!=j.pageFirst||
               text(rows.back(),"node_ref")!=j.pageLast||token.empty()){
                out.error="stale_cursor";return;
            }
            q.erase("anchor_ref");
            q["cursor"]=std::move(token);
            page=send(q);
        }
        if(!consistent(page))return;
        out.next=text(page,"cursor");
        out.previous=text(page,"previous_cursor");
        out.offset=page.value("offset",int64_t(0));
        if(j.tree){
            out.branches.push_back({out.root,"我的文件",0,true,false});
            children(out.root,1);
            if(!out.error.empty())return;
        }
        std::map<string,string> names{{out.dir,out.path.back().name}};
        for(auto& row:page.at("items")){
            auto item=entry(row);
            if(j.at.deep&&!relative(item,names))return;
            out.rows.push_back(std::move(item));
        }
    }
public:
    explicit Client(Result& r):out(r),j(r.job){}
    void execute(){
        auto volume=send({{"op","volume.status"}});
        if(!expect(volume))return;
        out.readOnly=text(volume,"state")=="read_only";
        out.home=volume.value("home",false);
        out.freeBytes=volume.value("free_bytes",int64_t(0));
        out.seq=volume.value("seq",int64_t(0));
        if(j.work==Work::Probe)return;
        auto root=send({{"op","root.get"}});
        if(!consistent(root))return;
        auto actual=text(root.at("node"),"node_ref");
        if(actual.empty()||(!j.root.empty()&&j.root!=actual)){out.error="wrong_volume";return;}
        out.root=actual;
        out.dir=j.at.dir.empty()?actual:j.at.dir;
        if(j.downloads&&j.work==Work::List&&j.at.dir.empty()){
            auto dest=send({{"op","folder.resolve"},{"folder_ref",actual},{"segments",Json::array({"下载"})}});
            if(text(dest,"error")=="not_found"||text(dest,"error")=="not_folder")out.missingDownloads=true;
            else if(!consistent(dest))return;
            else out.dir=text(dest.at("node"),"node_ref");
        }
        if(j.mutation())change();
        else list();
    }
};
} // namespace

Jobs::~Jobs(){
    if(!started)return;
    {
        std::lock_guard<std::mutex> guard(lock);
        stop=true;
    }
    wake.notify_one();
    pthread_join(thread,nullptr);
}
void Jobs::run(){
    for(;;){
        Result result;
        {
            std::unique_lock<std::mutex> guard(lock);
            wake.wait(guard,[this]{return stop||!pending.empty();});
            if(stop)return;
            result.job=std::move(pending.front());
            pending.erase(pending.begin());
            running=true;
        }
        Client(result).execute();
        {
            std::lock_guard<std::mutex> guard(lock);
            running=false;
            replies.push_back(std::move(result));
        }
    }
}
bool Jobs::submit(Job job){
    if(!started){
        pthread_attr_t attr;
        if(pthread_attr_init(&attr))return false;
        auto rc=pthread_attr_setstacksize(&attr,1024*1024);
        if(!rc)rc=pthread_create(&thread,&attr,[](void* arg)->void*{
            static_cast<Jobs*>(arg)->run();
            return nullptr;
        },this);
        pthread_attr_destroy(&attr);
        if(rc)return false;
        started=true;
    }
    forget(job.card);
    {
        std::lock_guard<std::mutex> guard(lock);
        if(pending.size()>=2*capacity+1)return false;
        if(job.mutation())pending.insert(std::find_if(pending.begin(),pending.end(),
            [](const Job& j){return !j.mutation();}),std::move(job));
        else pending.push_back(std::move(job));
    }
    wake.notify_one();
    return true;
}
void Jobs::forget(cp::Id id){
    std::lock_guard<std::mutex> guard(lock);
    pending.erase(std::remove_if(pending.begin(),pending.end(),[&](const Job& j){
        return j.card==id&&!j.mutation();
    }),pending.end());
}
vector<Result> Jobs::take(){
    std::lock_guard<std::mutex> guard(lock);
    return std::exchange(replies,{});
}
bool Jobs::busy(){
    std::lock_guard<std::mutex> guard(lock);
    return running||!pending.empty()||!replies.empty();
}
} // namespace demo::folder
