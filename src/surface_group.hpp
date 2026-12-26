#pragma once
#include "raster.hpp"
#include "surface_source.hpp"
#include <optional>

namespace canvas {
namespace surface {
// Intersect in wide coordinates. Slot positions can be outside the card,
// while every address computed below must be inside the destination image.
inline Rect intersect(Rect a, Rect b) {
    const int x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    const auto right = std::min(int64_t(a.x)+a.w,int64_t(b.x)+b.w);
    const auto bottom = std::min(int64_t(a.y)+a.h,int64_t(b.y)+b.h);
    if (x >= right || y >= bottom) return {};
    return {x,y,int(right-x),int(bottom-y)};
}

// Both native controls and independent surfaces use the same clipped blit.
// Only a resize preview may stretch a snapshot. It never becomes interactive.
inline Rect blit(Raster& dst, Rect box, Rect clip, const uint32_t* pixels,
                 int width, int height, uint8_t opacity = 255) {
    if (!pixels || width < 1 || height < 1 || !opacity) return {};
    const Rect area = intersect(intersect(box,clip),intersect(dst.clip,{0,0,dst.W,dst.H}));
    if (!area.w || !area.h) return {};
    for (int y=area.y; y<area.y+area.h; ++y) {
        const auto* row = pixels + (size_t(y-box.y)*height/box.h)*width;
        auto* out = dst.pixels.data()+size_t(y)*dst.W+area.x;
        if (width==box.w && opacity==255) std::copy_n(row+(area.x-box.x),area.w,out);
        else for (int x=0; x<area.w; ++x)
            out[x] = blend(out[x],row[size_t(area.x+x-box.x)*width/box.w],opacity);
    }
    return area;
}
} // namespace surface

// One group per card. The caller supplies slots in back-to-front paint order
// and owns all sources. No borrowed pixel pointer survives draw().
class SurfaceGroup {
    using Event = native::Input;
    struct Slot {
        SurfaceSource* source;
        uint64_t generation, configuration, frame;
        Rect box, hit;
        bool live() const {
            const auto f = source->snapshot();
            return f.current && f.generation==generation && f.configuration==configuration &&
                   f.number>=frame && f.width==box.w && f.height==box.h;
        }
    };
    Rect bounds{};
    std::vector<Slot> staged, shown;
    SurfaceSource* focus = nullptr;
    bool pressed = false;

    const Slot* selected() const {
        if (focus) for (const auto& slot:shown) if (slot.source==focus) return &slot;
        return nullptr;
    }
    const Slot* hit(int x, int y) const {
        for (auto it=shown.rbegin(); it!=shown.rend(); ++it)
            if (it->hit.contains(x,y)) return &*it;
        return nullptr;
    }
    bool select(const Slot* slot) {
        if (!slot || !slot->live()) return false;
        if (slot->source==focus) return true;
        cancel();
        if (!slot->source->input({Event::Focus,0,0,1})) return false;
        focus = slot->source;
        return true;
    }
public:
    // All bounds, clips and optional input regions are in display pixels.
    void begin(Rect content) {
        bounds=content;
        staged.clear();
    }
    bool draw(Raster& dst, SurfaceSource& source, Rect box,
              std::optional<Rect> inputRegion = {}, uint8_t opacity = 255) {
        const auto f=source.snapshot();
        if (!f.generation || !f.configuration || !f.number || f.width<1 || f.height<1 ||
            size_t(f.height)>f.count/size_t(f.width)) return false;
        for (const auto& slot:staged) if (slot.source==&source) return false;
        const auto clipped=surface::blit(dst,box,bounds,f.pixels,f.width,f.height,opacity);
        if (!clipped.w || !clipped.h) return false;
        const auto area=inputRegion ? surface::intersect(clipped,*inputRegion) : clipped;
        const bool ready=f.current && f.width==box.w && f.height==box.h;
        // An old-size preview occludes lower slots but cannot take input.
        staged.push_back({&source,f.generation,f.configuration,ready?f.number:0,box,area});
        return ready;
    }
    void presented(bool success) {
        if (!success) { clear(); return; }
        if (const auto* old=selected()) {
            const bool retained=std::any_of(staged.begin(),staged.end(),[&](const Slot& s) {
                return s.source==focus && s.generation==old->generation &&
                       s.configuration==old->configuration && s.frame && s.hit.w && s.live();
            });
            if (!retained) cancel();
        }
        shown.swap(staged);
        staged.clear();
        for (const auto& slot:shown)
            if (slot.frame && slot.live()) slot.source->presented(slot.frame);
    }
    bool focused() const { return focus!=nullptr; }
    bool captured() const { return pressed; }
    void cancel() {
        const auto* old=selected();
        if (old && old->source->snapshot().generation==old->generation) {
            old->source->input({Event::Cancel});
            old->source->input({Event::Focus,0,0,0});
        }
        pressed=false;
        focus=nullptr;
    }
    void clear() {
        cancel();
        shown.clear();
        staged.clear();
    }
    bool input(Event ev) {
        if (ev.type==Event::Cancel || (ev.type==Event::Focus && !ev.value)) {
            cancel();
            return true;
        }
        const bool pointer=ev.type==Event::Down || ev.type==Event::Up ||
                           ev.type==Event::Move || ev.type==Event::Wheel;
        if ((ev.type==Event::Up && !pressed) || (ev.type==Event::Down && pressed)) return false;
        if (const auto* old=selected(); old && !old->live()) {
            const bool lost=pressed;
            cancel();
            if (lost) return false;
        }
        if (ev.type==Event::Focus) {
            for (auto it=shown.rbegin(); it!=shown.rend(); ++it)
                if (it->frame && it->hit.w && select(&*it)) return true;
            return false;
        }
        const auto* slot=pointer && !pressed ? hit(ev.x,ev.y) : selected();
        if (!slot || !slot->frame || !slot->live()) {
            if (ev.type==Event::Down) cancel();
            return false;
        }
        if ((ev.type==Event::Down || ev.type==Event::Wheel) && !select(slot)) return false;
        if (pointer) {
            ev.x-=slot->box.x;
            ev.y-=slot->box.y;
        }
        const bool sent=slot->source->input(ev);
        if (ev.type==Event::Down) pressed=sent;
        if (ev.type==Event::Up) pressed=false;
        if (!sent && ev.type!=Event::Move) cancel();
        return sent;
    }
};
} // namespace canvas
