#pragma once

#include "raster.hpp"

namespace canvas::native {
// The compositor supplies trusted captions, pointer position and the same
// projected button rectangles it uses for input. No embedded surface can
// select frame actions, supply a status badge or draw outside its content.
template<class UI>
class FramePainter {
    UI& ui;
    static constexpr RGB blue = 0x315eee, green = 0x128375, dim = 0x526781;
    static constexpr RGB paper = 0xffffff, ink = 0x142440, divider = 0xcfdae9;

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
        const auto fill = hover(r) ? 0xd6e6ff : 0xeaf2ff;
        const int cy = r.cy(), x = r.x+u(2.6), radius = u(1);
        ui.box({r.x+u(.4),r.y+u(.9),r.w-2*u(.4),r.h-2*u(.9)},fill,u(2.1));
        ui.box({x-radius,cy-radius,2*radius,2*radius},blue,radius);
        const int inner = u(.52);
        ui.box({x-inner,cy-inner,2*inner,2*inner},fill,inner);
        const auto previous = ui.clip;
        const int end = r.x+r.w-u(1.65), start = r.x+u(4.25);
        ui.clip = clipped({start,r.y,end-start-u(ui.textWidthVU(shortcut,1.55)+.4),r.h});
        ui.text(title,start,cy,u(1.75),0x204da7,0,true);
        ui.clip = previous;
        ui.text(shortcut,end,cy,u(1.55),dim,2);
    }

    template<class Draw>
    void window(Rect w, Rect content, bool focused, Draw drawContent) const {
        ui.shade({w.x,w.y+u(1),w.w,w.h},u(3),34);
        ui.box(w,focused ? 0x9dbaf9 : 0xb4c6dc,u(2));
        ui.box({w.x+1,w.y+1,w.w-2,w.h-2},paper,u(1.9));
        const auto previous = ui.clip;
        ui.clip = clipped(content);
        ui.box(content,0xf1f5fc);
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
        const auto clip = clipped(box);
        if (width<1 || height<1 || clip.w<1 || clip.h<1) return;
        for (int y=clip.y; y<clip.y+clip.h; ++y) {
            const auto* from = pixels + (size_t(y-box.y)*height/box.h)*width;
            auto* to = ui.pixels.data()+size_t(y)*ui.W+clip.x;
            if (width==box.w) std::copy_n(from+(clip.x-box.x),clip.w,to);
            else for (int x=0; x<clip.w; ++x) to[x] = from[size_t(clip.x+x-box.x)*width/box.w];
        }
    }

    // Give the owner the available label width so it can preserve important
    // identity information when shortening a long status string.
    template<class Status>
    void caption(Rect w, Rect content, Rect firstButton, const std::string& title,
                 const std::string& notice, bool pending, Status status) const {
        const int cy = w.y+u(2.5), x = w.x+u(3);
        ui.line(w.x+2,content.y-1,w.x+w.w-3,content.y-1,divider,1);
        ui.box({x-u(1.18),cy-u(1.18),u(2.36),u(2.36)},blue,u(1.18));
        ui.box({x-u(.66),cy-u(.66),u(1.32),u(1.32)},paper,u(.66));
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

    void controls(Rect w, Rect fit, Rect hide, Rect close, Rect grip, bool maximized=false) const {
        if (close.w) {
            if (hover(close)) ui.box(close,0xffeded,u(1));
            const int q = u(.65), x = close.cx(), y = close.cy();
            for (int sign : {-1,1})
                ui.line(x-q,y-q*sign,x+q,y+q*sign,hover(close) ? 0xbc3645 : dim,1.7);
        }
        if (hide.w) {
            if (hover(hide)) ui.box(hide,0xe9f0fd,u(1));
            ui.line(hide.cx()-u(.8),hide.cy(),hide.cx()+u(.8),hide.cy(),dim,1.8);
        }
        if (fit.w) {
            if (hover(fit)) ui.box(fit,0xe9f0fd,u(1));
            const int k = u(maximized?.65:.74);
            const int offset=maximized?u(.2):0;
            auto outline=[&](int d){
                const int x=fit.cx()-k+d,y=fit.cy()-k-d;
                ui.box({x,y,2*k,2*k},dim,2);
                ui.box({x+2,y+2,2*k-4,2*k-4},hover(fit)?0xe9f0fd:paper,1);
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
