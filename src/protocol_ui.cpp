#include "board_controls.hpp"
#include "shell_palette.hpp"
#include "dock_paint.hpp"
#include "card_frame.hpp"
#include <optional>
#include "board_motion.hpp"
#include "protocol_ui.hpp"
#include "file_open.hpp"
#include "workspace.hpp"
#ifdef AIOS_ORBIT
#include "host.hpp"
#include "downloads.hpp"
#endif
#ifdef AIOS_WEB_CARDS
#include "cards-host.hpp"
#endif
#include <cstdio>
#include <ctime>
#include <set>
#include <utility>

namespace demo {
using canvas::blend;
using std::to_string;
namespace {
constexpr RGB ink=0x17253e, dim=0x53657e, muted=0x60758c, blue=0x315eee, pale=0xeff4ff;
constexpr RGB white=0xffffff, edge=0xe2e9f2, green=0x118073;
// One lattice for the background, drag previews and drop positions.
namespace work=canvas::workspace;
constexpr int gridX=work::gridX, gridY=0, pitch=work::gridStep;
constexpr int legacyTop=12, legacyBottom=86;
bool snapAxis(int& start,int delta,double unit,int origin,int low,int high,bool edge) {
    if(low>high)return false;
    if(edge){low=work::up(low);high=work::down(high);if(low>high)return false;}
    const int first=int(std::ceil(double(low-origin)/pitch));
    const int last=int(std::floor(double(high-origin)/pitch));
    if(first>last)return false;
    // Round the absolute position once. At a midpoint choose the larger index.
    const double index=(start-origin+delta/unit)/pitch;
    start=origin+pitch*std::clamp(int(std::floor(index+.5)),first,last);
    return true;
}
constexpr RGB series[]={0x496fed,0x1ba798,0xf6ad49};
// Only valid UTF-8 reaches the renderer. Widths include the selected font weight.
unsigned codepoint(const string& text,size_t& i){
    unsigned value=static_cast<unsigned char>(text[i++]);
    if(value>=128){
        int n=value<224?1:value<240?2:3;
        value&=(1u<<(6-n))-1;
        while(n--&&i<text.size())value=value*64+(text[i++]&63);
    }
    return value;
}
double glyphAdvance(const UI& ui,unsigned c,int size,bool bold,bool* missing=nullptr){
    const int k=std::max(8,size);
    if(ui.type.empty())return c<128?k*.6:k; // Tests without a font atlas.
    auto g=c>65535?ui.type.end():ui.type.find(c+65536u*bold);
    if(g==ui.type.end()){
        if(missing)*missing=true;
        g=ui.type.find('?');
    }
    return g==ui.type.end()?0:g->second.advance*k/(48.*64.);
}
double runWidth(const UI& ui,const string& text,int size,bool bold,bool* missing=nullptr){
    double width=0;
    for(size_t i=0;i<text.size();)width+=glyphAdvance(ui,codepoint(text,i),size,bold,missing);
    return width;
}
// Use the same glyph advances as Raster::text. Never cut a UTF-8 byte sequence.
std::vector<string> wrapGlyphs(const UI& ui,const string& source,int width,int size,bool bold=false) {
    std::vector<string> lines;
    string row;
    double used=0;
    size_t wordStart=0;
    double wordOffset=0;
    for(size_t i=0;i<source.size();){
        size_t start=i;
        unsigned c=codepoint(source,i);
        if(c=='\r')continue;
        if(c=='\n'){lines.push_back(row);row.clear();used=0;wordStart=0;continue;}
        double advance=glyphAdvance(ui,c,size,bold);
        // Keep a numeric value with a short unit if it fits a fresh line.
        auto digit=[](unsigned v){return v>='0'&&v<='9';};
        if(!row.empty()&&digit(c)&&(!start||(!digit(source[start-1])&&source[start-1]!='.'))){
            size_t end=i;
            while(end<source.size()&&(digit(source[end])||source[end]=='.'))++end;
            if(end<source.size()&&source[end]==' ')++end;
            const size_t unitStart=end;
            while(end<source.size()&&((source[end]>='A'&&source[end]<='Z')||
                  (source[end]>='a'&&source[end]<='z')||source[end]=='%'))++end;
            if(end>unitStart&&end-unitStart<=5){
                const auto token=runWidth(ui,source.substr(start,end-start),size,bold);
                if(token<=width&&used+token>width){
                    lines.push_back(row);row.clear();used=0;wordStart=0;
                }
            }
        }
        if(!row.empty()&&used+advance>width){
            // Prefer a word boundary. Wide unbroken tokens and CJK can wrap
            // between glyphs, including on narrow tab labels.
            if(c>32&&c<127&&wordStart>0&&used-wordOffset+advance<=width){
                lines.push_back(row.substr(0,wordStart-1));
                row.erase(0,wordStart);
                used-=wordOffset;
            }else{
                lines.push_back(row);row.clear();used=0;
            }
            wordStart=0;
            if(c==' ')continue;
        }
        if(c=='\t')row+=' ';else row.append(source,start,i-start);
        used+=advance;
        if(c==' '&&row.size()>1){wordStart=row.size();wordOffset=used;}
        else if(c>=128)wordStart=0;
    }
    if(!row.empty()||lines.empty())lines.push_back(row);
    return lines;
}
Rect clipTo(Rect a,Rect b){
    int x=std::max(a.x,b.x),y=std::max(a.y,b.y);
    return {x,y,std::max(0,std::min(a.x+a.w,b.x+b.w)-x),
                std::max(0,std::min(a.y+a.h,b.y+b.h)-y)};
}
canvas::Paint paint(const string& name,double opacity){
    if(name.empty()||name=="none")return {};
    static const std::map<string,RGB> colors={
        {"ink",ink},{"muted",muted},{"paper",white},{"white",white},{"black",0},
        {"accent",blue},{"blue",blue},{"green",green},{"red",0xe04455},{"orange",0xf49a25}
    };
    auto it=colors.find(name);
    if(it==colors.end())return {};
    return {it->second,int(std::round(255*std::clamp(opacity,0.,1.)))};
}
string numberLabel(double value){
    char buf[40];
    std::snprintf(buf,sizeof buf,"%.6g",value);
    return buf;
}
double snapValue(const cp::Node& n,double value){
    return std::clamp(n.minimum+n.step*std::round((value-n.minimum)/n.step),n.minimum,n.maximum);
}
double luminance(RGB color){
    static const auto table=[](){
        std::array<double,256> levels{};
        for(int i=0;i<256;++i){
            double v=i/255.;
            levels[i]=v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);
        }
        return levels;
    }();
    return .2126*table[(color>>16)&255]+.7152*table[(color>>8)&255]+.0722*table[color&255];
}
double contrast(RGB a,RGB b){
    const double x=luminance(a)+.05,y=luminance(b)+.05;
    return std::max(x,y)/std::min(x,y);
}
// Preserve the hue where possible. Only negotiated, opaque labels can opt
// into a different text shade. Shapes and exact-coordinate artwork are untouched.
RGB readable(RGB color,RGB backdrop,double goal){
    if(contrast(color,backdrop)>=goal)return color;
    RGB toward=contrast(0,backdrop)>contrast(white,backdrop)?0:white;
    for(int i=1;i<16;i++){
        RGB adjusted=blend(color,toward,i*16);
        if(contrast(adjusted,backdrop)>=goal)return adjusted;
    }
    return toward;
}
}

string timeString(int minute) {
    char s[20];
    std::snprintf(s,sizeof s,"%02d:%02d",minute/60,minute%60);
    return s;
}
UI::UI(int w,int h,bool gridFrames):Raster(w,h),model(work::extent(w,h),gridFrames),unit(work::scale(w,h)),
    left(work::pixels(w,h).x),top(work::pixels(w,h).y){
    wallpaper();
}
void UI::wallpaper(){
    const int w=W,h=H;
    const bool dark=prefs.dark();
    for(int y=0;y<h;y++)for(int x=0;x<w;x++){
        float a=float(x)/w, b=float(y)/h;
        pixels[y*w+x]=dark?blend(blend(0x18253a,0x121b2b,int(a*245)),
                            blend(0x111925,0x13262c,int(a*a*255)),int(b*255)):
                      blend(blend(0xe8effd,0xf3f6fc,int(a*245)),
                            blend(0xf6f9fd,0xe4f3f5,int(a*a*255)),int(b*255));
    }
    const auto area=model.runtime.discover().area;
    const int size=std::max(1,px(.26));
    if(prefs.state.values[aios::settings::Grid])
    for(int y=gridY;y<=area.h;y+=pitch)for(int x=gridX;x<=area.w;x+=pitch)
    {
        const auto p=physical({x,y,0,0});
        box({p.x-size/2,p.y-size/2,size,size},dark?0x6684a9:0x92a6c1,size/2,dark?100:90);
    }
    background=pixels;
}
void UI::previewDrag(Id owner,int dxPixels,int dyPixels) {
    drag={};
    const auto& roots=model.view.root.children;
    auto n=std::find_if(roots.begin(),roots.end(),[owner](const cp::Node& v){return v.id==owner;});
    if(n==roots.end()||!n->visible||n->pinned||unit<=0)return;
    auto target=n->bounds;
    const int right=model.runtime.discover().area.w;
    if(snapAxis(target.x,dxPixels,unit,gridX,0,right-target.w,cloud) &&
       snapAxis(target.y,dyPixels,unit,gridY,cloud?work::top:legacyTop,
                (cloud?model.runtime.discover().area.h:legacyBottom)-target.h,cloud))
        drag={owner,target};
}
int UI::px(double vu) const {return int(std::round(vu*unit));}
double UI::adaptiveTextSize(const string& style,const string& text) const {
    // Reserve display type for short values. Emphasize a long result
    // without allowing it to dominate the rest of the composition.
    if(style=="result")return textWidthVU(text,3.,true)<=24?3.:2.2;
    if(style=="headline")return textWidthVU(text,3.,true)<=36?3.:2.55;
    if(style=="heading")return 2.55;
    if(style=="strong")return 2.2;
    if(style=="value")return 2.28;
    if(style=="note")return 1.82;
    if(style=="subtle")return 1.75;
    return 2.;
}
int UI::textWidthVU(const string& s,double sizeVU,bool bold) const {
    return int(std::ceil(runWidth(*this,s,px(sizeVU),bold)/std::max(.01,unit)-1e-8));
}
int UI::textLines(const string& s,double sizeVU,int widthVU,bool bold) const {
    return int(wrapGlyphs(*this,s,px(widthVU),px(sizeVU),bold).size());
}
Rect UI::physical(cp::Box b) const {
    const auto r=cp::project(b,unit);
    return {r.x+left,r.y+top,r.w,r.h};
}
#ifdef AIOS_ORBIT
std::vector<cp::Box> UI::externalAreas() const {
    auto areas=appHost ? appHost->areas() : std::vector<cp::Box>{};
#ifdef AIOS_WEB_CARDS
    if(cardsHost&&!checks)cardsHost->appendAreas(areas);
#endif
    if(!checks)for(const auto& w:windows.written)
        if((w.key.kind==canvas::wm::Kind::Linux||w.key.kind==canvas::wm::Kind::Launcher)&&!w.minimized)areas.push_back(w.box);
    if(!checks)for(const auto& v:folders.views)if(!v.minimized)areas.push_back(v.box);
    if(prefs.visible()&&!checks)areas.push_back(prefs.box);
    return areas;
}
#endif
void UI::label(string s,int x,int y,double vu,RGB color,int align,bool bold) {
    runText(s,x,y,px(vu),color,align,bold);
}
static bool roundedContains(Rect rect,int radius,int x,int y) {
    if(!rect.contains(x,y))return false;
    if(!radius)return true;
    // Measure at pixel centers, including the end caps of a floating pill.
    const int r=std::min({radius,rect.w/2,rect.h/2});
    const double dx=std::max(0.,r-.5-std::min(x-rect.x,rect.x+rect.w-1-x));
    const double dy=std::max(0.,r-.5-std::min(y-rect.y,rect.y+rect.h-1-y));
    return dx*dx+dy*dy<=r*r;
}
bool Hit::contains(int x,int y) const {
    return roundedContains(rect,radius,x,y)&&(!cardRadius||roundedContains(cardBounds,cardRadius,x,y));
}
bool Hit::overlaps(Rect other) const {
    const auto common=clipTo(rect,other);
    if(common.w<=0||common.h<=0)return false;
    return contains(std::clamp(rect.cx(),common.x,common.x+common.w-1),
                    std::clamp(rect.cy(),common.y,common.y+common.h-1));
}
Hit UI::hit(int x,int y) const {
    for(auto i=hits.rbegin();i!=hits.rend();++i)if(i->contains(x,y)){
        if(i->window.kind==canvas::wm::Kind::Linux&&i->action=="linux/content"&&
           windows.external&&!windows.external->accepts(i->window,x,y))continue;
        return *i;
    }
    return {{0,0,0,0},"",0};
}
void UI::add(Rect r,string action,Id owner,Id target,int radius) {
    auto area=clipTo(clip,r);
    if(area.w<=0||area.h<=0)return;
    hits.push_back({area,action,owner,target,model.view.revision,radius});
    if(focus==action&&!focus.empty()){
        int k=px(.28);
        line(r.x+k,r.y+r.h-k,r.x+r.w-k,r.y+r.h-k,blue,px(.3));
    }
}

cp::Box UI::answerPreview() const {
    const auto area=model.runtime.discover().area;
    const cp::Box preferred{area.w/2+6,area.h-8,32,6};
    // Reserve and paint the same slot. The in-flight answer must not cover
    // a manually placed card and revoke its reference on the next model call.
    for(int gap=6;area.w/2+gap+preferred.w<=area.w;++gap){
        for(int x:{area.w/2+gap,area.w/2-gap-preferred.w}){
            if(x<0)continue;
            auto slot=preferred;
            slot.x=x;
            if(dock.enabled&&work::underControls(slot,area.w,area.h))continue;
            const auto& roots=model.view.root.children;
            if(std::none_of(roots.begin(),roots.end(),[&](const auto& root){
                auto b=root.bounds;
                return root.visible&&b.x<slot.x+slot.w&&slot.x<b.x+b.w&&
                       b.y<slot.y+slot.h&&slot.y<b.y+b.h;
            }))return slot;
        }
    }
    return preferred;
}

int UI::timeSample(const string& source) const {
    if(!trialSource||source!=trialSource)return secondsOfDay;
    // Advance the hour by a quarter turn, the minute by a quarter turn,
    // or a digital reading by a second. Never mutate the system clock.
    return (secondsOfDay+(source=="timeA.hour"?10800:source=="timeA.minute"?900:1))%86400;
}

double UI::binding(const cp::Node& n,const string& port,double fallback){
    auto it=n.bindings.find(port);
    if(it==n.bindings.end())return fallback;
    const string& source=it->second;
    if(source.rfind("timeA.",0)!=0)return model.localValue(source);
    liveSeconds=true;
    if(source=="timeA.hour")return (timeSample(source)%43200)/120.;
    if(source=="timeA.minute")return (timeSample(source)%3600)/10.;
    if(source=="timeA.second")return (secondsOfDay%60)*6.;
    return fallback;
}

void UI::graphic(const cp::Node& n,Rect r,bool adaptive){
    for(const auto& m:n.marks){
        double degrees=m.rotation;
        if(!m.key.empty()){
            const auto port="mark/"+m.key+"/";
            if(!binding(n,port+"visible",1))continue;
            degrees+=binding(n,port+"rotation");
            if(observing){
                auto source=n.bindings.find(port+"rotation");
                if(source!=n.bindings.end())
                    observing->rotation(m,source->second,unit,r.x+px(m.px),r.y+px(m.py));
            }
        }
        const double angle=std::remainder(degrees,360.)*.017453292519943295;
        const double cs=std::cos(angle),sn=std::sin(angle);
        // The pivot is in graphic-local VU. Project once and clip after rotation.
        auto X=[&](double x,double y){return r.x+unit*(m.px+cs*(x-m.px)-sn*(y-m.py));};
        auto Y=[&](double x,double y){return r.y+unit*(m.py+sn*(x-m.px)+cs*(y-m.py));};
        auto fill=paint(m.fill,m.opacity),stroke=paint(m.stroke,m.opacity);
        const double x=X(m.x,m.y),y=Y(m.x,m.y);
        // Keep one changed sample per visible mark until the frame is written.
        // The final check rejects samples painted over by later elements.
        int u=std::lround(x),v=std::lround(y);
        if(observing&&m.type=="line"){
            u=std::lround((x+X(m.x2,m.y2))*.5);
            v=std::lround((y+Y(m.x2,m.y2))*.5);
        }else if(observing&&m.type=="rect"){
            auto offset=fill.opacity?m.w*.5:0.;
            u=std::lround(X(m.x+offset,m.y+m.h*.5));
            v=std::lround(Y(m.x+offset,m.y+m.h*.5));
        }else if(observing&&!fill.opacity)u=std::lround(x+m.r*unit);
        const bool sample=observing&&clip.contains(u,v)&&m.type!="text";
        const RGB before=sample?pixels[v*W+u]:0;
        if(m.type=="line"){
            segment(x,y,X(m.x2,m.y2),Y(m.x2,m.y2),m.width*unit,stroke);
        }else if(m.type=="point"||m.type=="circle"){
            double radius=m.r*unit;
            rounded(x,y,2*radius,2*radius,radius,0,fill,stroke,m.width*unit);
        }else if(m.type=="rect"){
            double a=m.x+m.w*.5,b=m.y+m.h*.5;
            rounded(X(a,b),Y(a,b),unit*m.w,unit*m.h,unit*m.radius,angle,fill,stroke,m.width*unit);
        }else if(m.type=="text"){
            int align=m.align=="center"?1:m.align=="right"?2:0;
            if(adaptive&&fill.opacity==255){
                const double shift=(1-align)*runWidth(*this,m.text,px(m.size),false)*.5;
                int cx=int(std::round(x+cs*shift)),cy=int(std::round(y+sn*shift));
                if(clip.contains(cx,cy))fill.color=readable(fill.color,pixels[cy*W+cx],m.size>=3?3.:4.5);
            }
            runText(m.text,int(std::round(x)),int(std::round(y)),px(m.size),fill.color,align,false,fill.opacity,angle);
            if(observing&&fill.opacity&&clip.contains(u,v)&&!m.text.empty()){
                observing->labels.emplace_back(n.id,size_t(&m-n.marks.data())+1);
                observing->caption(n,size_t(&m-n.marks.data())+1);
            }
        }
        if(sample&&before!=pixels[v*W+u]){
            const bool point=m.type=="point"||m.type=="circle";
            const bool red=point&&(fill.opacity?m.fill:m.stroke)=="red";
            probes.push_back({observing->id.root,size_t(v*W+u),pixels[v*W+u],point,red});
        }
    }
}

void UI::control(const cp::Node& n,Rect r,Id owner){
    const auto& palette=canvas::chrome(cardDark);
    const auto ink=palette.ink,dim=palette.dim,blue=palette.blue,pale=palette.pale;
    const bool hover=clip.contains(mx,my);
    const bool adapted=std::find(model.adaptedRoots.begin(),model.adaptedRoots.end(),owner)!=model.adaptedRoots.end();
    if(n.type=="switch"){
        const bool enabled=binding(n,"value")!=0;
        const int h=std::min(px(3.1),r.h),w=std::min(px(5.8),r.w);
        const int inset=std::max(1,px(.31)),d=h-inset*2;
        box({r.x,r.cy()-h/2,w,h},enabled?palette.primary:adapted?0x73849c:0xb7c5da,h/2);
        box({r.x+(enabled?w-inset-d:inset),r.cy()-d/2,d,d},white,d/2);
        label(n.text,r.x+w+px(1.15),r.cy(),1.95,hover?blue:ink);
    }else if(n.type=="button"){
        const bool primary=n.style=="primary";
        box(r,primary?(hover?0x254cce:palette.primary):(hover?palette.hover:pale),px(1.45));
        label(n.text,r.cx(),r.cy(),1.9,primary?white:blue,1,true);
    }else if(n.type=="slider"){
        double value=slider.target==n.id?slider.value:binding(n,"value");
        const int a=r.x+px(1.2),b=r.x+r.w-px(1.2);
        int y=r.cy();
        if(r.h>=px(5)){
            int labelY=r.y+px(1.25);
            label(n.text,r.x,labelY,1.8,dim);
            label(numberLabel(value),r.x+r.w,labelY,1.8,blue,2,true);
            y+=px(1.2);
        }
        int v=a+int(std::round((b-a)*std::clamp((value-n.minimum)/(n.maximum-n.minimum),0.,1.)));
        box({a,y-px(.35),b-a,px(.7)},adapted?0x73849c:edge,px(.35));
        box({a,y-px(.35),v-a,px(.7)},blue,px(.35));
        box({v-px(1.2),y-px(1.2),px(2.4),px(2.4)},blue,px(1.2));
        box({v-px(.74),y-px(.74),px(1.48),px(1.48)},white,px(.74));
    }
    add(r,"local/"+to_string(n.id),owner,n.id);
}

void UI::previewSlider(Id target,int pointerX){
    const auto* n=model.view.get(target);
    if(!n||n->type!="slider"||n->eventTarget.empty())return;
    auto r=physical(n->bounds);
    const int inset=px(1.2);
    double pos=std::clamp((pointerX-r.x-inset)/double(std::max(1,r.w-inset*2)),0.,1.);
    slider={target,model.view.revision,snapValue(*n,n->minimum+pos*(n->maximum-n->minimum))};
}

bool UI::activate(Id target,int direction){
    if(!target||panel!=Panel::None||model.runtime.captured())return false;
    const auto& scene=model.view;
    if(std::none_of(hits.begin(),hits.end(),[&](const Hit& h){
        return h.target==target&&h.revision==scene.revision;
    }))return false;
    const auto* n=scene.get(target);
    if(!n||n->eventTarget.empty())return false;
    const string kind=n->type;
    double value=0;
    if(kind=="slider"){
        if(slider.target&&slider.revision!=scene.revision){slider={};return false;}
        value=slider.target==target?slider.value:binding(*n,"value");
        if(direction){
            slider={target,scene.revision,snapValue(*n,value+direction*n->step)};
            return true;
        }
    }else if(direction)return false;
    else if(kind=="switch")value=!binding(*n,"value");
    else if(kind!="button")return false;
    slider={};
    // localEvent replaces the snapshot. Do not dereference n after this point.
    if(!model.localEvent(target,value))return false;
    if(!checks)std::fprintf(stderr,"CP local event=%llu type=%s node=%llu rev=%llu\n",
        static_cast<unsigned long long>(++eventSerial),kind.c_str(),
        static_cast<unsigned long long>(target),static_cast<unsigned long long>(scene.revision));
    return true;
}
void UI::surface(Rect r,int radiusVU,bool theme) {
    const auto& shell=canvas::chrome(darkChrome&&theme);
    shade({r.x,r.y+px(.85),r.w,r.h},px(3.5),24);
    box(r,darkChrome&&theme?shell.edge:0xdde6f0,px(radiusVU));
    int b=std::max(1,px(.12));
    box({r.x+b,r.y+b,r.w-2*b,r.h-2*b},shell.paper,px(radiusVU)-b);
}
void UI::icon(string t,int x,int y,RGB c){
    auto l=[&](double a,double b,double d,double e){
        line(x+px(a),y+px(b),x+px(d),y+px(e),c,float(unit*.23));
    };
    auto ring=[&](double start,double end,double radius){
        for(double a=start;a<end;a+=.22)
            l(std::cos(a)*radius,std::sin(a)*radius,std::cos(a+.22)*radius,std::sin(a+.22)*radius);
    };
    if(t=="power"){ring(-1,4.03,1.08);l(0,-1.45,0,-.1);}
    if(t=="clock"){ring(0,6.22,1.12);l(0,-.65,0,0);l(0,0,.53,.32);}
    if(t=="help"){ring(0,6.22,1.25);label("?",x,y,2,c,1,true);}
    if(t=="dismiss"||t=="closeExplorer"){l(-.8,-.8,.8,.8);l(.8,-.8,-.8,.8);}
    if(t=="pin"){
        l(.16,-1.25,1.25,-.16);l(.36,-1,-.7,-.3);l(1,-.36,.3,.7);
        l(-1,-.4,.4,1);l(-.3,.3,-1.25,1.25);
    }
    if(t=="clear"){
        l(-1,-.72,1,-.72);l(-.34,-1.1,.34,-1.1);l(-.76,-.36,-.62,1);
        l(.76,-.36,.62,1);l(-.62,1,.62,1);
    }
    if(t=="restore"){ring(-2.44,2.25,1.08);l(-.92,-1.35,-.92,-.42);l(-.92,-.42,-.13,-.42);}
    if(t=="analysis"){l(-1,.95,-1,-.27);l(0,.95,0,-1.12);l(1,.95,1,-.62);}
    if(t=="quiet"){l(-1.1,-.8,1,-.8);l(-1.1,0,1,0);l(-1.1,.8,.27,.8);}
    if(t=="camera"){
        l(-1.2,-.8,-.6,-.8);l(-.6,-.8,-.32,-1.1);l(-.32,-1.1,.38,-1.1);
        l(.38,-1.1,.62,-.8);l(.62,-.8,1.2,-.8);
        l(-1.2,-.8,-1.2,.87);l(1.2,-.8,1.2,.87);l(-1.2,.87,1.2,.87);
        ring(0,6.2,.47);
    }
}

// A theme illustration confined to the surface. Layout stays independent of it.
void UI::sky(Rect r){
    int rad=px(3);
    for(int j=0;j<r.h;j++){
        double dy=std::max(0.,rad-.5-std::min(j,r.h-1-j));
        int cut=rad-int(std::sqrt(rad*rad-dy*dy)+.5);
        RGB c=blend(0x142b61,0x3865cc,j*245/r.h);
        box({r.x+cut,r.y+j,r.w-2*cut,1},c);
    }
    int x=r.x+r.w-px(5.25),y=r.y+px(10.7);
    for(int i=0;i<23;i++){
        int xx=x+px(-9+(i*17%126)*.1),yy=y-px(2+(i*29%71)*.1);
        box({xx,yy,px(.21),px(.21)},white,1,80+i*7);
    }
    box({x-px(6.1),y-px(8.4),px(2.3),px(2.3)},0xffebb6,px(1.2));
    for(int i=0;i<13;i++){
        int h=px(.6+(i*13%23)*.11);
        box({x+px(i-9),y-h,px(.94),h},0x8cacfa,0,100);
    }
    for(int i=-1;i<=1;i+=2){
        line(x,y-px(7.9),x+i*px(.6),y-px(3.8),0xffc69f,px(.24));
        line(x+i*px(.6),y-px(3.8),x+i*px(2.3),y,0xff966f,px(.42));
    }
    for(int i=0;i<4;i++){
        int w=px(.8+.3*i);
        line(x-w,y-px(3.7-i*.77),x+w,y-px(3.7-i*.77),0xffd4a6,px(.21));
    }
    box({x-px(1.2),y-px(4.1),px(2.4),px(.64)},0xffede0,1);
    line(r.x+px(2),y+px(.8),r.x+r.w-px(2),y+px(.8),0x597fc7,px(.12));
}

void UI::chart(Rect r,Id owner){
    const int axis=r.x+px(10),span=r.w-px(15);
    const int topY=r.y+px(7),height=r.h-px(7);
    for(int i=0;i<3;i++){
        int x=r.x+px(i*12),y=r.y+px(1.7);
        box({x,y-px(.64),px(1.3),px(1.3)},series[i],px(.4));
        label(stageNames[i],x+px(2.3),y,1.92,dim);
        add({x,r.y,px(11),px(4)},"stage"+to_string(i),owner);
    }
    label("单位  ms",r.x+r.w,r.y+px(1.7),1.7,muted,2);
    for(int i=0;i<=4;i++){
        int x=axis+span*i/4;
        label(to_string(i*10),x,r.y+px(6.3),1.68,muted,1);
        line(x,topY+px(.8),x,r.y+r.h-px(.3),edge,px(.13));
    }
    Sample data[]={model.old,model.recent,model.forecast()};
    for(int row=0;row<3;row++){
        auto& v=data[row];
        int h=std::min(px(4.6),height/5),y=topY+height*(2*row+1)/6;
        label(v.label,r.x,y,2.1,row==2?blue:ink,0,true);
        int x=axis,elapsed=0;
        for(int i=0;i<3;i++){
            elapsed+=v.ms[i];
            int end=axis+span*elapsed/40;
            if(end<=x)continue;
            Rect b{x,y-h/2,std::max(1,end-x-px(.24)),h};
            RGB c=series[i];
            if(row==2)c=blend(c,white,137);
            if(b.contains(mx,my))c=blend(c,ink,32);
            box(b,c,px(.75));
            if(row==2&&i==2){
                for(int j=px(.7);j<b.w-px(1.7);j+=px(1.2))
                    line(x+j,b.y+h-px(.42),x+j+px(1.18),b.y+px(.42),0xffdb9d,px(.3));
            }
            if(b.w>px(3))label(to_string(v.ms[i]),b.cx(),y,1.95,(row==2||i==2)?ink:white,1,true);
            if(row==1&&model.selected.stage==stageKeys[i]){
                line(b.x+px(.4),b.y+h+px(.45),b.x+b.w-px(.4),b.y+h+px(.45),ink,px(.25));
            }
            add(b,"stage"+to_string(i),owner);
            x=end;
        }
        label(to_string(v.total())+" ms",x+px(1),y,2.04,row==2?blue:ink,0,true);
    }
}

} // namespace demo

#include "assist_proof.hpp"

namespace demo {
static bool authoredArtwork(const cp::Node& n){
    return n.type=="graphic"||n.style=="sky"||
        std::any_of(n.children.begin(),n.children.end(),authoredArtwork);
}
void UI::element(const cp::Node& n,Id owner,int dxVU,int dyVU) {
    if(!n.visible||!binding(n,"visible",1))return;
    auto b=n.bounds;
    b.x+=dxVU;b.y+=dyVU;
    Rect r=physical(b);
    Rect previous=clip;
    bool topLevel=n.id==owner;
    const bool assistant=std::find(model.adaptedRoots.begin(),model.adaptedRoots.end(),owner)!=model.adaptedRoots.end();
    if(topLevel) {
        cardDark=darkChrome&&!authoredArtwork(n);
        if(n.style=="sky")sky(r);else surface(r,assistant?2:3,cardDark);
        add(r,"drag",owner,0,px(assistant?2:3));
    }
    const auto& palette=canvas::chrome(cardDark);
    const auto ink=palette.ink,dim=palette.dim,muted=palette.muted,blue=palette.blue,pale=palette.pale;
    clip=clipTo(clip,r);
    if(observing&&(clip.w!=r.w||clip.h!=r.h))observing->clear=false;
    if(clip.w<=0||clip.h<=0){clip=previous;return;}
    if(observing&&!n.internal)observing->rendered.push_back(n.id);
    bool over=r.contains(mx,my);
    int x=r.x,y=r.cy();
    if(n.style=="sunken")box(r,cardDark?palette.field:0xf3f7fc,px(1.8));
    // The reference pass draws the same frame, separators and headings,
    // without any of the data, artwork or controls that must be visible.
    if(checks&&checks->decorationOnly&&
       (n.type=="graphic"||!n.eventTarget.empty()||
        (n.type=="text"&&!n.isHeading()))){
        clip=previous;
        return;
    }
    // A full-bleed graphic or control must respect its containing card even
    // when the child has square corners. Keep the painted shell as backdrop.
    const auto firstChildHit=hits.size();
    std::optional<canvas::RoundedFrame> mask;
    if(topLevel&&cloud&&!n.internal)mask.emplace(*this,r,px(assistant?2:3));
    if(observing&&(n.type=="text"||n.type=="button"||n.type=="switch"||n.type=="slider"))
        observing->caption(n);
    if(n.type=="graphic"){
        graphic(n,r,assistant);
    }else if(!n.eventTarget.empty()){
        control(n,r,owner);
    }else if(n.action.empty()&&(n.type=="button"||n.type=="switch"||n.type=="slider")){
        // An unbound control must never inherit the legacy alarm or chart behavior.
        box(r,cardDark?palette.field:0xf3f7fc,px(1.35));
        label(n.text,r.cx(),y,1.85,muted,1);
    }else if(n.name=="explorerTitle"||n.name.rfind("explorerBody",0)==0){
        bool title=n.name=="explorerTitle";
        double size=title?2.55:2.15;
        int pad=title?0:px(2.5),limit=title?2:4;
        auto rows=wrapGlyphs(*this,n.text,r.w-2*pad-px(2.5),px(size));
        if(int(rows.size())>limit){rows.resize(limit);rows.back()+="...";}
        int step=px(title?2.9:3.5);
        int first=y-step*(int(rows.size())-1)/2;
        for(const auto& row:rows){
            label(row,x+pad,first,size,ink,0,title);
            first+=step;
        }
    }else if(n.type=="text"){
        auto t=n.text;
        auto textPort=n.bindings.find("text");
        bool localTime=textPort!=n.bindings.end()&&textPort->second=="timeA.hms";
        if(localTime){
            liveSeconds=true;
            const auto seconds=timeSample(textPort->second);
            t=timeString(seconds/60)+":"+(seconds%60<10?"0":"")+to_string(seconds%60);
        }else if(textPort!=n.bindings.end())t=numberLabel(binding(n,"text"));
        if(n.data=="time.jst")t=now;
        if(n.data=="camera.delta")t=model.summary();
        if(n.data=="camera.detail")t=model.explanation();
        if(n.data=="whatif.wait")t=to_string(model.simulatedWait)+" ms";
        if(n.data=="whatif.total")t=to_string(model.forecast().total())+" ms";
        if(n.data=="whatif.saved")t="减少 "+to_string(model.recent.total()-model.forecast().total())+" ms";
        if(n.data=="camera.selected") {
            int i=model.selected.stage==stageKeys[0]?0:model.selected.stage==stageKeys[1]?1:2;
            auto diff=model.recent.ms[i]-model.old.ms[i];
            t=stageNames[i]+"     "+to_string(model.old.ms[i])+" ms   →   "+
              to_string(model.recent.ms[i])+" ms     +"+to_string(diff)+" ms";
            box({x,y-px(1),px(.6),px(2)},series[i],px(.3));
            x+=px(1.75);
        }
        auto s=n.style;
        if(observing&&!t.empty()&&!n.isHeading()){
            observing->body=true;
            observing->hms|=localTime&&n.data.empty();
            if(textPort==n.bindings.end()&&n.data.empty())observing->labels.emplace_back(n.id,0);
        }
        if(localTime){
            // Style changes must affect the bound digits too. Keep the
            // default clock reading stable and centred between ticks.
            const auto size=s.empty()||s=="label"?3.:adaptiveTextSize(s,t);
            const bool subdued=s=="note"||s=="subtle";
            label(t,r.cx(),y,std::min(size,n.bounds.h*.78),s=="value"?blue:subdued?dim:ink,1,!subdued);
        }else if(assistant&&n.data.empty()&&textPort==n.bindings.end()){
            const bool strong=s=="heading"||s=="headline"||s=="strong"||s=="value"||s=="result";
            const double size=adaptiveTextSize(s,t);
            const auto rows=wrapGlyphs(*this,t,px(b.w),px(size),strong);
            const int step=px(std::ceil(size*1.16));
            int center=y-int(rows.size()-1)*step/2;
            for(const auto& row:rows){
                label(row,s=="value"?x+r.w:x,center,size,
                      s=="value"?blue:strong?ink:dim,s=="value"?2:0,strong);
                center+=step;
            }
        }else if(s=="title"){
            box({x,y-px(2),px(4),px(4)},pale,px(1));
            icon("camera",x+px(2),y,blue);label(t,x+px(5.5),y,2.67,ink,0,true);
        }else if(s=="badge"||s=="delta"){
            box(r,s=="badge"?0xfff4e2:0xe4f6ee,px(2));
            label(t,r.cx(),y,s=="badge"?1.67:1.85,s=="badge"?0x905002:green,1,true);
        }else if(s=="headline")label(t,x,y,3.35,ink,0,true);
        else if(s=="heading")label(t,x,y,2.55,ink,0,true);
        else if(s=="strong")label(t,x,y,2.2,ink,0,true);
        else if(s=="result")label(t,x,y,4.6,ink,0,true);
        else if(s=="value")label(t,x+r.w,y,2.28,blue,2,true);
        else if(s=="caption")label(t,x+px(.65),y,1.8,0xe5edff,0,true);
        else if(s=="clock")label(t,x+px(.45),y-px(.5),5.35,white,0,true);
        else label(t,x,y,s=="note"?1.82:s=="subtle"?1.68:2,dim);
    }else if(n.type=="bars")chart(r,owner);
    else if(n.type=="button") {
        if(n.style=="icon"){
            auto win=model.view.get(owner);
            bool on=n.action=="pin"&&win&&win->pinned;
            if(on||over)box(r,pale,px(1.6));
            icon(n.action,r.cx(),y,on?blue:dim);
        }else if(n.action.rfind("browse",0)==0){
            bool active=n.action=="browse"+to_string(model.explorerIndex);
            box(r,active?palette.primary:(over?palette.hover:pale),px(1.6));
            auto rows=wrapGlyphs(*this,n.text,r.w-px(2.6),px(1.85));
            if(rows.size()>2){rows.resize(2);rows.back()+="...";}
            int first=y-(rows.size()==2?px(1.12):0);
            for(const auto& row:rows){
                label(row,r.cx(),first,1.85,active?white:blue,1,true);
                first+=px(2.24);
            }
        }else if(n.style=="glass"){
            box(r,white,px(1.5),over?65:36);
            label(n.text,r.cx(),y,1.88,white,1,true);
        }else{
            if(over||n.style!="small")box(r,over?0xe2ebff:white,px(1.3));
            label(n.text,r.cx(),y,1.85,blue,1,true);
        }
        add(r,n.action,owner);
    }else if(n.type=="switch"){
        box({x,y-px(1.4),px(5.2),px(2.8)},alarm.ready&&alarm.enabled?0x12b899:0x6f8bc9,px(1.4));
        box({x+px(alarm.ready&&alarm.enabled?2.72:.3),y-px(1.1),px(2.2),px(2.2)},white,px(1.1));
        label(alarm.ready?(alarm.enabled?timeString(alarm.minute)+"  工作日":n.text):"暂不可用",
            x+px(6.25),y,1.75,white);
        add(r,n.action,owner);
    }else if(n.type=="slider"){
        int a=x+px(1.2),b=x+r.w-px(1.2);
        int v=a+(b-a)*model.simulatedWait/model.recent.ms[2];
        box({a,y-px(.4),b-a,px(.8)},edge,px(.4));
        box({a,y-px(.4),v-a,px(.8)},blue,px(.4));
        box({v-px(1.2),y-px(1.2),px(2.4),px(2.4)},blue,px(1.2));
        box({v-px(.68),y-px(.68),px(1.36),px(1.36)},white,px(.68));
        add(r,n.action,owner);
    }else if(n.type=="rule")box({x,y,r.w,std::max(1,px(.12))},edge);
    for(const auto& child:n.children)element(child,owner,dxVU,dyVU);
    if(mask){
        mask->finish();
        for(auto i=firstChildHit;i<hits.size();++i){
            hits[i].cardBounds=r;
            hits[i].cardRadius=px(assistant?2:3);
        }
    }
    clip=previous;
    if(topLevel&&!checks)BoardControls::draw(*this,n,r);
}

void UI::toolbar() {
    const auto& shell=canvas::chrome(darkChrome);
    const auto area=model.runtime.discover().area;
    const int extra=area.w-work::width;
    const auto bar=physical({0,0,area.w,work::top});
    const int cy=bar.cy();
    auto X=[&](double x){return left+px(x);};
    box({0,0,W,bar.y+bar.h},darkChrome?0x151f30:0xfafcff);
    box({0,bar.y+bar.h-1,W,1},darkChrome?shell.edge:0xd6e0ef);
    for(int i=-1;i<=1;++i){
        const int y=cy+px(i*.96);
        line(X(2.1),y+px(.38),X(3.35),y-px(.38),shell.blue,px(.46));
        line(X(3.35),y-px(.38),X(4.6),y+px(.38),shell.blue,px(.46));
    }
    label("AIOS",X(6),cy,2.4,shell.ink,0,true);
    auto divider=[&](int x){box({X(x),cy-px(1.12),1,px(2.24)},darkChrome?shell.edge:0xd1dceb);};
    divider(14);
    const bool layout=layoutPending&&!working;
    const bool assist=!working&&(model.quiet||model.dismissed);
    const bool offer=!typing&&!reading&&!drag.owner&&panel==Panel::None&&(layout||assist);
    // Let a short-lived status use the subtitle on narrow displays. It
    // must not move a button between pointer down and release.
    const bool arrange=organizer&&!offer&&!drag.owner&&!checks;
    const bool subtitle=personal&&extra<(arrange?24:12)&&!offer&&!drag.owner&&(arrival||!model.notice.empty());
    if(!subtitle)label("Living Canvas",X(15.5),cy,1.82,shell.dim);
    const auto language=physical({29,0,6,work::top});
    const bool active=ime.language!=canvas::input::Language::English;
    const bool over=language.contains(mx,my);
    box({language.x,language.y+px(1),language.w,language.h-2*px(1)},
        over?shell.hover:active?shell.pale:shell.field,px(1.25));
    label(ime.label(),language.cx(),cy,1.92,active||over?shell.blue:shell.dim,1,true);
    if(!checks&&panel==Panel::None)add(language,"ime/cycle");
#ifdef AIOS_ORBIT
    if(appHost&&!checks)appHost->drawRestore(*this);
#endif
    auto action=[&](int x,int w,const string& title,const string& name,bool accent){
        const auto r=physical({x,0,w,work::top});
        const bool hover=r.contains(mx,my);
        if(accent||hover)
            box({r.x,r.y+px(.85),r.w,r.h-2*px(.85)},hover?shell.hover:darkChrome?shell.pale:0xeaf1ff,px(2.2));
        label(title,r.cx(),cy,1.76,accent||hover?shell.blue:shell.dim,1,true);
        add(r,name);
    };
    const Rect old=clip;
    // Keep transient status in the same strip, outside the app restore slot.
    auto statusText=[&](int x,int w,const string& text,RGB color){
        if(text.empty()||w<4)return;
        const auto r=physical({x,0,w,work::top});
        clip=clipTo(old,r);
        const auto lines=wrapGlyphs(*this,text,r.w-px(2),px(1.75));
        if(!lines.empty())label(lines.front()+(lines.size()>1?"…":""),r.cx(),cy,1.75,color,1);
        clip=old;
    };
    // Keep all three local entries reachable during narrow-screen notices
    // and layout offers. Only a live drag needs the full coordinate strip.
    const bool compact=extra<12&&offer;
    const int cell=compact?8:arrange&&extra<6?11:12;
    const int arrangeX=50+3*cell;
    const int arrangeWidth=extra<6?9:13;
    const int statusStart=!personal?50:drag.owner?62:arrangeX+(arrange?arrangeWidth:0);
    if(personal){
        const auto count=dueCount>99?"99+":to_string(dueCount);
        auto entry=[&](int slot,const string& name,const string& text,const string& shortText,bool accent){
            const int x=50+slot*cell;
            if(!working&&!typing&&panel==Panel::None)
                action(x,cell,compact?shortText:text,name,accent);
            else statusText(x,cell,compact?shortText:text,accent?shell.blue:shell.dim);
        };
        entry(0,"inbox",dueCount?"到期  "+count:"提醒   F4",dueCount?"到期 "+count:"提醒 F4",dueCount>0);
        if(!drag.owner){
            entry(1,"library","资料   F5","资料 F5",false);
            entry(2,"preferences","设置   F6","设置 F6",prefs.visible());
        }
    }
    if(arrange&&panel==Panel::None&&!working&&!typing){
        auto r=physical({arrangeX,0,arrangeWidth-3,work::top});
        auto more=physical({arrangeX+arrangeWidth-3,0,3,work::top});
        const bool hover=r.contains(mx,my),menu=more.contains(mx,my);
        box({r.x,r.y+px(.95),r.w+more.w,r.h-2*px(.95)},hover||menu?shell.hover:shell.pale,px(1.5));
        label(arrangeWidth==9?"整理":"整理  F8",r.cx(),cy,1.78,shell.blue,1,true);
        box({more.x,cy-px(.85),1,px(1.7)},shell.edge);
        line(more.cx()-px(.61),cy-px(.3),more.cx(),cy+px(.28),shell.blue,px(.19));
        line(more.cx(),cy+px(.28),more.cx()+px(.61),cy-px(.3),shell.blue,px(.19));
        add(r,"organize/balanced");add(more,"layout");
    }
    if(offer){
        if(layout)action(75+extra,17,"预览布局   G","layout",true);
        else action(75+extra,17,"允许辅助绘图","resume-visuals",true);
    }
    if(subtitle)
        statusText(15,14,arrival?"新提醒   ·   F4":model.notice,arrival?shell.blue:shell.ink);
    else if(arrival&&!drag.owner&&!offer)
        statusText(statusStart,92-statusStart+extra,"新提醒   ·   F4",shell.blue);
    else if(drag.owner)
        statusText(statusStart,92-statusStart+extra,"网格吸附   "+to_string(drag.target.x)+", "+to_string(drag.target.y)+
                   " VU   ·   Esc 取消",shell.blue);
    else if(!working&&!offer&&model.notice.empty()&&selectedView&&model.view.get(selectedView))
        statusText(statusStart,92-statusStart+extra,extra<6?"选中":"已选中窗口",shell.blue);
    else statusText(statusStart,(offer?74:92)-statusStart+extra,model.notice,shell.ink);
    if(enabled&&!working&&!typing&&panel==Panel::None)
        action(93+extra,13,"上下文   K","context",false);
    if(credential.available&&!enabled&&!working&&!typing&&panel==Panel::None)
        action(106+extra,18,"DeepSeek API Key","connect-key",true);
    else statusText(106+extra,18,enabled?modelName:date,shell.dim);
    divider(125+extra);
    box({X(127+extra),cy-px(.48),px(.96),px(.96)},offlineCanvas?shell.dim:connected?shell.green:0xdb9139,px(.48));
    label(offlineCanvas?"离线模式":connected?"网络已连接":"等待网络",X(129+extra),cy,1.7,shell.dim);
    label(enabled?"云端开启":"云端关闭",X(139+extra),cy,1.7,enabled?shell.blue:shell.dim);
    divider(147+extra);
    for(int i=0;i<2;++i){
        const auto r=physical({148+extra+i*6,0,6,work::top});
        const string name=i?"power":"help";
        const bool hover=r.contains(mx,my);
        if(hover)box({r.x+px(.6),r.y+px(.6),r.w-2*px(.6),r.h-2*px(.6)},shell.pale,px(2.4));
        icon(name,r.cx(),cy,hover?shell.blue:shell.dim);
        add(r,name);
    }
}

#include "settings_paint.hpp"
#include "answer_paint.hpp"
#include "folder_paint.hpp"
#include "file_paint.hpp"
#ifdef AIOS_ORBIT
#include "download_paint.hpp"
#endif

void UI::controls() {
    if(cloud){toolbar();return;}
    int x=left+px(8), y=top+px(7.25);
    for(int i=0;i<3;i++){
        int yy=y+px((i-1)*1.34);
        line(x+px(.5),yy+px(.6),x+px(2),yy-px(.4),blue,px(.67));
        line(x+px(2),yy-px(.4),x+px(3.6),yy+px(.6),blue,px(.67));
    }
    label("AIOS",x+px(5.3),y,3.1,ink,0,true);
    box({x+px(15.3),y-px(1.4),px(.12),px(2.8)},0xb8c6dd);
    label("Living Canvas",x+px(17.4),y,2.26,dim);
    label(date,left+px(135),y,1.97,dim,2);
    for(int i=0;i<2;++i){
        auto r=physical({139+i*8,4,6,6});
        string t=i?"power":"help";
        if(r.contains(mx,my))box(r,white,px(2));
        icon(t,r.cx(),r.cy(),dim);
        add(r,t);
    }
    if(model.view.root.children.empty()){
        label("画布已清空",W/2,H/2-px(3),3.8,ink,1,true);
        label("按 R 恢复布局，已保存的数据不受影响",W/2,H/2+px(3),2.1,dim,1);
    }else if(model.quiet&&!model.view.find("analysis")){
        label(model.summary(),left+px(10),top+px(41),3.05,ink,0,true);
        label("基于示例数据    ·    选择下方的相机分析可展开图解",left+px(10),top+px(47),2,dim);
    }
    Rect dock=physical({46,88,68,8});
    surface(dock);
    struct Item {int start,width; string id,title; bool on;};
    Item items[]={
        {47,13,"clock","时钟",bool(model.view.find("clock"))},
        {61,17,"analysis","相机分析",bool(model.view.find("analysis"))},
        {79,15,"quiet","仅文字",model.quiet},
        {95,6,"clear","",false},{102,11,"restore","复位",false}
    };
    for(auto& a:items){
        Rect r=physical({a.start,89,a.width,6});
        if(a.on||r.contains(mx,my))box(r,a.on?pale:0xf4f6f8,px(2));
        int ix=a.title.empty()?r.cx():r.x+px(a.id=="restore"?2.7:3.1);
        icon(a.id,ix,r.cy(),a.on?blue:dim);
        label(a.title,ix+px(2.35),r.cy(),1.94,a.on?blue:ink,0,true);
        add(r,a.id);
    }
    y=dock.cy();
    box({x,y-px(.5),px(1),px(1)},0x16a183,px(.5));
    label("本地运行",x+px(2),y,1.78,dim);
    label("Canvas Protocol   0.1",left+px(152),y,1.78,muted,2);
}

// The display owns all caret locations. Store only whole UTF-8 boundaries,
// in pixels from the last rendered text, including the current horizontal pan.
void UI::placeCursor(canvas::input::Editor& field,int x,int y,bool extend) {
    if(stops.empty())return;
    auto distance=[&](const auto& s){
        return int64_t(std::abs(y-s.y))*100000+std::abs(x-s.x);
    };
    auto best=std::min_element(stops.begin(),stops.end(),[&](auto a,auto b){
        return distance(a)<distance(b);
    });
    field.caret=best->offset;
    if(!extend)field.anchor=field.caret;
    field.clamp();
}
void UI::editBox(canvas::input::Editor& field,Rect area,double size,int rows) {
    const auto& colors=canvas::chrome(darkChrome);
    const auto old=clip;
    clip=clipTo(clip,area);
    stops.clear();
    field.clamp();
    const auto& value=field.draft;
    const auto a=std::min(field.caret,field.anchor),b=std::max(field.caret,field.anchor);
    const int height=px(3.1),font=px(size);
    int current=int(std::count(value.begin(),value.begin()+field.caret,'\n'));
    int first=std::max(0,current-rows+1);
    for(int row=0,start=0;row<first+rows;++row){
        auto end=field.lineEnd(start);
        if(row>=first){
            const int y=area.cy()+(2*(row-first)+1-rows)*height/2;
            const auto lineText=value.substr(start,end-start);
            const auto cursor=std::clamp(field.caret,size_t(start),end);
            const int width=int(std::ceil(runWidth(*this,lineText,font,false)));
            const int offset=int(std::round(runWidth(*this,value.substr(start,cursor-start),font,false)));
            const int leftEdge=area.x+2-std::max(0,std::min(width,offset+px(2))-area.w+5);
            double x=leftEdge;
            for(size_t i=start;;){
                int pos=int(std::round(x));
                stops.push_back({pos,y,i});
                if(i==field.caret){
                    imeX=pos;imeY=y;
                    box({pos-1,y-font*2/3,std::max(2,px(.17)),font*4/3},colors.blue);
                }
                if(i==end)break;
                const auto from=i;
                x+=glyphAdvance(*this,codepoint(value,i),font,false);
                if(from>=a&&from<b)
                    box({pos,y-height/2,int(std::round(x))-pos,height},colors.blue,0,65);
            }
            label(lineText,leftEdge,y,size,colors.ink);
        }
        if(end==value.size())break;
        start=int(end+1);
    }
    clip=old;
}

// No client, template, model or trial renderer ever receives the preedit.
void UI::candidates() {
    if(!ime.active()||checks)return;
    const auto& colors=canvas::chrome(darkChrome);
    const auto old=clip;
    const auto first=ime.page(),last=std::min(first+ime.pageSize,ime.choices.size());
    int widths[canvas::input::Method::pageSize]{};
    int sum=0;
    for(size_t i=first;i<last;++i){
        int w=std::clamp(textWidthVU(ime.choices[i].text,2.1)+6,9,25);
        widths[i-first]=w;sum+=w;
    }
    int total=std::max(sum+3,45);
    int w=px(total),h=px(11);
    int x=std::clamp(imeX-px(3),px(1),std::max(px(1),W-w-px(1)));
    int y=imeY+px(3);
    if(typing)y=H-px(10+3*std::min(3,int(std::count(prompt.draft.begin(),prompt.draft.end(),'\n'))))-h;
    else if(y+h>H-px(1))y=imeY-px(3)-h;
    y=std::clamp(y,px(6.3),H-h);
    Rect panelBox{x,y,w,h};
    shade(panelBox,px(1.4),55);
    box(panelBox,colors.edge,px(1.65));
    box({x+1,y+1,w-2,h-2},colors.paper,px(1.65));
    add(panelBox,"ime/border");
    int cy=y+px(2.7);
    label(ime.zh()?"拼音":"かな",x+px(1.7),cy,1.58,colors.dim);
    const auto& preview=!ime.zh()&&ime.converting&&ime.selected<ime.choices.size()?ime.choices[ime.selected].text:ime.preedit;
    clip=clipTo(old,{x+px(6),y,w-px(21),px(5)});
    int edge=std::min(0,clip.w-int(std::ceil(runWidth(*this,preview,px(2.02),false))));
    label(preview,clip.x+edge,cy,2.02,colors.ink);
    clip=old;
    auto pages=(ime.choices.size()+ime.pageSize-1)/ime.pageSize;
    if(pages>1){
        label(to_string(first/ime.pageSize+1)+"/"+to_string(pages),x+w-px(10.8),cy,1.5,colors.dim,1);
        for(int i=0;i<2;++i){
            Rect target{x+w-px(8-i*4),y,px(4),px(5)};
            if(target.contains(mx,my))box(target,colors.hover,px(1));
            label(i?">":"<",target.cx(),cy,2,colors.blue,1,true);
            add(target,i?"ime/next":"ime/prev");
        }
    }
    box({x+px(1.5),y+px(5.1),w-px(3),1},colors.edge);
    int cur=0;
    for(size_t i=first;i<last;++i){
        int width=widths[i-first];
        Rect r{x+px(cur+1.5),y+px(5.7),px(width),px(4.6)};
        cur+=width;
        bool chosen=i==ime.selected;
        if(chosen||r.contains(mx,my))box(r,chosen?colors.primary:colors.hover,px(1.1));
        label(to_string(i-first+1),r.x+px(1),r.cy(),1.54,chosen?white:colors.dim);
        clip=clipTo(old,{r.x+px(3),r.y,r.w-px(3.4),r.h});
        label(ime.choices[i].text,clip.x,r.cy(),2.1,chosen?white:colors.ink);
        clip=old;
        add(r,"ime/pick/"+to_string(i));
    }
}

void UI::cloudControls() {
    const auto& shell=canvas::chrome(darkChrome);
    const auto area=model.runtime.discover().area;
    const int dx=area.w/2-work::orbX,dy=area.h-work::bottom;
    auto dock=[&](cp::Box b){b.x+=dx;b.y+=dy;return physical(b);};
    auto X=[&](double v){return left+px(v+dx);};
    auto Y=[&](double v){return top+px(v+dy);};
    auto star=[&](double x,double y,double size,RGB color){
        int r=std::max(1,px(size));
        for(int i=-r;i<=r;++i){
            double d=1-std::sqrt(double(std::abs(i))/r);
            int span=int(std::round(d*d*r));
            box({X(x)-span,Y(y)+i,2*span+1,1},color);
        }
    };
    const int cy=Y(work::orbY);

    // Expand from a single anchored orb. Keep native controls and the working
    // area live while typing. Proportional glyph widths determine the length.
    const auto& draft=prompt.draft;
    double extent=0;
    int rows=0;
    for(size_t i=0;;){
        const auto end=prompt.lineEnd(i);
        extent=std::max(extent,runWidth(*this,draft.substr(i,end-i),px(2.02),false)/unit);
        ++rows;
        if(end==draft.size())break;
        i=end+1;
    }
    rows=std::min(rows,4);
    const int width=typing?std::clamp(int(std::ceil(extent+15)),attachmentName.empty()?30:52,76):8;
    const int extraHeight=typing?(rows-1)*3:0;
    const auto bar=dock({work::orbX-width/2,work::orbY-4-extraHeight,width,8+extraHeight});
    const int cx=typing?bar.x+bar.w-px(4):X(work::orbX);
    const int r=px(work::orbRadius);
    Rect orb{cx-r,cy-r,r*2,r*2};
    if(typing){
        const int radius=px(4);
        box(bar,prompt.overflow?0xc14944:0x7091bd,radius,150);
        box({bar.x+1,bar.y+1,bar.w-2,bar.h-2},shell.paper,radius-1,245);
        if(draft.empty())label("输入问题",bar.x+px(3.6),cy,1.83,shell.muted);
        editBox(prompt,{bar.x+px(3),bar.y,bar.w-px(12),bar.h},2.02,rows);
        add(bar,"edit",0,0,radius);
        if(enabled&&attachmentName.empty()){
            Rect pick{bar.x-px(7),cy-px(2.8),px(5.6),px(5.6)};
            box(pick,shell.paper,px(2.8),248);
            line(pick.cx()-px(1.08),cy,pick.cx()+px(1.08),cy,shell.blue,px(.28));
            line(pick.cx(),cy-px(1.08),pick.cx(),cy+px(1.08),shell.blue,px(.28));
            add(pick,"pick-file",0,0,px(2.8));
        }else if(!attachmentName.empty()){
            Rect tag{bar.x,bar.y-px(6.6),bar.w,px(5.6)};
            box(tag,shell.paper,px(1.75),252);
            const auto old=clip;
            clip=clipTo(old,{tag.x+px(1.6),tag.y,tag.w-px(8),tag.h});
            label(preparingAttachment?"正在读取 · 点按取消":("随问题发送给 DeepSeek   "+attachmentName),
                  clip.x,tag.cy(),1.72,shell.dim);
            clip=old;
            icon("dismiss",tag.x+tag.w-px(3),tag.cy(),shell.dim);
            add(tag,"detach",0,0,px(1.75));
        }
    }
    // A launcher is a Canvas card. The prompt remains available for asking
    // the model to edit the design while the user is looking at it.
    add(orb,listening?"mic-cancel":working?"stop":typing?(draft.empty()&&!ime.active()?"close-chat":"send"):"prompt",0,0,r);
    const bool hovering=!hits.empty()&&hits.back().contains(mx,my);
    const int alpha=working||typing||listening?244:hovering?220:162;
    // Blend directly with the current scene. No opaque backing or bottom dock.
    for(int y=-r;y<r;y++)for(int x=-r;x<r;x++){
        double d=std::hypot(x+.5,y+.5)/r;
        if(d>1)continue;
        double glow=std::max(0.,1.-std::hypot(x/double(r)+.39,y/double(r)+.55)*.78);
        auto tint=blend(0x3633bb,0x3975fc,int(255*(1.-d*.75)));
        tint=blend(tint,0x65efe3,int(235*glow*glow));
        if(listening)tint=blend(0x007366,0x16bea5,int(255*glow));
        if(d>.93)tint=blend(tint,white,85);
        dot(cx+x,cy+y,tint,int(alpha*std::min(1.,(1.-d)*r+.5)));
    }
    if(listening){
        for(int i=-2;i<=2;i++){
            const int h=px(.36+(3-std::abs(i))*(.12+micLevel*.042));
            box({cx+px(i*.68)-px(.19),cy-h,px(.38),2*h},white,px(.2));
        }
    }else if(working)box({cx-px(.83),cy-px(.83),px(1.66),px(1.66)},white,px(.35));
    else if(typing&&(!draft.empty()||ime.active())){
        line(cx,cy-px(1.2),cx,cy+px(1.2),white,px(.32));
        for(int sign:{-1,1})line(cx,cy-px(1.2),cx+sign*px(1.1),cy,white,px(.32));
    }else{
        star((cx-left)/unit-dx-.14,work::orbY+.12,1.65,white);
        star((cx-left)/unit-dx+1.07,work::orbY-1.01,.58,white);
    }
    if(speaking&&panel==Panel::None){
        Rect stop{bar.x-px(typing?25:26),cy-px(2.5),px(16),px(5)};
        box(stop,shell.paper,px(2.5),246);
        box({stop.x+px(2),cy-px(.67),px(1.34),px(1.34)},0x4371ed,px(.24));
        label("停止朗读",stop.x+px(5),cy,1.8,shell.ink);
        add(stop,"silence",0,0,px(2.5));
    }
    if(typing||panel!=Panel::None)return;
    if(listening||!mediaStatus.empty()){
        Rect status{cx+px(4),cy-px(2.65),px(listening?44:29),px(5.3)};
        box(status,shell.paper,px(2.65),248);
        label(listening?"正在聆听 · 说完自动发到云端 · 点按取消":
              cleaningUpload?mediaStatus:mediaStatus+" · 点按取消",
              status.cx(),status.cy(),1.72,shell.ink,1);
        add(status,listening?"mic-cancel":cleaningUpload?"blocked":"stop",0,0,px(2.65));
        return;
    }
    if(this->dock.open)return;
    if(!transcript.open){
        if(!answer.empty()||working||!transcript.turns.empty()){
            // The collapsed orb needs only one line, even for a long reply.
            // Avoid laying out the entire transcript on every pointer frame.
            string previewText;
            if(expandAnswer)previewText="回答后自动展开";
            else if(answer.empty())previewText=working?"正在回答…":"查看对话记录";
            else if(answer.size()<=512)previewText=answer;
            else {
                size_t at=working?answer.size()-512:512;
                while(at<answer.size()&&(answer[at]&0xc0)==0x80)++at;
                previewText=working?answer.substr(at):answer.substr(0,at);
            }
            auto rows=wrapGlyphs(*this,previewText,px(25),px(1.74));
            Rect preview=physical(answerPreview());
            box(preview,shell.paper,px(3),226);
            label((working?rows.back():rows.front())+(rows.size()>1?"…":""),preview.x+px(2),preview.cy(),1.74,shell.dim);
            add(preview,"read",0,0,px(3));
        }
        if(hovering&&!working&&answer.empty()&&transcript.turns.empty()){
            Rect hint=dock({64,work::orbY-9,32,5});
            box(hint,shell.ink,px(2.5));
            label("点按提问   /   长按说话",hint.cx(),hint.cy(),1.75,white,1);
        }
    }
}

void UI::showRecord(int index,const string& text){
    library.index=index;
    library.page=0;
    library.lines=wrapGlyphs(*this,text,px(99),px(2.03));
}
void UI::overlay() {
    const auto& shell=canvas::chrome(darkChrome);
    if(panel==Panel::None){
        if(cloud)return;
        if(drag.owner) {
            Rect r=physical({57,4,46,6});
            box(r,shell.paper,px(3));
            label("网格吸附    "+to_string(drag.target.x)+", "+to_string(drag.target.y)+
                  " VU    ·    Esc 取消",r.cx(),r.cy(),1.75,shell.blue,1,true);
        }else if(!model.notice.empty()) {
            Rect r=physical({47,3,66,7});
            box(r,shell.ink,px(2));
            label(model.notice,r.cx(),r.cy(),1.84,white,1);
        }
        return;
    }
    hits.clear();
    box({0,0,W,H},0x0c1f40,0,113);
#ifdef AIOS_ORBIT
    if(panel==Panel::Downloads&&downloadsView)return paintDownloads();
#endif
    if(panel==Panel::Credential)return paintCredential();
    if(panel==Panel::File&&fileView)return paintFile();
    const auto desktop=model.runtime.discover().area;
    const int trim=panel==Panel::Inbox&&!month.visible()?10*(5-std::clamp(int(inbox.size()),1,5)):0;
    const int dx=(desktop.w-work::width)/2,dy=(desktop.h-work::bottom+trim)/2;
    const int panelX=px(dx),panelY=px(dy);
    auto popup=[&](cp::Box b){b.x+=dx;b.y+=dy;return physical(b);};
    Rect pane=popup({50,29,60,42});
    if(panel!=Panel::Inbox&&panel!=Panel::Library)surface(pane);
    auto title=[&](string t){label(t,W/2,panelY+px(35),2.9,shell.ink,1,true);};
    auto button=[&](cp::Box area,string t,string a,bool primary) {
        auto r=popup(area);
        box(r,primary?shell.primary:shell.pale,px(1.6));
        label(t,r.cx(),r.cy(),2,primary?white:shell.ink,1,true);
        add(r,a);
    };
    auto sub=[&](string t,int y){label(t,W/2,panelY+px(y),2.1,shell.dim,1);};
    if(panel==Panel::Context||panel==Panel::Layout){
        const bool privacy=panel==Panel::Context;
        surface(popup({32,19,96,62}));
        auto lineAt=[&](const string& text,int y,RGB color=dim){
            label(text,W/2,panelY+px(y),1.84,color==dim?shell.dim:color,1);
        };
        label(privacy?"本机授权   ·   上下文":layoutPending||!organizer?"本机确认   ·   布局":"整理白板",W/2,panelY+px(25),2.65,shell.ink,1,true);
        if(privacy){
            auto field=[&](const string& name){
                auto at=contextInfo.find(" "+name+"=");
                if(at==string::npos)return string("-");
                at+=name.size()+2;
                return contextInfo.substr(at,contextInfo.find(' ',at)-at);
            };
            lineAt("共享范围   "+field("share")+"     请求数   "+field("requests")+
                   "     上次摘要   "+field("bytes")+" B",31);
            lineAt("本机记录   "+to_string(transcript.turns.size())+" 条     可用问答   "+field("turns")+
                   " 轮     上次使用   "+field("fields"),36);
            lineAt("接收方",42,shell.ink);
            const auto lines=wrapGlyphs(*this,destinationInfo,px(83),px(1.84));
            const bool fits=lines.size()<=3;
            if(fits)for(size_t i=0;i<lines.size();++i)lineAt(lines[i],46+int(i)*3,shell.blue);
            else lineAt("地址过长，请在串口核对完整接收方。",47);
            lineAt("默认共享窗口标题、类型与位置，不发送网页或卡片正文。",56);
            lineAt("本机记录仅保留到会话结束。撤销共享会清空对话并停用画布工具。",60);
            if(fits){
                button({37,65,26,6},"仅下一题","consent/share once",true);
                button({67,65,26,6},"当前任务","consent/share session",false);
            }
            button({97,65,26,6},"撤销共享","consent/revoke",false);
            button({37,73,26,5},"清空对话","forget-chat",false);
            button({97,73,26,5},"查看对话","open-chat",false);
        }else{
            if(layoutPending){
                // Trusted local silhouettes only. Never redraw private contents.
                auto miniature=[&](int x,bool after){
                    label(after?"调整后":"当前",panelX+px(x+20),panelY+px(30),1.8,shell.ink,1,true);
                    box(popup({x,33,40,19}),shell.pale,px(.6));
                    const double scale=std::min(40./desktop.w,18.5/(desktop.h-work::top));
                    auto tile=[&](cp::Box b,RGB color){
                        box({panelX+px(x+20+(b.x-desktop.w*.5)*scale),
                             panelY+px(33.25+(b.y-work::top)*scale),
                             std::max(1,px(b.w*scale)-1),std::max(1,px(b.h*scale)-1)},color,px(.3));
                    };
                    for(const auto& n:model.view.root.children)if(n.visible){
                        auto it=std::find_if(previewMoves.begin(),previewMoves.end(),
                            [&](const cp::Shift& m){return m.root==n.id;});
                        if(it==previewMoves.end())tile(n.bounds,0xb7c6df);
                        else tile(after?it->after:it->before,0xce7525);
                    }
                    if(after)for(auto b:previewAdds)tile(b,shell.blue);
                };
                miniature(38,false);
                miniature(82,true);
                lineAt("橙色为移动视图，蓝色为新增内容",55,shell.ink);
                const auto lines=wrapGlyphs(*this,layoutInfo,px(84),px(1.84));
                if(lines.size()<=2){
                    for(size_t i=0;i<lines.size();++i)lineAt(lines[i],58+int(i)*3);
                    button({37,65,26,6},"接受布局","arrange/accept",true);
                }else lineAt("请在串口核对完整预览。",60);
                button({67,65,26,6},"保持原位","arrange/reject",false);
            }else if(organizer){
                lineAt("选择一次排列方式   ·   卡片之间至少留一格",31);
                auto style=[&](int x,const char* id,const char* text,std::initializer_list<cp::Box> blocks){
                    auto r=popup({x,36,20,19});
                    const bool hover=r.contains(mx,my);
                    surface(r);
                    box(r,hover?shell.hover:shell.pale,px(1.6));
                    int n=0;
                    for(auto b:blocks){
                        b.x+=x+2;b.y+=38;
                        box(popup(b),n++?darkChrome?0x6580af:0xadc4f7:shell.blue,px(.48));
                    }
                    label(text,r.cx(),panelY+px(51.5),1.94,hover?shell.blue:shell.ink,1,true);
                    add(r,string("organize/")+id);
                };
                style(37,"balanced","均衡",{{0,0,7,4},{8,0,8,4},{0,5,7,5},{8,5,8,5}});
                style(59,"columns","分栏",{{0,0,5,10},{6,0,4,10},{11,0,5,10}});
                style(81,"rows","分行",{{0,0,16,3},{0,4,16,2},{0,7,16,3}});
                style(103,"focus","突出主窗",{{0,0,10,10},{11,0,5,4},{11,5,5,5}});
                lineAt(arrangementResize?"固定位置与小地址栏不动。只调整可缩放卡片的大小。":
                                         "本次只移动卡片，保留所有尺寸。放不下时保持原位。",60);
                if(arrangementUndo)button({37,65,27,6},"撤销整理  Shift + F8","organize/undo",true);
                else{
                    const auto hint=popup({37,65,40,6});
                    label("F8 整理    ·    Ctrl + F8 选样式",hint.x,hint.cy(),1.84,shell.dim);
                }
                const auto option=popup({103,65,20,6});
                const int h=px(3.1),w=px(5.8),pad=std::max(1,px(.31)),d=h-pad*2;
                const int x=option.x+option.w-w;
                box({x,option.cy()-h/2,w,h},arrangementResize?shell.primary:shell.dim,h/2);
                box({x+(arrangementResize?w-pad-d:pad),option.cy()-d/2,d,d},white,d/2);
                label("自适应大小",x-px(1.6),option.cy(),1.95,option.contains(mx,my)?shell.blue:shell.ink,2);
                add(option,"organize/resize");
            }else{
                lineAt("没有待确认的布局。",42,shell.ink);
                lineAt("撤销只恢复最近的布局变化，保留业务数据。",49);
            }
            if(layoutPending||!organizer)button({97,65,26,6},"撤销布局","arrange/undo",false);
            else if(auxiliaryUndo)button({97,73,26,5},"撤销辅助布局","arrange/undo",false);
        }
        button({67,73,26,5},"返回","cancel",false);
        return;
    }
    if(panel==Panel::Library){
        auto& p=library;
        surface(popup({22,9,116,82}));
        auto textAt=[&](const string& s,int x,double y,double size,RGB color,bool strong=false){
            label(s,panelX+px(x),panelY+px(y),size,color,0,strong);
        };
        auto single=[&](const string& s,int width,double size,bool strong=false){
            auto lines=wrapGlyphs(*this,s,px(width-2),px(size),strong);
            if(lines.empty())return string{};
            return lines.front()+(lines.size()>1?"…":"");
        };
        if(p.details()){
            const auto& row=p.rows[p.index];
            button({28,13,12,6},"返回","cancel",false);
            textAt(single(row.title,63,2.62,true),43,16,2.62,shell.ink,true);
            auto del=popup({113,13,19,6});
            box(del,darkChrome?0x502d3c:0xffeef0,px(1.6));
            label("删除数据",del.cx(),del.cy(),1.95,darkChrome?0xff90a2:0xba243d,1,true);
            add(del,"lib-delete");
            textAt(single(row.types,71,1.9),28,23,1.9,shell.blue,true);
            textAt("仅在本机查看   ·   此刻快照",105,23,1.78,shell.dim);
            box(popup({27,27,106,51}),shell.field,px(1.7));
            for(int n=0;n<Library::perPage;++n){
                int index=p.page*Library::perPage+n;
                if(index>=int(p.lines.size()))break;
                textAt(p.lines[index],30,30.6+3.36*n,2.03,shell.ink);
            }
            if(p.page)button({28,81,13,6},"上一页","lib-prev",false);
            if(p.page+1<p.pages())button({119,81,13,6},"下一页","lib-next",false);
            label(p.status.empty()?to_string(p.page+1)+"  /  "+to_string(p.pages()):p.status,
                  W/2,panelY+px(84),1.87,shell.dim,1);
            return;
        }
        textAt("本机资料库",28,16,2.9,shell.ink,true);
        button({44,13,15,6},"我的文件","folders",false);
        const auto search=popup({61,13,43,6});
        box(search,darkChrome?shell.field:0xf1f5fc,px(1.8));
        if(searchBox.draft!=p.query)searchBox.reset(p.query);
        if(p.query.empty())textAt("搜索标题或正文",63,16,1.86,shell.dim);
        editBox(searchBox,popup({63,13,31,6}),1.95,1);
        add(search,"lib-edit");
        add(physical({29,0,6,work::top}),"ime/cycle");
        if(!p.query.empty()){
            auto clear=popup({95,13,9,6});
            label("清空",clear.cx(),clear.cy(),1.78,shell.blue,1,true);
            add(clear,"lib-clear");
        }
        button({106,13,12,6},"刷新","lib-refresh",false);
        button({120,13,12,6},"关闭","cancel",true);
        int categoryIndex=0;
        for(const auto& c:Library::categories){
            const int columns=int(std::size(Library::categories));
            const int x=28+104*categoryIndex/columns;
            const int end=28+104*(++categoryIndex)/columns;
            const auto r=popup({x,22,end-x,5});
            const bool chosen=p.kind==c.kind;
            if(chosen||r.contains(mx,my))box(r,chosen?shell.primary:shell.pale,px(1.6));
            label(c.name,r.cx(),r.cy(),1.77,chosen?white:shell.dim,1,true);
            add(r,string("lib-kind/")+c.kind);
        }
        if(p.rows.empty()){
            label(p.query.empty()&&p.kind.empty()?"本机还没有资料":"没有匹配的资料",W/2,panelY+px(51),2.5,shell.ink,1,true);
            label("保存的资料会留在这里，关闭卡片不影响数据",W/2,panelY+px(57),1.9,shell.dim,1);
        }
        for(size_t i=0;i<p.rows.size();++i){
            const auto& row=p.rows[i];
            const int y=30+int(i)*10;
            box({panelX+px(28),panelY+px(y),px(104),1},darkChrome?shell.edge:0xe0e8f4);
            auto suffix=to_string(i);
            const auto area=popup({28,y,64,10});
            if(area.contains(mx,my))box(area,shell.field,px(1.6));
            textAt(single(row.title,62,2.22,true),29,y+3.3,2.22,shell.ink,true);
            textAt(single(row.types,62,1.77),29,y+6.9,1.77,shell.dim);
            add(area,"lib-view/"+suffix);
            if(row.view&&!row.open)button({101,y+2,15,6},"重开卡片","lib-open/"+suffix,true);
            else textAt(row.open?"白板上":"已保存",105,y+5,1.77,row.open?shell.green:shell.dim,true);
            button({119,y+2,13,6},"查看","lib-view/"+suffix,false);
        }
        if(p.offset)button({28,81,13,6},"上一页","lib-prev",false);
        if(p.more)button({119,81,13,6},"下一页","lib-next",false);
        label(p.status.empty()?"搜索仅在本机进行    ·    F5 关闭":p.status,W/2,panelY+px(84),1.82,shell.dim,1);
        return;
    }
    if(panel==Panel::Inbox){
        surface(popup({30,14,100,72-trim}));
        auto textAt=[&](string t,int x,double y,double size,RGB color,bool bold=false){
            label(t,panelX+px(x),panelY+px(y),size,color,0,bold);
        };
        if(month.visible()){
            textAt(month.first.substr(0,7),35,19,2.9,shell.ink,true);
            textAt("东京时间   ·   月历",35,22.3,1.7,shell.dim);
            button({55,17,9,6},"上年","year-prev",false);
            button({66,17,9,6},"上月","month-prev",false);
            button({77,17,9,6},"本月","month-today",false);
            button({88,17,9,6},"下月","month-next",false);
            button({99,17,10,6},"下年","year-next",false);
            button({112,17,13,6},"关闭","cancel",true);
            constexpr const char* week[]={"一","二","三","四","五","六","日"};
            for(int i=0;i<7;++i)label(week[i],panelX+px(41+13*i),panelY+px(26),1.95,i<5?shell.dim:shell.blue,1,true);
            const RGB orange=darkChrome?0xffb377:0xa24a0b;
            for(size_t i=0;i<month.days.size();++i){
                const auto& d=month.days[i];
                int index=month.weekday-1+int(i),col=index%7,row=index/7;
                auto r=popup({35+13*col,29+8*row,12,7});
                const bool today=d.date==month.today,chosen=d.date==inboxDay;
                const bool hover=r.contains(mx,my)||focus=="date/"+d.date;
                RGB bg=today?shell.primary:hover?darkChrome?shell.hover:0xdce7ff:chosen?shell.pale:col<5?shell.field:shell.pale;
                if(!today&&chosen){
                    box(r,shell.primary,px(1.3));
                    box({r.x+1,r.y+1,r.w-2,r.h-2},bg,px(1.3)-1);
                }else box(r,bg,px(1.3));
                const bool marked=d.events||d.pending||d.alarms;
                label(to_string(i+1),r.cx(),marked?r.y+px(2.05):r.cy(),2.18,today?white:shell.ink,1,true);
                auto count=[&](int value,int offset,RGB fg,RGB tint){
                    if(!value)return;
                    Rect tag={r.cx()+px(offset)-px(1.7),r.y+px(3.73),px(3.4),px(2.65)};
                    box(tag,tint,px(.88));
                    label(value>99?"99+":to_string(value),tag.cx(),tag.cy(),1.55,fg,1,true);
                };
                count(d.events,-4,shell.blue,darkChrome?0x213758:0xdce6ff);
                count(d.pending,0,shell.green,darkChrome?0x183d3e:0xd6f4ec);
                count(d.alarms,4,orange,darkChrome?0x483427:0xffe8d4);
                add(r,"date/"+d.date);
            }
            if(inboxStatus.empty()){
                textAt("日程",35,80,1.9,shell.blue,true);
                textAt("待办",42,80,1.9,shell.green,true);
                textAt("闹钟",49,80,1.9,orange,true);
                textAt("点日期查看安排",61,80,1.85,shell.dim);
            }else textAt(inboxStatus,35,80,1.95,shell.dim);
            button({99,77,11,6},"今天","day-today",false);
            button({112,77,13,6},"已到期","inbox-due",false);
            return;
        }
        const bool day=!inboxDay.empty();
        if(day){
            textAt(inboxDay,35,19,2.55,shell.ink,true);
            textAt(inboxWeekday+"   ·   东京时间",35,22.3,1.7,shell.dim);
            button({54,17,8,6},"月历","month-open",false);
            button({64,17,10,6},"前一天","day-prev",false);
            button({76,17,9,6},"今天","day-today",false);
            button({87,17,10,6},"后一天","day-next",false);
            button({99,17,11,6},"已到期","inbox-due",false);
        }else{
            textAt("已到期",35,20,2.9,shell.ink,true);
            textAt("东京时间   ·   "+to_string(dueCount)+" 项",47,20,1.75,shell.dim);
            button({66,17,14,6},"月历","month-open",false);
            button({82,17,14,6},"日历","day-today",false);
            button({98,17,12,6},"刷新","inbox-refresh",false);
        }
        button({112,17,13,6},"关闭","cancel",true);
        if(inbox.empty()){
            label(day?"这一天没有安排":"暂无到期提醒",W/2,panelY+px(28),2.5,shell.ink,1,true);
            label(day?"按左右方向键切换日期，Home 回到今天":"关机期间错过的提醒会安静地保存在这里",
                  W/2,panelY+px(33),1.95,shell.dim,1);
        }
        for(size_t i=0;i<inbox.size()&&i<5;++i){
            const auto& row=inbox[i];
            const auto y=25+int(i)*10;
            const string suffix=to_string(i);
            box({panelX+px(35),panelY+px(y),px(90),1},darkChrome?shell.edge:0xe0e8f4);
            if(day){
                textAt(row.when,35,y+3.25,2.04,shell.ink,true);
                textAt(row.kind,35,y+6.75,1.65,row.done?shell.green:shell.blue,true);
                auto names=wrapGlyphs(*this,row.title,px(45),px(2.12));
                if(!names.empty())textAt(names[0]+(names.size()>1?"…":""),60,y+5,2.08,row.done?shell.dim:shell.ink,true);
                if(row.canFinish)button({109,y+2,16,6},"完成","finish/"+suffix,true);
                else if(row.canReopen)button({109,y+2,16,6},"撤销完成","reopen/"+suffix,false);
                continue;
            }
            auto names=wrapGlyphs(*this,row.title,px(41),px(2.2));
            if(!names.empty())textAt(names[0]+(names.size()>1?"…":""),35,y+3.25,2.1,shell.ink,true);
            textAt(row.kind,35,y+6.75,1.65,shell.blue,true);
            textAt(row.when,43,y+6.75,1.75,shell.dim);
            if(row.canFinish)button({80,y+2,11,6},"完成","finish/"+suffix,true);
            button({93,y+2,19,6},"稍后 9 分钟","later/"+suffix,false);
            button({114,y+2,11,6},"忽略","ack/"+suffix,false);
        }
        if(inboxOffset)button({35,77-trim,13,6},"上一页","inbox-prev",false);
        if(inboxMore)button({112,77-trim,13,6},"下一页","inbox-next",false);
        if(!inboxStatus.empty()||!inbox.empty())
            label(inboxStatus.empty()?(day?"左右键切换日期    ·    Home 回到今天":"忽略只移除这次提醒，原记录保留"):inboxStatus,
                  W/2,panelY+px(80-trim),1.82,shell.dim,1);
        return;
    }
    if(panel==Panel::ObjectDelete){
        title("删除本机数据？");
        auto lines=wrapGlyphs(*this,objectDeleteTitle,px(50),px(2.1));
        if(!lines.empty())sub(lines[0],41);
        if(lines.size()>1)sub(lines[1]+(lines.size()>2?"…":""),45);
        auto counts=wrapGlyphs(*this,objectDeleteContents,px(52),px(1.8));
        for(size_t i=0;i<counts.size()&&i<2;++i)
            label(counts[i],W/2,panelY+px(49+int(i)*3),1.8,shell.ink,1,true);
        sub("将删除此记录和关联视图。无法撤销",56);
        button({55,61,24,6},"取消","cancel",false);
        auto del=popup({81,61,24,6});
        box(del,0xc02736,px(1.6));
        label("删除数据",del.cx(),del.cy(),2,white,1,true);
        add(del,"delete-object");
        return;
    }
    bool single=panel==Panel::Help||panel==Panel::Reminder;
    if(single)button({68,61,24,6},"知道了","cancel",true);
    else{
        button({55,61,24,6},"取消","cancel",false);
        button({81,61,24,6},panel==Panel::Power?"关机":panel==Panel::Settings?"继续":"确认","confirm",true);
    }
    if(panel==Panel::Help){
        title("画布操作");
        sub(cloud?"Ctrl + Space   英语 / 拼音 / 日语":"拖动吸附网格点   ·   Esc 取消拖动",42);
        sub(cloud?"点按小球打字   ·   长按说话   ·   Esc 取消":"左右键调整等待时间   ·   D 展开明细",46);
        sub(cloud?"K 上下文与对话记录   ·   G 布局与撤销":"A 闹钟   ·   T 时钟   ·   P 固定分析窗",50);
        if(cloud&&personal)sub("F4 提醒   ·   F5 资料   ·   F6 设置   ·   F8 整理",54);
        sub(cloud?"Ctrl  +  A 全选  /  C 复制  /  V 粘贴  /  Z 撤销":"C 清空   ·   R 恢复   ·   Esc 返回",58);
    }else if(panel==Panel::Power){
        title("关闭 AIOS");
        sub("确认安全关闭虚拟机？",48);
    }else if(panel==Panel::Reminder){
        title("工作日闹钟");
        sub("东京时间    "+timeString(alarm.minute),48);
    }else if(panel==Panel::Confirm){
        title("AIOS   ·   确认修改");
        sub(pending.enabled?"开启工作日闹钟":"关闭工作日闹钟",43);
        sub(timeString(pending.minute)+"    东京时间",49);
        sub("仅在画布运行时显示提醒",55);
    }else if(panel==Panel::Settings){
        title("工作日闹钟");
        sub("东京时间    "+timeString(pending.minute),42);
        button({55,47,11,5},"-1 h","hour-",false);
        button({68,47,11,5},"+1 h","hour+",false);
        button({81,47,11,5},"-1 min","min-",false);
        button({94,47,11,5},"+1 min","min+",false);
        sub("确认保存后开启提醒",56);
    }
}
void UI::guides(Rect r) {
    // Mark the shared origin even though the card itself has rounded corners.
    const int stroke=std::max(1,px(.14));
    for(int x=gridX;x<=model.runtime.discover().area.w;x+=pitch)
        box({physical({x,0,0,0}).x-px(.7),r.y-stroke/2,px(1.4),stroke},blue,0,144);
    for(int y=cloud?work::top:legacyTop;y<=(cloud?model.runtime.discover().area.h:legacyBottom);y+=pitch)
        box({r.x-stroke/2,physical({0,y,0,0}).y-px(.7),stroke,px(1.4)},blue,0,144);
}
void UI::draw(canvas::BoardMotion* motion,std::chrono::steady_clock::time_point stamp) {
    pixels=background;
    hits.clear();
    draftFrame={};
    probes.clear();
    draftFrame.revision=model.view.revision;
    draftFrame.viewport=model.view.viewport;
    draftFrame.interaction=model.interactionSerial;
    draftFrame.sheet=transcript.open;
    draftFrame.typing=typing;
    draftFrame.modal=panel!=Panel::None;
    liveSeconds=false;
    if(slider.revision!=model.view.revision||panel!=Panel::None)slider={};
    const auto target=physical(drag.target);
    if(drag.owner)guides(target);
    // Trial renderers and pointer captures always use exact logical geometry.
    if(checks||drag.owner||prefs.dragging||folders.dragging||transcript.placing)motion=nullptr;
    const auto shown=[&](const cp::Node& n){return n.visible&&binding(n,"visible",1);};
    using namespace canvas::wm;
    using Motion=canvas::BoardMotion;
    std::vector<Window> scene;
    const bool desktop=dock.enabled&&!checks;
    auto heading=[](const auto& self,const cp::Node& n)->string{
        if(n.visible&&n.isHeading()&&!n.text.empty())return n.text;
        for(auto& child:n.children)if(child.visible){
            auto text=self(self,child);
            if(!text.empty())return text;
        }
        return {};
    };
    for(auto& n:model.view.root.children)if(shown(n)){
        string title=heading(heading,n);
        if(title.empty())title="白板卡片 "+std::to_string(n.id);
        scene.push_back({{Kind::Board,n.id,n.generation},n.bounds,std::move(title)});
    }
#ifdef AIOS_WEB_CARDS
    if(cardsHost&&!checks)cardsHost->collect(scene,false);
#endif
#ifdef AIOS_ORBIT
    if(appHost&&!checks){
        const auto areas=appHost->areas();
        windows.status[unsigned(App::Orbit)]=appHost->compact()?Status::Idle:Status::Running;
        scene.push_back({{Kind::Orbit,0,cp::Id(appHost->compact()?2:1)},
            areas.empty()?cp::Box{}:areas.front(),"Orbit",App::Orbit,areas.empty(),
            appHost->compact(),false,appHost->full()});
    }
#endif
#ifdef AIOS_WEB_CARDS
    if(cardsHost&&!checks)cardsHost->collect(scene,true);
#endif
    if(desktop&&windows.external)windows.external->collect(scene,windows.status);
    if(!checks)for(const auto& v:folders.views)
        scene.push_back({{Kind::Folder,v.id,1},v.box,"文件夹 "+to_string(v.id),App::None,
                         v.minimized,false,v.restored,v.maximized});
    if(prefs.visible()&&!checks)
        scene.push_back({{Kind::Settings,0,prefs.generation},prefs.box,"设置"});
    if(cloud&&transcript.open&&!checks)
        scene.push_back({transcript.key(),transcript.box,"对话记录"});
    if(drag.owner){
        auto i=std::find_if(scene.begin(),scene.end(),[&](auto& w){return w.key.kind==Kind::Board&&w.key.id==drag.owner;});
        if(i!=scene.end())std::rotate(i,i+1,scene.end());
    }
    if(desktop){
        if(panel!=Panel::None)dock.fold();
        if(dock.showing()){
            dock.place(model.runtime.discover().area);
            scene.push_back({dock.key(),dock.box,"程序坞"});
        }
    }
    const auto& layers=desktop?windows.compose(scene):scene;
    if(desktop)dock.list(windows,layers);
    auto adapted=[&](cp::Id id){
        const auto& roots=model.adaptedRoots;
        return std::find(roots.begin(),roots.end(),id)!=roots.end();
    };
    if(motion){
        std::vector<Motion::Item> stack;
        for(const auto& w:layers)if(!w.minimized&&!w.popup){
            auto k=w.key;
            Motion::Key id{0,~cp::Id(0)};
            int radius=px(1.6);
            if(k.kind==Kind::Board){id={k.id,k.generation};radius=px(adapted(k.id)?2:3);}
            if(k.kind==Kind::Orbit){id.second=k.generation;radius=px(2);}
            if(k.kind==Kind::Web)id.second=3+k.generation*64+k.id;
            if(k.kind==Kind::Linux)id.second=(cp::Id(1)<<62)+k.id;
            if(k.kind==Kind::Folder){id.second=(cp::Id(1)<<61)+k.id;radius=px(2);}
            if(k.kind==Kind::Launcher){id.second=(cp::Id(1)<<60)+k.generation;radius=px(3);}
            if(k.kind==Kind::Answer){id.second=(cp::Id(1)<<59)+k.generation;radius=px(3);}
            stack.push_back({id,w.box,physical(w.box),radius});
        }
        motion->begin(*this,stack,unit,stamp,panel==Panel::None&&!prefs.state.values[aios::settings::Reduce]);
    }
    for(auto& w:layers){
        const auto k=w.key;
        auto paint=[&](){
            const auto first=hits.size();
            if(k.kind==Kind::Board){
                const auto* node=model.view.get(k.id);
                if(!node)return;
                auto& n=*node;
                if(cloud&&!drag.owner&&panel==Panel::None&&!n.internal){
                    observing=&draftFrame.views[n.id];
                    observing->id=ai::ViewIdentity::from(n);
                    observing->clear=true;
                }
                if(n.id==drag.owner){
                    element(n,n.id,drag.target.x-n.bounds.x,drag.target.y-n.bounds.y);
                    const int radius=std::max(2,px(.84));
                    box({target.x-radius,target.y-radius,2*radius,2*radius},white,radius);
                    const int inner=std::max(1,px(.54));
                    box({target.x-inner,target.y-inner,2*inner,2*inner},blue,inner);
                }else element(n,n.id);
                observing=nullptr;
            }
#ifdef AIOS_ORBIT
            else if(k.kind==Kind::Orbit)appHost->draw(*this);
#endif
#ifdef AIOS_WEB_CARDS
            else if(k.kind==Kind::Web)cardsHost->drawWindow(*this,int(k.id));
#endif
            else if(k.kind==Kind::Folder&&!w.minimized){
                if(auto v=folders.get(k.id))paintFolder(*v);
            }
            else if(k.kind==Kind::Settings)paintPreferences();
            else if(k.kind==Kind::Answer)paintAnswers();
            else if(k.kind==Kind::Launcher)dock.drawCard(*this,layers);
            else if(k.kind==Kind::Linux&&windows.external&&!w.minimized)windows.external->paint(*this,k);
            for(auto i=first;i<hits.size();++i)hits[i].window=k;
        };
        if(motion&&!w.minimized&&!w.popup)motion->paint(*this,paint);
        else paint();
    }
    if(motion)motion->end(*this);
    controls();
    if(desktop&&!typing&&panel==Panel::None)dock.draw(*this,windows,layers);
    if(cloud)cloudControls();
    overlay();
    if(cloud)candidates();
    if(!hostCursor&&mx>=0&&my>=0) {
        for(int y=0;y<=px(2.1);y++){
            int edgeX=y*3/4, stop=std::min(edgeX,px(1.2)),start=std::max(0,y-px(1.5));
            for(int x=start;x<=stop;x++)dot(mx+x,my+y,x==start||x==stop?white:ink);
        }
        line(mx+px(.88),my+px(1.37),mx+px(1.47),my+px(2.61),white,px(.66));
        line(mx+px(.88),my+px(1.37),mx+px(1.47),my+px(2.61),ink,px(.36));
    }
}
void UI::recordFrame(bool success){
    written.ready=false;
    if(!success||!model.frameReady||model.presentedRevision!=draftFrame.revision||
       model.presentedInteraction!=draftFrame.interaction)return;
    for(const auto& p:probes)if(pixels[p.index]==p.color){
        auto& view=draftFrame.views.at(p.root);
        view.marker|=p.point;
        view.red|=p.red;
        if(!p.red)++view.shapes;
    }
    for(auto& entry:draftFrame.views){
        const auto id=entry.first;
        auto& view=entry.second;
        auto start=std::find_if(hits.begin(),hits.end(),[&](const Hit& h){
            return h.owner==id&&h.action=="drag";
        });
        if(start==hits.end()){view.clear=false;continue;}
        view.placed=true;
        for(auto it=start+1;it!=hits.end();++it){
            if(it->owner!=id){
                // A later root, answer card or trusted overlay wins the hit.
                if(it->overlaps(start->rect))view.clear=false;
            }else if(it->target){
                const auto* control=model.view.get(it->target);
                auto front=hit(it->rect.cx(),it->rect.cy());
                // Runtime validates the state scope on commit. Recheck the
                // value binding and actual hit without firing the event.
                const bool bound=control&&!control->eventTarget.empty()&&
                    !control->eventMap.empty()&&(control->type=="button"||
                    (control->bindings.count("value")&&control->bindings.at("value")==control->eventTarget));
                if(bound&&front.target==it->target&&
                   front.owner==id&&front.revision==draftFrame.revision)view.control=true;
                else view.clear=false;
            }
        }
    }
    draftFrame.hits=draftFrame.serial=written.serial+1;
    draftFrame.ready=true;
    written=std::move(draftFrame);
}
} // namespace demo
