#pragma once
#include "raster.hpp"

namespace canvas {
// Apply one compositor mask after every content path (live, preview,
// rollback and loading). Only the corner patches depend on the backdrop.
// Clip and coverage use the same pixel centers as demo::Hit::contains.
class RoundedFrame {
    Raster& ui;
    Rect rect;
    int radius;
    std::vector<RGB> saved;
    template<class Visit> void corners(Visit visit)const{
        for(int k=0;k<4;++k)for(int j=0;j<radius;++j){
            const int y=rect.y+((k&2)?rect.h-1-j:j);
            if(unsigned(y)>=unsigned(ui.H))continue;
            for(int i=0;i<radius;++i){
                const int x=rect.x+((k&1)?rect.w-1-i:i);
                if(unsigned(x)<unsigned(ui.W)&&ui.clip.contains(x,y))
                    visit(ui.pixels[size_t(y)*ui.W+x],i,j);
            }
        }
    }
public:
    RoundedFrame(Raster& raster,Rect box,int r):ui(raster),rect(box),
        radius(std::clamp(r,0,std::max(0,std::min(box.w,box.h)/2))){
        saved.reserve(4*radius*radius);
        corners([&](RGB& pixel,int,int){saved.push_back(pixel);});
    }
    void finish(){
        size_t n=0;
        corners([&](RGB& pixel,int i,int j){
            const double x=radius-.5-i,y=radius-.5-j;
            const int coverage=int(std::lround((radius+.5-std::sqrt(x*x+y*y))*255));
            pixel=blend(saved[n++],pixel,coverage);
        });
    }
};
} // namespace canvas
