#pragma once
#include "window_manager.hpp"
#include "raster.hpp"
#include <cmath>
#include <string_view>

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
// The grab strip, the launcher card and the rail share the same art.
template<class UI>
void drawAppIcon(UI& ui,App app,Rect icon){
    const int s=icon.w,x=icon.cx(),y=icon.cy();
    const RGB fg=0xffffff;
    const bool installed=app>=App::User0&&app<App::Count;
    const std::string_view title=installed?label(app):"";
    const RGB color=title=="Google Chrome"?0xf0f4fa:title=="NetSurf"?0x1a91b5:title=="L3afpad"?0x2b9479:
        app==App::WeChat?0x0abe65:app==App::Orbit?0x315ffc:
        app==App::Terminal?0x16263e:app>=App::User0?0x6652cf:0x078988;
    drawTile(ui,icon,color);
    const auto scale=[&](double v){return int(std::lround(v*s));};
    auto line=[&](double a,double c,double d,double e,double t=.052){
        ui.line(x+scale(a),y+scale(c),x+scale(d),y+scale(e),fg,float(std::max(1,scale(t))));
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
    }else if(app==App::Terminal){
        line(-.25,-.16,-.085,0);line(-.085,0,-.25,.16);
        ui.box({x,y+scale(.14),scale(.26),std::max(1,scale(.055))},0x65edc9,1);
    }else if(title=="Google Chrome"){
        for(int i=0;i<s;++i)for(int j=0;j<s;++j){
            double a=(i+.5)/s-.5,b=(j+.5)/s-.5;
            if(a*a+b*b>.405*.405)continue;
            RGB c=b<-.152||(a<0&&b<1.732*a+.304)?0xe64b40:
                  b>-1.732*a+.304?0xf5b52f:0x189e67;
            ui.dot(icon.x+i,icon.y+j,c);
        }
        oval(0,0,.39,.39,fg);
        oval(0,0,.30,.30,0x307be9);
    }else if(title=="NetSurf"){
        oval(0,0,.68,.68,fg);oval(0,0,.59,.59,color);
        for(double dy:{-.11,.11})line(-.30,dy,.30,dy,.036);
        for(double dx:{-.065,.065}){
            line(0,-.31,dx*2.2,0,.04);line(dx*2.2,0,0,.31,.04);
        }
    }else if(title=="L3afpad"){
        ui.box({x-scale(.23),y-scale(.31),scale(.46),scale(.62)},fg,scale(.06));
        for(double a:{-.14,0.,.14})
            ui.box({x-scale(.14),y+scale(a),scale(a>0?.17:.28),std::max(1,scale(.04))},color,1);
    }else if(installed){
        ui.box({x-scale(.29),y-scale(.25),scale(.58),scale(.5)},fg,scale(.08));
        ui.box({x-scale(.24),y-scale(.085),scale(.48),scale(.275)},color,scale(.035));
        oval(-.17,-.17,.065,.065,color);
        oval(-.05,-.17,.065,.065,color);
    }else{
        for(int i=-1;i<=1;i++){
            line(-.24,.15*i,.24,.15*i);
            oval(i==0?.11:-.1,.15*i,.124,.124,fg);
        }
    }
}
} // namespace canvas::wm
