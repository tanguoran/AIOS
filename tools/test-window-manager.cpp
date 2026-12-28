#ifdef NDEBUG
#undef NDEBUG
#endif
#include "desktop_format.hpp"
#include "window_manager.hpp"
#include "workspace.hpp"
#include <cassert>
#include <cstdio>

using namespace canvas::wm;
namespace {
constexpr Key web{Kind::Web,1,1}, other{Kind::Web,1,2}, note{Kind::Board,1,1};
constexpr Key strip{Kind::Orbit,0,2}, wx{Kind::Linux,1,1}, gtk{Kind::Linux,2,1};
constexpr Key menu{Kind::Linux,3,1}, submenu{Kind::Linux,4,1}, dialog{Kind::Linux,5,1};
Window win(Key k,App a=App::None){
    return {k,{2,6,36,20},"title",a};
}
void stacking(){
    Windows wm;
    auto bar=win(strip,App::Orbit);
    bar.compact=true;
    auto card=win(web);
    card.behindLauncher=true;
    wm.compose({bar,win(note)});
    assert(wm.written.empty()&&!wm.focused());
    wm.publish(true);
    auto list=wm.compose({bar,win(note),card});
    assert(list[0].key==web&&list[1].key==strip);
    wm.raise(web);
    wm.compose({bar,win(note),card});
    assert(wm.focused()==note&&wm.pendingFocus()==web);
    wm.publish(true);
    assert(wm.get(web)&&wm.written.back().key==web&&wm.focused()==web);
    // A request against the previous generation cannot target a reopened card.
    wm.raise(web);
    wm.compose({win(other),win(note),bar,win(wx,App::WeChat)});
    wm.publish(true);
    assert(!wm.get(web)&&wm.get(other)&&wm.focused()==wx);
    auto running=win(wx,App::WeChat);
    running.minimized=true;
    wm.compose({win(other),bar,running});
    wm.publish(true);
    assert(wm.focused()==other&&wm.get(wx)->minimized);
    wm.compose({bar});
    wm.publish(false);
    assert(!wm.get(strip)&&!wm.focused()&&wm.written.empty());
}
void hierarchy(){
    Windows wm;
    auto popup=win(menu,App::WeChat);
    popup.popup=true;
    popup.parent=wx;
    auto nested=win(submenu,App::WeChat);
    nested.popup=true;
    nested.parent=menu;
    auto a=win(wx,App::WeChat),b=win(gtk,App::Example);
    auto order=wm.compose({a,nested,popup,b});
    assert(order.size()==4&&order[1].key==menu&&order[2].key==submenu&&order.back().key==gtk);
    assert(wm.pendingFocus()==gtk);
    assert(Dock::count(order,App::WeChat)==1);
    wm.publish(true);
    wm.raise(wx);
    order=wm.compose({b,a,popup,nested});
    assert(wm.pendingFocus()==wx&&order.back().key==submenu);
    a.minimized=true;
    order=wm.compose({a,popup,nested,b});
    assert(order.size()==2&&wm.pendingFocus()==gtk);
    popup.parent=gtk;
    order=wm.compose({b,popup,nested});
    assert(order.size()==1); // wrong application
    auto modal=win(dialog,App::WeChat);
    modal.modal=true;
    modal.parent=wx;
    a.minimized=false;
    wm.compose({a,modal,b});
    wm.publish(true);
    wm.raise(wx);
    order=wm.compose({a,modal,b});
    assert(order.back().key==dialog&&order[order.size()-2].key==wx);
    assert(Dock::count(order,App::WeChat)==1);
    assert(Dock::count({modal},App::WeChat)==1); // parent already left
    modal.modal=false;
    assert(Dock::count({a,modal},App::WeChat)==2);
}
void catalog(){
    Windows wm;
    Dock dock;
    dock.enabled=true;
    dock.show(Dock::Menu::Apps);
    dock.list(wm,{});
    assert(!dock.lookup("app/wechat")&&!dock.lookup("app/gtk")&&!dock.lookup("app/orbit"));
    wm.status[unsigned(App::WeChat)]=Status::Running;
    wm.status[unsigned(App::Example)]=Status::Idle;
    auto w=win(wx,App::WeChat);
    w.fixedSize=true;
    dock.show(Dock::Menu::Group,App::WeChat);
    dock.list(wm,{w});
    assert(dock.lookup("app/wechat")&&!dock.lookup("app/gtk"));
    assert(dock.lookup("min/"+wx.token())&&dock.lookup("close/"+wx.token()));
    assert(!dock.lookup("size/"+wx.token()));
    w.fixedSize=false;
    dock.list(wm,{w});
    assert(dock.lookup("size/"+wx.token()));
    dock.show(Dock::Menu::Windows);
    vector<Window> many{w,win(note)};
    for(int i=0;i<10;++i)many.push_back(win({Kind::Web,cp::Id(i),3}));
    dock.list(wm,many);
    assert(dock.rows.size()==12);
    assert(dock.lookup("view/"+note.token())&&!dock.lookup("view/"+web.token()));
    dock.page=1;dock.selected=11;
    dock.list(wm,{w});
    assert(dock.page==0&&dock.selected==0);
}
void launcher(){
    LauncherLayout layout;
    assert(layout.append({"terminal",{0,0,12,13},false,"mint"}));
    assert(!layout.append({"terminal",{12,0,12,13},false,{}}));
    assert(!layout.append({"app0",{11,12,19,7},true,{}}));
    assert(!layout.append({"app0",{69,0,12,13},false,{}}));
    assert(!layout.append({"app0",{12,0,12,13},false,"unknown"}));
    assert(!layout.append({"app0",{12,0,18,7},true,{}}));
    assert(!layout.append({"app0",{12,0,19,6},true,{}}));
    assert(!layout.append({"app0",{12,0,11,13},false,{}}));
    assert(layout.append({"preferences",{12,0,19,7},true,"rose"}));
    for(bool compact:{true,false}){
        LauncherLayout grid;
        for(int i=0;i<LauncherLayout::perPage;++i){
            auto slot=LauncherLayout::preset(i,compact);
            slot.key=std::to_string(i);
            assert(grid.append(slot));
        }
    }
    Windows wm;
    for(auto a:apps)wm.status[unsigned(a)]=Status::Idle;
    Dock d;
    d.enabled=true;
    d.design=layout;
    d.show(Dock::Menu::Apps);
    auto k=d.key();
    const cp::Box area{0,0,160,100};
    d.place(area);
    assert(d.box.x==37&&d.box.y==34&&d.box.w==86&&d.box.h==53);
    d.moveTo(area,25,13);
    assert(d.box.x==26&&d.box.y==12);
    d.moveTo(area,-7,94);
    assert(d.box.x==0&&d.box.y==37);
    d.list(wm,{win(k)});
    assert(d.pages()==3&&d.visible()==2&&d.entries()==14);
    assert(d.rows[0].app==App::Terminal&&d.rows[1].id=="preferences");
    d.selected=2;d.follow();assert(d.page==1&&d.first()==2&&d.visible()==8);
    d.selected=13;d.follow();assert(d.page==2&&d.first()==10&&d.visible()==4);
    d.show(Dock::Menu::Windows);
    d.list(wm,{win(note),win(k)});
    assert(d.entries()==1&&d.foreground==note&&d.rows.front().target==note&&d.key()==k);
    d.fold();
    d.show(Dock::Menu::Apps);
    d.place(area);
    assert(!(d.key()==k)&&d.box.x==0&&d.box.y==37);
    wm.status[unsigned(App::Terminal)]=Status::Absent;
    d.list(wm,{});
    assert(d.design.slots.empty()&&!d.lookup("app/terminal")&&d.page==0);
}
void exitStates(){
    assert(withoutWindows(true,0,true)==Status::Background);
    assert(withoutWindows(false,0,false)==Status::Idle);
    assert(withoutWindows(false,1,false)==Status::Failed);
    assert(withoutWindows(false,139,true)==Status::Failed);
    assert(withoutWindows(false,28,true)==Status::Exited);
    assert(inactive(Status::Exited)&&!inactive(Status::Background));
    Windows wm;
    wm.status[unsigned(App::User0)]=Status::Exited;
    Dock d;
    d.show(Dock::Menu::Apps);
    d.list(wm,{});
    assert(d.lookup("app/app0"));
    assert(std::none_of(d.rail.begin(),d.rail.end(),[](auto& b){return b.app==App::User0;}));
}
void controls(){
    using namespace canvas::workspace;
    assert(underControls({53,87,23,11},160,100));
    assert(underControls({83,93,5,5},178,100));
    assert(!underControls({2,87,67,11},160,100));
    assert(!underControls({83,87,77,13},160,100));
    const auto spot=place(18,12,usable({0,0,160,100}),{{0,6,160,78},{0,84,50,16}});
    assert(spot.w&&!underControls(spot,160,100));
    assert(place(160,94,usable({0,0,160,100}),{}).h==94);
}
void preferences(){
    using namespace aios::desktop;
    auto okay=[](Json pins){
        Json doc={{"v",1},{"items",Json::array({{{"pins",pins},{"auto",false}}})}};
        return dockValid(decode(doc.dump(),false));
    };
    assert(okay({"orbit","gtk","wechat"})&&okay(Json::array()));
    assert(!okay({"wechat","wechat"})&&!okay({"wechat","script"})&&!okay({0}));
    assert(!okay({"/usr/bin/wechat"})&&!okay({"orbit",true}));
    assert(!dockValid(decode(R"({"v":1,"items":[{"pins":[],"auto":false,"cmd":"x"}]})",false)));
    assert(!dockValid(decode(R"({"v":2,"items":[{"pins":[],"auto":false}]})",false)));
}
}
int main(){
    stacking();hierarchy();catalog();launcher();exitStates();controls();preferences();
    std::puts("PASS stacking, presentation, generations, popup and modal ownership, dock, preferences");
}
