// Living Canvas. All interaction, layout and compositing run in the guest.
#include "canvas_core.hpp"
#include "display.hpp"
#include "input_keys.hpp"
#include "media.hpp"
#include "raster.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <grp.h>
#include <linux/input-event-codes.h>
#include <unistd.h>

namespace canvas {
namespace {
constexpr RGB ink=0x192642, blue=0x296bff, gray=0x71849d, white=0xffffff;
enum Kind { Clock,Photo,Note,Video,Count };
enum Panel { None,Tune,Help,Shutdown };
enum Action { NoAction,Rearrange,Settings,Power,Minus,Plus,Center,Guide,Clear,Restore,
              Previous,Next,Expand,Play,Seek,World,Cancel,Confirm,Defaults,
              Task=30,Toggle=40,Slider=50,MoveObject=60 };
struct Hit {Rect rect; int action; int owner;};
int64_t now(){
    timespec t{};clock_gettime(CLOCK_MONOTONIC,&t);
    return t.tv_sec*1000LL+t.tv_nsec/1000000;
}
float noise(int i,int j,int seed){
    uint32_t n=(uint32_t(i)*397+uint32_t(j)*17911+seed*317711u)*0x45d9f3b;
    n=(n^(n>>16))*0x45d9f3b;
    return float((n^(n>>16))&65535)/65535;
}
std::string seconds(int t){
    char buf[16];std::snprintf(buf,sizeof buf,"00:%02d",t);return buf;
}
const Rect places[2][4]={
    {{155,116,392,70},{136,249,547,341},{793,127,302,199},{767,414,376,212}},
    {{710,514,392,70},{578,124,553,343},{176,410,307,202},{128,122,390,219}}
};
constexpr int digits[11][5]={
    {62,65,65,65,62},{0,66,127,64,0},{98,81,73,73,70},{34,65,73,73,54},
    {24,20,18,127,16},{39,69,69,69,57},{62,73,73,73,50},{1,113,9,5,3},
    {54,73,73,73,54},{38,73,73,73,62},{36}
};
constexpr const char* titles[]={"珠穆朗玛峰","玉龙雪山","马特洪峰"};
constexpr const char* checklist[]={"雪山上的第一束光","海浪拍打礁石","日落时的长镜头"};
constexpr const char* days[]={"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
constexpr const char* tabs[]={"时钟","照片","清单","视频"};
}

class Canvas : public Raster {
    Display display;
    canvas::input::Keyboard keys;
    Media media;
    CoreClient core;
    std::vector<RGB> backdrop,output;
    std::vector<Hit> hits;
    std::array<int,Count> order{Clock,Photo,Note,Video};
    Rect region[Count]{};
    int prefs[3]={16,65,52};
    int layout=0,zoom=100,visible=15,focus=-1,photo=0,checks=1;
    int mx=640,my=400,sx=0,sy=0,grab=0,owner=-1,frame=0;
    int64_t start=0,playingSince=0,wave=0,lastClick=0;
    int lastOwner=-1,waveX=0,waveY=0;
    bool moving=false,playing=false,utc=false,connected=false,showPointer=false;
    Panel panel=None;
    float scale=1;
    int offX=0,offY=0;
    void add(Rect r,int action,int kind=-1){hits.push_back({r,action,kind});}
    void reset(){
        for(int i=0;i<Count;i++) {
            auto r=places[layout][i];
            region[i]={640+(r.x-640)*zoom/100,378+(r.y-378)*zoom/100,
                       r.w*zoom/100,r.h*zoom/100};
        }
    }
    void assemble(){start=now();}
    void check(int index){
        checks^=1<<index;
        connected=core.saveChecks(checks);
        std::fprintf(stderr,"Canvas check=%d saved=%d\n",checks,connected);
    }
    void play(){
        visible|=1<<Video;
        playing=!playing;
        if(playing)playingSince=now()-40*frame;
        std::fprintf(stderr,"Canvas play=%d frame=%d\n",playing,frame);
    }
    void pointer();
    void background();
    void controls();
    void popup();
    void drawClock(Rect r,float phase);
    void rim(Rect r,int kind,const RGB* src,int iw,int ih,float phase);
    void scene(int kind,float phase);
    void present();
    void render();
    void slide();
    void press(int action);
    void input(Input e);
public:
    int run();
};

void Canvas::background(){
    for(int y=0;y<H;y++)for(int x=0;x<W;x++){
        float u=(x-630)/675.f,v=(y-338)/543.f;
        pixels[y*W+x]=blend(0xfefeff,0xeff5fd,std::min(255,int(160*(u*u+v*v))));
    }
    for(int y=12;y<H;y+=22)for(int x=12;x<W;x+=22){
        dot(x,y,0xb0c4df,130);dot(x+1,y,0xc4d3e8,85);dot(x,y+1,0xc4d3e8,80);
    }
    backdrop=pixels;
}
void Canvas::drawClock(Rect r,float phase){
    time_t t=std::time(nullptr)+(utc?0:9*3600);
    auto value=*gmtime(&t);
    int code[]={value.tm_hour/10,value.tm_hour%10,10,value.tm_min/10,value.tm_min%10};
    float pitch=r.h/7.f;
    int col=0;
    for(int digit:code){
        int n=digit==10?1:5;
        for(int i=0;i<n;i++)for(int j=0;j<7;j++){
            if(!(digits[digit][i]&(1<<j)))continue;
            float a=noise(i+col,j,3);
            int x=r.x+int((col+i)*pitch),y=r.y+int(j*pitch);
            int z=int((.35f+a*.28f)*pitch*prefs[1]/65);
            if(std::abs(mx-x)+std::abs(my-y)<42)z+=4;
            RGB c=blend(0x579bff,0x1246de,int(10+j*26+52*a));
            int side=int((pitch-.6f)*std::clamp(phase*1.5f-a*.5f,0.f,1.f));
            if(side>0){
                shade({x+1,y+5,side,side},6,48);
                voxel(x+int((1-phase)*(a-.5f)*88),y,side,z,c);
            }
        }
        col+=n+1;
    }
    if(phase>.8){
        text(utc?"UTC":days[value.tm_wday],r.x+r.w*73/100,r.cy()-15,20*zoom/100,ink,0,true);
        text(std::to_string(value.tm_mon+1)+"月"+std::to_string(value.tm_mday)+"日",r.x+r.w*73/100,r.cy()+14,16*zoom/100,gray);
    }
    add(r,World,Clock);
}

// Surface data stays continuous. Perimeter cells borrow colors from nearby
// samples. The scene transition temporarily tessellates the entire view.
void Canvas::rim(Rect r,int kind,const RGB* src,int iw,int ih,float phase){
    const int s=prefs[0], nx=std::max(1,r.w/s),ny=std::max(1,r.h/s);
    const float spread=prefs[2]*.01f, lift=prefs[1]*.01f;
    int d=int(s*.5f*lift);
    if(phase>.84f){
        shade({r.x+4,r.y+14,r.w-4,r.h-3},36,44);
        RGB side=kind==Note?0xdce5f3:kind==Video?0x366574:0x415779;
        box({r.x+s,r.y+r.h-1,r.w-3*s,d+1},side,1);
        box({r.x+r.w-1,r.y+s,d/2+1,r.h-3*s},side,1);
    }
    const int64_t age=now()-wave;
    for(int j=-4;j<ny+4;j++)for(int i=-4;i<nx+4;i++){
        int x=r.x+int(std::round(i*r.w/float(nx))),y=r.y+int(std::round(j*r.h/float(ny)));
        float u=std::clamp((i+.5f)/nx,0.f,1.f),v=std::clamp((j+.5f)/ny,0.f,1.f);
        float a=noise(i,j,kind+1),b=noise(i,j,11),p=noise(i,j,18);
        int edge=std::max({-i,i-nx+1,-j,j-ny+1});
        if((i+j<2||i+j>=nx+ny-3)&&edge<=0)edge=1;
        bool inside=edge<=0;
        if(inside&&phase>=1)continue;
        if(!inside){
            float corner=std::abs((u*2-1)*(v*2-1));
            float strength=corner*(kind==Video?.7f+.52f*std::abs(u-v):.7f+.52f*std::abs(u+v-1));
            const float density[]={0,1.45f,.6f,.24f,.085f};
            if(a>spread*1.85f*density[edge]*(strength+.09f))continue;
        }
        float arrival=std::clamp((phase-.25f*u-.15f*a)/.60f,0.f,1.f);
        if(arrival<=0)continue;
        float travel=(1-arrival)*(1-arrival);
        int size=std::max(1,int(s*(edge>1?.28f+.55f*b:.82f+.15f*b)*(1-travel*.8f)));
        x+=int((a-.5f)*travel*137);y+=int((p-.5f)*travel*159);
        if(edge>1){x+=int(s*(b-.45f));y+=int(s*(p-.45f));}
        RGB tone=0xf9fcff;
        if(src)tone=src[int(v*(ih-1))*iw+int(u*(iw-1))];
        if(!inside){
            if(kind==Note)tone=p>.79f?blend(blue,white,int(50+150*b)):blend(0xcde2ff,white,int(220*b));
            else {
                if(p<.24f)tone=kind==Photo?0x367bfc:0x30becb;
                tone=blend(tone,0xe8f3ff,int(35+120*b+edge*14));
            }
        }
        int rise=int(size*(.3f+.76f*p)*lift);
        if(!inside){
            int dist=std::abs(mx-x)+std::abs(my-y);
            rise+=std::max(0,50-dist)/5;
            if(age<700){
                float delta=std::abs(std::hypot(float(x-waveX),float(y-waveY))-age*.92f);
                rise+=int(std::max(0.f,1-delta/55)*s*(1-age/700.f));
            }
            shade({x+2,y+4,size,size},std::max(5,size/2),45);
        }
        voxel(x,y,size,rise,tone);
    }
}
void Canvas::scene(int kind,float phase){
    Rect r=region[kind];
    if(kind==Clock){drawClock(r,phase);return;}
    const bool full=focus==kind;
    const RGB* source=kind==Note?nullptr:kind==Video?media.frame(frame):media.photo(photo);
    int iw=kind==Video?1280:kind==Photo?media.photoWidth(photo):0;
    int ih=kind==Video?720:kind==Photo?media.photoHeight(photo):0;
    if(full){
        float ratio=std::min(1190.f/iw,700.f/ih);
        int w=int(iw*ratio),h=int(ih*ratio);
        r={(W-w)/2,(H-h)/2,w,h};
    }else rim(r,kind,source,iw,ih,phase);
    if(phase<.72f)return;
    int s=full?0:prefs[0], right=r.x+r.w,bottom=r.y+r.h;
    add(r,MoveObject,kind);
    if(kind==Note){
        box({r.x+2*s,r.y,r.w-2*s,s},white);
        box({r.x+s,r.y+s,r.w-s,s},white);
        box({r.x,r.y+2*s,r.w,r.h-4*s},white);
        box({r.x,bottom-2*s,r.w-s,s},white);
        box({r.x,bottom-s,r.w-2*s,s},white);
        auto x=[&](int n){return r.x+n*r.w/302;};
        auto y=[&](int n){return r.y+n*r.h/199;};
        for(int i=0;i<3;i++){
            int row=y(31+i*7);
            line(x(25),row,x(27),row+2,blue);
            line(x(27),row+2,x(31),row-2,blue);
            line(x(36),row,x(44),row,blue);
        }
        text("拍摄清单",x(56),y(38),19*zoom/100,ink,0,true);
        int count=(checks&1)+((checks>>1)&1)+((checks>>2)&1);
        text(std::to_string(count)+" / 3",x(276),y(38),14*zoom/100,gray,2);
        for(int i=0;i<3;i++){
            int cy=y(81+i*40),cx=x(34),size=19*zoom/100;
            bool done=checks&(1<<i);
            Rect row={x(14),cy-r.h/11,r.w-28,r.h*2/11};
            if(row.contains(mx,my))box(row,0xeff5ff,7);
            add(row,Task+i,Note);
            box({cx-size/2,cy-size/2+2,size,size},done?0x174bd7:0xdce5f3,5);
            box({cx-size/2,cy-size/2,size,size},done?blue:0xbfccde,5);
            if(done){
                line(cx-5,cy,cx-1,cy+4,white,2);
                line(cx-1,cy+4,cx+5,cy-4,white,2);
            }else box({cx-size/2+1,cy-size/2+1,size-2,size-2},0xf9fbff,4);
            text(checklist[i],x(57),cy,16*zoom/100,done?0x97a6bb:ink);
            if(done)line(x(57),cy,x(57+int(std::string(checklist[i]).size()/3)*16),cy,0x9dadc3,1);
        }
        return;
    }
    blit(r,source,iw,ih,s,std::min(255,int(255*(phase-.72f)/.28f)),!full);
    bool hover=r.contains(mx,my);
    if(full||hover){
        int x=right-30,y=r.y+29;
        box({x-17,y-17,34,34},ink,17,135);
        add({x-21,y-21,42,42},Expand,kind);
        if(full){
            line(x-5,y-5,x+5,y+5,white);line(x-5,y+5,x+5,y-5,white);
        }else{
            line(x-6,y+6,x+6,y-6,white);line(x-6,y+6,x-1,y+6,white);
            line(x-6,y+6,x-6,y+1,white);line(x+6,y-6,x+1,y-6,white);line(x+6,y-6,x+6,y-1,white);
        }
    }
    if(kind==Photo){
        int x=r.x+31,y=bottom-34;
        if(!full){
            box({x-7,y-9,15,15},white,7);box({x-5,y-7,11,11},ink,5,215);
            box({x-2,y-4,5,5},white,2);line(x-5,y+3,x,y+9,white);line(x+5,y+3,x,y+9,white);
            text(titles[photo],x+17,y,18*zoom/100,white,0,true);
        }
        for(int i=0;i<3;i++){
            int dotX=right-102+24*i;
            box({dotX-(i==photo?9:3),y-3,i==photo?18:6,6},white,3,i==photo?255:152);
            add({dotX-12,y-16,24,32},70+i,Photo);
        }
        if(hover||full)for(int sign:{-1,1}){
            x=sign>0?right-30:r.x+30;y=r.cy();
            box({x-18,y-18,36,36},ink,18,99);
            line(x-3*sign,y-7,x+4*sign,y,white);
            line(x+4*sign,y,x-3*sign,y+7,white);
            add({x-21,y-21,42,42},sign>0?Next:Previous,Photo);
        }
    }else{
        int cx=r.cx(),cy=r.cy(),y=bottom-(full?37:26);
        if(!playing||hover){
            box({cx-27,cy-27,54,54},white,27,128);
            box({cx-26,cy-26,52,52},0x496275,26,102);
            if(!playing)for(int i=0;i<17;i++){
                int dy=(16-i)*10/16;
                box({cx-6+i,cy-dy,1,2*dy+1},white);
            }else for(int i:{-6,3})box({cx+i,cy-9,4,19},white,1);
            add({cx-35,cy-35,70,70},Play,Video);
        }
        if(!full||hover||!playing){
            if(full)box({r.x+16,y-18,r.w-32,36},ink,15,124);
            text(seconds(frame/25),r.x+30,y,12,white);
            text("00:08",right-62,y,12,white,2);
            int end=right-108;
            box({r.x+75,y-2,end-r.x-75,3},white,1,96);
            int pos=(end-r.x-75)*frame/199;
            box({r.x+75,y-2,pos,3},white,1);box({r.x+71+pos,y-5,9,9},white,4);
            add({r.x+75,y-15,end-r.x-75,30},Seek,Video);
            for(int i:{-1,1})for(int j:{-1,1}){
                int x=right-42+i*7,l=y+7*j;
                line(x,l,x-i*5,l,white,1.5f);line(x,l,x,l-j*5,white,1.5f);
            }
            add({right-61,y-15,38,30},Expand,Video);
        }
    }
}
void Canvas::controls(){
    // App mark, system actions, and five live selectors on a common rail.
    for(auto p:std::array<std::pair<int,int>,4>{{{48,35},{37,46},{59,46},{48,53}}})
        voxel(p.first,p.second,12,5,blue);
    text("AIOS",86,46,24,ink,0,true);
    box({164,36,1,20},0xcbd6e5);
    text("Living Canvas",181,46,16,gray);
    auto hover=[&](Rect rect,int action){
        add(rect,action);if(rect.contains(mx,my))box(rect,0xdfeaff,12);
    };
    hover({984,26,83,40},Rearrange);
    for(int i:{0,9})for(int j:{0,9})box({996+i,39+j-(i&&!j?3:0),7,7},i&&!j?blue:ink,2);
    text("重组",1022,46,15,ink);
    hover({1072,26,118,40},Settings);
    for(int j:{0,1,2}){
        line(1086,40+j*7,1103,40+j*7,ink,1.5f);
        box({1088+j%2*8,37+j*7,6,6},ink,3);
    }
    text("体素调节",1115,46,15,ink);
    box({1198,37,1,18},0xcbd6e5);
    hover({1209,26,40,40},Power);
    for(float a=.72f;a<=5.57f;a+=.025f)
        dot(1229+int(std::round(9*std::sin(a))),47-int(std::round(9*std::cos(a))),ink);
    line(1229,36,1229,45,ink);
    const Rect rail{406,704,468,60};
    shade({407,716,466,54},32,32);box({406,706,468,60},0xe3e9f5,22);box(rail,white,22);
    hover({414,714,48,40},Restore);
    for(int j=-2;j<=2;j++)for(int i=-2;i<=2;i++){
        int distance=std::abs(i)+std::abs(j);
        if(distance<=2)voxel(435+i*7,733+j*7,6,3,blend(0x1e52ea,0x9bc6ff,distance*91));
    }
    box({470,723,1,22},0xdfe6f0);
    for(int i=0;i<4;i++){
        int x=483+80*i;
        hover({x,714,76,40},Toggle+i);
        const bool on=visible&(1<<i);
        voxel(x+9,732,9,3,on?blue:0xd7dfe9);
        text(tabs[i],x+28,734,15,on?ink:gray);
    }
    box({808,723,1,22},0xdfe6f0);
    hover({816,714,48,40},Clear);
    if(visible){
        for(int j=0;j<6;j++)line(838+j,725+j,827+j,736+j,gray,1.7f);
        line(827,736,833,742,gray);line(833,742,850,742,gray);
    }else text("恢复",840,735,14,blue,1);
    if(!visible){box({570,376,140,48},white,18);text("恢复画布",640,400,17,blue,1);add({570,376,140,48},Restore);}
    hover({27,716,36,36},Minus);hover({62,716,65,36},Center);hover({127,716,36,36},Plus);
    line(39,734,51,734,gray);
    text(std::to_string(zoom)+"%",95,734,14,gray,1);
    line(138,734,150,734,gray);line(144,728,144,740,gray);
    if(!connected)text("当前会话",1095,734,14,0x9a642c);
    box({1211,718,32,32},0xbdc9de,16);box({1212,719,30,30},0xf4f8ff,15);
    hover({1209,716,36,36},Guide);text("?",1227,734,17,ink,1);
}

void Canvas::popup(){
    hits.clear();add({0,0,W,H},Cancel);
    if(panel==Tune){
        Rect b{909,79,299,272};
        shade({911,90,294,265},34,52);box(b,white,22);add(b,NoAction);
        text("体素调节",935,111,18,ink,0,true);text("恢复默认",1182,111,13,blue,2);
        add({1107,90,85,38},Defaults);
        const char* labels[]={"颗粒大小","浮雕高度","离散程度"};
        for(int i=0;i<3;i++){
            int y=151+i*61;
            text(labels[i],935,y,15,ink);
            text(std::to_string(prefs[i])+(i?"%":" px"),1182,y,14,blue,2);
            int pos=i?prefs[i]*245/100:(prefs[i]-9)*245/18;
            box({936,y+21,245,5},0xe3ebf6,2);
            box({936,y+21,pos,5},blue,2);
            box({928+pos,y+15,17,17},blue,8);
            add({925,y+7,267,33},Slider+i);
        }
        text("关闭",1059,326,14,gray,1);add({926,307,266,40},Cancel);
    }else{
        box({0,0,W,H},ink,0,73);
        if(panel==Shutdown){
            box({460,318,360,164},white,22);text("确认关机？",640,364,23,ink,1,true);
            box({486,410,145,44},0xeff4fb,14);box({650,410,145,44},blue,14);
            text("取消",558,432,16,ink,1);text("关机",722,432,16,white,1);
            add({650,410,145,44},Confirm);
        }else{
            box({414,225,452,350},white,24);text("画布操作",448,266,21,ink,0,true);
            const char* left[]={"拖动","双击","R / 0","空格","Esc","勾选"};
            const char* right[]={"移动对象","放大照片或视频","重组画布或重置","播放或暂停视频","退出聚焦","保存清单状态"};
            for(int i=0;i<6;i++){
                text(left[i],450,310+36*i,16,blue);text(right[i],558,310+36*i,16,ink);
            }
            text("关闭",640,540,15,blue,1);
        }
    }
}

void Canvas::pointer(){
    if(!showPointer)return;
    for(int y=0;y<=20;y++){
        int end=y*3/4;
        if(y>14)end=7;
        int left=y>14?y-14:0;
        for(int x=left;x<=end;x++)
            dot(mx+x,my+y,x==left||x==end||y==14?white:ink);
    }
    line(mx+7,my+13,mx+11,my+22,white,6);
    line(mx+7,my+13,mx+11,my+22,ink,3);
}
void Canvas::present(){
    if(display.width()==W&&display.height()==H){display.present(pixels.data());return;}
    // Aspect-preserving fallback when the hypervisor doesn't offer the requested mode.
    for(int y=offY;y<display.height()-offY;y++){
        int j=std::min(H-1,int((y-offY)/scale));
        for(int x=offX;x<display.width()-offX;x++)
            output[y*display.width()+x]=pixels[j*W+std::min(W-1,int((x-offX)/scale))];
    }
    display.present(output.data());
}
void Canvas::render(){
    const auto t=now();
    if(playing)frame=int(((t-playingSince)/40)%200);
    hits.clear();
    if(focus>=0){
        std::fill(pixels.begin(),pixels.end(),0x0e1725);
        add({0,0,W,H},Cancel);scene(focus,1);
    }else{
        pixels=backdrop;
        float phase=std::min(1.f,float(t-start)/650);
        for(int kind:order)if(visible&(1<<kind))scene(kind,phase);
        controls();
    }
    if(panel!=None)popup();
    pointer();present();
}

void Canvas::slide(){
    if(grab>=Slider&&grab<Slider+3){
        int n=grab-Slider;
        float f=std::clamp((mx-936)/245.f,0.f,1.f);
        prefs[n]=n==0?9+int(f*18+.5f):int(f*100+.5f);
    }else if(grab==Seek){
        for(auto h:hits)if(h.action==Seek){
            frame=std::clamp((mx-h.rect.x)*199/h.rect.w,0,199);
            playingSince=now()-frame*40;
            break;
        }
    }
}
void Canvas::press(int action){
    if(action>=Task&&action<Task+3){check(action-Task);return;}
    if(action>=Toggle&&action<Toggle+4){
        visible^=1<<(action-Toggle);
        if(!(visible&(1<<Video)))playing=false;
        return;
    }
    if(action>=70&&action<73){photo=action-70;return;}
    switch(action){
    case World:utc=!utc;break;
    case Clear:if(visible){visible=0;playing=false;}else visible=15;break;
    case Restore:visible=15;reset();assemble();break;
    case Rearrange:
        layout=1-layout;visible=15;reset();assemble();
        std::fprintf(stderr,"Canvas layout=%d\n",layout);break;
    case Minus:case Plus:
        zoom=std::clamp(zoom+(action==Minus?-10:10),75,115);reset();break;
    case Center:zoom=100;layout=0;visible=15;reset();break;
    case Power:panel=Shutdown;break;
    case Guide:panel=Help;break;
    case Settings:panel=Tune;break;
    case Cancel:if(panel!=None)panel=None;else focus=-1;break;
    case Confirm:if(core.poweroff())std::fprintf(stderr,"Canvas shutdown requested\n");panel=None;break;
    case Defaults:prefs[0]=16;prefs[1]=65;prefs[2]=52;break;
    case Expand:
        focus=focus>=0?-1:owner;
        if(focus==Photo)playing=false;
        break;
    case Next:case Previous:
        photo=(photo+(action==Next?1:2))%3;
        std::fprintf(stderr,"Canvas photo=%d\n",photo);break;
    case Play:play();break;
    case MoveObject:
        if(owner==Photo||owner==Video){
            if(lastOwner==owner&&now()-lastClick<385){press(Expand);lastOwner=-1;}
            else{lastOwner=owner;lastClick=now();}
        }
        break;
    }
}
void Canvas::input(Input e){
    if(e.type==Input::Cancel){keys.reset();grab=0;moving=false;return;}
    if(e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat){
        keys.update(e.value,e.type!=Input::KeyUp,e.type==Input::KeyRepeat);
        if(e.type==Input::KeyUp||(keys.mods()&6))return;
        if(e.type==Input::KeyRepeat&&e.value!=KEY_LEFT&&e.value!=KEY_RIGHT)return;
        if(e.value==KEY_ESC){press(Cancel);return;}
        if(panel!=None)return;
        if(e.value==KEY_SPACE&&focus!=Photo)press(Play);
        if(e.value==KEY_RIGHT)press(Next);
        if(e.value==KEY_LEFT)press(Previous);
        if(focus>=0)return;
        if(e.value==KEY_R)press(Rearrange);
        if(e.value==KEY_0)press(Center);
        if(e.value==KEY_H)press(Guide);
        if(e.value==KEY_C)press(Clear);
        if(e.value==KEY_T)press(Settings);
        if(e.value==KEY_MINUS)press(Minus);
        if(e.value==KEY_EQUAL)press(Plus);
        return;
    }
    showPointer=true;
    int ox=mx,oy=my;
    mx=int((e.x-offX)/scale);my=int((e.y-offY)/scale);
    if(e.type==Input::Wheel&&panel==None&&focus<0){
        prefs[0]=std::clamp(prefs[0]+e.value,9,27);return;
    }
    if(e.type==Input::Down){
        sx=mx;sy=my;moving=false;grab=0;owner=-1;
        for(auto it=hits.rbegin();it!=hits.rend();it++)if(it->rect.contains(mx,my)){
            grab=it->action;owner=it->owner;break;
        }
        if(owner>=0&&focus<0){
            auto pos=std::find(order.begin(),order.end(),owner);
            if(pos!=order.end())std::rotate(pos,pos+1,order.end());
            wave=now();waveX=mx;waveY=my;
        }
        slide();
    }else if(e.type==Input::Move&&grab){
        slide();
        if(owner>=0&&focus<0&&grab!=Seek&&std::abs(mx-sx)+std::abs(my-sy)>5)moving=true;
        if(moving){
            auto& r=region[owner];
            r.x=std::clamp(r.x+mx-ox,40-r.w,W-40);
            r.y=std::clamp(r.y+my-oy,85-r.h,H-65);
        }
    }else if(e.type==Input::Up&&grab){
        if(!moving)press(grab);
        else std::fprintf(stderr,"Canvas move=%d at %d,%d\n",owner,region[owner].x,region[owner].y);
        moving=false;grab=0;
    }
}
int Canvas::run(){
    // Let the USB hub enumerate the guest tablet and keyboard before dropping UID.
    for(int i=0;i<80&&access("/dev/input/event1",F_OK)!=0;i++)usleep(50000);
    if(!display.open())return 1;
    if(setgroups(0,nullptr)||setgid(1000)||setuid(1000))return 1;
    std::fputs("Canvas assets loading\n",stderr);
    if(!openType("/usr/share/aios/type.bin")||!media.open()){
        std::fprintf(stderr,"Canvas assets failed\n");return 1;
    }
    std::fputs("Canvas connecting to Core\n",stderr);
    checks=core.loadChecks();
    connected=checks>=0;
    if(!connected)checks=1;
    scale=std::min(display.width()/float(W),display.height()/float(H));
    offX=(display.width()-int(W*scale))/2;offY=(display.height()-int(H*scale))/2;
    output.resize(display.width()*display.height(),0xf3f7fc);
    std::fputs("Canvas composing scene\n",stderr);
    background();reset();assemble();render();
    std::fprintf(stderr,"Canvas ready %dx%d uid=%d checks=%d core=%d\n",display.width(),display.height(),int(geteuid()),checks,connected);
    for(;;){
        const auto t=now();
        const bool animation=playing||t-start<760||t-wave<730;
        Input event;
        if(display.next(event,animation?8:1000)){
            input(event);
            for(int i=0;i<96&&display.next(event,0);i++)input(event);
        }else if(!animation&&std::time(nullptr)%60!=0)continue;
        render();
    }
}
}
int main(){
    canvas::Canvas session;
    return session.run();
}
