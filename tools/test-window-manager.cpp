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
    const cp::Box area=canvas::workspace::extent(1280,800);
    d.place(area);
    assert(d.box.x==36&&d.box.y==33&&d.box.w==87&&d.box.h==54);
    d.moveTo(area,25,13);
    assert(d.box.x==24&&d.box.y==12);
    d.moveTo(area,-7,94);
    assert(d.box.x==0&&d.box.y==33);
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
    assert(!(d.key()==k)&&d.box.x==0&&d.box.y==33);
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
    const auto area=usable(extent(1280,800));
    auto entire=place(area.w,area.h,area,{});
    assert(entire.h==93&&entire.w==159&&entire.x==0&&entire.y==6);
    assert(!place(area.w+1,area.h,area,{}).w);
}
void gridFrames(){
    namespace ws=canvas::workspace;
    for(int w:{800,1024,1153,1280,1366,1920,2048,2560,3440,3840,4096}){
        for(int h:{600,719,720,768,800,900,1080,1440,2160,2303}){
            const int unit=ws::scale(w,h), pitch=3*unit;
            const auto pixels=ws::pixels(w,h),board=ws::extent(w,h),area=ws::usable(board);
            assert(ws::aligned(area)&&area.y==6&&area.w>=159&&area.h>=93);
            assert(pixels.w==board.w*unit&&pixels.h==board.h*unit);
            assert(w-pixels.w>=0&&w-pixels.w<pitch&&h-pixels.h>=0&&h-pixels.h<pitch);
            assert(pixels.x==(w-pixels.w)/2&&pixels.y==(h-pixels.h)/2);
            for(int size:{1,2,3,5,17,39,41,71,92,area.w-1,area.w,area.w+7}){
                for(int pos=-5;pos<=std::max(board.w,board.h)+4;++pos){
                    auto box=ws::frame({pos,pos,size,size},area);
                    assert(ws::aligned(box)&&box.w>=std::min(size,area.w)&&box.h>=std::min(size,area.h));
                    assert(box.x>=0&&box.y>=6&&box.x+box.w<=board.w&&box.y+box.h<=board.h);
                    auto second=ws::frame(box,area);
                    assert(second.x==box.x&&second.y==box.y&&second.w==box.w&&second.h==box.h);
                }
            }
        }
    }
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
    Json item={{"x",41},{"y",27},{"w",78},{"h",60},{"auto",true}};
    auto valid=[](Json value){
        Json doc={{"v",1},{"items",Json::array({value})}};
        return answerValid(decode(doc.dump(),false));
    };
    assert(valid(item));
    const Json invalid={{"auto",0},{"x",-1},{"y",5},{"w",47},{"h",33},
                             {"question","private"},{"xBad",1e20},{"reply","no"}};
    for(auto& [key,value]:invalid.items()){
        auto changed=item;
        changed[key]=value;
        assert(!valid(changed));
    }
    item["w"]=UINT64_MAX;
    assert(!valid(item));
}
}
int main(){
    stacking();hierarchy();catalog();launcher();exitStates();controls();gridFrames();preferences();
    std::puts("PASS stacking, presentation, generations, popup and modal ownership, dock, preferences");
}
