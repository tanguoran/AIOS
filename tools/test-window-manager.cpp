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
    stacking();hierarchy();catalog();controls();preferences();
    std::puts("PASS stacking, presentation, generations, popup and modal ownership, dock, preferences");
}
