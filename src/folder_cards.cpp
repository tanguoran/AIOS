#include "folder_cards.hpp"
#include "folder_format.hpp"
#include "protocol_ui.hpp"
#include "workspace.hpp"
#include <charconv>
#include <ctime>
#include <cmath>
#include <linux/input-event-codes.h>

namespace demo::folder {
namespace {
using namespace std::chrono;
using Json=nlohmann::json;
using canvas::Input;
using canvas::wm::Kind;
using canvas::wm::Key;
namespace ws=canvas::workspace;
Key keyOf(const Card& v){return {Kind::Folder,v.id,1};}
void push(vector<Location>& list,const Location& item){
    if(list.size()==64)list.erase(list.begin());
    list.push_back(item);
}
int number(const string& cmd,std::string_view prefix,int limit){
    if(cmd.compare(0,prefix.size(),prefix)!=0)return -1;
    int value=-1;
    auto end=cmd.data()+cmd.size();
    auto parsed=std::from_chars(cmd.data()+prefix.size(),end,value);
    return parsed.ec==std::errc{}&&parsed.ptr==end&&value>=0&&value<limit?value:-1;
}
cp::Box fit(cp::Box r,cp::Box area){
    r.w=std::clamp(r.w,minWidth,area.w);
    r.h=std::clamp(r.h,minHeight,area.h-ws::top);
    return ws::frame(r,ws::usable(area));
}
string explain(const string& code){
    if(code=="name_conflict")return "这个位置已有同名项目";
    if(code=="invalid_name")return "名称无效，请检查分隔符和长度";
    if(code=="invalid_tag"||code=="tag_limit")return "标签无效或数量已达上限";
    if(code=="unchanged")return "名称没有变化";
    if(code=="read_only")return "文件卷只读";
    if(code=="no_space")return "文件卷空间不足";
    if(code=="unknown")return "结果待核对，请刷新后检查";
    if(code=="stale_target"||code=="stale_plan"||code=="stale_cursor"||code=="not_found")
        return "内容已改变，请重新选择";
    return "未能完成，请检查文件卷";
}
} // namespace

Controller::Controller(UI& u):ui(u),board(u.folders){}

void Controller::start(){
    auto items=slot.open();
    valid=slot.available()&&aios::desktop::foldersValid({{"items",items}});
    if(!valid)return;
    auto area=ui.model.runtime.discover().area;
    for(const auto& row:items){
        Card v;
        v.id=++nextId;
        v.root=row["root"];
        auto& a=v.at;
        a.dir=row["dir"];a.anchor=row["anchor"];
        a.filter.name=row["query"][0];a.filter.tag=row["query"][1];
        a.filter.kind=row["type"];a.filter.period=row["when"];a.filter.size=row["size"];
        a.filter.favorite=row["fav"];
        a.sort=row["sort"];a.descending=row["desc"];a.deep=row["deep"];
        v.icons=row["icons"];v.sidebar=row["tree"];
        v.maximized=row["max"];v.minimized=row["min"];
        auto& b=row["rect"];
        v.normal=fit({b[0],b[1],b[2],b[3]},area);
        v.box=v.maximized?ws::usable(area):v.normal;
        v.restored=true;
        board.views.push_back(std::move(v));
        load(board.views.back());
    }
    if(!items.empty())std::fprintf(stderr,"DESKTOP folders restored=%zu\n",items.size());
}
void Controller::presented(){
    if(!dirty||!valid||board.dragging||Clock::now()<saveAfter)return;
    Json items=Json::array();
    // Publish the last successful frame's order. No filenames, selection,
    // transient filter text, history, stale pages or operation credentials.
    for(const auto& w:ui.windows.written)if(w.key.kind==Kind::Folder){
        const auto* v=board.get(w.key.id);
        if(!v||v->root.empty()||v->at.dir.empty())continue;
        const auto& b=v->maximized?v->normal:v->box;
        const auto& a=v->at;
        const auto& f=a.filter;
        items.push_back({{"root",v->root},{"dir",a.dir},{"anchor",a.anchor},
            {"rect",{b.x,b.y,b.w,b.h}},{"max",v->maximized},{"min",v->minimized},
            {"icons",v->icons},{"tree",v->sidebar},{"sort",a.sort},{"desc",a.descending},
            {"type",f.kind},{"when",f.period},{"size",f.size},{"fav",f.favorite},
            {"deep",a.deep},{"query",Json::array({f.name,f.tag})}});
    }
    if(!slot.save(std::move(items))){
        saveAfter=Clock::now()+seconds(2);
        std::fputs("DESKTOP folders write_failed\n",stderr);
        return;
    }
    dirty=false;saveAfter={};
}
void Controller::message(Card& v,const string& s){
    v.notice=s;v.clearNotice=Clock::now()+seconds(4);
}
void Controller::load(Card& v,bool reset,bool delayed){
    if(reset){v.at.anchor.clear();v.at.selected.clear();v.scroll=0;v.reveal=false;}
    jobs.forget(v.id);
    v.cursor.clear();v.next.clear();v.previous.clear();
    ++v.request;
    v.loading=v.queued=true;
    v.due=Clock::now()+milliseconds(delayed?100:0);
    v.lastClick.clear();
}
void Controller::refresh(Card& v){
    if(!v.saving)load(v);
}
void Controller::received(Result& r){
    auto& j=r.job;
    if(j.work==Work::Probe){
        for(auto& c:board.views)if(!c.loading&&!c.saving){
            if((r.error.empty()&&(r.seq!=c.seq||r.readOnly!=c.readOnly))||
               (!r.error.empty()&&c.readError!=r.error))refresh(c);
        }
        return;
    }
    auto* view=board.get(j.card);
    if(j.mutation()){
        // A committed action invalidates all views of this volume, including
        // ancestors and recursive searches. Keep independent filter/history.
        if(view){
            auto& v=*view;
            v.saving=false;
            if(r.error.empty()){
                if(v.edit!=Edit::None){v.edit=Edit::None;v.field.reset();if(board.editing==v.id)board.editing=0;}
                v.menu=Menu::None;
                v.at.selected=r.changed;
                if(j.work==Work::NewFolder||j.work==Work::NewFile||j.work==Work::Rename){
                    v.at.anchor=r.changed;v.reveal=true;
                }
                message(v,j.work==Work::Rename?"已重命名":
                          j.work==Work::NewFolder?"已创建文件夹":j.work==Work::NewFile?"已创建文件":"已更新");
            }else message(v,explain(r.error));
        }
        if(r.error.empty()||r.error=="unknown"||r.error=="stale_target"||r.error=="stale_plan"||
           r.error=="stale_cursor"||r.error=="not_found")
            for(auto& c:board.views)refresh(c);
        return;
    }
    if(!view||j.ticket!=view->request)return;
    auto& v=*view;
    if(r.error=="stale_cursor"){
        load(v,false,true);
        return;
    }
    ++v.rendered;
    v.loading=false;
    v.readOnly=r.readOnly;v.home=r.home;
    v.seq=r.seq;
    v.readError=r.error;
    v.path.clear();v.rows.clear();v.branches.clear();
    if(!r.error.empty()){
        v.scroll=0;
        v.menu=Menu::None;
        return;
    }
    if(v.root.empty()||v.at.dir.empty())dirty=true;
    v.root=r.root; v.at.dir=r.dir;
    v.path=std::move(r.path);v.rows=std::move(r.rows);v.branches=std::move(r.branches);
    v.cursor.clear();v.previous=std::move(r.previous);v.next=std::move(r.next);v.offset=r.offset;
    const int row=v.index(v.at.anchor);
    // Only scroll as far as necessary for a freshly created, renamed or
    // located item. History and cold starts restore the saved top row.
    if(std::exchange(v.reveal,false)&&row>=0)
        v.scroll=std::clamp(v.scroll,std::max(0,(row/v.columns()+1-v.lines())*v.columns()),row);
    else v.scroll=std::max(0,row);
    if(v.index(v.at.selected)<0){
        v.at.selected.clear();
        if(v.menu==Menu::Details)v.menu=Menu::None;
    }
    v.clamp();
    if(v.edit!=Edit::Search&&v.at.anchor!=v.anchor()){
        v.at.anchor=v.anchor();dirty=true;
    }
}
void Controller::change(Card& v,Work work,string value,bool enabled){
    if(!v.canWrite())return;
    Job j;
    j.work=work;j.at=v.at;j.card=v.id;j.root=v.root;
    j.value=std::move(value);j.toggle=enabled;
    if(work!=Work::NewFolder&&work!=Work::NewFile){
        auto item=v.selected();
        if(!item||(v.form()&&(v.editTarget!=item->id||v.editRevision!=item->revision))){
            message(v,"内容已改变，请重新选择");return;
        }
        j.target=item->id;j.revision=item->revision;
    }
    if(jobs.submit(std::move(j))){
        v.saving=true;v.notice.clear();
    }else message(v,"服务正忙，请稍后再试");
}
bool Controller::tick(){
    bool repaint=dirty&&saveAfter!=Time{}&&Clock::now()>=saveAfter;
    auto now=Clock::now();
    for(auto& r:jobs.take()){
        received(r);
        repaint|=r.job.work!=Work::Probe;
    }
    bool any=false;
    for(auto& v:board.views){
        if(!v.notice.empty()&&now>=v.clearNotice){v.notice.clear();repaint=true;}
        if(v.at.filter.period&&v.ready()&&!v.minimized&&now>=v.resample)refresh(v);
        if(v.queued&&now>=v.due&&!v.saving){
            v.queued=false;
            Job j;
            j.ticket=v.request;j.card=v.id;j.root=v.root;j.at=v.at;j.tree=v.tree();j.showHidden=v.showHidden;
            j.cursor=v.cursor;j.expanded=v.expanded;
            if(!v.cursor.empty()&&!v.rows.empty()){
                j.pagingBack=v.pagingBack;j.revision=v.seq;
                j.pageFirst=v.rows.front().id;j.pageLast=v.rows.back().id;
            }
            if(v.edit==Edit::Search){
                if(v.field.draft!=v.at.filter.name)j.at.anchor.clear();
                j.at.filter.name=v.field.draft;
            }
            if(j.at.filter.period){
                const int days[]={0,1,7,30};
                if(v.cursor.empty()||!v.since)
                    v.since=std::max<int64_t>(0,(int64_t(std::time(nullptr))-86400LL*days[j.at.filter.period])*1000);
                j.since=v.since;v.resample=now+seconds(60);
            }
            if(!jobs.submit(std::move(j))){
                v.readError="unavailable";v.loading=false;repaint=true;
            }
        }
        any|=!v.minimized;
    }
    if(any&&now>=nextProbe&&!jobs.busy()){
        nextProbe=now+seconds(2);
        Job j;j.work=Work::Probe;
        jobs.submit(std::move(j));
    }
    return repaint;
}
int Controller::timeout(int ms){
    if(jobs.busy())return std::min(ms,15);
    for(auto& v:board.views)if(v.queued)return std::min(ms,25);
    return ms;
}
void Controller::root(){open(nullptr);}
void Controller::revealFile(const string& root,const string& dir,const string& selected){
    if(root.empty()||dir.empty())return;
    for(auto& v:board.views){
        if(v.root==root&&v.at.dir==dir&&!v.at.deep&&!v.at.filter.active()&&
           !v.saving&&v.edit==Edit::None){
            activate(keyOf(v));
            v.at.anchor=v.at.selected=selected;
            v.reveal=!selected.empty();
            load(v);
            return;
        }
    }
    auto count=board.views.size();
    open(nullptr);
    if(board.views.size()==count)return;
    auto& v=board.views.back();
    v.root=root;
    v.at.dir=dir;
    v.at.anchor=v.at.selected=selected;
    v.reveal=!selected.empty();
    load(v);
}
void Controller::open(const Card* source,const string& dir,int x,int y){
    if(int(board.views.size())>=capacity){
        if(source)message(*board.get(source->id),"已打开 8 张文件夹卡片");
        else ui.model.notice="已打开 8 张文件夹卡片";
        return;
    }
    const auto area=ui.model.runtime.discover().area;
    Card v;
    v.id=++nextId;
    if(source){
        v.root=source->root; v.at=source->at;v.at.selected.clear();
        v.icons=source->icons;v.sidebar=source->sidebar;
        if(!dir.empty()){
            v.at={};v.at.dir=dir;
        }
    }
    vector<cp::Box> taken;
    for(auto& w:ui.windows.written)if(!w.minimized)taken.push_back(w.box);
    for(const auto& existing:board.views)if(!existing.minimized)taken.push_back(existing.box);
    auto free=ws::usable(area);
    if(x>=0){
        v.box={ws::gridX+3*int(std::round(((x-ui.left)/ui.unit-ws::gridX)/3)),
               3*int(std::round((y-ui.top)/ui.unit/3)),normalWidth,normalHeight};
    }else{
        // Leave the startup address strip and the input ball usable.
        free.y+=9;free.h-=9;
        v.box=ws::place(normalWidth,normalHeight,free,taken);
        if(!v.box.w)v.box=ws::place(minWidth,normalHeight,free,taken);
        if(!v.box.w){
            const int step=int(board.views.size()%5);
            v.box={ws::gridX+3*((area.w-normalWidth)/6+step),15+3*step,normalWidth,normalHeight};
        }
    }
    v.box=v.normal=fit(v.box,area);
    board.views.push_back(std::move(v));
    auto& added=board.views.back();
    ui.windows.raise(keyOf(added));
    load(added);
    modified();
}
void Controller::locate(Card& v,Location to,bool remember){
    if(remember){push(v.back,v.at);v.forward.clear();}
    v.menu=Menu::None;v.notice.clear();v.readError.clear();
    v.at=std::move(to);v.scroll=0;v.reveal=false;
    load(v);
    dirty=true;
}
void Controller::visit(Card& v,const string& dir,string select){
    if(dir.empty())return;
    Location next;
    next.dir=dir;next.sort=v.at.sort;next.descending=v.at.descending;
    next.anchor=next.selected=std::move(select);
    locate(v,std::move(next));
    v.reveal=!v.at.selected.empty();
}
void Controller::history(Card& v,bool forward){
    auto& from=forward?v.forward:v.back;
    if(from.empty())return;
    push(forward?v.back:v.forward,v.at);
    auto to=std::move(from.back());from.pop_back();
    locate(v,std::move(to),false);
}
void Controller::page(Card& v,int step){
    if(!v.ready()||v.rows.empty())return;
    string cursor=step>0?v.next:v.previous;
    if(cursor.empty())return;
    // The anchor still describes the displayed page until a new page arrives.
    // Renewal may continue a read, but never across a changed revision.
    v.at.selected.clear();
    load(v);
    v.cursor=std::move(cursor);v.pagingBack=step<0;
    dirty=true;
}
void Controller::scroll(Card& v,int step){
    if(!v.ready())return;
    const int old=v.scroll;
    v.scroll+=step*v.columns();
    v.clamp();
    if(v.scroll==old)page(v,step);
    else{
        if(v.edit!=Edit::Search){v.at.anchor=v.anchor();dirty=true;}
        v.lastClick.clear();
    }
}
void Controller::arrangeFrame(Card& v,canvas::wm::Placement p){
    v.box=p.box;v.normal=p.normal;v.maximized=p.full;
    v.clamp();refresh(v);modified();
}
void Controller::resize(Card& v){
    if(!v.maximized){
        v.normal=v.box;
        v.box=ws::usable(ui.model.runtime.discover().area);
    }else v.box=v.normal;
    v.maximized=!v.maximized;
    v.clamp();refresh(v);modified();
}
Card* Controller::focused()const{
    const auto k=ui.windows.focused();
    return k.kind==Kind::Folder&&ui.panel==Panel::None&&!ui.typing&&!ui.reading&&
           !ui.dock.keys&&!ui.dock.showing()?board.get(k.id):nullptr;
}
bool Controller::activate(Key k){
    if(k.kind!=Kind::Folder)return false;
    auto v=board.get(k.id);
    if(!v||keyOf(*v)!=k)return false;
    if(v->minimized){v->minimized=false;refresh(*v);}
    v->restored=false;
    ui.windows.raise(k);
    modified();
    return true;
}
canvas::input::Editor* Controller::editor()const{
    auto v=focused();
    return v&&!v->saving&&v==board.editor()?&v->field:nullptr;
}
string Controller::focus()const{
    if(!editor())return {};
    auto& v=*board.editor();
    return "folder/"+std::to_string(v.id)+"/"+std::to_string(int(v.edit))+"/"+std::to_string(v.editEpoch);
}
void Controller::edit(Card& v,Edit what){
    if(v.saving||(!v.ready()&&what!=Edit::Search))return;
    if(what!=Edit::Search&&what!=Edit::TagFilter&&!v.canWrite())return;
    auto row=v.selected();
    if((what==Edit::Rename||what==Edit::Tag)&&!row)return;
    v.editTarget=row?row->id:"";
    v.editRevision=row?row->revision:0;
    v.menu=Menu::None;
    v.notice.clear();
    v.edit=what;
    ++v.editEpoch;
    board.editing=v.id;
    v.field.limit=(what==Edit::Tag||what==Edit::TagFilter)?40:what==Edit::Search?160:255;
    v.field.reset(what==Edit::Search?v.at.filter.name:what==Edit::TagFilter?v.at.filter.tag:
                  what==Edit::Rename?row->name:what==Edit::NewFile?"新建文稿.txt":"");
    if(what!=Edit::Search)v.field.selectAll();
    else v.liveName=v.field.draft;
}
void Controller::edited(){
    auto field=editor();
    if(!field)return;
    auto& v=*board.editor();
    if(field->overflow){message(v,"输入内容过长");return;}
    v.notice.clear();
    if(v.edit==Edit::Search&&v.liveName!=field->draft){
        v.liveName=field->draft;
        v.at.selected.clear();
        v.scroll=0;
        load(v,false,true);
    }
}
void Controller::finish(Card& v,bool accept){
    if(v.edit==Edit::None||v.saving)return;
    auto what=v.edit;
    const auto draft=v.field.draft;
    if(accept&&v.field.overflow){message(v,"输入内容过长");return;}
    if(accept&&v.form()&&what!=Edit::TagFilter){
        if(draft.empty()){message(v,"请先输入名称");return;}
        if(!v.canWrite()){message(v,"请等待目录可用");return;}
        if(what==Edit::Rename&&v.selected()&&draft==v.selected()->name)accept=false;
        if(accept){
            change(v,what==Edit::NewFolder?Work::NewFolder:what==Edit::NewFile?
                   Work::NewFile:what==Edit::Rename?Work::Rename:Work::Tag,draft,true);
            return;
        }
    }
    if(board.editing==v.id)board.editing=0;
    v.edit=Edit::None;v.field.reset();v.liveName.clear();
    if(what==Edit::Search){
        if(v.at.filter.name!=draft){
            if(accept){
                v.at.filter.name=draft;
                if(v.loading)load(v,true);
                else v.at.anchor=v.anchor();
                dirty=true;
            }else load(v);
        }
    }else if(what==Edit::TagFilter&&accept){
        v.at.filter.tag=draft;load(v,true);dirty=true;
    }
    v.notice.clear();
}
void Controller::blur(){
    if(auto v=board.editor()){
        if(v->saving){v->edit=Edit::None;v->field.reset();board.editing=0;}
        else finish(*v,false);
    }
    for(auto& v:board.views){v.menu=Menu::None;v.lastClick.clear();}
}
void Controller::cancel(){
    if(auto v=board.get(press.id);v&&board.dragging)v->box=press.origin;
    press={};board.dragging=false;
}

void Controller::action(Card& v,const string& cmd,int mods){
    if(cmd=="tag-prev"||cmd=="tag-next"){
        if(auto row=v.selected())v.tagPage=std::clamp(v.tagPage+(cmd=="tag-prev"?-1:1),0,std::max(0,(int(row->tags.size())-1)/4));
        return;
    }
    v.tagPage=0;
    if(cmd=="field"||cmd=="move"||cmd=="resize"||cmd=="wait")return;
    if(cmd=="apply"||cmd=="cancel"){
        finish(v,cmd=="apply");v.menu=Menu::None;return;
    }
    if(cmd=="close"||cmd=="min"){
        if(v.saving){message(v,"正在保存");return;}
        finish(v,false);v.menu=Menu::None;
        if(cmd=="min")v.minimized=true;
        else{
            auto id=v.id;
            jobs.forget(id);
            auto& list=board.views;
            list.erase(std::find_if(list.begin(),list.end(),[id](auto& w){return w.id==id;}));
        }
        modified();return;
    }
    if(v.saving)return;
    if(v.form())return;
    if(cmd=="search"&&v.edit==Edit::Search)return;
    if(v.edit==Edit::Search){
        finish(v,cmd!="clear-name"&&cmd!="reset");
        if(v.edit!=Edit::None)return;
    }
    v.menu=Menu::None;
    if(cmd=="size"){resize(v);return;}
    if(cmd=="copy"){open(&v);return;}
    if(cmd=="refresh"){refresh(v);return;}
    if(cmd=="back"||cmd=="forward"){history(v,cmd=="forward");return;}
    if(cmd=="home"){visit(v,v.root);return;}
    if(cmd=="search"){edit(v,Edit::Search);if(mods&2)v.field.selectAll();return;}
    if(cmd=="filter"){v.menu=Menu::Filter;return;}
    if(cmd=="sort"){v.menu=Menu::Sort;return;}
    if(cmd=="icons"){
        v.icons=!v.icons;v.clamp();v.at.anchor=v.anchor();dirty=true;return;
    }
    if(cmd=="sidebar"){v.sidebar=!v.sidebar;v.clamp();refresh(v);dirty=true;return;}
    auto& f=v.at.filter;
    if(cmd=="deep")v.at.deep=!v.at.deep;
    else if(cmd=="hidden"){v.showHidden=!v.showHidden;v.treeScroll=0;}
    else if(cmd=="favonly")f.favorite=!f.favorite;
    else if(cmd=="clear-name")f.name.clear();
    else if(cmd=="clear-tag")f.tag.clear();
    else if(cmd=="reset"){f={};v.showHidden=false;}
    else if(auto i=number(cmd,"type/",int(std::size(types)));i>=0){
        f.kind=i;if(i==1)f.size=0;
    }else if(auto i=number(cmd,"when/",int(std::size(times)));i>=0)f.period=i;
    else if(auto i=number(cmd,"bytes/",int(std::size(sizes)));i>=0){
        f.size=i;if(i&&f.kind==1)f.kind=2;
    }else if(auto i=number(cmd,"order/",int(std::size(fields)));i>=0){
        v.at.descending=v.at.sort==i?!v.at.descending:i==1;
        v.at.sort=i;
    }else{
        if(!v.ready())return;
        auto* item=v.selected();
        if(cmd=="up"&&v.path.size()>=2)visit(v,v.path[v.path.size()-2].id,v.at.dir);
        else if(auto i=number(cmd,"path/",int(v.path.size()));i>=0){
            if(v.path[i].id!=v.at.dir)visit(v,v.path[i].id,i+1<int(v.path.size())?v.path[i+1].id:"");
            else if(f.active()||v.at.deep)visit(v,v.at.dir);
        }else if(auto i=number(cmd,"tree/",int(v.branches.size()));i>=0)visit(v,v.branches[i].id);
        else if(auto i=number(cmd,"branch/",int(v.branches.size()));i>0){
            auto& id=v.branches[i].id;
            auto it=std::find(v.expanded.begin(),v.expanded.end(),id);
            if(it!=v.expanded.end())v.expanded.erase(it);
            else if(v.expanded.size()<32)v.expanded.push_back(id);
            else{message(v,"请先折叠部分目录");return;}
            refresh(v);
        }else if(cmd=="prev"||cmd=="next")page(v,cmd=="prev"?-1:1);
        else if(cmd=="new"&&v.canWrite())v.menu=Menu::Create;
        else if(cmd=="mkdir")edit(v,Edit::NewFolder);
        else if(cmd=="create-file")edit(v,Edit::NewFile);
        else if(cmd=="rename")edit(v,Edit::Rename);
        else if(cmd=="tag")edit(v,Edit::Tag);
        else if(cmd=="tag-filter")edit(v,Edit::TagFilter);
        else if(cmd=="favorite"&&item)change(v,Work::Favorite,{},!item->favorite);
        else if(cmd=="info"&&item)v.menu=Menu::Details;
        else if(cmd=="attach"&&item&&!item->folder&&!ui.working)attachment=*item;
        else if(cmd=="locate"&&item)visit(v,item->parent,item->id);
        else if(cmd=="blank")v.at.selected.clear();
        else if(item&&cmd.rfind("untag/",0)==0){
            if(auto i=number(cmd,"untag/",int(item->tags.size()));i>=0)change(v,Work::Tag,item->tags[i],false);
        }else{
            const bool row=cmd.rfind("row/",0)==0;
            int i=number(cmd,row?"row/":"enter/",int(v.rows.size()));
            if(cmd=="enter")i=v.index(v.at.selected);
            if(i<0)return;
            auto& entry=v.rows[i];
            v.at.selected=entry.id;
            auto now=Clock::now();
            bool go=!row||(entry.id==v.lastClick&&now-v.clicked<milliseconds(500));
            v.lastClick=go?"":entry.id;v.clicked=now;
            if(entry.folder&&(mods&2))open(&v,entry.id);
            else if(go&&entry.folder)visit(v,entry.id);
            else if(go)opening=entry;
        }
        return;
    }
    load(v,true);dirty=true;
}

bool Controller::pointer(const Input& e,bool& redraw){
    if(e.type==Input::Cancel){cancel();return false;}
    const bool down=e.type==Input::Down;
    if(e.type!=Input::Move&&!down&&e.type!=Input::Up&&e.type!=Input::Wheel&&
       e.type!=Input::RightDown&&e.type!=Input::RightUp)return false;
    if(board.views.empty()||ui.panel!=Panel::None||(e.type==Input::Move&&!captured()))return false;
    const auto hit=ui.hit(e.x,e.y);
    const bool over=hit.window.kind==Kind::Folder&&hit.action.rfind("folder/",0)==0;
    auto* v=board.get(captured()?press.id:over?hit.window.id:0);
    if(!v){
        if(down||e.type==Input::RightDown)blur();
        return false;
    }
    ui.mx=e.x;ui.my=e.y;
    redraw=true;
    if(captured()){
        int dx=e.x-press.x,dy=e.y-press.y;
        bool drag=press.action=="move"||press.action=="resize";
        if(e.type==Input::Move||e.type==Input::Up){
            if(std::max(std::abs(dx),std::abs(dy))>=std::max(4.,ui.unit*.65))press.moved=true;
            if(drag&&press.moved&&!v->maximized){
                board.dragging=true;
                ui.previewFolder(*v,press.origin,dx,dy,press.action=="resize");
            }else if(press.moved&&press.action=="field"&&editor())ui.placeCursor(v->field,e.x,e.y,true);
        }
        if(e.type!=Input::Up)return true;
        auto prior=std::exchange(press,{});
        if(board.dragging){
            board.dragging=false;v->normal=v->box;
            v->clamp();
            if(v->sidebar&&(prior.origin.w>=96)!=v->tree())refresh(*v);
            modified();return true;
        }
        if(prior.revision!=v->rendered&&prior.action!="close"&&prior.action!="size"&&
           prior.action!="min"&&prior.action!="apply"&&prior.action!="cancel"&&
           prior.action!="search"&&prior.action!="filter"&&prior.action!="deep")return true;
        if(prior.moved){
            // A drop on empty canvas creates another view only. No move or
            // filesystem operation is inferred from the destination pixels.
            if(!hit.window&&hit.action.empty()&&v->ready()&&e.y>=ui.physical({0,6,1,1}).y){
                int i=number(prior.action,"row/",int(v->rows.size()));
                if(i>=0&&v->rows[i].folder)open(v,v->rows[i].id,e.x,e.y);
            }
            return true;
        }
        if(over&&hit.window==keyOf(*v)&&hit.action=="folder/"+prior.action)
            action(*v,prior.action,prior.mods);
        return true;
    }
    if(e.type==Input::Wheel){
        if(!v->form()&&v->menu==Menu::None){
            if(v->tree()&&e.x<ui.physical({v->box.x+v->side(),v->box.y,1,1}).x){
                v->treeScroll-=e.value;v->clamp();
            }else scroll(*v,-e.value);
        }
        return true;
    }
    if(!down&&e.type!=Input::RightDown)return true;
    if((board.editing&&board.editing!=v->id)||ui.windows.focused()!=keyOf(*v))blur();
    auto cmd=hit.action.substr(7);
    ui.focus.clear();ui.reading=false;
    v->restored=false;
    ui.windows.raise(keyOf(*v));dirty=true;
    if(e.type==Input::RightDown){
        if(int i=number(cmd,"row/",int(v->rows.size()));i>=0&&v->ready()&&!v->form()){
            if(v->edit==Edit::Search)finish(*v,true);
            v->at.selected=v->rows[i].id;
            v->menu=Menu::Details;
        }
        return true;
    }
    if(cmd=="field"&&v==board.editor())ui.placeCursor(v->field,e.x,e.y,e.mods&1);
    press={v->id,v->rendered,e.x,e.y,e.mods,cmd,v->box,false};
    return true;
}
bool Controller::key(const Input& e,bool& redraw){
    if(e.type!=Input::Key&&e.type!=Input::KeyRepeat&&e.type!=Input::KeyUp)return false;
    int code=e.value,mods=e.mods&7;
    if(captured()){
        if(code==KEY_ESC){cancel();redraw=true;}
        return true;
    }
    auto* card=focused();
    if(!card)return false;
    auto& v=*card;
    if(code==KEY_F1||code==KEY_F2||code==KEY_F3||code==KEY_F4||code==KEY_F5||code==KEY_F6||
       code==KEY_F7||(code==KEY_SLASH&&v.edit==Edit::None)){
        if(e.type==Input::Key)blur();
        return false;
    }
    if(e.type==Input::KeyUp){redraw=false;return true;}
    redraw=true;
    bool enter=code==KEY_ENTER||code==KEY_KPENTER;
    if(v.edit!=Edit::None){
        if(code==KEY_ESC||enter)finish(v,enter);
        return true;
    }
    if(code==KEY_ESC){
        if(v.menu!=Menu::None)v.menu=Menu::None;
        else if(!v.at.selected.empty())v.at.selected.clear();
        else if(v.at.filter.active())action(v,"reset");
        else return false;
        return true;
    }
    if(v.menu!=Menu::None){if(enter)v.menu=Menu::None;return true;}
    if(e.type==Input::KeyRepeat&&(mods||code<KEY_HOME||code>KEY_PAGEDOWN))return true;
    if(mods==2&&code==KEY_F)action(v,"search",mods);
    else if(mods==2&&code==KEY_H)action(v,"hidden");
    else if(mods==2&&code==KEY_D)action(v,"copy");
    else if(mods==2&&code==KEY_W)action(v,"close");
    else if(mods==2&&code==KEY_R)action(v,"rename");
    else if(mods==3&&code==KEY_N)action(v,"mkdir");
    else if(mods==2&&code==KEY_N)action(v,"create-file");
    else if(mods==4&&code==KEY_HOME)action(v,"home");
    else if(mods==4&&code==KEY_LEFT)action(v,"back");
    else if(mods==4&&code==KEY_RIGHT)action(v,"forward");
    else if((mods==4&&code==KEY_UP)||(!mods&&code==KEY_BACKSPACE))action(v,"up");
    else if(enter)action(v,"enter",mods);
    else if(!mods&&code==KEY_SPACE)action(v,"info");
    else if(!mods&&code==KEY_PAGEUP)action(v,"prev");
    else if(!mods&&code==KEY_PAGEDOWN)action(v,"next");
    else if(!mods&&v.ready()&&!v.rows.empty()&&
            (code==KEY_LEFT||code==KEY_RIGHT||code==KEY_UP||code==KEY_DOWN||code==KEY_HOME||code==KEY_END)){
        int i=v.index(v.at.selected);
        int step=code==KEY_LEFT?-1:code==KEY_RIGHT?1:code==KEY_UP?-v.columns():v.columns();
        if(code==KEY_HOME)i=0;
        else if(code==KEY_END)i=int(v.rows.size())-1;
        else i=i<0?0:std::clamp(i+step,0,int(v.rows.size())-1);
        v.at.selected=v.rows[i].id; v.lastClick.clear();
        if(i<v.scroll)v.scroll=i;
        if(i>=v.scroll+v.visible())v.scroll=(i/v.columns()-v.lines()+1)*v.columns();
        v.clamp();v.at.anchor=v.anchor();dirty=true;
    }else redraw=false;
    return true;
}
} // namespace demo::folder
