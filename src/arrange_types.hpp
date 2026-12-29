#pragma once
#include "workspace.hpp"
#include <algorithm>
#include <vector>

// Geometry only. Inputs come from the last published compositor frame.
// Never inspect pixels, card contents, app IDs or application-specific layouts.
namespace canvas::arrange {
using cp::Box;
using std::vector;
constexpr int gap=workspace::gridStep;
enum class Style {Balanced, Columns, Rows, Focus};
enum class Side {Left, Right, Top, Bottom};
struct Options {
    Style style=Style::Balanced;
    Side side=Side::Left;
    int lead=-1;                 // index in this exact snapshot
    int share=60;                // percent along the primary axis
    bool resize=true;
    bool operator==(const Options& o)const{
        return style==o.style&&side==o.side&&lead==o.lead&&share==o.share&&resize==o.resize;
    }
};
struct Tile {
    Box box;
    // Zero minimum means that axis has a fixed length. A zero maximum
    // allows expansion to the workspace edge. Locked tiles are obstacles.
    int minW=0,minH=0;
    bool locked=false;
    int maxW=0,maxH=0;
    Box natural{};
};
inline bool equal(Box a,Box b){return a.x==b.x&&a.y==b.y&&a.w==b.w&&a.h==b.h;}
inline bool inside(Box a,Box b){
    return b.w>0&&b.h>0&&b.x>=a.x&&b.y>=a.y&&b.w<=a.w&&b.h<=a.h&&
        b.x-a.x<=a.w-b.w&&b.y-a.y<=a.h-b.h;
}
inline bool apart(Box a,Box b,int spacing=gap){
    return a.x+a.w+spacing<=b.x||b.x+b.w+spacing<=a.x||
           a.y+a.h+spacing<=b.y||b.y+b.h+spacing<=a.y;
}
struct Plan {
    vector<Box> boxes;
    const char* error=nullptr;
    int moved=0,resized=0,free=0;
    explicit operator bool()const{return !error;}
};

} // namespace canvas::arrange
