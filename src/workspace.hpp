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
inline constexpr int gridX = 2;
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

// Keep type and controls isotropic. Expand the long side of the design
// grid and let the outermost cell absorb sub-VU pixel rounding.
inline double scale(int w,int h){return std::min(double(w)/width,double(h)/bottom);}
inline cp::Box extent(int w,int h){
    const double unit=scale(w,h);
    if(unit<=0)return {};
    return {0,0,int(std::lround(w/unit)),int(std::lround(h/unit))};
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
    cp::Box fallback{};
    for(int gap:{gridStep,0}){
        for(int y=area.y;y+height<=area.y+area.h;++y){
            if((y-top)%gridStep&&y+height!=area.y+area.h)continue;
            for(int x=0;x+width<=area.w;++x){
                if((x-gridX)%gridStep&&x&&x+width!=area.w)continue;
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
