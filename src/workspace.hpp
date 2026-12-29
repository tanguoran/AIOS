#pragma once
#include "protocol.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

// Integer VU coordinates. The bottom edge is exclusive. Floating controls
// overlay the workspace and never reserve a row in the scene's layout.
namespace canvas::workspace {
inline constexpr int top = 6;
inline constexpr int bottom = 100;
inline constexpr int width = 160;
inline constexpr int height = bottom - top;
inline constexpr int gridX = 0;
inline constexpr int gridStep = 3;
inline constexpr int orbX = width / 2;
inline constexpr int orbY = 95;
inline constexpr int orbRadius = 3;
inline constexpr int dockPitch = 8;
inline constexpr int bottomInset = bottom - orbY;
inline cp::Box prompt(int w,int h){
    return {w/2-orbRadius,h-bottomInset-orbRadius,2*orbRadius,2*orbRadius};
}
inline cp::Box launcher(int w,int h){
    auto b=prompt(w,h);
    b.x-=dockPitch;
    return b;
}

// Square integer VU, whole 3 VU cells. The outer gutters take the spare
// pixels, split evenly (at most one extra pixel on the right/bottom).
inline constexpr int down(int n){return n-n%gridStep;}
inline constexpr int up(int n){return down(n+gridStep-1);}
inline int snap(int n,int low,int high){
    const int first=up(low),last=down(high);
    return last<first?low:std::clamp(down(std::clamp(n,low,high)+gridStep/2),first,last);
}
inline bool aligned(cp::Box b){
    return !(b.x%gridStep||b.y%gridStep||b.w%gridStep||b.h%gridStep);
}
inline int scale(int w,int h){
    // Preserve the readable 160 x 100 baseline, rounded to complete cells.
    return std::max(1,std::min(w/down(width),h/down(bottom)));
}
inline cp::Box extent(int w,int h){
    if(w<=0||h<=0)return {};
    const int unit=scale(w,h);
    return {0,0,down(w/unit),down(h/unit)};
}
inline cp::Box pixels(int w,int h){
    const auto a=extent(w,h);
    const int unit=scale(w,h),bw=a.w*unit,bh=a.h*unit;
    return {(w-bw)/2,(h-bh)/2,bw,bh};
}
// Call after validating the requested rectangle. Grow outward to fit its
// content, shifting at most the needed cells back from a screen edge.
inline cp::Box frame(cp::Box b,cp::Box space){
    if(b.w<=0||b.h<=0||space.w<gridStep||space.h<gridStep)return {};
    b.w=up(std::min(b.w,down(space.w)));
    b.h=up(std::min(b.h,down(space.h)));
    b.x=snap(b.x,space.x,space.x+space.w-b.w);
    b.y=snap(b.y,space.y,space.y+space.h-b.h);
    return b;
}
inline cp::Box usable(cp::Box area){return {0,top,area.w,area.h-top};}
inline bool intersects(cp::Box a,cp::Box b){
    return a.x<b.x+b.w&&b.x<a.x+a.w&&a.y<b.y+b.h&&b.y<a.y+a.h;
}
inline bool underControls(cp::Box box,int width,int height){
    return intersects(box,prompt(width,height))||intersects(box,launcher(width,height));
}
// Prefer a one-grid gutter. Also try tight packing and the physical edges.
// Return a real rectangle, used for both the prompt and the actual proposal.
inline cp::Box place(int width,int height,cp::Box area,const std::vector<cp::Box>& occupied){
    if(width<=0||height<=0||width>area.w||height>area.h)return {};
    width=up(width);height=up(height);
    cp::Box fallback{};
    for(int gap:{gridStep,0}){
        for(int y=up(area.y);y+height<=area.y+area.h;y+=gridStep){
            for(int x=up(area.x);x+width<=area.x+area.w;x+=gridStep){
                cp::Box candidate{x,y,width,height};
                bool fit=true;
                for(auto b:occupied)if(intersects(candidate,{b.x-gap,b.y-gap,b.w+2*gap,b.h+2*gap})){
                    fit=false;break;
                }
                if(fit){
                    if(!underControls(candidate,area.w,area.y+area.h))return candidate;
                    if(!fallback.w)fallback=candidate;
                }
            }
        }
    }
    return fallback;
}
} // namespace canvas::workspace
