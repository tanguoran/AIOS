#pragma once
#include "workspace.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace canvas::wm {
// A layout consists of slots bound by semantic ID. Painting, keyboard order
// and hit testing all consume this one plan. No callback is serializable.
struct LauncherLayout {
    static constexpr int width=80,height=36,perPage=8;
    struct Tile {
        std::string key;
        cp::Box box;
        bool row=false;
        std::string tone;
    };
    bool compact=false;
    std::string accent="blue";
    std::vector<Tile> slots;
    static bool validTone(const std::string& value){
        return value=="blue"||value=="mint"||value=="violet"||value=="amber"||value=="rose"||value=="slate";
    }
    bool append(Tile tile){
        auto b=tile.box;
        if(slots.size()>=14||b.x<0||b.y<0||b.w>width||b.h>height||
           b.x>width-b.w||b.y>height-b.h||b.w<(tile.row?19:12)||b.h<(tile.row?7:13)||
           (!tile.tone.empty()&&!validTone(tile.tone)))return false;
        for(auto& old:slots)
            if(old.key==tile.key||workspace::intersects(b,old.box))return false;
        slots.push_back(std::move(tile));
        return true;
    }
    // Keep every newly installed or unmentioned entry accessible. Explicit
    // slots use page zero. Later pages use the same built-in adaptive grid.
    static Tile preset(int index,bool rows){
        const int cols=rows?2:4,w=width/cols,h=height/(perPage/cols);
        return {{},{index%cols*w,index/cols*h,w,h},rows,{}};
    }
};
} // namespace canvas::wm
