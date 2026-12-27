#pragma once
#include "window_manager.hpp"
#include "raster.hpp"
#include <cmath>

namespace canvas::wm {
template<class UI>
void drawTile(UI& ui,Rect icon,RGB color){
    const int s=icon.w;
    ui.box(icon,color,s/4);
    for(int n=1;n<=s/2;++n){
        const int inset=int(std::ceil(std::max(0.,s*.25-n)));
        ui.box({icon.x+inset+2,icon.y+n,s-4-2*inset,1},0xffffff,0,int(34*(1.-2.*n/s)));
    }
}
// Local launcher art belongs to the trusted installation, never the client.
// Share it with the title bar so a window and its Dock tile are recognizable.
template<class UI>
void drawAppIcon(UI& ui,App app,Rect icon){
    const int s=icon.w,x=icon.cx(),y=icon.cy();
    const RGB fg=0xffffff;
    const RGB color=app==App::WeChat?0x0abe65:app==App::Orbit?0x315ffc:0x078988;
    drawTile(ui,icon,color);
    const auto scale=[&](double v){return int(std::lround(v*s));};
    auto line=[&](double a,double c,double d,double e){
        ui.line(x+scale(a),y+scale(c),x+scale(d),y+scale(e),fg,float(std::max(1,scale(.052))));
    };
    auto oval=[&](double dx,double dy,double w,double h,RGB col){
        ui.rounded(x+s*dx,y+s*dy,s*w,s*h,s*std::min(w,h)/2,0,{col,255},{},0);
    };
    if(app==App::WeChat){
        oval(-.092,-.067,.49,.41,fg);
        line(-.2,.05,-.24,.13);
        oval(.12,.09,.5,.44,color);
        oval(.12,.09,.42,.36,fg);
        line(.2,.2,.25,.27);
        for(double offset:{-.082,.082}){
            oval(-.095+offset,-.11,.055,.055,color);
            oval(.118+offset,.055,.05,.05,color);
        }
    }else if(app==App::Orbit){
        oval(0,0,.61,.61,fg);
        oval(0,0,.36,.36,color);
        oval(.19,-.18,.13,.13,0xbbd9ff);
    }else{
        for(int i=-1;i<=1;i++){
            line(-.24,.15*i,.24,.15*i);
            oval(i==0?.11:-.1,.15*i,.124,.124,fg);
        }
    }
}
} // namespace canvas::wm
