#pragma once

#include "raster.hpp"
#include "surface_group.hpp"

namespace canvas::native {
// The compositor supplies trusted captions, pointer position and the same
// projected button rectangles it uses for input. No embedded surface can
// select frame actions, supply a status badge or draw outside its content.
template<class UI>
class FramePainter {
    UI& ui;
    const bool dark=ui.darkChrome;
    const RGB blue=dark?0x85aaff:0x315eee,green=dark?0x57d2ad:0x128375,dim=dark?0xafc0da:0x526781;
    const RGB paper=dark?0x1c293d:0xffffff,ink=dark?0xeaf2ff:0x142440,divider=dark?0x3c5069:0xcfdae9;

    int u(double n) const { return std::max(1,int(std::lround(ui.unit*n))); }
    bool hover(Rect r) const { return r.contains(ui.mx,ui.my); }
    Rect clipped(Rect box) const {
        const auto clip = ui.clip;
        const int x = std::max({0,clip.x,box.x}), y = std::max({0,clip.y,box.y});
        return {x,y,std::max(0,std::min({ui.W,clip.x+clip.w,box.x+box.w})-x),
                    std::max(0,std::min({ui.H,clip.y+clip.h,box.y+box.h})-y)};
    }

public:
    explicit FramePainter(UI& target) : ui(target) {}

    void restore(Rect r, const std::string& title, const std::string& shortcut) const {
        const auto fill = dark?(hover(r)?0x334b72:0x263756):hover(r)?0xd6e6ff:0xeaf2ff;
        const int cy = r.cy(), x = r.x+u(2.6), radius = u(1);
        ui.box({r.x+u(.4),r.y+u(.9),r.w-2*u(.4),r.h-2*u(.9)},fill,u(2.1));
        ui.box({x-radius,cy-radius,2*radius,2*radius},blue,radius);
        const int inner = u(.52);
        ui.box({x-inner,cy-inner,2*inner,2*inner},fill,inner);
        const auto previous = ui.clip;
        const int end = r.x+r.w-u(1.65), start = r.x+u(4.25);
        ui.clip = clipped({start,r.y,end-start-u(ui.textWidthVU(shortcut,1.55)+.4),r.h});
        ui.text(title,start,cy,u(1.75),dark?0x99bbff:0x204da7,0,true);
        ui.clip = previous;
        ui.text(shortcut,end,cy,u(1.55),dim,2);
    }

    void framePanel(Rect w, bool focused, int outer, int inner) const {
        ui.box(w,dark?(focused?0x6184bb:0x445775):focused?0x9dbaf9:0xb4c6dc,outer);
        ui.box({w.x+1,w.y+1,w.w-2,w.h-2},paper,inner);
    }

    template<class Draw>
    void window(Rect w, Rect content, bool focused, Draw drawContent, bool opaqueSlot=true) const {
        ui.shade({w.x,w.y+u(1),w.w,w.h},u(3),34);
        framePanel(w,focused,u(2),u(1.9));
        const auto previous = ui.clip;
        ui.clip = clipped(content);
        if(opaqueSlot)ui.box(content,dark?0x192639:0xf1f5fc);
        drawContent();
        ui.clip = previous;
    }

    // A resize previews the previous buffer, without changing its owner or
    // resampling relative to the dirty rectangle instead of the whole view.
    void surface(Rect box, const uint32_t* pixels, int width, int height,
                 const std::string& placeholder) const {
        if (!pixels) {
            ui.text(placeholder,box.cx(),box.cy(),u(2),dim,1);
            return;
        }
        surface::blit(ui,box,ui.clip,pixels,width,height);
    }

    // Give the owner the available label width so it can preserve important
    // identity information when shortening a long status string.
    template<class Status>
    void caption(Rect w, Rect content, Rect firstButton, const std::string& title,
                 const std::string& notice, bool pending, Status status, bool defaultIcon=true) const {
        const int cy = w.y+u(2.5), x = w.x+u(3);
        ui.line(w.x+2,content.y-1,w.x+w.w-3,content.y-1,divider,1);
        if (defaultIcon) {
            ui.box({x-u(1.18),cy-u(1.18),u(2.36),u(2.36)},blue,u(1.18));
            ui.box({x-u(.66),cy-u(.66),u(1.32),u(1.32)},paper,u(.66));
        }
        const int right = (firstButton.w ? firstButton.x : w.x+w.w)-u(1);
        const int split = w.x+std::max(u(13.7),u(7.4+ui.textWidthVU(title,2.12,true)));
        const int left = split+u(3.7);
        const auto previous = ui.clip;
        ui.clip = clipped({w.x,w.y,right-w.x,content.y-w.y});
        ui.text(title,w.x+u(5.4),cy,u(2.12),ink,0,true);
        ui.line(split,cy-u(.9),split,cy+u(.9),divider,1);
        ui.box({split+u(1.9),cy-u(.39),u(.78),u(.78)},pending ? blue : green,u(.39));
        int space = std::max(0,right-left);
        ui.clip = clipped({left,w.y,space,content.y-w.y});
        if (!notice.empty()) {
            space = std::max(0,space-u(ui.textWidthVU(notice,1.65,true)+3));
            ui.text(notice,right-u(1),cy,u(1.65),0xb45121,2,true);
        }
        ui.clip = clipped({left,w.y,space,content.y-w.y});
        ui.text(status(space/u(1.9)),left,cy,u(1.78),dim);
        ui.clip = previous;
    }

    void downloads(Rect r,bool active,bool attention) const {
        const auto color=active||hover(r)?blue:dim;
        if(hover(r)||active)ui.box({r.x+u(.5),r.y+u(.5),r.w-u(1),r.h-u(1)},dark?0x304566:0xe9f0fd,u(1.2));
        const int x=r.cx(),y=r.cy(),d=u(.75);
        ui.line(x,y-u(1.05),x,y+u(.35),color,1.8);
        for(int sign:{-1,1})ui.line(x,y+u(.35),x+d*sign,y-u(.35),color,1.8);
        ui.line(x-u(.95),y+u(.98),x+u(.95),y+u(.98),color,1.8);
        if(attention||active)ui.box({x+u(1),y-u(1.65),u(.86),u(.86)},active?blue:green,u(.43));
    }

    void controls(Rect w, Rect fit, Rect hide, Rect close, Rect grip, bool maximized=false) const {
        if (close.w) {
            if (hover(close)) ui.box(close,0xffeded,u(1));
            const int q = u(.65), x = close.cx(), y = close.cy();
            for (int sign : {-1,1})
                ui.line(x-q,y-q*sign,x+q,y+q*sign,hover(close) ? 0xbc3645 : dim,1.7);
        }
        if (hide.w) {
            if (hover(hide)) ui.box(hide,(dark?0x304566:0xe9f0fd),u(1));
            ui.line(hide.cx()-u(.8),hide.cy(),hide.cx()+u(.8),hide.cy(),dim,1.8);
        }
        if (fit.w) {
            if (hover(fit)) ui.box(fit,(dark?0x304566:0xe9f0fd),u(1));
            const int k = u(maximized?.65:.74);
            const int offset=maximized?u(.2):0;
            auto outline=[&](int d){
                const int x=fit.cx()-k+d,y=fit.cy()-k-d;
                ui.box({x,y,2*k,2*k},dim,2);
                ui.box({x+2,y+2,2*k-4,2*k-4},hover(fit)?(dark?0x304566:0xe9f0fd):paper,1);
            };
            if(maximized)outline(offset);
            outline(-offset);
        }
        if (grip.w) {
            const int ex = w.x+w.w-u(.68), ey = w.y+w.h-u(.68);
            for (int n=1; n<=3; ++n) {
                const int d = u(.56*n);
                ui.line(ex-d,ey,ex,ey-d,hover(grip)?blue:dim,1.5);
            }
        }
    }
};
} // namespace canvas::native
