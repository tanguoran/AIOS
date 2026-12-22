// Host-only input and projection checks. No guest or model sees this fixture.
#include "browser.hpp"
#include "scene-view.hpp"
#include <cassert>
#include <cstdio>

using namespace orbit;

int main() {
    Controls plan;
    plan.free = true;
    plan.order = {Part::Address, Part::Go, Part::Back};
    auto box = [&](Part part) -> canvas::Rect& { return plan.boxes[size_t(part)]; };
    box(Part::Page) = {20,20,116,68};
    box(Part::Address) = {8,8,60,7};
    box(Part::Go) = {141,45,8,8};
    box(Part::Back) = {6,66,6,6};
    SceneView view;
    assert(view.project(plan,16));
    assert(view.project(plan,8.5));
    assert(!view.project(plan,36)); // The failed resize must leave the old view intact.
    auto addr = view.local[Part::Address], go = view.local[Part::Go];
    assert(addr.x<0 && addr.y<0 && go.x>view.local[Part::Page].w);
    const auto outer = cp::project(view.frame,8.5);
    auto body=SceneView::content({outer.x,outer.y,outer.w,outer.h},8.5);
    assert(body.x+addr.x==68 && body.y+addr.y==68);
    Browser browser;
    int sizes=0, actions=0, pageClicks=0;
    browser.pageSize=[&](int w,int h){assert(w==body.w&&h==body.h); ++sizes;};
    browser.command=[&](const std::string& op,const std::string& url){
        ++actions;
        if(actions==1)assert(op=="navigate" && url=="https://a.com/");
        else assert(op=="back" && url.empty());
    };
    browser.pageInput=[&](const Input& input){
        if(input.type==Input::Down || input.type==Input::Up){
            assert(input.x==20 && input.y==10);
            ++pageClicks;
        }
    };
    browser.bindExternal(plan,view.local);
    std::vector<uint32_t> pixels(size_t(body.w)*body.h,0x123456);
    browser.frame(pixels.data(),body.w,body.h);
    canvas::Raster raster(1360,850);
    assert(raster.openType("build/native-assets/type.bin"));
    browser.draw(raster,body);
    auto pixel=[&](int x,int y){return raster.pixels[(body.y+y)*raster.W+body.x+x];};
    assert(pixel(20,10)==0x123456 && !pixel(addr.cx(),addr.cy()));
    browser.drawExternal(raster,body);
    assert(pixel(addr.cx(),addr.cy()) && pixel(go.cx(),go.cy()) && !pixel(-50,20));
    assert(pixel(20,10)==0x123456);
    auto click=[&](canvas::Rect r){
        browser.input({Input::Down,r.cx(),r.cy()});
        browser.input({Input::Up,r.cx(),r.cy()});
    };
    click(addr);
    for(int code : {30,52,46,24,50}){ // a.com
        browser.input({Input::KeyDown,0,0,code});
        browser.input({Input::KeyUp,0,0,code});
    }
    assert(!actions && !pageClicks);
    browser.input({Input::Down,go.cx(),go.cy()});
    browser.input({Input::Up,20,10});
    assert(!actions && !pageClicks);
    click(go);
    click(go);
    assert(actions==1 && !pageClicks);
    State state;
    state.url="https://a.com/";
    state.canBack=true;
    browser.state(state);
    // A new document cannot receive input through the old document's pixels.
    click({19,9,2,2});
    assert(!browser.hasFrame() && !pageClicks);
    browser.frame(pixels.data(),body.w,body.h);
    click({19,9,2,2});
    assert(pageClicks==2);
    const auto oldBack=view.local[Part::Back];
    box(Part::Back).y=50;
    assert(view.project(plan,16));
    assert(view.project(plan,8.5));
    browser.bindExternal(plan,view.local);
    assert(browser.hasFrame() && sizes==1 && actions==1);
    click(oldBack);
    assert(actions==1);
    click(view.local[Part::Back]);
    assert(actions==2 && pageClicks==2);
    std::puts("PASS external paint, signed hit coordinates, protected input, Go, Back, no re-navigation or resize");
}
