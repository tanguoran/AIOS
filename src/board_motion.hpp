#pragma once
#include "raster.hpp"
#include "workspace.hpp"
#include <chrono>
#include <utility>

namespace canvas {

// Presentation only. A layer never owns a hit, an application or a document.
// No frame-count clock: on a slow framebuffer skip straight to the current pose.
class BoardMotion {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    using Key = std::pair<cp::Id,cp::Id>; // root and generation, 0 reserved for the app
    struct Item {
        Key key;
        cp::Box box;
        Rect rect;
        int radius;
    };
    struct Pose { Rect rect; int alpha; };
    static constexpr int enterMs=320, leaveMs=215, launcherMs=205, handoffMs=100;

    // Critically damped unit step. Normalize the short tail for exact endpoints.
    static double spring(double t) {
        const auto response=[](double x){return 1-(1+x)*std::exp(-x);};
        return response(8*std::clamp(t,0.,1.))/response(8);
    }
    static Pose pose(const Item& item,double unit,double progress) {
        const auto& b=item.box;
        const auto& r=item.rect;
        // Compute a delta from the actual painted corner so that even a
        // legacy unaligned view retains the centred screen's pixel origin.
        const auto delta=[&](int n,int origin){
            if(n%workspace::gridStep==0)return 0;
            const int step=workspace::gridStep;
            const int i=std::max(0,int(std::floor((n-origin)/double(step)+.5)));
            return int(std::lround((origin+i*step-n)*unit));
        };
        const int x=r.x+delta(b.x,workspace::gridX);
        const int y=r.y+delta(b.y,workspace::top);
        const double f=spring(progress);
        const int seed=std::max(2,int(std::round(.3*unit)));
        const auto at=[&](int a,int z){return int(std::lround(a+(z-a)*f));};
        const double opacity=std::clamp(progress/.27,0.,1.);
        return {{at(x-seed/2,r.x),at(y-seed/2,r.y),at(seed,r.w),at(seed,r.h)},
                int(std::round(255*opacity*opacity*(3-2*opacity)))};
    }

    bool pending() const {return moving;}
    int wait(Time now) const {
        if(!moving)return 100;
        return std::max(0,int(std::chrono::ceil<std::chrono::milliseconds>(next-now).count()));
    }
    // A pointer press over a departing surface must not fall through. Nor
    // may an invisible part of an arriving control take a click.
    bool occludes(int x,int y) const {
        for(auto i=layers.rbegin();i!=layers.rend();++i){
            const bool inside=i->item.rect.contains(x,y);
            if(!i->animating){
                if(inside)return false;
                continue;
            }
            const auto p=pose(i->item,unit,i->progress);
            // The revealed pixels use their original, unscaled coordinates.
            // Finish the frame before dispatching to a visible destination.
            if(!inside&&!p.rect.contains(x,y))continue;
            if(i->exiting||!inside)return true;
            return p.alpha<160||!p.rect.contains(x,y);
        }
        return false;
    }
    void finish(){
        for(auto& l:layers)l.animating=false;
        moving=false;
    }
    void reset(){layers.clear();moving=false;primed=false;}

    // Merge departures into the original stacking order, below any surviving
    // neighbour that covered them. The input is in back-to-front paint order.
    void begin(Raster& dst,const std::vector<Item>& visible,double scale,Time now,bool animate=true){
        unit=scale;
        next=now+std::chrono::milliseconds(16);
        moving=false;
        cursor=0;
        std::vector<Layer> ordered;
        ordered.reserve(visible.size()+layers.size());
        const auto exists=[&](Key key){
            return std::any_of(visible.begin(),visible.end(),[&](const auto& v){return v.key==key;});
        };
        bool replacingApp=false;
        for(auto& l:layers){
            if(exists(l.item.key))continue;
            if(!l.exiting){
                l.exiting=l.animating=true;
                l.start=now;
                l.duration=leaveMs;
                l.from=l.progress;
            }
            if(!l.item.key.first)replacingApp=true;
        }
        size_t old=0;
        auto departures=[&](size_t end){
            for(;old<end;++old){
                auto& l=layers[old];
                if(l.exiting&&animate&&l.animating&&!l.image.empty()&&advance(l,now))
                    ordered.push_back(std::move(l));
            }
        };
        // Reserve from the front so the topmost surface always fits, even
        // when the board contains a deep stack of overlapping views.
        size_t capacity=size_t(dst.W)*dst.H*2;
        size_t first=visible.size();
        while(first){
            const auto r=visible[first-1].rect;
            const auto count=size_t(r.w)*r.h;
            if(count>capacity)break;
            capacity-=count;
            --first;
        }
        for(size_t i=0;i<visible.size();++i){
            const auto& v=visible[i];
            auto it=std::find_if(layers.begin(),layers.end(),[&](const Layer& l){return l.item.key==v.key;});
            const bool fresh=it==layers.end();
            if(!fresh)departures(size_t(it-layers.begin()));
            else if(!v.key.first)departures(layers.size());
            Layer l=fresh?Layer{}:std::move(*it);
            const auto r=v.rect;
            l.cache=i>=first&&r.w>0&&r.h>0&&r.x>=0&&r.y>=0&&r.x+r.w<=dst.W&&r.y+r.h<=dst.H;
            if(!l.cache)std::vector<RGB>().swap(l.image);
            if(fresh||l.exiting){
                const bool handoff=!v.key.first&&replacingApp;
                l.animating=primed&&animate&&l.cache;
                l.start=now+std::chrono::milliseconds(handoff?handoffMs:0);
                l.duration=handoff?launcherMs:enterMs;
                l.from=fresh?0:l.progress;
                l.exiting=false;
            }
            if(!animate||!l.cache||(!fresh&&(r.w!=l.item.rect.w||r.h!=l.item.rect.h)))l.animating=false;
            l.item=v;
            if(l.animating)advance(l,now);
            if(!l.animating)l.progress=1;
            ordered.push_back(std::move(l));
        }
        departures(layers.size());
        layers=std::move(ordered);
        primed=true;
    }

    template<class Draw>
    void paint(Raster& dst,Draw draw){
        exits(dst);
        auto& l=layers[cursor++];
        if(l.animating&&!l.image.empty()){
            reveal(dst,l);
            return;
        }
        // Capture only this root's interior, before higher views, system
        // controls, answers and cursor. Restore its underlay on the first tick.
        const auto r=l.item.rect;
        Rect area{};
        if(l.animating){
            const int pad=int(std::ceil(5*unit));
            area={std::max(0,r.x-pad),std::max(0,r.y-pad),0,0};
            area.w=std::min(dst.W,r.x+r.w+pad)-area.x;
            area.h=std::min(dst.H,r.y+r.h+pad)-area.y;
            copy(dst,area,under,false);
        }
        draw();
        if(l.cache&&(!moving||l.animating||l.image.size()!=size_t(r.w)*r.h))
            copy(dst,r,l.image,false);
        if(l.animating){
            copy(dst,area,under,true);
            reveal(dst,l);
        }
    }
    void end(Raster& dst){
        exits(dst);
        if(!moving)std::vector<RGB>().swap(under);
    }
private:
    struct Layer {
        Item item{};
        std::vector<RGB> image;
        bool cache=false,animating=false,exiting=false;
        Time start{};
        int duration=enterMs;
        double progress=1,from=0;
    };
    std::vector<Layer> layers;
    std::vector<RGB> under;
    size_t cursor=0;
    double unit=1;
    Time next{};
    bool moving=false,primed=false;

    bool advance(Layer& l,Time now){
        const double t=std::clamp(std::chrono::duration<double,std::milli>(now-l.start).count()/l.duration,0.,1.);
        // Spend more of the shorter reverse trajectory near the grid point.
        const double phase=l.exiting?t*(1.55-.55*t):t;
        l.progress=l.from+((l.exiting?0.:1.)-l.from)*phase;
        l.animating=t<1;
        moving|=l.animating;
        return l.animating;
    }
    void exits(Raster& dst){
        while(cursor<layers.size()&&layers[cursor].exiting)reveal(dst,layers[cursor++]);
    }
    static void copy(Raster& dst,Rect r,std::vector<RGB>& buffer,bool restore){
        if(!restore)buffer.resize(size_t(r.w)*r.h);
        for(int y=0;y<r.h;++y){
            auto a=dst.pixels.data()+size_t(y+r.y)*dst.W+r.x;
            auto b=buffer.data()+size_t(y)*r.w;
            if(restore)std::copy_n(b,r.w,a);
            else std::copy_n(a,r.w,b);
        }
    }
    void reveal(Raster& dst,const Layer& l) const {
        const auto p=pose(l.item,unit,l.progress);
        if(!p.alpha)return;
        const auto r=p.rect,src=l.item.rect;
        const int corner=std::min({l.item.radius,r.w/2,r.h/2});
        const int soft=std::max(1,int(std::round(3.5*unit)));
        dst.shade({r.x,r.y+int(std::round(.85*unit)),r.w,r.h},soft,24*p.alpha/255);
        dst.box(r,0xffffff,corner,p.alpha);
        // A rounded aperture slides over native-resolution content. Glyphs
        // never stretch. The far edges and the shadow follow the same spring.
        const int inset=std::max(1,int(std::round(.12*unit)));
        if(r.w<=2*inset||r.h<=2*inset)return;
        const auto inner=std::max(0,corner-inset);
        // Taper the content at the two moving edges. Limit the blend to a
        // narrow fringe so the body remains a scanline copy even at 4K.
        const int feather=std::min(int(std::round(2.4*unit)),
                                   std::max(src.w-r.w,src.h-r.h));
        auto weight=[&](int distance){
            if(distance>=feather)return p.alpha;
            const double t=double(distance)/feather;
            return int(std::round(p.alpha*t*t*(3-2*t)));
        };
        const int offsetX=r.x-src.x,offsetY=r.y-src.y;
        for(int y=inset;y<r.h-inset;++y){
            if(unsigned(y+r.y)>=unsigned(dst.H)||unsigned(y+offsetY)>=unsigned(src.h))continue;
            const double dy=std::max(0.,corner-.5-std::min(y,r.h-1-y));
            const int cut=dy>0?corner-int(std::sqrt(std::max(0.,inner*inner-dy*dy))):inset;
            const int left=std::max({cut,-r.x,-offsetX}),right=std::min({r.w-cut,src.w-offsetX,dst.W-r.x});
            if(left>=right)continue;
            auto* out=dst.pixels.data()+size_t(y+r.y)*dst.W+(r.x+left);
            auto* in=l.image.data()+size_t(y+offsetY)*src.w+(offsetX+left);
            const int alpha=weight(r.h-inset-y);
            const int body=std::clamp(r.w-inset-feather-left,0,right-left);
            if(alpha==255)std::copy_n(in,body,out);
            else for(int x=0;x<body;++x)out[x]=blend(out[x],in[x],alpha);
            for(int x=body;x<right-left;++x)
                out[x]=blend(out[x],in[x],std::min(alpha,weight(r.w-inset-left-x)));
        }
    }
};
} // namespace canvas
