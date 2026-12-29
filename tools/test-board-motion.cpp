// Deterministic presentation clock. No display, network, or real application.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "board_motion.hpp"
#include "protocol_ui.hpp"
#include <cassert>
#include <cstdio>

using Motion=canvas::BoardMotion;
using namespace std::chrono_literals;

static void layers(){
    canvas::Raster dst(800,500);
    Motion m;
    const Motion::Item back{{1,1},{20,18,30,20},{100,90,150,100},10};
    const Motion::Item front{{0,1},{14,12,80,60},{70,60,400,300},10};
    const Motion::Item compact{{0,2},{14,12,42,8},{70,60,210,40},8};
    auto frame=[&](int ms,std::vector<Motion::Item> items){
        std::fill(dst.pixels.begin(),dst.pixels.end(),0);
        m.begin(dst,items,5,Motion::Time{}+std::chrono::milliseconds(ms));
        for(auto& item:items)m.paint(dst,[&]{dst.box(item.rect,item.key.first?0xff0000:0xffffff,item.radius);});
        m.end(dst);
    };
    frame(0,{back,front});
    const auto covered=dst.pixels;
    frame(10,{front});
    frame(98,{front});
    assert(m.pending()&&dst.pixels==covered&&!m.occludes(135,120));
    frame(250,{front});
    assert(!m.pending());
    frame(300,{compact});
    assert(m.pending()&&m.occludes(315,170));
    frame(450,{compact});
    assert(m.pending());
    frame(620,{compact});
    assert(!m.pending()&&dst.pixels[80*800+90]==0xffffff&&dst.pixels[170*800+315]==0);
    frame(640,{});
    frame(710,{});
    auto interrupted=dst.pixels;
    frame(710,{compact});
    assert(m.pending()&&interrupted==dst.pixels);
    m.finish();
    frame(711,{compact});
    assert(!m.pending());
    frame(720,{});
    m.reset();
    frame(725,{});
    assert(!m.pending()&&std::all_of(dst.pixels.begin(),dst.pixels.end(),[](auto c){return !c;}));
    std::puts("PASS stack, app handoff, reversal, interruption and failed display reset");
}

static void check(int w,int h,FILE* frames){
    demo::UI ui(w,h);
    assert(ui.openType("build/native-assets/type.bin"));
    ui.cloud=true;
    ui.hostCursor=true;
    ui.secondsOfDay=9*3600+41*60+26;
    Motion m;
    auto draw=[&](int ms){ui.draw(&m,Motion::Time{}+std::chrono::milliseconds(ms));};
    draw(0);
    const auto blank=ui.pixels;
    cp::Node clock;
    clock.id=1;clock.generation=1;clock.type="window";clock.bounds={66,39,30,18};
    auto label=[&](cp::Box bounds,const char* text,const char* style){
        auto& n=clock.children.emplace_back();
        n.id=clock.children.size()+1;n.type="text";n.bounds=bounds;n.text=text;n.style=style;
    };
    label({69,41,24,4},"东京时间","heading");
    label({69,45,24,6},"","value");
    clock.children.back().bindings["text"]="timeA.hms";
    label({69,51,24,4},"JST    /    UTC +09:00","note");
    ui.model.view.root.children={clock};
    ui.model.adaptedRoots={clock.id};
    ui.draw();
    const auto canonical=ui.pixels;
    const auto r=ui.physical(clock.bounds);
    Motion::Item v{{1,1},clock.bounds,r,int(2*ui.unit)};
    const auto seed=Motion::pose(v,ui.unit,0);
    assert(seed.rect.cx()==r.x&&seed.rect.cy()==r.y);
    auto legacy=v;
    legacy.box.x-=1;
    legacy.box.y+=1;
    legacy.rect=ui.physical(legacy.box);
    auto snapped=Motion::pose(legacy,ui.unit,0);
    assert(snapped.rect.cx()==r.x&&snapped.rect.cy()==r.y);
    auto save=[&]{
        if(!frames)return;
        // 600 x 360 BGRA, cropped from the actual 1920 x 1200 software renderer.
        for(int y=r.y-72;y<r.y+288;++y)
            assert(std::fwrite(ui.pixels.data()+y*w+r.x-120,4,600,frames)==600);
    };
    draw(10);
    assert(m.pending()&&blank==ui.pixels&&m.wait(Motion::Time{}+10ms)==16);
    assert(m.occludes(r.cx(),r.cy()));
    int previous=0;
    for(int i=0;i<=32;++i){
        draw(10+i*10);
        save();
        const auto p=Motion::pose(v,ui.unit,i/32.);
        assert(p.rect.w>=previous);
        previous=p.rect.w;
        if(i==10){
            assert(!m.occludes(r.cx(),r.cy())&&m.occludes(r.x+r.w-3,r.y+r.h-3));
            assert(p.rect.w>r.w/2&&p.rect.w<r.w);
            assert(ui.pixels!=blank&&ui.pixels!=canonical);
        }
    }
    assert(!m.pending()&&canonical==ui.pixels);
    ++ui.secondsOfDay;
    draw(380);
    assert(!m.pending()&&canonical!=ui.pixels);
    --ui.secondsOfDay;
    draw(400);
    ui.model.view.root.children.clear();
    for(int i=0;i<=22;++i){
        draw(410+std::min(i*10,Motion::leaveMs));
        save();
        if(i==10)assert(m.occludes(r.cx(),r.cy())&&ui.pixels!=canonical&&ui.pixels!=blank);
    }
    assert(!m.pending()&&ui.pixels==blank&&m.wait(Motion::Time{}+1s)==100);
    std::printf("PASS %dx%d grid, reveal, hit guard, stable tick, exit and exact endpoints\n",w,h);
}

int main(int argc,char** argv){
    layers();
    check(1280,800,nullptr);
    check(1360,850,nullptr);
    FILE* frames=argc==2?std::fopen(argv[1],"wb"):nullptr;
    assert(argc==1||frames);
    check(1920,1200,frames);
    if(frames)std::fclose(frames);
}
