#pragma once
#include "controls.hpp"

namespace orbit {
// Geometry probes for historical host fixtures. No second renderer.
inline Layout placeControls(const Controls& c,int width,int height,bool busy){
    Layout out;
    if(c.free)return out;
    for(auto& i:c.plan.project(catalog(),width,height,{busy?"busy":"idle"})){
        if(!i.id.empty())out[resolve(i.id)]=i.box;
        else if(i.role==canvas::native::Role::Panel)out.panels.push_back(i.box);
    }
    return out;
}

inline Part Layout::hit(int x,int y) const {
    for(size_t i=1;i<rects.size();++i)if(rects[i].contains(x,y))return Part(i);
    return Part::None;
}
} // namespace orbit
