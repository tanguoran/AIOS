#pragma once
#include "protocol.hpp"
#include <algorithm>
#include <cmath>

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

// Keep type and controls isotropic. Expand the long side of the design
// grid and let the outermost cell absorb sub-VU pixel rounding.
inline double scale(int w,int h){return std::min(double(w)/width,double(h)/bottom);}
inline cp::Box extent(int w,int h){
    const double unit=scale(w,h);
    if(unit<=0)return {};
    return {0,0,int(std::lround(w/unit)),int(std::lround(h/unit))};
}
inline cp::Box usable(cp::Box area){return {0,top,area.w,area.h-top};}
} // namespace canvas::workspace
