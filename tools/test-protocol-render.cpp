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
    const auto outer=ui.model.view.root.children.front().bounds;
    assert(outer.x==9&&outer.y==15&&outer.w==45&&outer.h==60);
    const auto face=ui.physical(ui.model.view.root.children.front().children.front().bounds);
    assert(face.w==40*k&&face.h==28*k);
    auto pixel=[&](int x,int y){return ui.pixels[(y*k+face.y)*ui.W+x*k+face.x];};
    assert(!ui.liveSeconds&&pixel(13,9)==0xe04455&&pixel(9,13)==0xffffff);
    assert(pixel(0,9)==0x118073&&pixel(-1,9)==0xffffff);
    assert(pixel(23,8)==0xffffff&&pixel(26,8)==0x315eee);
    bool glyph=false;
    for(int y=13*k;y<19*k;++y)for(int x=27*k;x<33*k;++x)
        if(ui.pixels[(y+face.y)*ui.W+x+face.x]!=0xffffff)glyph=true;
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
    ui.previewSlider(drag.target,face.x+20*k);
    assert(ui.slider.value==90&&ui.model.localValue("angle")==0);
    ui.slider={}; // cancel the pointer capture
    assert(ui.activate(drag.target,1)&&ui.slider.value==15&&ui.model.localValue("angle")==0);
    ui.previewSlider(drag.target,face.x+20*k);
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
    const int right=ui.model.runtime.discover().area.w;
    const int x=right-45;
    expect(clock,half-1,-half,x,15);
    expect(clock,int(std::ceil(1.5*ui.unit)),-half-1,x+3,12);
    expect(clock,0,0,x,15);
    expect(analysis,-width,-height,0,12);
    expect(analysis,width,height,right-102,15);
    expect(simulation,width,height,right-36,39);
    expect(clock,width,height,right-36,63);
    expect(clock,int(-8.75*ui.unit),int(2.5*ui.unit),x-9,18);
    ui.now="09:41";
    ui.draw();
    auto card=ui.physical(ui.drag.target);
    assert(ui.hit(card.x+card.w/2,card.y+card.h/2).owner==clock);
    assert(ui.pixels[card.y*width+card.x]==0x315eee);
    const auto preview=ui.pixels;
    ui.drag={};
    assert(ui.model.move(clock,x-9,18));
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
    assert(ui.model.view.get(clock)->bounds.y==24);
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
    assert(at(ui.model.runtime.discover().area.w-78,3).action=="layout"&&at(ui.model.runtime.discover().area.w-60,3).action=="context");
    assert(at(ui.model.runtime.discover().area.w-9,3).action=="help"&&at(ui.model.runtime.discover().area.w-3,3).action=="power");
    assert(at(151,6).action.empty()&&at(12,95).action.empty());
    ui.layoutPending=false;
    ui.model.dismissed=true;
    ui.draw();
    assert(at(ui.model.runtime.discover().area.w-78,3).action=="resume-visuals"&&at(56,92).action.empty());
    // Put real canvas content under the orb, including its transparent corners.
    cp::Node root,graphic;
    root.type="window";root.box={ui.model.runtime.discover().area.w/2-18,ui.model.runtime.discover().area.h-22,36,22};
    graphic.type="graphic";graphic.box={1,1,34,20};
    cp::Mark fill;fill.type="rect";fill.w=34;fill.h=20;fill.fill="black";
    graphic.marks={fill};root.children={graphic};
    cp::Op op;op.kind="create";op.node=root;
    cp::Request req;req.version="0.2";req.request=ui.model.next++;req.ops={op};
    const auto area=ui.model.runtime.discover().area;
    const int ox=area.w/2,oy=area.h-5;
    const auto p=ui.physical({ox+2,oy,1,1});
    const int index=p.y*w+p.x;
    const auto light=ui.pixels[index];
    assert(ui.model.runtime.apply(req).status=="committed");
    ui.model.view=ui.model.runtime.inspect();
    ui.draw();
    const auto orb=at(ox,oy);
    assert(orb.action=="prompt"&&at(ox-3,oy-3).action=="drag"&&at(ox,oy+4).action=="drag");
    assert(!orb.overlaps({orb.rect.x,orb.rect.y,2,2})&&orb.overlaps(p));
    const auto dark=ui.pixels[index];
    assert((light&255)>(dark&255)+30&&(dark&255)>100);
    ui.typing=true;
    ui.draw();
    assert(at(ox-15,oy-4).action=="drag"&&at(ox,oy).action=="edit");
    assert(at(ox+11,oy).action=="close-chat");
    ui.prompt.reset("hello");
    ui.draw();
    assert(at(ox+11,oy).action=="send");
    ui.typing=false;ui.working=true;
    ui.draw();
    // The preview avoids the bottom card. Its former position
    // remains a drag target and the actual preview must own the read hit.
    const auto slot=ui.answerPreview();
    assert(slot.x==ui.model.view.root.children[0].bounds.x+36&&at(ox,oy).action=="stop"&&at(ox+15,oy).action=="drag");
    assert(at(slot.x+slot.w/2,slot.y+slot.h/2).action=="read");
    ui.previewDrag(ui.model.view.root.children.front().id,0,-10000);
    assert(ui.drag.owner&&ui.drag.target.y==ws::top);
    ui.previewDrag(ui.drag.owner,0,10000);
    assert(ui.drag.target.y+ui.drag.target.h==area.h);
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
           ui.prefs.rows[1]==s::Network&&ui.prefs.box.h==18);
    auto countSwitches=[&]{
        return std::count_if(ui.hits.begin(),ui.hits.end(),[](const demo::Hit& h){
            return h.action.rfind("prefs-set-",0)==0;
        });
    };
    assert(countSwitches()==0);
    ui.openPreferences();
    ui.draw();
    assert(ui.prefs.full&&ui.prefs.rows.size()==s::Count&&countSwitches()==5);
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
    assert(ui.drag.owner==id&&ui.drag.target.x==12&&ui.drag.target.y==21);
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
    assert(b.w>=159&&b.h>=99&&ws::aligned(b)&&std::floor(ui.unit)==ui.unit);
    assert(b.w*ui.unit<=width&&width-b.w*ui.unit<px(3));
    assert(b.h*ui.unit<=height&&height-b.h*ui.unit<px(3));
    const auto whole=ws::pixels(width,height);
    assert(usable.x==whole.x&&usable.w==whole.w&&usable.y==whole.y+px(ws::top));
    assert(usable.h+usable.y==whole.y+whole.h);
    ui.draw();
    assert(ui.pixels[width-1]==ui.pixels[0]);
    const int right=whole.x+whole.w,cy=whole.y+px(3);
    assert(ui.hit(right-1,cy).action=="power");
    assert(ui.hit(right-px(9),cy).action=="help");
    assert(ui.hit(right-px(60),cy).action=="context");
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
    // Last complete cell participates in hits, fractional gutters don't.
    const int bottom=whole.y+whole.h;
    for(int x:{bounds.x,right-1}){
        assert(ui.hit(x,bounds.cy()).owner==id);
        for(int y:{bounds.y,bottom-1})assert(ui.hit(x,y).owner!=id);
    }
    assert(ui.hit(bounds.cx(),bounds.y).owner==id);
    assert(ui.hit(bounds.cx(),bottom-1).owner==id);
    if(bottom<height)assert(ui.hit(bounds.cx(),bottom).owner!=id);
    if(right<width)assert(ui.hit(right,bounds.cy()).owner!=id);
    ui.panel=demo::Panel::Power;
    ui.draw();
    assert(ui.hit(width/2+px(13),height/2+px(14)).action=="confirm");
    std::printf("PASS %dx%d whole board %dx%d VU and both edges\n",width,height,b.w,b.h);
}

static void checkAnswers(int w,int h){
    using Card=demo::AnswerCard;
    demo::UI ui(w,h);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=ui.enabled=ui.dock.enabled=true;
    auto& c=ui.transcript;
    auto paint=[&](){
        ui.draw();
        ui.model.presentedRevision=ui.model.view.revision;
        ui.model.presentedInteraction=ui.model.interactionSerial;
        ui.model.frameReady=true;
        ui.recordFrame(true);
        ui.windows.publish(true);
        assert(ui.frame().ready);
    };
    auto has=[&](const std::string& action){
        for(const auto& hit:ui.hits)if(hit.action==action&&
            ui.hit(hit.rect.cx(),hit.rect.cy()).action==action)return true;
        return false;
    };
    for(int n=0;n<1000;++n){
        c.begin("第 "+std::to_string(n+1)+" 个问题");
        c.finish("中文 and English.\nA second line.",n%2?"":" · 操作已核实",false);
    }
    ui.answer="A second line.";
    paint();
    assert(!c.open&&c.autoHide&&has("read"));
    ui.panel=demo::Panel::Context;paint();
    assert(has("open-chat")&&has("cancel")&&has("forget-chat"));
    ui.panel=demo::Panel::None;
    ui.readAnswers();paint();
    assert(ui.frame().sheet&&ui.windows.focused()==c.key()&&!has("read"));
    assert(has("answer/prompt")&&has("answer/close")&&has("answer/resize"));
    assert(has("answer/bar")&&has("answer/auto")&&c.earlier&&!c.later&&c.cache.size()<10);
    auto r=ui.physical(c.box);
    assert(ui.hit(r.x,r.y).window!=c.key()&&ui.hit(r.cx(),r.y+int(3*ui.unit)).action=="answer/move");
    c.scroll(-3*c.row);paint();
    assert(c.later&&has("answer/latest")&&c.earlier);
    c.go(Card::Jump::First);paint();
    assert(c.top==1&&!c.earlier&&c.later&&has("answer/copy/1"));
    c.seek=.5;paint();
    assert(c.top>450&&c.top<550&&c.cache.size()<10);
    auto id=c.top;
    c.box=ui.placeCard(c.box,-50000,-50000,true,c.minWidth,c.minHeight);
    assert(c.box.w==canvas::workspace::up(c.minWidth)&&c.box.h==canvas::workspace::up(c.minHeight));
    ui.darkChrome=true;paint();
    assert(c.top==id&&has("answer/resize")&&has("answer/auto")&&has("answer/close")&&has("answer/prompt"));
    c.box=ui.placeCard(c.box,-50000,-50000,false,c.minWidth,c.minHeight);
    assert(c.box.x==0&&c.box.y==6);
    c.box=ui.placeCard(c.box,50000,50000,true,c.minWidth,c.minHeight);
    const auto area=ui.model.runtime.discover().area;
    assert(c.box.w==area.w&&c.box.h==area.h-6);
    c.box={10000,10000,400,400};c.fit(area);
    assert(c.box.x+c.box.w==area.w&&c.box.y+c.box.h==area.h);
    c.box={2,9,54,40};c.fit(area);
    assert(c.box.x==3&&c.box.h==42);
    c.begin("长回答");
    std::string answer(256*1024,'a');
    c.finish(answer,"",false);paint();
    assert(c.earlier&&c.later&&c.selected("")==answer&&c.cache.size()<=2);
    c.go(Card::Jump::End);paint();
    assert(!c.later&&c.earlier&&c.selected("")==answer);
    c.autoHide=false;ui.blurAnswers();paint();
    assert(c.open&&!ui.reading&&has("answer/close"));
    ui.blurAnswers(true);paint();
    assert(!c.open&&c.cache.empty()&&has("read"));
    const auto saved=c.box;
    ui.readAnswers();
    c.begin("search");
    const auto idSearch=std::to_string(c.turns.back().id);
    c.finish("A citation [1].",{},false,{{"https://example.org/path","A real lookup result"}});
    c.go(Card::Jump::End);paint();
    assert(has("answer/source/"+idSearch+"/0"));
    assert(c.selected("")=="A citation [1].");
    c.begin("waiting");
    ui.clearConversation();
    c.finish("late response","",false);paint();
    assert(!has("read")&&!c.open&&!ui.reading&&c.turns.empty()&&c.cache.empty()&&
           c.box.x==saved.x&&c.box.w==saved.w&&!c.autoHide&&ui.answer.empty());
    std::printf("PASS %d x %d answer card, virtual scroll, placement, receipt and revoke\n",w,h);
}
static void checkTranscriptBudget(){
    demo::AnswerCard card;
    card.show({0,0,160,100});
    card.begin("oldest");card.finish("old answer","old receipt",false);
    card.top=card.copyId=card.turns.front().id;
    card.cache[card.top].reply.push_back("old answer");
    const std::string reply(256*1024,'a');
    const auto count=card.budget/reply.size()+1;
    for(size_t i=0;i<count;++i){
        card.begin("question "+std::to_string(i));
        card.finish(reply,"done "+std::to_string(i),false);
    }
    assert(!card.turns.empty()&&card.turns.size()<count);
    assert(card.top==card.turns.front().id&&card.cache.empty());
    assert(card.selected("fallback")=="fallback");
    assert(card.turns.back().end()-card.turns.front().start<=card.budget);
    auto index=count-card.turns.size();
    for(const auto& turn:card.turns){
        assert(turn.question=="question "+std::to_string(index)&&turn.reply==reply);
        assert(turn.notice=="done "+std::to_string(index));
        ++index;
    }
    const auto last=card.turns.back().id;
    card.clear();
    card.begin("new session");
    assert(card.turns.size()==1&&card.turns.front().id>last&&card.turns.front().start==0);
    std::puts("PASS transcript byte budget, intact turns and obsolete copy targets");
}
int main() {
    checkTranscriptBudget();
    checkAnswers(800,600);
    checkAnswers(1366,768);
    checkAnswers(2560,1440);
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
