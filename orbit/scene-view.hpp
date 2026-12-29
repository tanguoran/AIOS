#pragma once

#include "controls.hpp"
#include "protocol.hpp"
#include "workspace.hpp"
#include "surface.hpp"
#include <cmath>

namespace orbit {
// Resolve the same outer rectangle for the trusted frame, WebKit allocation,
// absolute Canvas hit table and the editor's local cursor coordinates.
struct SceneView {
    cp::Box frame{};
    Layout local{};
    std::vector<cp::Box> widgets;
    static canvas::Rect content(canvas::Rect outer, double scale) {
        const auto px = [scale](double v){ return std::max(1,int(std::lround(v*scale))); };
        const int inset = px(.5), header = px(5);
        return {outer.x+inset,outer.y+header,outer.w-2*inset,outer.h-header-px(1)};
    }
    bool project(const Controls& plan, double scale, canvas::scene::Viewport screen={}) {
        if (!plan.free || !std::isfinite(scale) || scale < 1 || scale > 64) return false;
        const auto r = plan.boxes[size_t(Part::Page)];
        SceneView candidate;
        candidate.frame = {r.x,r.y,r.w,r.h};
        auto projectBox=[&](cp::Box b){
            auto rect=cp::project(b,scale);
            if(screen.width>0&&screen.height>0){
                const auto board=canvas::workspace::pixels(screen.width,screen.height);
                rect.x+=board.x;rect.y+=board.y;
            }
            return rect;
        };
        const auto outer = projectBox(candidate.frame);
        const auto body = content({outer.x,outer.y,outer.w,outer.h},scale);
        if (body.w < 512 || body.h < 320 ||
            body.w > surfaceMaxWidth || body.h > surfaceMaxHeight) return false;
        candidate.local[Part::Page] = {0,0,body.w,body.h};
        for (auto part : plan.order) {
            const auto g = plan.boxes[size_t(part)];
            candidate.widgets.push_back({g.x,g.y,g.w,g.h});
            const auto p = projectBox(candidate.widgets.back());
            if (p.w < (part==Part::Address ? 180 : 32) || p.h < 32) return false;
            candidate.local[part] = {p.x-body.x,p.y-body.y,p.w,p.h};
        }
        *this = std::move(candidate);
        return true;
    }
};
} // namespace orbit
