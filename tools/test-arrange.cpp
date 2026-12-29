// Native geometry and transaction tests. No display, VM disks or model.
#include "card_arranger.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>

using namespace canvas::arrange;
namespace ws=canvas::workspace;
namespace {
#define REQUIRE(e) do{if(!(e)){std::fprintf(stderr,"arrange line %d: %s\n",__LINE__,#e);std::abort();}}while(false)
constexpr Box desk{0,6,180,96};
const Tile bar{{0,6,42,6},0,0,true},clockTile{{63,12,24,15}},note{{30,24,54,42},33,24,false,96,78},
           browser{{3,9,117,72},54,42},folder{{0,15,75,66},60,48};

int check(Box area,const vector<Tile>& input,const Options& o,const Plan& p){
    REQUIRE(p&&p.boxes.size()==input.size());
    int covered=0,moves=0,resizes=0,movable=0;
    for(size_t i=0;i<input.size();++i){
        auto b=p.boxes[i];
        const auto& t=input[i];
        REQUIRE(ws::aligned(b)&&inside(area,b));
        REQUIRE(!(t.locked||!o.resize||!t.minW)||b.w==t.box.w);
        REQUIRE(!(t.locked||!o.resize||!t.minH)||b.h==t.box.h);
        if(t.locked)REQUIRE(equal(b,t.box));
        else if(o.resize){
            REQUIRE(b.w>=t.minW&&b.h>=t.minH);
            REQUIRE((!t.maxW||b.w<=t.maxW)&&(!t.maxH||b.h<=t.maxH));
        }
        for(size_t j=0;j<i;++j){
            auto a=p.boxes[j];
            REQUIRE(a.x+a.w+3<=b.x||b.x+b.w+3<=a.x||a.y+a.h+3<=b.y||b.y+b.h+3<=a.y);
        }
        covered+=b.w*b.h;
        moves+=b.x!=t.box.x||b.y!=t.box.y;
        resizes+=b.w!=t.box.w||b.h!=t.box.h;
        movable+=!t.locked;
    }
    REQUIRE(p.moved==moves&&p.resized==resizes&&p.free==movable);
    return 100*covered/(area.w*area.h);
}
Plan fit(const vector<Tile>& input,Options o={},int coverage=0){
    const auto p=solve(desk,input,o);
    REQUIRE(check(desk,input,o,p)>=coverage);
    return p;
}
void fail(const vector<Tile>& input,const char* code,Options o={}){
    auto p=solve(desk,input,o);
    REQUIRE(!p&&p.error==std::string(code)&&p.boxes.empty()&&!p.resized&&!p.moved);
}
void layouts(){
    fit({bar,clockTile,note,clockTile});
    fit({bar,note,note,note,note},{},85);
    fit({bar,note,note,clockTile,clockTile,note,note,clockTile,note,clockTile,note},{},80);
    fit({browser,folder,clockTile},{},72);
    // Keep the two large reading panes together below the fixed top row.
    const Box small{0,6,159,93};
    const vector<Tile> mixed{bar,{{126,9,30,15},0,0,true},{{9,21,42,36},30,24,false,84,72},
                             {{60,24,39,39},27,27,false,78,78},{{111,45,36,18}}};
    const auto plan=solve(small,mixed);
    REQUIRE(check(small,mixed,{},plan)>=84);
    REQUIRE(plan.boxes.back().y==6&&plan.boxes[2].y==plan.boxes[3].y);
    // Neither largest-first nor top-left packing can recover this tight
    // tiling. The 147-wide card must begin below the two short cards.
    const auto crowded=fit({{{78,78,93,21}},{{0,30,30,72},0,0,true},
                            {{39,60,84,21}},{{24,6,147,72}}},{},94);
    REQUIRE(equal(crowded.boxes[3],{33,30,147,72}));
    fail({folder,folder,folder,folder},"no_space"); // two rows of 48 VU need 99 VU with their gap
}
void preferences(){
    auto movable=Tile{{6,12,45,30},24,18};
    auto columns=fit({movable,movable,movable},{Style::Columns});
    auto rows=fit({movable,movable,movable},{Style::Rows});
    for(auto b:columns.boxes)REQUIRE(b.y==desk.y&&b.h==desk.h);
    for(auto b:rows.boxes)REQUIRE(b.x==desk.x&&b.w==desk.w);
    for(auto side:{Side::Left,Side::Right,Side::Top,Side::Bottom}){
        for(int share:{35,55,75}){
            auto p=fit({movable,movable,movable},{Style::Focus,side,1,share});
            auto b=p.boxes[1];
            const bool sideBySide=side==Side::Left||side==Side::Right;
            const int target=(sideBySide?desk.w:desk.h)*share;
            REQUIRE(std::abs((sideBySide?b.w:b.h)*100-target)<=150);
            if(side==Side::Left)REQUIRE(b.x==desk.x);
            if(side==Side::Top)REQUIRE(b.y==desk.y);
            if(side==Side::Right)REQUIRE(b.x+b.w==desk.x+desk.w);
            if(side==Side::Bottom)REQUIRE(b.y+b.h==desk.y+desk.h);
        }
    }
    fit({bar,note,note,clockTile},{Style::Balanced,Side::Left,-1,60,false});
    Tile pin{{60,36,60,30},0,0,true};
    fit({bar,pin,movable,movable,movable,clockTile});
    fail({bar},"nothing_to_arrange");
    fail({bar,bar,note},"locked_overlap");
    fail({{desk},clockTile},"no_space");
    fail({{{10,12,24,15}}},"invalid_frame");
    fail({bar,note},"invalid_focus",{Style::Focus,Side::Right,0});
    fail({note},"invalid_focus",{Style::Focus,Side::Right,1});
    fail({note},"invalid_focus",{Style::Focus,Side::Right,0,76});
    // Filling exactly to the edge must leave the hard internal gap.
    fit({{{0,6,90,96}},{{0,6,87,96}}},{},97);
    fail({{{0,6,90,96}},{{0,6,90,96}}},"no_space");
}
void runtime(){
    cp::Catalog catalog;
    catalog.area={0,0,180,102};catalog.gridFrames=true;
    cp::Runtime r(catalog);
    cp::Node a;a.type="window";a.name="A";a.box={0,6,30,18};
    cp::Node b=a;b.name="B";b.box.x=42;
    cp::Node c=b;c.name="C";c.box.x=84;c.pinned=true;
    cp::Node text;text.type="text";text.name="label";text.text="Current";text.box={3,6,18,3};
    a.children={text};
    auto ids=r.restore({a,b,c});
    REQUIRE(ids.size()==3&&ids[0]&&ids[1]&&ids[2]&&r.markManual(ids[0]));
    const cp::Shift x{ids[0],a.box,{30,45,30,18}},y{ids[1],b.box,{72,45,30,18}};
    const auto rev=r.revision();
    REQUIRE(!r.arrangeFrames({x,{ids[2],c.box,{0,6,30,18}}}));
    REQUIRE(!r.arrangeFrames({x,x}));
    REQUIRE(!r.arrangeFrames({x,{ids[1],b.box,{53,45,30,18}}}));
    REQUIRE(!r.arrangeFrames({x,{ids[1],b.box,{54,45,33,18}}}));
    REQUIRE(!r.arrangeFrames({x,{ids[1],b.box,{54,0,30,18}}}));
    r.busy(ids[0]);
    REQUIRE(!r.arrangeFrames({x,y}));
    r.busy(0);
    REQUIRE(r.revision()==rev&&equal(r.inspect().get(ids[0])->bounds,x.before));
    REQUIRE(r.arrangeFrames({x,y})&&r.revision()==rev+1);
    REQUIRE(!r.arrangeFrames({x,y}));
    const auto after=r.inspect();
    REQUIRE(equal(after.get(ids[0])->bounds,x.after)&&equal(after.get(ids[1])->bounds,y.after));
    REQUIRE(after.get(ids[0])->generation==1&&after.get(ids[0])->contentRevision==1&&r.manual(ids[0]));
    REQUIRE(equal(after.find("label")->bounds,{33,51,18,3}));
    REQUIRE(after.get(ids[2])->pinned&&equal(after.get(ids[2])->bounds,c.box));
}
// Generate a known feasible full layout, scatter the frames, then ask
// for an unrelated ordering. All dimensions and the hard gap must survive.
void tightMatrix(){
    std::mt19937 random(61);
    for(int trial=0;trial<240;++trial){
        vector<Box> parts{desk};
        const size_t count=4+random()%5;
        while(parts.size()<count){
            const size_t slot=random()%parts.size();
            auto b=parts[slot];
            const bool rotate=b.w<b.h;
            if(rotate){std::swap(b.x,b.y);std::swap(b.w,b.h);}
            if(b.w<33)continue;
            auto a=b;
            a.w=15+3*int(random()%((b.w-33)/3+1));
            b.x+=a.w+3;b.w-=a.w+3;
            if(rotate){
                std::swap(a.x,a.y);std::swap(a.w,a.h);
                std::swap(b.x,b.y);std::swap(b.w,b.h);
            }
            parts[slot]=a;
            parts.push_back(b);
        }
        vector<Tile> input;
        for(auto b:parts){
            bool pin=input.size()==1&&trial%2;
            if(!pin){
                b.x=3*int(random()%((desk.w-b.w)/3+1));
                b.y=desk.y+3*int(random()%((desk.h-b.h)/3+1));
            }
            input.push_back({b,0,0,pin});
        }
        fit(input,{Style::Balanced,Side::Left,-1,60,false});
    }
    std::puts("PASS 240 exact-fit mixed fixed frames after scattering, with and without a pin");
}
void matrix(){
    std::mt19937 random(20261229);
    int accepted=0;
    for(int i=0;i<600;++i){
        const auto area=ws::usable(ws::extent(800+random()%2400,600+random()%1000));
        const auto n=1+random()%14;
        vector<Tile> input;
        if(i%2)input.push_back(bar);
        for(unsigned j=0;j<n;++j){
            int w=18+(random()%19)*3,h=9+(random()%18)*3;
            int x=(random()%((area.w-w)/3+1))*3,y=6+(random()%((area.h-h)/3+1))*3;
            Tile t{{x,y,w,h}};
            if(random()%3){t.minW=18;t.minH=9;t.maxW=w*2;t.maxH=h*2;}
            input.push_back(t);
        }
        Options o{Style(random()%4),Side(random()%4),-1,int(35+random()%41),i%7!=0};
        auto plan=solve(area,input,o);
        if(!plan){REQUIRE(plan.boxes.empty()&&std::string(plan.error)=="no_space");continue;}
        ++accepted;
        check(area,input,o,plan);
        auto repeated=solve(area,input,o);
        REQUIRE(repeated&&std::equal(plan.boxes.begin(),plan.boxes.end(),repeated.boxes.begin(),equal));
    }
    REQUIRE(accepted>430);
    std::printf("PASS %d/600 variable workspaces arranged, remaining batches safely declined\n",accepted);
}
}
int main(){layouts();preferences();runtime();tightMatrix();matrix();}
