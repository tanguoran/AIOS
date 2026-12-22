#pragma once

#include "raster.hpp"

// Provider-independent geometry, style and input coordinates. A viewport
// has its own design extent. Project both edges to avoid cracks at fractional
// scale. Decoration is non-interactive and lies below every bound surface.
namespace canvas::scene {
enum class Kind { Surface, TextInput, Button, Panel };
struct Style {
    std::string tone="neutral",shape="soft",variant="outline",display="icon";
    int radius(Rect box) const {
        const int r=std::min(box.w,box.h)/2;
        return shape=="square"?0:shape=="round"?r:std::min(10,r);
    }
};

struct Node {
    Kind kind;
    std::string binding;
    Rect box;
    Style style{};
};
struct Limits {
    size_t nodes;
    int surfaceWidth, surfaceHeight;
};

inline bool intersects(Rect a, Rect b, int gap = 0) {
    return a.x < b.x+b.w+gap && b.x < a.x+a.w+gap &&
           a.y < b.y+b.h+gap && b.y < a.y+a.h+gap;
}

struct Viewport {
    int width=0,height=0;
    Rect project(Rect b,int w,int h) const {
        auto edge=[](int at,int pixels,int extent){
            return int((int64_t(at)*pixels+extent/2)/extent);
        };
        if(width<=0||height<=0||w<=0||h<=0)return {};
        const int x=edge(b.x,w,width),y=edge(b.y,h,height);
        return {x,y,edge(b.x+b.w,w,width)-x,edge(b.y+b.h,h,height)-y};
    }
};
} // namespace canvas::scene
