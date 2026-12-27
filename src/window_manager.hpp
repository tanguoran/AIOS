#pragma once
#include "protocol.hpp"
#include "linux_catalog.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace demo {struct UI;}
namespace canvas::wm {
using std::string;
using std::vector;

// The compositor owns the order. A slot, a window title, a PID and a rectangle
// can all be reused, so none of them alone identifies a target.
enum class Kind {None, Board, Web, Orbit, Settings, Linux};
enum class App:unsigned {None, Orbit, WeChat, Example, Count};
enum class Status {Absent, Idle, Starting, Running, Background, Failed};
struct Key {
    Kind kind=Kind::None;
    cp::Id id=0, generation=0;
    explicit operator bool() const{return kind!=Kind::None;}
    bool operator==(Key b) const{return kind==b.kind&&id==b.id&&generation==b.generation;}
    bool operator!=(Key b) const{return !(*this==b);}
    string token()const{
        return std::to_string(int(kind))+"."+std::to_string(id)+"."+std::to_string(generation);
    }
};
struct Window {
    Key key;
    cp::Box box;
    string title;
    App app=App::None;
    bool minimized=false,compact=false,behindLauncher=false,maximized=false;
    bool popup=false; // subordinate, never a separate task
    Key parent{};
    bool fixedSize=false,modal=false;
};
inline const char* label(App a){
    switch(a){
        case App::Orbit:return "Orbit";
        case App::WeChat:return gui_apps[GUI_WX].label;
        case App::Example:return gui_apps[GUI_GTK].label;
        default:return "";
    }
}
inline const char* code(App a){
    switch(a){
        case App::Orbit:return "orbit";
        case App::WeChat:return gui_apps[GUI_WX].key;
        case App::Example:return gui_apps[GUI_GTK].key;
        default:return "";
    }
}
inline constexpr App apps[]={App::Orbit,App::WeChat,App::Example};
inline App appOf(const string& name){
    for(auto a:apps)if(name==code(a))return a;
    return App::None;
}
enum class Action {Activate,Minimize,Close,Maximize,Restore};
struct External {
    virtual ~External()=default;
    virtual void collect(vector<Window>&,std::array<Status,unsigned(App::Count)>&) const=0;
    virtual void paint(demo::UI&,Key)=0;
    virtual bool launch(App)=0;
    virtual bool manage(demo::UI&,Key,Action)=0;
    virtual bool accepts(Key,int,int) const=0;
    virtual void blur()=0;
    virtual void presented(bool)=0;
};

class Windows {
    vector<Window> pending;
    vector<Key> raises;
    Key active{},next{};
    template<class List>
    static auto find(List& list,Key key){
        return std::find_if(list.begin(),list.end(),[&](auto& w){return w.key==key;});
    }
public:
    vector<Window> written; // corresponds only to the last successful, settled display write
    std::array<Status,unsigned(App::Count)> status{};
    External* external=nullptr;
    Key focused()const{return active;}
    const Window* get(Key key)const{
        auto it=find(written,key);
        return it==written.end()?nullptr:&*it;
    }
    void raise(Key key){
        if(!key)return;
        raises.erase(std::remove(raises.begin(),raises.end(),key),raises.end());
        raises.push_back(key);
    }
    // New content enters above existing work. At boot restored cards are
    // placed below the address strip, including late WebView handshakes.
    const vector<Window>& compose(const vector<Window>& all){
        pending.clear();
        for(auto& w:written){
            auto it=find(all,w.key);
            if(it!=all.end()&&!it->popup)pending.push_back(*it);
        }
        for(auto& w:all){
            if(w.popup||find(pending,w.key)!=pending.end())continue;
            auto at=pending.end();
            if(w.behindLauncher)at=std::find_if(pending.begin(),pending.end(),
                [](auto& e){return e.key.kind==Kind::Orbit&&e.compact;});
            pending.insert(at,w);
        }
        for(auto k:raises){
            auto i=std::find_if(pending.begin(),pending.end(),[&](auto& w){return w.key==k;});
            if(i!=pending.end())std::rotate(i,i+1,pending.end());
        }
        // Keep the current transient chain over its owner even after a
        // raise. Never let a transient borrow another application's group.
        for(size_t pass=0;pass<pending.size();++pass){
            bool changed=false;
            for(size_t child=0;child<pending.size();++child){
                auto& v=pending[child];
                if(!v.modal||!v.parent||v.key==v.parent)continue;
                auto owner=find(pending,v.parent);
                if(owner==pending.end()||owner->app!=v.app||owner<=pending.begin()+child)continue;
                std::rotate(pending.begin()+child,pending.begin()+child+1,owner+1);
                changed=true;
            }
            if(!changed)break;
        }
        next={};
        for(auto i=pending.rbegin();i!=pending.rend();++i)
            if(!i->minimized){next=i->key;break;}
        // Attach a popup immediately above its parent, below every unrelated
        // higher window. Parent and popup live and minimize as a group.
        // A submenu may arrive before its parent in the latest enumeration.
        for(;;){
            bool added=false;
            for(auto it=all.rbegin();it!=all.rend();++it)if(it->popup&&find(pending,it->key)==pending.end()){
                auto parent=find(pending,it->parent);
                if(parent==pending.end()||parent->minimized||parent->app!=it->app)continue;
                pending.insert(parent+1,*it);
                added=true;
            }
            if(!added)break;
        }
        return pending;
    }
    Key pendingFocus()const{return next;}
    void publish(bool ok){
        if(ok){
            written=pending;
            active=next;
            raises.clear();
        }else{
            written.clear();
            active={};
        }
        if(external)external->presented(ok);
    }
};

struct Dock {
    enum class Menu {None,Apps,Windows,Group};
    struct Button {string id,name,detail; Key target{}; App app=App::None;};
    bool enabled=false,open=false,keys=false,autoHide=false;
    Menu menu=Menu::None;
    App group=App::None;
    vector<App> pinned{App::Orbit,App::WeChat};
    vector<Button> rail,rows;
    int selected=0,page=0;
    static constexpr int pageSize=8;
    bool pinnedApp(App a)const{return std::find(pinned.begin(),pinned.end(),a)!=pinned.end();}
    bool showing()const{return menu!=Menu::None;}
    void fold(){open=keys=false;menu=Menu::None;selected=page=0;}
    void show(Menu m,App a=App::None){
        open=true;menu=m;group=a;selected=page=0;
    }
    static string statusOf(Status s){
        switch(s){
            case Status::Starting:return "启动中";
            case Status::Running:return "运行中";
            case Status::Background:return "后台 · 暂无唤回入口";
            case Status::Failed:return "启动失败";
            case Status::Idle:return "未启动";
            default:return "";
        }
    }
    static bool independent(const vector<Window>& stack,const Window& w){
        if(w.popup)return false;
        if(!w.modal)return true;
        return std::none_of(stack.begin(),stack.end(),[&](auto& owner){
            return owner.key==w.parent&&owner.app==w.app&&!owner.minimized;
        });
    }
    static int count(const vector<Window>& stack,App a){
        return int(std::count_if(stack.begin(),stack.end(),[&](auto& v){return v.app==a&&independent(stack,v);}));
    }
    void list(const Windows& wm,const vector<Window>& stack){
        rail.clear();rows.clear();
        auto app=[&](App a){
            const auto n=count(stack,a);
            auto text=statusOf(wm.status[unsigned(a)]);
            if(n>1)text=std::to_string(n)+" 个窗口";
            else for(auto& w:stack)if(w.app==a&&!w.popup){
                if(w.minimized)text="已最小化";
                else if(w.compact)text="待输入";
                break;
            }
            return Button{string("app/")+code(a),label(a),text,{},a};
        };
        auto add=[&](App a){
            if(wm.status[unsigned(a)]!=Status::Absent)rail.push_back(app(a));
        };
        for(auto a:pinned)add(a);
        for(auto a:apps)if(!pinnedApp(a)&&
            (wm.status[unsigned(a)]!=Status::Idle||count(stack,a)))add(a);
        rail.push_back({"grid","全部应用","F7"});
        rail.push_back({"overview","窗口总览",""});
        rail.push_back({"library","资料库","F5"});
        rail.push_back({"preferences","设置","F6"});
        auto item=[&](const Window& w){
            string title=w.title;
            if(w.key.kind==Kind::Linux&&count(stack,w.app)>1)
                title+=" · 窗口 "+std::to_string(uint32_t(w.key.id));
            const bool blocked=std::any_of(stack.begin(),stack.end(),[&](auto& child){
                return child.modal&&child.parent==w.key&&!child.minimized&&child.app==w.app;
            });
            rows.push_back({"view/"+w.key.token(),title,
                blocked?"有对话框":w.minimized?"已最小化":w.compact?"待输入":w.key==wm.pendingFocus()?"当前":"已打开",
                w.key,w.app});
        };
        if(menu==Menu::Apps){
            for(auto a:apps)if(wm.status[unsigned(a)]!=Status::Absent)rows.push_back(app(a));
            rows.push_back({"inbox","提醒","F4"});
            rows.push_back({"library","资料库","F5"});
            rows.push_back({"preferences","设置","F6"});
            rows.push_back({"auto","离开时自动收起",autoHide?"开":"关"});
            rows.push_back({"fold","收起程序坞","F7"});
        }else if(menu==Menu::Windows){
            for(auto a:apps)for(auto& w:stack)if(w.app==a&&independent(stack,w))item(w);
            for(auto i=stack.rbegin();i!=stack.rend();++i)if(i->app==App::None&&!i->popup)item(*i);
        }else if(menu==Menu::Group&&group!=App::None&&wm.status[unsigned(group)]!=Status::Absent){
            const Window* top=nullptr;
            for(auto& w:stack)if(w.app==group&&independent(stack,w)){
                item(w);
                if(!w.minimized||!top)top=&w;
            }
            if(!top)rows.push_back(app(group));
            else{
                auto suffix=count(stack,group)>1?" · "+std::to_string(uint32_t(top->key.id)):string{};
                if(!top->minimized){
                    rows.push_back({"min/"+top->key.token(),"最小化窗口"+suffix,"",top->key,group});
                    if(!top->compact&&!top->fixedSize)rows.push_back({"size/"+top->key.token(),
                        (top->maximized?"还原窗口":"最大化窗口")+suffix,"",top->key,group});
                }
                rows.push_back({"close/"+top->key.token(),"请求关闭窗口"+suffix,"",top->key,group});
            }
            rows.push_back({string("pin/")+code(group),pinnedApp(group)?"取消固定":"固定到程序坞","",{},group});
            if(pinnedApp(group)&&pinned.size()>1)
                rows.push_back({string("first/")+code(group),"移到固定项首位","",{},group});
        }
        const int size=int((showing()?rows:rail).size());
        selected=std::clamp(selected,0,std::max(0,size-1));
        page=std::clamp(page,0,std::max(0,(size-1)/pageSize));
    }
    const Button* lookup(const string& action)const{
        for(auto* list:{&rows,&rail})for(auto& b:*list)if(action==b.id)return &b;
        return nullptr;
    }
    void draw(demo::UI&,const Windows&,const vector<Window>&);
};
} // namespace canvas::wm
