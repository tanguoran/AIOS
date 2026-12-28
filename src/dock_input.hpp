#pragma once
#include "desktop_client.hpp"
#include "display.hpp"
#include "protocol_ui.hpp"
#include <chrono>
#include <linux/input-event-codes.h>

namespace canvas::wm {
class DockInput {
    using Clock=std::chrono::steady_clock;
    using Menu=Dock::Menu;
    DesktopSlot preferences{"dock"};
    Clock::time_point hide{};
    string pressed;
    int startX=0,startY=0;
    cp::Box origin{};
    bool right=false;
    bool shift=false;
    static void scroll(Dock& d,int step){
        d.page=std::clamp(d.page+step,0,d.pages()-1);
        d.selected=d.first();
    }
    void save(demo::UI& ui,vector<App> original,bool autoHide){
        auto& d=ui.dock;
        auto pins=nlohmann::json::array();
        for(auto a:d.pinned)pins.push_back(code(a));
        if(!preferences.available()||!preferences.save(nlohmann::json::array({{{"pins",pins},{"auto",d.autoHide}}}))){
            d.pinned=std::move(original);
            d.autoHide=autoHide;
            ui.model.notice="程序坞偏好未保存";
        }
    }
public:
    void start(demo::UI& ui){
        if(!ui.cloud)return;
        ui.dock.enabled=true;
        const auto items=preferences.open();
        if(!aios::desktop::dockValid({{"items",items}}))return;
        auto& d=ui.dock;
        d.pinned.clear();
        for(auto& s:items[0]["pins"])d.pinned.push_back(appOf(s.get<string>()));
        d.autoHide=items[0]["auto"].get<bool>();
        std::fprintf(stderr,"DOCK ready pins=%zu auto=%d\n",d.pinned.size(),d.autoHide);
    }
    bool captured()const{return !pressed.empty();}
    void cancel(){pressed.clear();shift=false;hide={};}
    bool tick(demo::UI& ui){
        auto& d=ui.dock;
        if(!d.open||!d.autoHide||ui.typing||ui.working||ui.reading||d.keys||captured()||hide==Clock::time_point{}||Clock::now()<hide)
            return false;
        d.fold();hide={};
        return true;
    }
    bool input(demo::UI& ui,const Input& e,string& command){
        auto& d=ui.dock;
        if(!d.enabled||ui.panel!=demo::Panel::None||ui.typing||ui.reading){
            cancel();d.dragging=false;return false;
        }
        const bool key=e.type==Input::Key||e.type==Input::KeyRepeat||e.type==Input::KeyUp;
        if(key){
            if(e.value==KEY_LEFTSHIFT||e.value==KEY_RIGHTSHIFT)shift=e.type==Input::Key;
            if(e.value==KEY_F7){
                if(e.type==Input::Key&&!captured()){
                    if(d.open)d.fold();
                    else{d.show(Menu::None);d.keys=true;d.selected=std::max(0,int(d.rail.size())-4);}
                }
                return true;
            }
            if(!d.showing()&&!d.keys&&!(d.open&&e.value==KEY_ESC))return false;
            if(e.type!=Input::Key||captured())return true;
            d.keys=true;
            const auto& list=d.showing()?d.rows:d.rail;
            const int n=int(list.size());
            auto current=d.selected<n?list[d.selected]:Dock::Button{};
            if(e.value==KEY_ESC)command=d.showing()?"back":"fold";
            else if(e.value==KEY_F4||e.value==KEY_F5||e.value==KEY_F6){
                command=e.value==KEY_F4?"inbox":e.value==KEY_F5?"library":"preferences";
            }else if(d.showing()&&(e.value==KEY_PAGEUP||e.value==KEY_PAGEDOWN))
                scroll(d,e.value==KEY_PAGEUP?-1:1);
            else if(n){
                if(e.value==KEY_ENTER||e.value==KEY_SPACE)command=current.id;
                else if(e.value==KEY_MENU||e.value==KEY_COMPOSE||(e.value==KEY_F10&&shift)){
                    if(current.app!=App::None)d.show(Menu::Group,current.app);
                }else if(e.value==KEY_HOME)d.selected=0;
                else if(e.value==KEY_END)d.selected=n-1;
                else if(e.value==KEY_LEFT||e.value==KEY_UP)d.selected=(d.selected+n-1)%n;
                else if(e.value==KEY_TAB||e.value==KEY_RIGHT||e.value==KEY_DOWN)
                    d.selected=(d.selected+(e.value==KEY_TAB&&shift?n-1:1))%n;
                d.follow();
            }
            return true;
        }
        const auto action=ui.hit(e.x,e.y).action;
        const bool over=action.rfind("dock/",0)==0;
        if(e.type==Input::Move){
            if(!over&&d.open&&d.autoHide&&!d.keys){
                if(hide==Clock::time_point{})hide=Clock::now()+std::chrono::milliseconds(900);
            }else hide={};
        }
        if(!over&&!captured()){
            if(e.type==Input::Down||e.type==Input::RightDown){
                if((action=="prompt"||action=="stop")&&d.showing()){d.keys=false;hide={};}
                else if(d.showing()){
                    // Dismiss the transient card without sending either half of
                    // an accidental click into the application underneath.
                    pressed="outside";right=e.type==Input::RightDown;
                    d.keys=false;hide={};
                    return true;
                }else d.fold();
            }
            return false;
        }
        ui.mx=e.x;ui.my=e.y;
        if(d.dragging){
            if(e.type==Input::Move||e.type==Input::Up){
                d.moveTo(ui.model.runtime.discover().area,
                         origin.x+int(std::lround((e.x-startX)/ui.unit)),
                         origin.y+int(std::lround((e.y-startY)/ui.unit)));
                if(e.type==Input::Up){pressed.clear();d.dragging=false;}
            }
            return true;
        }
        if(e.type==Input::Wheel&&d.showing()){scroll(d,e.value<0?1:-1);return true;}
        if(e.type==Input::Down||e.type==Input::RightDown){
            if(!captured()){
                pressed=action;right=e.type==Input::RightDown;
                if(ui.hit(e.x,e.y).window.kind==Kind::Launcher)ui.windows.raise(d.key());
                if(!right&&action=="dock/drag"){
                    d.dragging=true;origin=d.box;startX=e.x;startY=e.y;
                }
            }
            d.keys=false;
        }else if((e.type==Input::Up||e.type==Input::RightUp)&&captured()&&right==(e.type==Input::RightUp)){
            if(pressed=="outside")command="dismiss";
            else if(pressed==action&&over){
                const auto id=action.substr(5);
                if(right&&id!="dismiss"){
                    if(auto b=d.lookup(id);b&&b->app!=App::None)d.show(Menu::Group,b->app);
                    else if(id=="grid")d.show(Menu::Apps);
                }else command=id;
            }
            pressed.clear();
        }
        return true;
    }
    // Resolve only an action present in the last displayed list. Never parse
    // an arbitrary application path, title, URL or user-supplied command.
    bool resolve(demo::UI& ui,const string& id,Dock::Button& choice,Action& operation){
        auto& d=ui.dock;
        auto& wm=ui.windows;
        if(id.empty()||id=="plate")return false;
        if(id=="fold"){d.fold();return false;}
        if(id=="back"||id=="dismiss"){
            const bool keyboard=d.keys;
            d.show(Menu::None);
            d.keys=keyboard;
            d.selected=std::max(0,int(d.rail.size())-4);
            return false;
        }
        if(id=="grid"){
            if(d.menu==Menu::Apps)d.fold();
            else d.show(Menu::Apps);
            return false;
        }
        if(id=="apps"||id=="windows"){
            d.show(id=="apps"?Menu::Apps:Menu::Windows);
            ui.windows.raise(d.key());
            return false;
        }
        if(id=="overview"){d.show(d.menu==Menu::Windows?Menu::None:Menu::Windows);return false;}
        if(id=="next"||id=="prev"){scroll(d,id=="next"?1:-1);return false;}
        if(id=="library"||id=="inbox"||id=="preferences"||id=="folders"){
            choice.id=id;
            d.fold();
            return true;
        }
        auto b=d.lookup(id);
        if(!b)return false;
        choice=*b;
        const auto a=b->app;
        if(id=="auto"||id.rfind("pin/",0)==0||id.rfind("first/",0)==0){
            auto original=d.pinned;
            const auto old=d.autoHide;
            if(id=="auto")d.autoHide=!d.autoHide;
            else{
                auto i=std::find(d.pinned.begin(),d.pinned.end(),a);
                if(i==d.pinned.end())d.pinned.push_back(a);
                else{
                    d.pinned.erase(i);
                    if(id.rfind("first/",0)==0)d.pinned.insert(d.pinned.begin(),a);
                }
            }
            save(ui,original,old);
            std::fprintf(stderr,"DOCK preferences pins=%zu auto=%d\n",d.pinned.size(),d.autoHide);
            return false;
        }
        operation=Action::Activate;
        if(id.rfind("app/",0)==0){
            auto& stack=wm.written;
            if(wm.status[unsigned(a)]==Status::Absent)return false;
            if(wm.status[unsigned(a)]==Status::Starting){ui.model.notice="应用启动中";return false;}
            if(wm.status[unsigned(a)]==Status::Background){
                ui.model.notice="应用仍在后台，暂未提供唤回入口";return false;
            }
            for(auto& w:stack)if(w.app==a&&Dock::independent(stack,w)&&(!choice.target||!w.minimized))choice.target=w.key;
            const auto* view=wm.get(choice.target);
            if(view&&(Dock::count(stack,a)>1||
                (view->key==wm.focused()&&!view->compact&&d.menu!=Menu::Apps))){
                d.show(Menu::Group,a);
                return false;
            }
        }else if(auto w=wm.get(b->target)){
            if(id.rfind("min/",0)==0)operation=Action::Minimize;
            if(id.rfind("close/",0)==0)operation=Action::Close;
            if(id.rfind("size/",0)==0)operation=w->maximized?Action::Restore:Action::Maximize;
        }else return false;
        d.fold();
        return true;
    }
};
} // namespace canvas::wm
