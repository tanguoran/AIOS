#include "downloads.hpp"
#include "download_import.hpp"
#include "download_wire.hpp"
#include "folder_cards.hpp"
#include "protocol_ui.hpp"
#include "site.hpp"
#include "text.hpp"
#include <chrono>
#include <cstdio>
#include <linux/input-event-codes.h>

namespace demo::downloads {
using Json=nlohmann::json;
using canvas::Input;
using namespace std::chrono;
namespace wire=orbit::download;
namespace {
using Time=steady_clock::time_point;
struct Item : Row {
    wire::Channel link;
    Time since=steady_clock::now(),paint{};
    cp::Id ticket=0;
    bool ask=false;
    folder::Result dest;
    string saved;
    std::unique_ptr<Import> saving;
};
bool goodName(const string& name){
    return !name.empty()&&name.size()<=255&&name!="."&&name!=".."&&
           name.find_first_not_of(" .")!=string::npos&&
           name.find_first_of("/\\")==string::npos&&aios::valid_text(name);
}
string describe(const string& code){
    if(code=="no_space")return "可用空间不足";
    if(code=="read_only")return "文件卷只读";
    if(code=="no_volume"||code=="not_configured"||code=="offline")return "未连接「我的文件」";
    if(code=="unknown")return "结果待核对，请在文件夹中查看";
    if(code=="name_conflict")return "同名文件过多";
    if(code=="stale_target"||code=="parent_missing"||code=="not_found")return "保存位置已变化";
    if(code=="depth_limit")return "目录层级已达上限";
    if(code=="network")return "下载中断";
    if(code=="incomplete")return "文件不完整";
    if(code=="busy")return "任务已满，请稍后重试";
    return "无法保存，请检查文件卷";
}
} // namespace

struct Manager::Impl {
    UI& ui;
    folder::Controller& folders;
    View view;
    wire::Channel listener;
    folder::Jobs lookup;
    vector<std::unique_ptr<Item>> items;
    cp::Id serial=0;
    int64_t revision=0;
    bool changed=false;
    string pressed;
    Impl(UI& u,folder::Controller& f):ui(u),folders(f){}
    void preferences(bool write){
        Json q={{"op",write?"downloads_set":"downloads_get"}};
        if(write){q["ask"]=!view.ask;q["rev"]=revision;}
        auto r=Json::parse(canvas::CoreClient{}.settings(q.dump()),nullptr,false);
        if(!r.is_object()||!r.value("ok",false)||!r.contains("ask")||!r["ask"].is_boolean()){
            if(write)preferences(false);
            else{view.valid=false;view.ask=true;}
            view.error=write?"偏好未保存，请重试":"无法读取偏好，将询问保存位置";
            return;
        }
        revision=r.value("rev",int64_t(0));
        view.valid=true;
        view.ask=r.at("ask");
        view.error.clear();
    }
    Item* find(cp::Id id){
        for(auto& p:items)if(p->id==id)return p.get();
        return nullptr;
    }
    void notice(const string& s){
        if(ui.panel!=Panel::Downloads&&!ui.working&&!ui.reading&&!ui.typing)ui.model.notice=s;
    }
    void finish(Item& item,const string& code){
        item.link.reset();
        lookup.forget(item.id);
        item.saving.reset();
        item.state=code.empty()?Phase::Saved:code=="cancelled"?Phase::Cancelled:Phase::Failed;
        // The green dot is a new, confirmed save. Refreshing a directory,
        // cancelling or closing the panel must not create an unread result.
        view.attention=item.state==Phase::Saved&&ui.panel!=Panel::Downloads;
        if(item.state==Phase::Saved){
            folders.filesChanged();
            notice("已保存 Ctrl+J");
        }else if(item.state==Phase::Failed){
            item.problem=describe(code);
            notice(item.problem+"   ·   Ctrl+J");
        }else notice("已取消下载");
        std::fprintf(stderr,"Orbit download id=%llu result=%s\n",
                     (unsigned long long)item.id,code.empty()?"saved":code=="cancelled"?"cancelled":"failed");
        if(view.picker.id==item.id){
            view.picker={};ui.ime.reset();pressed.clear();
            if(ui.panel==Panel::Downloads&&item.state==Phase::Cancelled)ui.panel=Panel::None;
        }
        changed=true;
    }
    void cancel(Item& item){
        if(!item.active())return;
        if(item.saving){
            if(!item.saving->cancel())view.error="正在核对提交结果";
        }else finish(item,"cancelled");
    }
    void query(Item& item,const string& dir={},const string& cursor={}){
        folder::Job job;
        job.card=item.id;job.ticket=++item.ticket;
        job.root=item.dest.root;job.at.dir=dir;job.cursor=cursor;
        job.at.filter.kind=1;job.limit=directories;job.downloads=dir.empty();
        if(item.state==Phase::Choosing)view.picker.busy=true;
        else item.state=Phase::Checking;
        if(!lookup.submit(std::move(job)))finish(item,"busy");
        changed=true;
    }
    void accept(Item& item){
        if(item.dest.path.empty()||item.dest.readOnly||!goodName(item.name))return finish(item,"unavailable");
        if(item.total*2+wire::reserve>uint64_t(std::max<int64_t>(0,item.dest.freeBytes)))
            return finish(item,"no_space");
        if(send(item.link.fd,"Y",1,MSG_NOSIGNAL)!=1)return finish(item,"network");
        item.state=Phase::Receiving;
        item.place=item.dest.path.back().name;
        item.dest.rows.clear();
        if(view.picker.id==item.id){
            view.picker={};ui.ime.reset();ui.panel=Panel::None;
        }
        notice("下载中 Ctrl+J");
        std::fprintf(stderr,"Orbit download id=%llu receiving\n",(unsigned long long)item.id);
        changed=true;
    }
    void resolved(folder::Result& r){
        if(!r.job.card){
            if(ui.panel!=Panel::Downloads||view.picker.id)return;
            if(!r.error.empty())view.error=describe(r.error);
            else if(r.missingDownloads)view.error="未找到下载文件夹";
            else{
                ui.panel=Panel::None;
                folders.revealFile(r.root,r.dir,{});
            }
            changed=true;
            return;
        }
        const bool created=r.job.work==folder::Work::NewFolder;
        if(created&&r.error.empty())folders.filesChanged();
        auto* p=find(r.job.card);
        if(!p||r.job.ticket!=p->ticket||(p->state!=Phase::Choosing&&p->state!=Phase::Checking))return;
        auto& item=*p;
        if(created){
            auto& picker=view.picker;
            if(!r.error.empty()){
                picker.busy=false;
                picker.notice=r.error=="name_conflict"?"此处已有同名项目":
                    r.error=="unknown"?"创建结果待核对，请先查看文件夹":
                    r.error=="stale_cursor"?"目录已更新，请重新选择位置":describe(r.error);
                changed=true;
                return;
            }
            picker.creating=false;
            picker.directory.reset();
            picker.notice.clear();
            return query(item,r.changed);
        }
        if(r.error=="stale_cursor"&&r.job.cursor.empty()&&item.ticket<3)return query(item,r.job.at.dir);
        if(!r.error.empty()){
            if(view.picker.id==item.id&&!item.dest.path.empty()){
                view.picker.notice="位置已变化，请重新选择";
                view.picker.busy=false;
                view.picker.folder.next.clear();view.picker.folder.previous.clear();
                changed=true;
                return;
            }
            return finish(item,r.error);
        }
        if(r.readOnly)return finish(item,"read_only");
        item.dest=std::move(r);
        if(item.state==Phase::Checking&&!item.ask&&!item.dest.missingDownloads)return accept(item);
        item.state=Phase::Choosing;
        if(view.picker.id==item.id){
            view.picker.folder=item.dest;
            view.picker.busy=false;
            view.picker.notice.clear();
        }
        changed=true;
    }
    void showPicker(Item& item){
        auto& p=view.picker;
        p={};p.id=item.id;p.host=item.host;p.folder=item.dest;
        p.name.limit=255;p.name.reset(item.name);p.name.selectAll();
        if(item.dest.missingDownloads)p.notice="未找到下载目录，请选择保存位置";
        ui.ime.reset();ui.focus.clear();ui.panel=Panel::Downloads;ui.dock.fold();
        view.attention=false;changed=true;
        std::fprintf(stderr,"Orbit download id=%llu picker\n",(unsigned long long)item.id);
    }
    void packet(Item& item,const wire::Message& m,int file){
        if(file>=0){
            struct stat st{};
            auto flags=fcntl(file,F_GETFL);
            if(item.state!=Phase::Receiving||flags<0||(flags&O_ACCMODE)!=O_RDONLY||
               (flags&O_PATH)||fstat(file,&st)||st.st_uid!=1002||!S_ISREG(st.st_mode)||st.st_nlink||
               st.st_size<0||uint64_t(st.st_size)!=m.bytes||m.bytes<item.progress||
               (item.total&&m.bytes!=item.total)){
                close(file);return finish(item,"incomplete");
            }
            item.link.reset();
            item.state=Phase::Saving;item.total=m.bytes;item.progress=0;
            item.saving=std::make_unique<Import>(file,m.bytes,item.name,item.dest.path);
            if(!item.saving->start())return finish(item,"unavailable");
            changed=true;
            return;
        }
        if(item.state==Phase::Requested&&m.event==wire::Offer){
            if(m.ask>1||m.name[sizeof(m.name)-1]||m.host[sizeof(m.host)-1]||
               !goodName(m.name)||(m.host[0]&&!orbit::publicName(m.host)))return finish(item,"incomplete");
            if(!view.valid)preferences(false);
            item.name=m.name;item.host=m.host;item.total=m.bytes;item.ask=m.ask||view.ask;
            view.page=0;
            return query(item);
        }
        if(m.event==wire::Progress&&item.state==Phase::Receiving&&m.bytes>=item.progress&&
           (!item.total||m.bytes<=item.total)){
            item.progress=m.bytes;
            changed|=ui.panel==Panel::Downloads;
            return;
        }
        finish(item,m.event==wire::Full?"no_space":m.event==wire::Invalid?"incomplete":"network");
    }
    void pump(Item& item,Time now){
        if(item.saving){
            auto& w=*item.saving;
            if(!w.done()){
                if(now>=item.paint){
                    item.paint=now+milliseconds(100);
                    auto bytes=w.copied.load();
                    if(bytes!=item.progress){item.progress=bytes;changed|=ui.panel==Panel::Downloads;}
                }
                return;
            }
            auto code=w.error;
            if(code.empty()){item.saved=w.node;item.name=w.name;}
            return finish(item,code);
        }
        if(item.state==Phase::Requested&&now-item.since>seconds(5))return cancel(item);
        for(int i=0;i<6&&item.link.fd>=0;++i){
            wire::Message m;int file=-1;
            int got=item.link.read(m,file);
            if(got<0)return finish(item,"network");
            if(!got)break;
            packet(item,m,file);
        }
    }
    void listen(){
        if(listener.fd<0)return;
        for(unsigned int i=0;i<wire::concurrent;++i){
            int fd=accept4(listener.fd,nullptr,nullptr,SOCK_CLOEXEC|SOCK_NONBLOCK);
            if(fd<0)return;
            if(!orbit::runtimePeer(fd,1002)){close(fd);continue;}
            const auto active=std::count_if(items.begin(),items.end(),[](auto& j){return j->active();});
            if(active>=wire::concurrent){
                close(fd);notice("下载任务已满   ·   Ctrl+J");changed=true;continue;
            }
            if(items.size()>=24){
                auto old=std::find_if(items.rbegin(),items.rend(),[](auto& j){return !j->active();});
                if(old!=items.rend())items.erase(std::next(old).base());
            }
            auto item=std::make_unique<Item>();
            item->link.fd=fd;item->id=++serial;
            items.insert(items.begin(),std::move(item));changed=true;
        }
    }
    bool tick(bool allow){
        listen();
        auto now=steady_clock::now();
        for(auto& p:items)if(p->active())pump(*p,now);
        for(auto& r:lookup.take())resolved(r);
        if(allow&&pressed.empty()&&!view.picker.id&&(ui.panel==Panel::None||ui.panel==Panel::Downloads))
            for(auto it=items.rbegin();it!=items.rend();++it)
                if((*it)->state==Phase::Choosing){showPicker(**it);break;}
        if(!changed)return false;
        changed=false;
        view.rows.clear();view.active=false;
        for(auto& p:items){
            view.active|=p->active();
            if(p->state!=Phase::Requested)view.rows.push_back(*p);
        }
        return true;
    }
    void action(const string& cmd){
        auto& p=view.picker;
        if(cmd=="download-menu"){
            ui.focus.clear();ui.panel=Panel::Downloads;ui.ime.reset();ui.dock.fold();
            view.page=0;view.attention=false;changed=true;
            if(!view.valid)preferences(false);
            return;
        }
        if(cmd=="dl/close"){
            if(p.creating&&!p.busy){
                p.creating=false;p.notice.clear();ui.ime.reset();return;
            }
            if(auto* item=find(p.id))cancel(*item);
            else{ui.panel=Panel::None;view.error.clear();}
            return;
        }
        if(auto* item=find(p.id)){
            if(p.busy)return;
            auto& d=p.folder;
            if(p.creating){
                if(cmd!="dl/mkdir")return;
                if(p.directory.overflow||!goodName(p.directory.draft)){
                    p.notice="请输入有效的文件夹名，不能包含斜杠";return;
                }
                folder::Job j;
                j.card=item->id;j.ticket=++item->ticket;
                j.work=folder::Work::NewFolder;j.root=d.root;j.at.dir=d.dir;
                j.expectedPath=d.path;j.value=p.directory.draft;
                p.busy=lookup.submit(std::move(j));
                p.notice=p.busy?"正在创建文件夹":"请稍后重试";
                return;
            }
            if(cmd=="dl/save"){
                if(p.name.overflow||!goodName(p.name.draft)){
                    p.notice="请输入有效的文件名，不能包含斜杠";return;
                }
                item->name=p.name.draft;
                accept(*item);
            }else if(cmd=="dl/new"){
                p.creating=true;p.directory.limit=255;p.directory.reset();
                p.notice.clear();ui.ime.reset();
            }else if(cmd=="dl/up"&&d.path.size()>1)query(*item,d.path[d.path.size()-2].id);
            else if(cmd=="dl/root")query(*item,d.root);
            else if(cmd=="dl/prev"&&!d.previous.empty())query(*item,d.dir,d.previous);
            else if(cmd=="dl/next"&&!d.next.empty())query(*item,d.dir,d.next);
            else for(size_t i=0;i<d.rows.size();++i)
                if(cmd=="dl/dir/"+d.rows[i].id&&d.rows[i].folder){
                    query(*item,d.rows[i].id);break;
                }
            return;
        }
        if(cmd=="dl/ask"){preferences(view.valid);return;}
        if(cmd=="dl/folder"){
            folder::Job job;job.downloads=true;job.limit=1;job.at.filter.kind=1;
            if(!lookup.submit(std::move(job)))view.error="请稍后重试";
            return;
        }
        if(cmd=="dl/next"&&int(view.rows.size())>(view.page+1)*perPage){++view.page;return;}
        if(cmd=="dl/prev"&&view.page){--view.page;return;}
        for(auto& job:items){
            auto id=std::to_string(job->id);
            if(cmd=="dl/cancel/"+id&&job->active()){cancel(*job);return;}
            if(cmd=="dl/locate/"+id&&job->state==Phase::Saved){
                ui.panel=Panel::None;
                folders.revealFile(job->dest.root,job->dest.dir,job->saved);
                return;
            }
        }
    }
    bool input(const Input& e){
        const bool visible=ui.panel==Panel::Downloads;
        if(e.type==Input::Cancel){pressed.clear();return false;}
        if(e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat){
            if(e.type==Input::Key&&e.value==KEY_J&&(e.mods&7)==2&&pressed.empty()&&
               (visible||(ui.panel==Panel::None&&!ui.typing&&!ui.reading&&
                         ui.windows.focused().kind==canvas::wm::Kind::Orbit))){
                action(visible?"dl/close":"download-menu");return true;
            }
            if(!visible)return false;
            if(e.type==Input::Key&&pressed.empty()){
                if(e.value==KEY_ESC)action("dl/close");
                if((e.value==KEY_ENTER||e.value==KEY_KPENTER)&&view.picker.id&&!ui.ime.active())
                    action(view.picker.creating?"dl/mkdir":"dl/save");
                if(e.value==KEY_UP&&(e.mods&4))action("dl/up");
                if(e.value==KEY_PAGEDOWN||e.value==KEY_PAGEUP)action(e.value==KEY_PAGEDOWN?"dl/next":"dl/prev");
            }
            return true;
        }
        if(!visible&&pressed.empty()&&e.type!=Input::Down)return false;
        const auto hit=ui.hit(e.x,e.y).action;
        if(!visible&&pressed.empty()&&hit!="download-menu")return false;
        ui.mx=e.x;ui.my=e.y;
        if(e.type==Input::Down)pressed=hit;
        if(e.type==Input::Up){
            auto start=std::exchange(pressed,{});
            if(!start.empty()&&start==hit)action(hit);
        }
        if(e.type==Input::Wheel&&visible&&pressed.empty())action(e.value>0?"dl/prev":"dl/next");
        return true;
    }
};

Manager::Manager(UI& u,folder::Controller& f):impl(std::make_unique<Impl>(u,f)){}
Manager::~Manager()=default;
void Manager::start(){
    impl->ui.downloadsView=&impl->view;
    impl->preferences(false);
    if(!impl->listener.open(true)){
        impl->view.error="下载服务未连接";
        std::fputs("Orbit downloads unavailable\n",stderr);
    }
}
bool Manager::tick(bool allow){return impl->tick(allow);}
bool Manager::input(const Input& e){return impl->input(e);}
bool Manager::captured()const{return !impl->pressed.empty();}
void Manager::cancelPress(){impl->pressed.clear();}
int Manager::fd()const{return impl->listener.fd;}
bool Manager::busy()const{return impl->view.active||impl->lookup.busy();}
string Manager::focus()const{
    const auto& p=impl->view.picker;
    return editor()?(p.creating?"mkdir/":"download/")+std::to_string(p.id):"";
}
canvas::input::Editor* Manager::editor()const{
    auto& p=impl->view.picker;
    return impl->ui.panel==Panel::Downloads&&p.id&&!(p.creating&&p.busy)?&p.field():nullptr;
}
void Manager::edited(){
    auto& p=impl->view.picker;p.notice=p.field().overflow?"名称过长":"";
}
} // namespace demo::downloads
