#include "test-layout.hpp"
#include "browser.hpp"
#include "quickbar.hpp"
#include <cassert>
#include <cstdio>

using namespace orbit;
using namespace canvas;

namespace {
// Parser fixtures only, never shipped as a model response or installed in a guest.
native::Json freeScene(const std::string& edge) {
    // Use the same absolute design coordinates the model provides. The
    // direction is a fixture parameter only, never sent to the compiler.
    const bool vertical = edge=="left" || edge=="right";
    const int x = edge=="right" ? 71 : 1, y = edge=="bottom" ? 54 : 1;
    auto nodes = native::Json::array();
    auto add = [&](const char* type,const char* binding,Rect box,const char* when=nullptr) {
        nodes.push_back({{"type",type},{"bind",binding},{"x",box.x},{"y",box.y},{"w",box.w},{"h",box.h}});
        if (when) nodes.back()["visible_when"]=when;
    };
    const Rect action = vertical ? Rect{x,19,28,5} : Rect{86,y,6,5};
    add("button","tabA.back",vertical ? Rect{x,1,28,5} : Rect{1,y,6,5});
    add("text_input","tabA.address",vertical ? Rect{x,7,28,5} : Rect{8,y,70,5});
    add("button","tabA.go",vertical ? Rect{x,13,28,5} : Rect{79,y,6,5});
    add("surface","tabA.page",vertical ? Rect{edge=="left" ? 30 : 0,0,70,60}
                                       : Rect{0,edge=="top" ? 7 : 0,100,53});
    add("button","tabA.reload",action,"idle");
    add("button","tabA.stop",action,"busy");
    add("button","tabA.forward",vertical ? Rect{x,25,28,5} : Rect{93,y,6,5});
    return {{"version","0.3"},{"width",100},{"height",60},{"nodes",nodes}};
}
std::string freePlan(const std::string& edge) { return freeScene(edge).dump(); }
const std::string oldToolbar = R"({"tab":"tabA","layout":"top","controls":[
      {"type":"button","action":"Web.Back"},
      {"type":"text_input","id":"address","submit":"Web.Navigate"},
      {"type":"button","action":"Web.Navigate","source":"address"},
      {"type":"surface","source":"Web.PageView"},
      {"type":"button","action":"Web.Reload"},
      {"type":"button","action":"Web.Stop"},
      {"type":"button","action":"Web.Forward"}]})";
const std::string prefab = R"({"tab":"tabA","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"})";

void contracts() {
    Controls plan;
    std::string error;
    assert(!schema('A').empty() && !schema('B').empty() && schema('C').empty());
    assert(compileControls('A',freePlan("left"),plan,error));
    assert(plan.custom && placeControls(plan,700,480,false)[Part::Page].x==210);
    for (char mode : {'A','B','C','S'})
        assert(!compileControls(mode,oldToolbar,plan,error));
    assert(!compileControls('B',freePlan("top"),plan,error));
    assert(!compileControls('A',prefab,plan,error));
    assert(!compileControls('C',prefab,plan,error));
    assert(!compileControls('B',prefab.substr(0,prefab.size()-1)+R"(,"events":{}})",plan,error));
    assert(!compileControls('B',R"({"tab":"tabB","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"})",
                            plan,error));
    assert(!compileControls('B',prefab.substr(0,prefab.size()-1)+R"(,"tab":"tabA"})",plan,error));
    auto invalid = freeScene("top");
    invalid["nodes"].back()["bind"]="tabA.back";
    assert(!compileControls('A',invalid.dump(),plan,error) && error == "duplicate_route");
    invalid = freeScene("top");
    invalid["nodes"][2]["source"]="private";
    assert(!compileControls('A',invalid.dump(),plan,error));
    invalid = freeScene("top");
    invalid["nodes"].erase(1);
    assert(!compileControls('A',invalid.dump(),plan,error) && error=="missing_input");
    // Rejected replacements must not change the previously usable scene.
    assert(placeControls(plan,700,480,false)[Part::Page].x==210);
    for (const auto* edge : {"top","bottom","left","right"}) {
        assert(compileControls('A',freePlan(edge),plan,error));
        for (bool busy : {false,true}) {
            auto layout = placeControls(plan,700,480,busy);
            for (auto part : {Part::Back,Part::Forward,Part::Address,Part::Go,Part::Reload,Part::Stop}) {
                auto r = layout[part];
                if (part == (busy ? Part::Reload : Part::Stop)) { assert(!r.w); continue; }
                assert(r.x >= 0 && r.y >= 0 && r.w >= 32 && r.h >= 32);
                if (part == Part::Address) assert(r.w>=180);
                assert(r.x+r.w <= 700 && r.y+r.h <= 480);
                assert(layout.hit(r.cx(),r.cy()) == part);
            }
        }
    }
}

void partialPlan() {
    auto decl = freeScene("bottom");
    auto& nodes = decl["nodes"];
    const auto stop=nodes[5], forward=nodes[6];
    nodes.erase(nodes.begin()+4,nodes.end());
    Browser browser;
    std::string error;
    int calls = 0;
    browser.command = [&](const auto&,const auto&){++calls;};
    assert(browser.configure('A',decl.dump(),error));
    browser.resize(700,480);
    assert(browser.pageRect().y == 0 && browser.pageRect().h == 424);
    browser.state({"http://127.0.0.1:8777/",{},false,true,true});
    browser.input({Input::KeyDown,0,0,106,4}); // No Forward
    browser.input({Input::KeyDown,0,0,63}); // No Reload
    assert(calls==0);
    // Stop is independently available while busy. Its slot may only be
    // shared with a mutually exclusive control.
    nodes.push_back(stop);
    assert(browser.configure('A',decl.dump(),error));
    nodes.push_back(freeScene("bottom")["nodes"][4]);
    nodes.back()["visible_when"]="busy";
    assert(!browser.configure('A',decl.dump(),error) && error=="node_overlap");
    nodes.back()=forward;
    assert(browser.configure('A',decl.dump(),error));
    browser.input({Input::KeyDown,0,0,106,4});
    assert(calls==1);
}

void save(const Raster& r, const char* path) {
    auto* file = std::fopen(path,"wb");
    assert(file);
    std::fprintf(file,"P6\n%d %d\n255\n",r.W,r.H);
    for (auto pixel : r.pixels)
        for (auto shift : {16,8,0}) std::fputc(int(pixel >> shift) & 255,file);
    assert(std::fclose(file)==0);
}

// Compare every painted glyph against a separate, unclipped reference. A
// colored outline alone does not prove that the actual reason was readable.
void expectNotice(const Raster& r, Rect box, const std::string& text, bool external) {
    Raster ref(240,24);
    for (unsigned char c : text) {
        const unsigned key = 65536u + c;
        ref.type.emplace(key,r.type.at(key));
    }
    ref.box({0,0,ref.W,ref.H},0xffffff);
    ref.text(text,ref.W-4,ref.H/2,12,0xb45121,2,true);
    int count = 0;
    const int right = box.x+box.w-(external ? 16 : 12);
    for (int row=0;row<ref.H;++row) for (int col=0;col<ref.W;++col) {
        auto expected = ref.pixels[row*ref.W+col];
        if (expected==0xffffff) continue;
        int x = right+col-(ref.W-4), y = box.cy()+row-ref.H/2;
        assert(box.contains(x,y) && r.pixels[y*r.W+x]==expected);
        ++count;
    }
    assert(count>20);
}

void failedNavigation(Raster& r) {
    Browser browser;
    int actions = 0;
    browser.command = [&](const auto&,const auto&){++actions;};
    Controls plan;
    plan.free = true;
    Layout layout;
    const Rect page{32,72,720,408};
    layout[Part::Page] = {0,0,page.w,page.h};
    auto bind = [&](bool address) {
        plan.order.clear();
        if (address) plan.order.push_back(Part::Address);
        layout[Part::Address] = address ? Rect{0,-56,180,32} : Rect{};
        browser.bindExternal(plan,layout);
    };
    bind(true);
    const std::string url = "https://www.bilibili.com/";
    browser.state({url,{}});
    std::vector<uint32_t> pixels(page.w*page.h,0x2468ab);
    browser.frame(pixels.data(),page.w,page.h);
    const std::pair<const char*,const char*> cases[] = {
        {"popup","No pop-up"}, {"method","GET only"}, {"scheme","Use HTTPS"},
        {"host","Bad domain"}, {"port","Port 443"}, {"forbidden","HTTP 403"},
        {"invalid_url","Bad URL"}, {"denied","Denied"}, {"policy","Policy"},
        {"network","Network"}, {"http","HTTP"}, {"tls","TLS error"},
        {"unsupported","Format"}, {"process","Service"}, {"renderer","Renderer"},
        {"unrecognized","Load error"}
    };
    for (auto [code,notice] : cases) {
        bind(true);
        browser.state({url,code});
        browser.draw(r,page);
        browser.drawExternal(r,page);
        assert(browser.headerNotice().empty());
        expectNotice(r,{page.x,page.y-56,180,32},notice,true);
        bind(false); // A scene may have only a Web.PageView.
        assert(browser.headerNotice()==notice);
        browser.draw(r,page);
        browser.drawExternal(r,page);
        assert(std::count(r.pixels.begin(),r.pixels.end(),0x2468ab)==page.w*page.h);
        browser.state({url,{}});
        assert(browser.headerNotice().empty());
    }
    assert(actions==0 && browser.hasFrame());
}

void customViewport(Raster& r) {
    const std::string pageOnly = R"({"version":"0.3","width":116,"height":66,"background":"ink","nodes":[
      {"type":"surface","bind":"tabA.page","x":0,"y":10,"w":116,"h":56}]})";
    const auto scene = pageOnly.substr(0,pageOnly.size()-2) + R"(,
      {"type":"panel","x":1,"y":0,"w":114,"h":12,"style":{"tone":"teal","shape":"square","variant":"filled"}},
      {"type":"button","bind":"tabA.back","x":82,"y":1,"w":9,"h":7,"style":{"tone":"blue","shape":"round","variant":"filled"}},
      {"type":"button","bind":"tabA.reload","x":94,"y":1,"w":20,"h":7,"style":{"tone":"rose","display":"label"}},
      {"type":"text_input","bind":"tabA.address","x":4,"y":1,"w":75,"h":7,"style":{"tone":"amber","shape":"round"}}]})";
    const Rect bounds{16,8,768,512}; // Fractional projection and a non-zero screen origin.
    Browser browser;
    Controls plan;
    std::string error;
    std::vector<std::string> actions;
    std::vector<Input> pageEvents;
    browser.command = [&](const auto& action,const auto& url) { actions.push_back(url.empty() ? action : url); };
    browser.pageInput = [&](const Input& event) { pageEvents.push_back(event); };
    browser.resize(bounds.w,bounds.h);
    auto install = [&](const std::string& json) {
        assert(compileControls('A',json,plan,error) && plan.custom && !plan.free);
        assert(browser.configure('A',json,error,true));
        browser.draw(r,bounds);
    };
    auto sample = [&](int x,int y) { return r.pixels[(bounds.y+y)*r.W+bounds.x+x]; };
    auto click = [&](int x,int y) {
        browser.input({Input::Down,x,y});
        browser.input({Input::Up,x,y});
    };
    auto press = [&](int key,int mods=0) {
        browser.input({Input::KeyDown,0,0,key,mods});
        browser.input({Input::KeyUp,0,0,key,mods});
    };
    install(scene);
    const auto layout = placeControls(plan,bounds.w,bounds.h,false);
    const auto back = layout[Part::Back], reload = layout[Part::Reload], page = browser.pageRect();
    const auto x = back.cx(), y = back.cy()-13;
    assert(sample(0,0)==0x101d31 && sample(back.x,back.y)==0x00746c);
    // The blank tab is all-disabled. Tones and variants remain distinguishable.
    assert(sample(x,y)==0xb7c9f3 && sample(x,back.y)==0x83a2ea);
    assert(sample(reload.cx(),reload.y+6)==0xf3dfe6);
    int cue=0;
    for (int i=reload.x+5;i<reload.x+reload.w/4;++i)
        cue+=sample(i,reload.cy())!=0xf3dfe6;
    assert(cue>0); // Disabled mark before the label, independent of tone.
    browser.input({Input::Move,x,y});
    browser.input({Input::Down,x,y});
    browser.draw(r,bounds);
    assert(sample(x,y)==0xb7c9f3 && sample(x,back.y)==0x83a2ea);
    browser.input({Input::Up,x,y});
    assert(actions.empty());
    auto teal = scene;
    teal.replace(teal.find("\"blue\""),6,"\"teal\"");
    teal.replace(teal.find("\"rose\""),6,"\"teal\"");
    install(teal);
    assert(sample(x,y)==0xadd2cf && sample(x,back.y)==0x71b1ad);
    assert(sample(reload.cx(),reload.y+6)==0xd9eae9);
    install(scene);
    const std::string url = "https://example.org/";
    browser.state({url,{},false,true});
    std::vector<uint32_t> pixels(page.w*page.h,0x013579);
    browser.frame(pixels.data(),page.w,page.h);
    browser.input({Input::Move,0,0});
    browser.draw(r,bounds);
    assert(sample(x,y)==0x2159da && sample(page.x+10,page.y)==0x013579); // Page covers panel.
    int inkPixels=0;
    for (int j=reload.y+5;j<reload.y+reload.h-5;++j)
        for (int i=reload.x+5;i<reload.x+reload.w-5;++i)
            inkPixels+=sample(i,j)!=0xffffff;
    assert(inkPixels>50); // The trusted Reload label was painted inside its frame.
    click(back.x,back.y);
    assert(actions.empty()); // Transparent corner.
    browser.input({Input::Move,x,y});
    browser.draw(r,bounds);
    const auto hover = sample(x,y);
    assert(hover!=0x2159da);
    browser.input({Input::Down,x,y});
    browser.draw(r,bounds);
    assert(sample(x,y)!=hover);
    browser.input({Input::Move,back.x,back.y});
    browser.input({Input::Up,x,y});
    assert(actions.empty());
    click(page.x+4,page.y+6);
    assert(pageEvents.back().type==Input::Up && pageEvents.back().x==4 && pageEvents.back().y==6);
    press(64); // F6 from WebKit to the first available control.
    browser.draw(r,bounds);
    assert(sample(x,back.y+2)==0xffffff && sample(x,y)==0x2159da);
    press(15);
    press(28);
    assert(actions.size()==1 && actions.back()=="reload");
    press(38,2); // Ctrl+L, replace the URL with a private draft.
    press(30);
    auto restyled = scene;
    restyled.replace(restyled.find("\"round\""),7,"\"square\"");
    restyled.replace(restyled.find("\"x\":4"),5,"\"x\":5");
    install(restyled);
    assert(browser.hasFrame() && actions.size()==1 && sample(back.x,back.y)!=0x00746c);
    press(28); // Enter without any Go button.
    press(28);
    assert(actions.size()==2 && actions.back()=="https://html.duckduckgo.com/html/?q=a");
    click(back.x,back.y);
    assert(actions.size()==3 && actions.back()=="back");
    browser.input({Input::Down,x,y});
    install(scene);
    browser.input({Input::Up,x,y});
    press(38,2);
    press(48);
    install(pageOnly);
    press(28);
    browser.state({url,"tls"});
    assert(browser.headerNotice()=="TLS error" && browser.hasFrame());
    install(scene);
    press(38,2);
    press(28);
    assert(actions.size()==3 && browser.headerNotice().empty()); // No stale draft or captured press.
    r.clip = {bounds.x+back.x+8,bounds.y+back.y+8,4,4};
    r.pixels.assign(r.pixels.size(),0x111111);
    browser.draw(r,bounds);
    assert(std::count(r.pixels.begin(),r.pixels.end(),0x111111)==r.W*r.H-16);
    r.clip = {0,0,r.W,r.H};
}

// Use the same public scene as the integration guide, with a live frame.
// A press that spans a state change must not turn Reload into Stop.
void mixedControls() {
    const auto layout=R"({"version":"0.3","width":116,"height":66,"nodes":[
        {"type":"surface","bind":"tabA.page","x":0,"y":0,"w":116,"h":57},
        {"type":"prefab","ref":"app/orbit/AddressField@1.0.0","variant":"compact","x":0,"y":57,"w":116,"h":9},
        {"type":"button","bind":"tabA.back","x":3,"y":46,"w":8,"h":8,"overlay":true,
         "style":{"tone":"blue","shape":"round","variant":"filled"}},
        {"type":"button","bind":"tabA.reload","x":105,"y":46,"w":8,"h":8,"overlay":true,"visible_when":"idle"},
        {"type":"button","bind":"tabA.stop","x":105,"y":46,"w":8,"h":8,"overlay":true,"visible_when":"busy"}
    ]})";
    Browser browser;
    std::string error;
    std::vector<std::string> actions;
    browser.command=[&](const auto& action,const auto&){actions.push_back(action);};
    int downs=0;
    browser.pageInput=[&](const auto& input){if(input.type==Input::Down)++downs;};
    browser.resize(928,528);
    assert(browser.configure('A',layout,error,true));
    State state{"https://example.org/",{},false,true};
    browser.state(state);
    std::vector<uint32_t> page(928*456,0xffffff);
    browser.frame(page.data(),928,456);
    assert(browser.hasFrame()&&browser.visibility().at("idle")&&!browser.visibility().at("busy"));
    auto click=[&](int x,int y){
        browser.input({Input::Down,x,y});
        browser.input({Input::Up,x,y});
    };
    click(24,368); // Transparent corner.
    assert(downs==1&&actions.empty());
    click(56,400);
    assert(downs==1&&actions==std::vector<std::string>{"back"});
    browser.input({Input::Down,872,400});
    state.busy=true;
    browser.state(state);
    browser.input({Input::Up,872,400});
    assert(actions.size()==1&&browser.visibility().at("busy")&&!browser.visibility().at("idle"));
    click(872,400);
    click(872,400);
    assert(actions.size()==2&&actions.back()=="stop");
    state.busy=false;
    browser.state(state);
    click(872,400);
    assert(downs==1&&actions.size()==3&&actions.back()=="reload");
    auto changed=native::Json::parse(layout);
    changed["nodes"][0]["y"]=9;
    changed["nodes"][1]["y"]=0;
    assert(browser.configure('A',changed.dump(),error,true));
    assert(browser.hasFrame()&&actions.size()==3);
    click(300,36);
    assert(downs==1&&actions.size()==3);
    click(300,496);
    assert(downs==2&&actions.size()==3);
}

void exercise(char mode, const std::string& decl, Raster& r, const char* preview) {
    Browser browser;
    int resizes = 0;
    std::vector<std::string> actions, addresses;
    std::vector<Input> input;
    browser.command = [&](const auto& a, const auto& b){actions.push_back(a);addresses.push_back(b);};
    browser.pageInput = [&](const Input& event){input.push_back(event);};
    browser.pageSize = [&](int w,int h){assert(w >= 1 && h >= 1);++resizes;};
    constexpr int width=768,height=512;
    browser.resize(width,height);
    std::string error;
    assert(resizes == 0 && !browser.ready());
    assert(browser.configure(mode,decl,error));
    assert(resizes == 1 && actions.empty());
    assert(!browser.configure(mode,decl,error,true));
    browser.navigatePublic("https://www.kernel.org/");
    assert(actions.empty());
    assert(!browser.configure(mode,"invalid",error));
    assert(resizes == 1 && browser.ready());
    assert(!browser.configure(mode=='A' ? 'B' : 'A',mode=='A' ? prefab : freePlan("top"),error));
    Controls plan;
    assert(compileControls(mode,decl,plan,error));
    const auto layout = placeControls(plan,width,height,false);
    Rect bounds{16,8,width,height};
    auto draw = [&]{browser.draw(r,bounds);};
    auto click = [&](Rect button) {
        browser.input({Input::Down,button.cx(),button.cy()});
        browser.input({Input::Up,button.cx(),button.cy()});
    };
    auto press = [&](int key,int mods=0) {
        browser.input({Input::KeyDown,0,0,key,mods});
        browser.input({Input::KeyUp,0,0,key,mods});
    };
    draw();
    if (preview) save(r,preview);
    click(layout[Part::Back]);
    assert(actions.empty());
    if (mode == 'C') {
        click(layout[Part::Home]);
        assert(actions.size()==1 && addresses.back()=="http://127.0.0.1:8777/");
    }
    press(38,2); // Ctrl+L
    for (int key : {2,3,8,52,11,52,11,52,2}) press(key); // 127.0.0.1
    press(39,1);
    for (int key : {9,8,8,8,53,30}) press(key); // 8777/a
    draw();
    size_t before = actions.size();
    press(28);
    click(layout[Part::Go]);
    assert(actions.size()==before+1 && actions.back()=="navigate");
    assert(addresses.back()=="http://127.0.0.1:8777/a");
    State state;
    state.url=addresses.back();
    state.busy=true;
    browser.state(state);
    click(layout[Part::Go]);
    assert(actions.size()==before+1);
    click(placeControls(plan,width,height,true)[Part::Stop]);
    assert(actions.back()=="stop");
    state.busy=false;
    state.canBack=true;
    browser.state(state);
    click(layout[Part::Back]);
    assert(actions.back()=="back");
    auto page=browser.pageRect();
    std::vector<uint32_t> pixels(page.w*page.h,0x96ab31);
    browser.frame(pixels.data(),page.w-1,page.h);
    assert(!browser.hasFrame());
    browser.frame(pixels.data(),page.w,page.h);
    assert(browser.hasFrame());
    r.clip = {bounds.x+page.x+2,bounds.y+page.y,4,4};
    r.pixels.assign(r.pixels.size(),0x111111);
    draw();
    assert(std::count(r.pixels.begin(),r.pixels.end(),0x96ab31)==16);
    assert(std::count(r.pixels.begin(),r.pixels.end(),0x111111)==r.W*r.H-16);
    r.clip = {0,0,r.W,r.H};
    draw();
    assert(std::count(r.pixels.begin(),r.pixels.end(),0x96ab31)==page.w*page.h);
    click(page);
    assert(input.back().type==Input::Up && input.back().x==page.w/2 && input.back().y==page.h/2);
    press(37); // Page receives K, not the canvas command.
    assert(input.back().type==Input::KeyUp && input.back().value==37);
    browser.input({Input::Wheel,page.x,page.y,-1});
    assert(input.back().type==Input::Wheel && input.back().x==0 && input.back().y==0);
    auto back = layout[Part::Back];
    before = actions.size();
    browser.input({Input::Down,back.cx(),back.cy()});
    browser.input({Input::Move,page.cx(),page.cy()});
    browser.input({Input::Up,back.cx(),back.cy()});
    assert(actions.size()==before);
    browser.input({Input::Down,page.cx(),page.cy()});
    browser.input({Input::Move,back.cx(),back.cy()});
    browser.input({Input::Up,page.cx(),page.cy()});
    assert(input.back().type==Input::Cancel && actions.size()==before);
    browser.input({Input::Down,page.cx(),page.cy()});
    browser.frame(nullptr,0,0); // Invalidate a same-URL document before its first frame.
    browser.input({Input::Up,page.cx(),page.cy()});
    assert(!browser.hasFrame() && input.back().type==Input::Focus && !input.back().value);
    browser.frame(pixels.data(),page.w,page.h);
    browser.input({Input::Down,page.cx(),page.cy()});
    browser.resize(width-16,height);
    browser.input({Input::Up,page.cx(),page.cy()});
    assert(!browser.hasFrame() && input.back().type==Input::Focus && !input.back().value);
    assert(resizes==2);
    before=actions.size();
    press(38,2);
    press(107); // End
    press(48); // b
    state.url="http://127.0.0.1:8777/c";
    browser.state(state);
    browser.input({Input::Cancel});
    press(28,8); // Autorepeat after cancellation is never a new submit.
    assert(actions.size()==before);
    press(38,2);
    press(28);
    assert(addresses.back()=="http://127.0.0.1:8777/ab");
    assert(actions.size()==before+1);
}

template<class Press> void typeText(const std::string& text, Press press) {
    const std::string rows[] = {
        "1234567890-=  qwertyuiop[]  asdfghjkl;'\x60 \\zxcvbnm,./",
        "!@#$%^&*()_+  QWERTYUIOP{}  ASDFGHJKL:\"~ |ZXCVBNM<>?"
    };
    for (char c : text) {
        if (c == ' ') { press(57); continue; }
        int shift = rows[0].find(c) == std::string::npos;
        auto pos = rows[shift].find(c);
        assert(pos != std::string::npos);
        press(2+int(pos),shift);
    }
}

void webControls(char mode, const std::string& decl, Raster& r, const char* preview) {
    Browser browser;
    std::string error;
    std::vector<std::string> actions, destinations;
    browser.command = [&](const auto& action,const auto& url) {
        actions.push_back(action);
        if (action=="navigate") destinations.push_back(url);
    };
    const bool bound = mode == 'A' || mode == 'B';
    browser.navigatePublic("https://www.kernel.org/");
    assert(!browser.configure('W',prefab,error));
    assert(browser.configure(mode,decl,error,bound));
    if (bound) {
        assert(!browser.configure(mode,decl,error,false) && error=="separate_session_required");
        assert(!browser.configure(mode,decl.substr(0,decl.size()-1)+R"(,"url":"https://example.org/"})",error,true));
    }
    assert(!browser.configure('C',{},error));
    browser.resize(r.W,r.H);
    auto draw = [&]{browser.draw(r,{0,0,r.W,r.H});};
    auto click = [&](int x,int y) {
        browser.input({Input::Down,x,y});
        browser.input({Input::Up,x,y});
    };
    auto press = [&](int key,int mods=0) {
        browser.input({Input::KeyDown,0,0,key,mods});
        browser.input({Input::KeyUp,0,0,key,mods});
    };
    auto type = [&](const std::string& text) { typeText(text,press); };
    auto enter = [&](const std::string& text) {
        press(38,2);
        type(text);
        draw();
        press(28);
    };
    auto append = [&](const std::string& text) {
        press(38,2);
        press(107);
        type(text);
        press(28);
    };

    draw();
    if (preview) save(r,preview);
    assert(actions.empty());
    auto page = browser.pageRect();
    click(page.cx(),page.cy()+64);
    if (bound) {
        // A/B have no implicit home button and cannot submit an unbound target.
        press(102,4);
        for (auto invalid : {"http://www.kernel.org/", "127.0.0.1:8777", "https://localhost/",
                             "https://192.168.1.1/", "search terms", "example.org"}) {
            browser.navigatePublic(invalid);
            assert(actions.empty());
        }
        browser.navigatePublic("https://www.kernel.org/");
        press(38,2);
        press(28); // The same submitted revision must not run again.
        press(1);
    } else browser.navigatePublic("https://example.org/"); // Private W has no planner.
    assert(actions.size()==1 && destinations.back()=="https://www.kernel.org/");
    browser.state({{},{},true});
    press(1);
    press(1);
    draw();
    assert(actions.size()==2 && actions.back()=="stop");
    browser.state({});
    if (bound) enter("www.kernel.org");
    else click(172,28); // Home after a cancelled first navigation.
    assert(destinations.size()==2 && destinations.back()=="https://www.kernel.org/");
    browser.state({{},"network"});
    draw();
    press(38,2);
    press(28); // Retry a failed first navigation without retyping.
    assert(destinations.size()==3 && destinations.back()=="https://www.kernel.org/");
    const std::string committed = "https://www.kernel.org/releases/";
    browser.state({committed,{}});
    enter("  Kernel.ORG/News?A=1&b=2#Top  ");
    assert(destinations.back()=="https://kernel.org/News?A=1&b=2#Top");
    browser.state({committed,{},true});
    browser.state({committed,"tls"});
    append("notes");
    assert(destinations.back()==committed+"notes");
    browser.state({committed,{},true});
    press(1);
    browser.state({committed,{}});
    append("index");
    assert(destinations.back()==committed+"index");
    browser.state({committed,{},true});
    enter("HTTPS://WWW.KERNEL.ORG:443");
    assert(destinations.back()=="https://www.kernel.org:443/");
    browser.state({committed,{}});
    enter("C++ & Linux v6.18 / ?");
    assert(destinations.back()=="https://html.duckduckgo.com/html/?q=C%2B%2B%20%26%20Linux%20v6.18%20%2F%20%3F");
    browser.state({committed,{},true});
    press(38,2);
    type("evdev");
    browser.state({"https://kernel.org/",{}});
    press(28);
    assert(destinations.back()=="https://html.duckduckgo.com/html/?q=evdev");
    browser.state({"https://kernel.org/",{}});
    auto before = actions.size();
    if (!bound) {
        Controls plan;
        assert(compileControls('C',{},plan,error));
        const auto box = placeControls(plan,r.W,r.H,false)[Part::Address];
        auto rejected = [&](const char* text, const char* expected) {
            enter(text);
            draw();
            expectNotice(r,box,expected,false);
            assert(actions.size()==before);
        };
        rejected("http://example.org/","HTTPS required");
        rejected("example.org:8080","Only port 443 allowed");
        rejected("https://localhost/","Public domain required");
        rejected("https://example.org/a b","Invalid address");
    }
    for (const auto& invalid : {"http://kernel.org/", "localhost", "127.0.0.1:8777", "https://",
        "kernel.org:8080", "user@example.org", "https://user:secret@example.org", "file:///tmp",
        "javascript:alert(1)", "https://example.org/a b", "example.local", "/tmp/file", "   "}) {
        enter(invalid);
        draw();
        assert(actions.size()==before);
    }
    enter(std::string(700,'+')); // Encoded address exceeds the transport limit.
    enter("https://kernel.org/"+std::string(2048,'a')); // Never send a truncated address.
    assert(actions.size()==before);
    press(1);
    enter("example.org");
    assert(actions.size()==before+1 && destinations.back()=="https://example.org/");
    browser.state({committed,{}});
    std::vector<uint32_t> pixels(page.w*page.h,0xfefefe);
    browser.frame(pixels.data(),page.w,page.h);
    press(38,2);
    type("draft.example.org");
    click(page.cx(),page.cy());
    append("current");
    assert(destinations.back()==committed+"current");
    if (bound) {
        before = actions.size();
        browser.navigatePublic("https://example.org/go");
        assert(actions.size()==before+1 && destinations.back()=="https://example.org/go");
        browser.state({committed,{},true});
        press(38,2);
        type("draft.example.org");
        auto changed = mode == 'A' ? freePlan("bottom") : prefab;
        if (mode == 'B') changed.replace(changed.find("compact"),7,"normal");
        assert(browser.configure(mode,changed,error,true));
        assert(browser.pageRect().h!=page.h);
        draw();
        browser.state({"https://example.org/after-redirect",{}});
        assert(actions.size()==before+1);
        press(28);
        assert(actions.size()==before+2 && destinations.back()=="https://draft.example.org/");
        assert(browser.configure(mode,decl,error,true));
        assert(actions.size()==before+2);
    }
}
void lightNavigation(Raster& r,int scale=1) {
    for(char mode : {'A','B'}){
        Browser browser;
        std::vector<std::string> actions, urls;
        browser.command=[&](const auto& action,const auto& url){
            actions.push_back(action);
            if(action=="navigate")urls.push_back(url);
        };
        auto press=[&](int code,int mods=0){
            browser.input({Input::KeyDown,0,0,code,mods});
            browser.input({Input::KeyUp,0,0,code,mods});
        };
        auto click=[&](Rect box){
            browser.input({Input::Down,box.cx(),box.cy()});
            browser.input({Input::Up,box.cx(),box.cy()});
        };
        std::string error;
        Controls plan;
        browser.resize(r.W,r.H);
        auto install=[&](const std::string& variant){
            const auto decl=native::Json{{"version","0.3"},{"ref","app/orbit/NavigationBar@2.0.0"},
                                         {"variant",variant}}.dump();
            assert(compileControls(mode,decl,plan,error));
            assert(browser.configure(mode,decl,error,true));
            browser.draw(r,{0,0,r.W,r.H});
            return placeControls(plan,r.W,r.H,false);
        };
        for(const std::string variant:{"daily","compact","reading"}){
            auto row=install(variant);
            bool daily=variant=="daily", reading=variant=="reading";
            assert(browser.pageRect().y==(daily?58:reading?38:46)*scale);
            assert(row[Part::Address].h==(daily?42:reading?32:36)*scale);
            assert(r.pixels[0]==blend(0xffffff,daily?0x2159da:reading?0x995007:0x475c77,9));
            if(daily){
                press(38,2);
                typeText("example.org",press);
                browser.draw(r,{0,0,r.W,r.H});
            }
            if(!reading){
                const auto go=row[Part::Go];
                assert(r.pixels[(go.y+5)*r.W+go.cx()]==(daily?0x2159da:0x00746c));
            }
        }
        // Reading has no Go. Reflow retained the editor, not a submission.
        assert(actions.empty());
        press(28); press(28);
        assert(urls.size()==1 && urls.back()=="https://example.org/");
        browser.state({urls.back(),{},true,true});
        click(placeControls(plan,r.W,r.H,true)[Part::Stop]);
        click(placeControls(plan,r.W,r.H,true)[Part::Stop]);
        assert(actions.size()==2 && actions.back()=="stop");
        auto row=install("compact");
        browser.state({urls.back(),{},false,true});
        press(38,2);
        typeText("www.kernel.org",press);
        click(row[Part::Go]);
        assert(actions.size()==3 && urls.back()=="https://www.kernel.org/");
        browser.state({urls.back(),{},true});
        auto page=browser.pageRect();
        std::vector<uint32_t> frame(page.w*page.h,0x123456);
        browser.frame(frame.data(),page.w,page.h);
        press(38,2);
        typeText("uncommitted",press);
        assert(browser.hasFrame() && !browser.userVisit("https://example.org/"));
        browser.reset();
        assert(!browser.hasFrame() && browser.pageRect().y==46*scale);
        press(28); press(1);
        click(row[Part::Go]);
        assert(actions.size()==3 && !browser.userVisit("http://127.0.0.1:8777/"));
        assert(browser.userVisit("https://example.org/") && urls.back()=="https://example.org/");
        assert(!browser.userVisit("https://example.org/") && actions.size()==4);
    }
}

void quickNavigation(Raster& r) {
    QuickBar bar;
    bool online=true;
    std::string url;
    std::vector<std::string> commits;
    auto event=[&](Input ev){
        const bool dirty=bar.input(ev,online,url);
        if(!url.empty()){
            assert(dirty);
            commits.push_back(url);
        }
    };
    auto press=[&](int key,int mods=0){
        event({Input::KeyDown,0,0,key,mods});
        event({Input::KeyUp,0,0,key,mods});
    };
    auto at=[&](int x,int y){event({Input::Down,x,y});event({Input::Up,x,y});};
    const Rect box{50,65,480,52};
    bar.draw(r,box);
    at(QuickBar::handleWidth/2,26);
    at(80,26);
    for(auto invalid:{"test","search words","127.0.0.1:8777","https://example.org:8080/"}){
        typeText(invalid,press);
        press(28);
        assert(commits.empty());
        press(38,2);
    }
    typeText("http://example.org",press);
    press(28);
    bar.draw(r,box);
    auto border=[&]{return r.pixels[(box.y+6)*r.W+box.cx()];};
    assert(commits.empty() && border()==0xb45121);
    press(38,2);
    typeText("EXAMPLE.ORG",press);
    bar.draw(r,box);
    assert(border()!=0xb45121);
    event({Input::Down,454,26});
    bar.draw(r,{40,40,300,44});
    event({Input::Up,278,22});
    assert(commits.empty());
    at(278,22); at(278,22);
    assert(commits.size()==1 && commits.back()=="https://example.org/");
    bar={};
    online=false;
    bar.draw(r,box);
    press(38,2);
    press(28);
    typeText("example.org",press);
    press(28);
    assert(commits.size()==1);
    press(38,2);
    typeText("127.0.0.1:8777",press);
    press(28); press(28);
    assert(commits.size()==2 && commits.back()=="http://127.0.0.1:8777/");
    Browser b;
    std::string error;
    int actions=0;
    b.command=[&](const auto& action,const auto& dest){
        assert(action=="navigate" && dest==commits.back());
        ++actions;
    };
    assert(!b.userVisit(commits.back()));
    assert(b.configure('C',{},error));
    assert(!b.userVisit("https://example.org/"));
    assert(!b.userVisit("http://127.0.0.1:8777/not-allowed"));
    assert(b.userVisit(commits.back()) && actions==1);
}
} // namespace

int main(int argc, char** argv) {
    contracts();
    partialPlan();
    Raster r(800,528);
    assert(r.openType("build/native-assets/type.bin"));
    exercise('C',{},r,argc > 1 ? argv[1] : nullptr);
    exercise('B',prefab,r,argc > 2 ? argv[2] : nullptr);
    exercise('A',freePlan("left"),r,argc > 3 ? argv[3] : nullptr);
    webControls('W',{},r,argc > 4 ? argv[4] : nullptr);
    webControls('A',freePlan("left"),r,argc > 5 ? argv[5] : nullptr);
    webControls('B',prefab,r,argc > 6 ? argv[6] : nullptr);
    failedNavigation(r);
    customViewport(r);
    mixedControls();
    lightNavigation(r);
    Raster large(2505,1426); // 117 x 72 VU window on a 3840 x 2160 display.
    assert(large.openType("build/native-assets/type.bin"));
    lightNavigation(large,2);
    quickNavigation(r);
    std::puts("Orbit control contracts, private address editing, rendering and input passed.");
}
