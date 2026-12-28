// Render the actual guest scene at two densities, without a display server.
#include "protocol_ui.hpp"
#include "workspace.hpp"
#include <cassert>
#include <cstdio>

// A vector, a numeric rotation and an optional label, independent of time sources.
static void checkComponents(int k){
    demo::UI ui(160*k,100*k);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=true;
    cp::Node root,graphic,toggle,slider,reset;
    root.type="window";root.box={8,15,44,60};
    root.state={{"enabled",{true,1,1}},{"angle",{false,0,0}}};
    graphic.type="graphic";graphic.box={2,2,40,28};
    cp::Mark rect,line,point,circle,text;
    rect.type="rect";rect.w=40;rect.h=28;rect.radius=2;rect.fill="paper";
    line.type="line";line.key="arm";line.stroke="red";line.width=.75;
    line.px=line.x=9;line.py=line.y=9;line.x2=15.25;line.y2=9;
    point.type="point";point.fill="green";point.x=.25;point.y=9;point.r=2;
    circle.type="circle";circle.stroke="blue";circle.x=23;circle.y=8;circle.r=3;circle.width=.5;
    text.type="text";text.fill="black";text.text="A";text.x=text.px=30;text.y=text.py=16;
    text.rotation=45;text.align="center";text.size=4;
    graphic.marks={rect,line,point,circle,text};
    graphic.bindings={{"mark/arm/visible","enabled"},{"mark/arm/rotation","angle"}};
    toggle.type="switch";toggle.box={2,32,20,7};toggle.text="Visible";
    toggle.bindings["value"]=toggle.eventTarget="enabled";toggle.eventMap="value";
    slider.type="slider";slider.box={2,42,40,8};slider.text="Angle";
    slider.maximum=180;slider.step=15;
    slider.bindings["value"]=slider.eventTarget="angle";slider.eventMap="value";
    reset.type="button";reset.text="Reset";reset.box={25,32,15,7};
    reset.eventTarget="enabled";reset.eventMap="reset";
    root.children={graphic,toggle,slider,reset};
    cp::Op op;op.kind="create";op.node=root;
    cp::Request req;req.version="0.2";req.request=ui.model.next++;req.ops={op};
    assert(ui.model.runtime.apply(req).status=="committed");
    ui.model.view=ui.model.runtime.inspect();
    ui.draw();
    auto pixel=[&](int x,int y){return ui.pixels[((y+17)*ui.W+x+10)*k];};
    assert(!ui.liveSeconds&&pixel(13,9)==0xe04455&&pixel(9,13)==0xffffff);
    assert(pixel(0,9)==0x118073&&pixel(-1,9)==0xffffff);
    assert(pixel(23,8)==0xffffff&&pixel(26,8)==0x315eee);
    bool glyph=false;
    for(int y=13*k;y<19*k;++y)for(int x=27*k;x<33*k;++x)
        if(ui.pixels[(y+17*k)*ui.W+x+10*k]!=0xffffff)glyph=true;
    assert(glyph);
    const auto sw=ui.hit(15*k,50*k),drag=ui.hit(30*k,61*k),btn=ui.hit(40*k,50*k);
    assert(sw.target&&drag.target&&btn.target&&sw.owner==drag.owner&&drag.owner==btn.owner);
    ui.panel=demo::Panel::Power;
    assert(!ui.activate(sw.target));
    ui.panel=demo::Panel::None;
    assert(ui.activate(sw.target));
    ui.draw();
    assert(pixel(13,9)==0xffffff);
    assert(ui.activate(btn.target));
    ui.draw();
    assert(pixel(13,9)==0xe04455);
    ui.previewSlider(drag.target,30*k);
    assert(ui.slider.value==90&&ui.model.localValue("angle")==0);
    ui.slider={}; // cancel the pointer capture
    assert(ui.activate(drag.target,1)&&ui.slider.value==15&&ui.model.localValue("angle")==0);
    ui.previewSlider(drag.target,30*k);
    assert(ui.activate(drag.target));
    ui.draw();
    assert(ui.model.view.revision==1&&ui.model.localValue("angle")==90);
    assert(pixel(9,13)==0xe04455&&pixel(13,9)==0xffffff);
    // Render an eventless snapshot: no legacy alarm, slider or button hit.
    for(auto& child:ui.model.view.root.children.front().children)child.eventTarget.clear();
    ui.draw();
    for(auto& h:{sw,btn,drag}){
        assert(ui.hit(h.rect.cx(),h.rect.cy()).action=="drag");
        assert(!ui.activate(h.target));
    }
    assert(pixel(2,33)==0xf3f7fc);
    ui.model.view=ui.model.runtime.inspect();
    ui.draw();
    // Let the button fill its parent. Its rectangular target and smaller
    // corner radius cannot cover the native card's transparent corners.
    auto& card=ui.model.view.root.children.front();
    auto button=card.children.back();
    button.bounds=card.bounds;
    card.children={button};
    const auto bounds=ui.physical(card.bounds);
    ui.draw();
    for(int x:{bounds.x,bounds.x+bounds.w-1}){
        assert(ui.hit(x,bounds.cy()).target==button.id);
        for(int y:{bounds.y,bounds.y+bounds.h-1})assert(ui.hit(x,y).owner!=card.id);
    }
    assert(ui.model.clear()&&!ui.activate(sw.target));
    std::printf("PASS %d px/VU marks, clipping, controls, preview, commit and stale hit rejection\n",k);
}

static void checkSnap(int width,int height) {
    demo::UI ui(width,height);
    assert(ui.openType("build/native-assets/type.bin"));
    assert(ui.type.count(U'吸')&&ui.type.count(U'附'));
    assert(ui.model.showClock()&&ui.model.compare(false));
    const auto clock=ui.model.view.find("clock")->id;
    const auto analysis=ui.model.view.find("analysis")->id;
    const auto simulation=ui.model.view.find("simulation")->id;
    const auto rev=ui.model.view.revision;
    auto expect=[&](cp::Id id,int dx,int dy,int x,int y){
        ui.previewDrag(id,dx,dy);
        assert(ui.drag.owner==id&&ui.drag.target.x==x&&ui.drag.target.y==y);
        assert(ui.model.view.revision==rev);
    };
    const int half=int(1.5*ui.unit);
    expect(clock,half-1,-half,116,15);
    expect(clock,int(std::ceil(1.5*ui.unit)),-half-1,119,12);
    expect(clock,0,0,116,15);
    expect(analysis,-width,-height,2,12);
    expect(analysis,width,height,56,18);
    expect(simulation,width,height,122,42);
    expect(clock,width,height,122,66);
    expect(clock,int(-8.75*ui.unit),int(2.5*ui.unit),107,18);
    ui.now="09:41";
    ui.draw();
    auto card=ui.physical(ui.drag.target);
    assert(ui.hit(card.x+card.w/2,card.y+card.h/2).owner==clock);
    assert(ui.pixels[card.y*width+card.x]==0x315eee);
    const auto preview=ui.pixels;
    ui.drag={};
    assert(ui.model.move(clock,107,18));
    ui.draw();
    // Shared-edge rounding must be identical for the preview and final subtree.
    for(int y=card.y+card.h/5;y<card.y+card.h*4/5;++y){
        const int from=y*width+card.x+card.w/5;
        assert(std::equal(preview.begin()+from,preview.begin()+from+card.w*3/5,ui.pixels.begin()+from));
    }
    assert(ui.model.pin(analysis));
    for(auto id:{analysis,simulation,ui.model.view.find("slider")->id}){
        ui.previewDrag(id,100,100);
        assert(!ui.drag.owner);
    }
    assert(ui.model.move(clock,101,25));
    assert(ui.model.view.get(clock)->bounds.y==25);
    std::printf("PASS %.2f px/VU grid preview, midpoint, clipping, pin and commit\n",ui.unit);
}

static void checkOverlay(int w,int h) {
    namespace ws=canvas::workspace;
    demo::UI ui(w,h);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=ui.enabled=true;
    ui.modelName="model-with-a-long-display-name";
    ui.layoutPending=true;
    auto at=[&](int x,int y){
        const auto r=ui.physical({x,y,1,1});
        return ui.hit(r.x,r.y);
    };
    ui.draw();
    assert(at(81,3).action=="layout"&&at(100,3).action=="context");
    assert(at(151,3).action=="help"&&at(157,3).action=="power");
    assert(at(151,6).action.empty()&&at(12,95).action.empty());
    ui.layoutPending=false;
    ui.model.dismissed=true;
    ui.draw();
    assert(at(81,3).action=="resume-visuals"&&at(56,92).action.empty());
    // Put real canvas content under the orb, including its transparent corners.
    cp::Node root,graphic;
    root.type="window";root.box={62,78,36,22};
    graphic.type="graphic";graphic.box={1,1,34,20};
    cp::Mark fill;fill.type="rect";fill.w=34;fill.h=20;fill.fill="black";
    graphic.marks={fill};root.children={graphic};
    cp::Op op;op.kind="create";op.node=root;
    cp::Request req;req.version="0.2";req.request=ui.model.next++;req.ops={op};
    const auto p=ui.physical({82,95,1,1});
    const int index=p.y*w+p.x;
    const auto light=ui.pixels[index];
    assert(ui.model.runtime.apply(req).status=="committed");
    ui.model.view=ui.model.runtime.inspect();
    ui.draw();
    const auto orb=at(ws::orbX,ws::orbY);
    assert(orb.action=="prompt"&&at(77,92).action=="drag"&&at(80,99).action=="drag");
    assert(!orb.overlaps({orb.rect.x,orb.rect.y,2,2})&&orb.overlaps(p));
    const auto dark=ui.pixels[index];
    assert((light&255)>(dark&255)+30&&(dark&255)>100);
    ui.typing=true;
    ui.draw();
    assert(at(65,91).action=="drag"&&at(80,95).action=="edit");
    assert(at(91,95).action=="close-chat");
    ui.prompt.reset("hello");
    ui.draw();
    assert(at(91,95).action=="send");
    ui.typing=false;ui.working=true;
    ui.draw();
    // The preview avoids the card ending at 98 VU. Its former position
    // remains a drag target and the actual preview must own the read hit.
    const auto slot=ui.answerPreview();
    assert(slot.x==98&&at(80,95).action=="stop"&&at(95,95).action=="drag");
    assert(at(slot.x+slot.w/2,slot.y+slot.h/2).action=="read");
    ui.previewDrag(ui.model.view.root.children.front().id,0,-10000);
    assert(ui.drag.owner&&ui.drag.target.y==ws::top);
    ui.previewDrag(ui.drag.owner,0,10000);
    assert(ui.drag.target.y+ui.drag.target.h==ws::bottom);
    std::printf("PASS %.2f px/VU toolbar, alpha, rounded input, pass-through and full height\n",ui.unit);
}

// Exercise the real hit map at the smallest legal card size. A visible
// glyph, an action name and an active target are separate assertions.
static void checkFolders(int width,int height){
    namespace f=demo::folder;
    namespace wm=canvas::wm;
    namespace s=aios::settings;
    demo::UI ui(width,height);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=true;
    ui.dock.enabled=true;
    auto& v=ui.folders.views.emplace_back();
    v.id=1;
    v.box={8,15,f::minWidth,f::minHeight};
    v.path.emplace_back().name="本地目录";
    v.rows.resize(32);
    for(size_t i=0;i<v.rows.size();++i){
        auto& row=v.rows[i];
        row.name="非常长的文件名 / ここはテスト "+std::to_string(i)+".PDF";
        row.id="local-only-"+std::to_string(i);
        row.path="子目录";row.tags={"private"};
    }
    auto& q=v.at.filter;
    q.kind=3;q.period=q.size=1;q.favorite=true;q.tag="private";
    v.at.deep=true;
    auto bounds=ui.physical(v.box);
    auto hit=[&](double x,double y){
        return ui.hit(bounds.x+int(std::lround(x*ui.unit)),bounds.y+int(std::lround(y*ui.unit))).action;
    };
    for(bool dark:{false,true}){
        s::Snapshot settings;
        settings.valid=settings.probe=true;
        settings.values[s::Dark]=dark;
        ui.applyPreferences(settings);
        v.readOnly=false;
        v.icons=false;v.scroll=0;
        ui.draw();
        ui.windows.publish(true);
        const auto& w=ui.windows.written.back();
        assert(w.key.kind==wm::Kind::Folder&&w.key.id==v.id&&w.title=="文件夹 1");
        for(int x:{bounds.x,bounds.x+bounds.w-1})for(int y:{bounds.y,bounds.y+bounds.h-1})
            assert(ui.hit(x,y).window.kind!=wm::Kind::Folder);
        assert(ui.pixels[(bounds.y+2)*ui.W+bounds.cx()]==(dark?0x22334au:0xf6f9ffu));
        assert(hit(29,4)=="folder/new"&&hit(57,4)=="folder/close");
        assert(hit(5,34)=="folder/row/0"&&hit(57,34)=="folder/enter/0");
        const char* chips[]={"type/0","when/0","bytes/0","clear-tag","favonly"};
        for(int i=0;i<5;++i)assert(hit(7+9.8*i,23.7)==std::string("folder/")+chips[i]);
        assert(hit(56,23.7)=="folder/reset"&&hit(58,46)=="folder/resize");
        v.icons=true;v.readOnly=true;
        v.scroll=32;v.clamp();
        assert(v.scroll==30&&v.visible()==3&&v.anchor()==v.rows[30].id);
        ui.draw();
        assert(hit(29,4)=="folder/wait"&&hit(7,30)=="folder/row/30");
        assert(hit(29,30)=="folder/row/31"&&hit(49,30)=="folder/blank");
        for(const auto& h:ui.hits){
            assert(h.action.find("local-only-")==std::string::npos);
            assert(h.action.find("private")==std::string::npos);
        }
    }
    v.minimized=true;
    ui.draw();
    assert(hit(7,30).rfind("folder/",0)!=0);
    std::printf("PASS %dx%d folder corners, compact filters, read-only, grid, dark mode and minimize\n",width,height);
}

static void checkPreferences(int width,int height) {
    namespace s=aios::settings;
    demo::UI ui(width,height);
    ui.cloud=true;
    assert(ui.openType("build/native-assets/type.bin"));
    s::Snapshot value;
    value.valid=value.probe=true;
    value.values[s::Network]=true;
    ui.applyPreferences(value);
    ui.openPreferences({s::Dark},false);
    ui.draw();
    auto pos=ui.physical(ui.prefs.box);
    assert(ui.prefs.box.h==9&&ui.prefs.box.w==30&&!ui.prefs.full);
    assert(ui.hit(pos.x+pos.w-int(std::lround(ui.unit*6.8)),pos.cy()).action=="prefs-set-dark_mode");
    assert(ui.hit(pos.cx(),pos.cy()).action=="prefs-move");
    for(int x:{pos.x,pos.x+pos.w-1})for(int y:{pos.y,pos.y+pos.h-1})
        assert(ui.hit(x,y).action!="prefs-move");
    assert(ui.pixels.front()==0xfafcff);
    value.values[s::Dark]=true;
    ui.applyPreferences(value);
    ui.openPreferences({s::Wireless},false);
    ui.draw();
    assert(ui.pixels.front()==0x151f30&&ui.prefs.rows.size()==2&&
           ui.prefs.rows[1]==s::Network&&ui.prefs.box.h==16);
    auto countSwitches=[&]{
        return std::count_if(ui.hits.begin(),ui.hits.end(),[](const demo::Hit& h){
            return h.action.rfind("prefs-set-",0)==0;
        });
    };
    assert(countSwitches()==0);
    ui.openPreferences();
    ui.draw();
    assert(ui.prefs.full&&ui.prefs.rows.size()==s::Count&&countSwitches()==3);
    auto rect=ui.physical(ui.prefs.box);
    assert(rect.x>=0&&rect.x+rect.w<=width&&rect.y>=int(std::lround(ui.unit*6))&&rect.y+rect.h<=height);
    const auto withGrid=ui.pixels;
    value.values[s::Grid]=false;
    ui.applyPreferences(value);
    ui.draw();
    assert(ui.pixels!=withGrid);
    value.values[s::Grid]=true;
    ui.applyPreferences(value);
    ui.draw();
    assert(ui.pixels==withGrid);
    ui.closePreferences();
    ui.draw();
    assert(countSwitches()==0);
    std::printf("PASS %dx%d settings geometry, rounded hits, network, theme and grid\n",width,height);
}

static void checkCloud(int scale) {
    demo::UI ui(160*scale,100*scale);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=true;
    ui.draw();
    for(int x=10;x<=34;x+=8)assert(ui.hit(x*scale,92*scale).action.empty());
    assert(ui.hit(80*scale,95*scale).action=="prompt");
    assert(ui.model.showClock());
    assert(ui.model.showExplorer("IPC",{{"Pipe","A byte stream."},{"Queue","Messages."},
        {"Memory","Shared pages."},{"Socket","A local connection."}}));
    ui.draw();
    assert(ui.hit(99*scale,20*scale).action=="closeExplorer");
    auto id=ui.model.view.find("explorer")->id;
    for(int i=0;i<4;++i){
        auto h=ui.hit((22+i*22)*scale,28*scale);
        assert(h.owner==id&&h.action=="browse"+std::to_string(i));
        assert(ui.model.selectExplorer(i));
        ui.draw();
    }
    ui.previewDrag(id,4*scale,7*scale);
    assert(ui.drag.owner==id&&ui.drag.target.x==11&&ui.drag.target.y==21);
    ui.drag={};
    assert(ui.model.close("explorer"));
    ui.draw();
    assert(ui.hit(99*scale,20*scale).action.empty()&&ui.model.view.find("clock"));
    std::printf("PASS %d px/VU cloud home, four tabs, snap and close\n",scale);
}

static void checkWorkspace(int width,int height) {
    namespace ws=canvas::workspace;
    demo::UI ui(width,height);
    ui.cloud=ui.enabled=true;
    const auto b=ui.model.runtime.discover().area;
    const auto usable=ui.physical(ws::usable(b));
    auto px=[&](int v){return int(std::lround(v*ui.unit));};
    assert(b.w>=160&&b.h>=100&&std::abs(b.w*ui.unit-width)<=ui.unit/2+.01);
    assert(std::abs(b.h*ui.unit-height)<=ui.unit/2+.01);
    assert(usable.x==0&&usable.w==width&&usable.y==px(ws::top)&&usable.h+usable.y==height);
    ui.draw();
    assert(ui.hit(width-1,1).action=="power");
    assert(ui.hit(width-px(9),px(3)).action=="help");
    assert(ui.hit(width-px(60),px(3)).action=="context");
    assert(ui.hit(width/2,height-px(5)).action=="prompt");
    assert(ui.model.showClock());
    const auto id=ui.model.view.find("clock")->id;
    ui.previewDrag(id,-width,-height);
    assert(ui.drag.target.x==0&&ui.drag.target.y==ws::top);
    ui.previewDrag(id,width,height);
    auto target=ui.drag.target;
    assert(target.x+target.w==b.w&&target.y+target.h==b.h);
    ui.drag={};
    assert(ui.model.move(id,target.x,target.y));
    ui.draw();
    const auto bounds=ui.physical(target);
    // A card can reach every screen edge. Its four transparent corner
    // pixels pass through even when the bounding rectangle touches a wall.
    for(int x:{bounds.x,width-1}){
        assert(ui.hit(x,bounds.cy()).owner==id);
        for(int y:{bounds.y,height-1})assert(ui.hit(x,y).owner!=id);
    }
    assert(ui.hit(bounds.cx(),bounds.y).owner==id);
    assert(ui.hit(bounds.cx(),height-1).owner==id);
    ui.panel=demo::Panel::Power;
    ui.draw();
    assert(ui.hit(width/2+px(13),height/2+px(14)).action=="confirm");
    std::printf("PASS %dx%d whole board %dx%d VU and both edges\n",width,height,b.w,b.h);
}

int main() {
    checkOverlay(1280,800);
    checkOverlay(1360,850);
    checkOverlay(2560,1600);
    checkPreferences(800,600);
    checkFolders(800,600);
    checkFolders(1366,768);
    checkFolders(2560,1600);
    checkPreferences(1360,850);
    checkPreferences(1920,1080);
    checkPreferences(2560,1600);
    checkSnap(1280,800);
    checkSnap(2560,1600);
    checkSnap(1360,850);
    checkWorkspace(800,600);
    checkWorkspace(1024,768);
    checkWorkspace(1366,768);
    checkWorkspace(1400,850);
    checkWorkspace(1920,1080);
    checkWorkspace(3440,1440);
    checkWorkspace(3840,2160);
    checkWorkspace(800,2160);
    for (int k : {8, 16}) {
        checkComponents(k);
        checkCloud(k);
        demo::UI ui(160*k,100*k);
        assert(ui.openType("build/native-assets/type.bin"));
        assert(ui.type.count(U'旧') && ui.type.count(U'旧'+65536));
        ui.now="09:41";
        ui.date="12月19日    星期六";
        ui.alarm.ready=true;
        assert(ui.model.showClock()&&ui.model.compare(false));
        ui.draw();
        assert(ui.hit(122*k,30*k).action=="alarm");
        assert(ui.hit(134*k,55*k).action=="slider");
        assert(ui.hit(146*k,30*k).action=="settings");
        assert(ui.hit(88*k,22*k).action=="drag");
        auto time=ui.physical(ui.model.view.find("time")->bounds);
        assert(time.w==32*k&&time.h==6*k);
        auto before=ui.pixels;
        ui.model.setWait(15);ui.draw();
        assert(before!=ui.pixels);
        for(int y=time.y;y<time.y+time.h;y++){
            auto i=y*ui.W+time.x;
            assert(std::equal(before.begin()+i,before.begin()+i+time.w,ui.pixels.begin()+i));
        }
        assert(ui.model.expand(true));
        ui.draw();
        assert(ui.model.clear());
        ui.draw();
        assert(ui.hit(122*k,30*k).action.empty());
        std::printf("PASS %d px/VU render, bounds, independent updates, hit removal\n", k);
    }
}
