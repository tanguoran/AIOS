#include "browser.hpp"

namespace orbit {
namespace {
using canvas::Raster;
using canvas::Rect;
using canvas::RGB;
constexpr RGB ink = 0x142a48, dim = 0x536780, signal = 0x295de6, pale = 0xe6edff;
constexpr RGB quiet = 0x9daec3, paper = 0xffffff, border = 0xd5dfec, amber = 0xb45121;
constexpr double tau = 6.283185307179586;

Rect intersect(Rect a, Rect b) {
    int x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    return {x, y, std::max(0,std::min(a.x+a.w,b.x+b.w)-x),
                  std::max(0,std::min(a.y+a.h,b.y+b.h)-y)};
}

Rect translated(Rect r, Rect parent) {
    return {r.x + parent.x, r.y + parent.y, r.w, r.h};
}

struct Palette {
    RGB accent, background;
};

Palette palette(const std::string& tone) {
    if (tone == "blue") return {0x2159da,0xe4edff};
    if (tone == "teal") return {0x00746c,0xdaf3ee};
    if (tone == "amber") return {0x995007,0xffefd7};
    if (tone == "rose") return {0xb12c59,0xffe6ed};
    if (tone == "ink") return {0x172944,0x101d31};
    return {0x475c77,0xeff3f8};
}

// Use the same pixel radius as input. Keep every stroke inside the box,
// including focus rings on controls flush with an edge of the viewport.
void styledBox(Raster& r, Rect box, const canvas::scene::Style& style,
               RGB fill, RGB stroke, bool focus = false) {
    const int radius = style.radius(box);
    r.box(box,stroke,radius);
    auto inset = [&](int d, RGB color) {
        r.box({box.x+d,box.y+d,box.w-2*d,box.h-2*d},color,std::max(0,radius-d));
    };
    if (focus) inset(2,paper);
    inset(focus ? 4 : 1,fill);
}

const char* label(Part part) {
    switch (part) {
    case Part::Back: return "Back";
    case Part::Forward: return "Forward";
    case Part::Reload: return "Reload";
    case Part::Stop: return "Stop loading";
    case Part::Go: return "Go to address";
    default: return "";
    }
}

struct Notice {
    const char* title;
    const char* brief;
    const char* hint;
};

// Only fixed local strings may appear in browser chrome.
Notice describe(const std::string& code) {
    if (code == "popup") return {"Pop-up blocked","No pop-up","Open the link in this tab."};
    if (code == "method") return {"Method blocked","GET only","Only GET requests are allowed."};
    if (code == "scheme") return {"HTTPS required","Use HTTPS","Use an https:// address."};
    if (code == "host") return {"Public domain required","Bad domain","Enter a public site name."};
    if (code == "port") return {"Only port 443 allowed","Port 443","Remove the port or use 443."};
    if (code == "forbidden") return {"HTTP 403 Forbidden","HTTP 403","Access was refused."};
    if (code == "invalid_url") return {"Invalid address","Bad URL","Check the address and try again."};
    if (code == "too_long") return {"Address is too long","Too long","Shorten the address."};
    if (code == "local_url") return {"Enter an HTTP or HTTPS address","Bad URL","Check the address."};
    if (code == "denied") return {"Permission denied","Denied","Orbit could not get permission."};
    if (code == "policy") return {"Navigation blocked","Policy","This navigation is not allowed."};
    if (code == "network") return {"Connection failed","Network","Check the network or try again."};
    if (code == "unsupported") return {"Unsupported response","Format","Orbit cannot display this response."};
    if (code == "tls") return {"Certificate error","TLS error","Orbit could not verify this site."};
    if (code == "http") return {"HTTP error","HTTP","The site returned an error."};
    if (code == "process") return {"Service unavailable","Service","Restart the browser."};
    if (code == "renderer") return {"Rendering failed","Renderer","Try reloading the page."};
    return {"Unable to load","Load error","Try reloading the page."};
}

// Match Raster::text for these ASCII, bold, size-12 labels. Reserve space
// using the actual font, including when the draft scrolls under the caret.
int labelWidth(const Raster& r, const char* text) {
    int advance = 0;
    for (; *text; ++text) {
        auto it = r.type.find(65536u + static_cast<unsigned char>(*text));
        if (it == r.type.end()) it = r.type.find('?');
        if (it != r.type.end()) advance += it->second.advance;
    }
    return (advance + 255) / 256;
}

void icon(Raster& r, Part part, int x, int y, RGB color) {
    auto line = [&](double a, double b, double c, double d) {
        r.segment(x+a,y+b,x+c,y+d,1.85,{color,255});
    };
    if (part == Part::Back || part == Part::Forward || part == Part::Go) {
        int direction = part == Part::Back ? -1 : 1;
        line(-8,0,8,0);
        line(direction,-7,8*direction,0);
        line(direction,7,8*direction,0);
    } else if (part == Part::Home) {
        line(-9,-1,0,-9); line(0,-9,9,-1);
        line(-7,-2,-7,8); line(7,-2,7,8);
        line(-7,8,-2,8); line(7,8,2,8);
        line(-2,8,-2,2); line(-2,2,2,2); line(2,2,2,8);
    } else if (part == Part::Stop) {
        line(-6,-6,6,6); line(-6,6,6,-6);
    } else if (part == Part::Reload) {
        for (int i=2; i<29; ++i) {
            double a = i*tau/32, b = (i+1)*tau/32;
            line(8*std::cos(a),8*std::sin(a),8*std::cos(b),8*std::sin(b));
        }
        line(7,-10,7,-4); line(7,-4,1,-4);
    }
}

void orbitMark(Raster& r, int x, int y) {
    r.rounded(x,y,48,48,24,0,{signal,255},{},0);
    r.rounded(x-3,y-4,29,29,15,0,{0x4d8bff,200},{},0);
    r.rounded(x,y,78,24,12,-.46,{}, {paper,255},6);
    r.rounded(x,y,78,24,12,-.46,{}, {ink,255},2.5);
    r.rounded(x+32,y-19,10,10,5,0,{0x10a991,255},{paper,255},2);
}

// Shadows are decorative. The foreground stays inside the declared hit box.
void floatingControl(Raster& r, Rect box, RGB fill, RGB edge, bool focus) {
    const int radius = std::min({box.w/2,box.h/2,14});
    const int stroke = focus ? 2 : 1;
    r.shade({box.x,box.y+2,box.w,box.h},6,28);
    r.rounded(box.x+box.w*.5,box.y+box.h*.5,box.w-stroke,box.h-stroke,
              radius-stroke*.5,0,{fill,255},{edge,255},stroke);
}

void addressIcon(Raster& r, int x, int y, RGB color) {
    // Generic web glyph, independent of the page's origin and TLS status.
    r.rounded(x,y,16,16,8,0,{}, {color,255},1.5);
    r.rounded(x,y,7,16,3.5,0,{}, {color,255},1.3);
    r.segment(x-8,y,x+8,y,1.4,{color,255});
}
} // namespace

std::string Browser::headerNotice() const {
    // No edit box in this scene. Leave the last good frame untouched.
    if ((!plan_.free && !plan_.custom) || layout_[Part::Address].w || !hasFrame() || state_.error.empty()) return {};
    return describe(state_.error).brief;
}

void Browser::paintAddress(Raster& r, Rect box, int origin) {
    bool editing = focused_ == Part::Address;
    bool web = publicWeb_;
    bool warning = !editError_.empty() ||
                   (!state_.error.empty() && !(web && editing && edited_ && revision_ != submitted_));
    int size = plan_.free ? 16 : box.h == 32 ? 14 : 15;
    int left = box.x + 12, right = box.x + box.w - 12;
    if (plan_.custom) {
        const auto& style = plan_.styles[size_t(Part::Address)];
        const auto accent = palette(style.tone).accent;
        const bool hover = hover_ == Part::Address;
        const auto edge = warning ? amber : editing || hover ? accent : canvas::blend(accent,paper,88);
        const auto fill = warning || style.variant == "outline" ? paper : canvas::blend(paper,accent,26);
        styledBox(r,box,style,fill,edge,editing);
        if (box.w >= 288) {
            addressIcon(r,left+10,box.cy(),warning ? amber : accent);
            left += 30;
        }
    } else if (plan_.free) {
        const RGB edge = warning ? amber : editing ? signal :
                         hover_ == Part::Address ? 0x93b1f3 : 0xc2d2e8;
        floatingControl(r,box,paper,edge,editing);
        if (!warning || box.w >= 240) {
            addressIcon(r,left+10,box.cy(),warning ? amber : editing ? signal : dim);
            left += 30;
        }
        right -= 4;
    } else {
        r.rounded(box.cx(),box.cy(),box.w-2,box.h-2,10,0,{paper,255},
                  {warning ? amber : editing ? signal : border,255},editing ? 2 : 1);
    }
    if (warning) {
        auto notice = describe(editError_.empty() ? state_.error : editError_);
        const char* text = labelWidth(r,notice.title) + 104 <= right-left ? notice.title : notice.brief;
        r.text(text,right,box.cy(),12,amber,2,true);
        right -= labelWidth(r,text) + 10;
    } else if (web && state_.busy && !editing) {
        r.text(stopRequested_ ? "Stopping" : "Loading",right,box.cy(),12,signal,2,true);
        right -= 72;
    } else if (!editing && box.w >= (plan_.free ? 360 : 300)) {
        r.box({right-50, box.cy()-10, 52, 20}, 0xf1f5fa, 5);
        r.text("Ctrl L",right-24,box.cy(),12,dim,1);
        right -= 58;
    }
    auto oldClip = r.clip;
    r.clip = intersect(oldClip, {left-1,box.y+2,right-left+2,box.h-4});
    stops_.clear();
    stops_.reserve(draft_.size()+1);
    double pen = left;
    for (unsigned char c : draft_) {
        stops_.push_back(int(std::lround(pen))-origin);
        auto it = r.type.find(c);
        if (it != r.type.end()) pen += it->second.advance*size / (48.*64.);
    }
    stops_.push_back(int(std::lround(pen))-origin);
    int offset = editing ? std::max(0, stops_[caret_]+origin - right + 2) : 0;
    for (int& stop : stops_) stop -= offset;
    int caret = stops_[caret_] + origin, anchor = stops_[anchor_] + origin;
    if (editing && caret != anchor)
        r.box({std::min(caret,anchor),box.cy()-11,std::abs(caret-anchor),22},0xc7dbff,2);
    if (draft_.empty()) {
        const char* hint = plan_.custom && right-left < 192 ? "Address" :
            !web ? "Enter an address" : plan_.free ? "Search or enter a URL" :
            right-left >= 336 ? "Search DuckDuckGo or enter a web address" : "Search or enter a URL";
        r.text(hint,left+2,box.cy(),size,dim);
    }
    else r.text(draft_,left-offset,box.cy(),size,ink);
    if (editing) r.box({caret,box.cy()-10,2,20},signal,1);
    r.clip = oldClip;
}

void Browser::paintBar(Raster& r, Rect bounds) {
    if (plan_.custom) {
        const auto clip = r.clip;
        for (auto part : plan_.order) {
            const auto box = translated(layout_[part],bounds);
            r.clip = intersect(clip,box);
            if (part == Part::Address) {
                paintAddress(r,box,bounds.x);
                continue;
            }
            const auto& style = plan_.styles[size_t(part)];
            const auto accent = palette(style.tone).accent;
            const bool active = enabled(part);
            const bool hover = active && hover_ == part;
            const bool press = hover && held_ == part;
            const bool focus = active && focused_ == part;
            const bool filled = style.variant == "filled";
            // In an empty tab every navigation action may be disabled. Keep
            // the declared tones distinguishable without suggesting a hover.
            const auto fill = !active ? canvas::blend(paper,accent,filled ? 82 : 38) :
                filled ? canvas::blend(accent,press ? 0 : paper,press ? 54 : hover ? 24 : 0) :
                canvas::blend(paper,accent,press ? 52 : hover ? 26 : 0);
            const auto edge = !active ? canvas::blend(paper,accent,filled ? 142 : 114) :
                focus ? ink : filled ? canvas::blend(accent,paper,56) : accent;
            const auto fg = !active ? (filled ? canvas::blend(ink,accent,124) : canvas::blend(dim,accent,60)) :
                filled ? paper : accent;
            styledBox(r,box,style,fill,edge,focus);
            int contentWidth = 20;
            if (style.display == "label") {
                // Only trusted action names can describe a navigation gesture.
                const auto* text = label(part);
                const int width = labelWidth(r,text);
                const int size = width*14 <= (box.w-16)*12 ? 14 : 12;
                contentWidth = (width*size+11)/12;
                r.text(text,box.cx(),box.cy()+int(press),size,fg,1,true);
            } else icon(r,part,box.cx(),box.cy()+int(press),fg);
            // A non-color cue where it fits, without shifting the action
            // label or replacing a compact button's recognizable icon.
            if (!active && box.w >= contentWidth+56) {
                const auto x = box.cx()-contentWidth/2-13, y = box.cy();
                r.rounded(x,y,11,11,5.5,0,{}, {fg,255},1.4);
                r.segment(x-4,y-4,x+4,y+4,1.4,{fg,255});
            }
        }
        r.clip = clip;
        return;
    }
    if (plan_.free) {
        // Each node uses the content origin, even on the left or above it.
        // Only the compositor clip applies to these independent controls.
        for (auto part : plan_.order) {
            const auto box = translated(layout_[part],bounds);
            if (!box.w || !box.h) continue;
            if (part == Part::Address) {
                paintAddress(r,box,bounds.x);
                continue;
            }
            const bool active = enabled(part);
            const bool hover = active && hover_ == part;
            const bool press = hover && held_ == part;
            const bool focus = active && focused_ == part;
            const bool go = part == Part::Go;
            RGB fill = !active ? 0xf7faff : press ? 0xd6e4ff : hover ? pale : paper;
            RGB edge = focus ? signal : hover ? 0x93b1f3 : 0xc2d2e8;
            RGB fg = !active ? quiet : hover || focus ? signal : ink;
            if (go) {
                fill = !active ? 0xd8e5ff : press ? 0x153dba : hover ? 0x204bd0 : signal;
                edge = !active ? 0xb9cef8 : focus ? 0x142f91 : 0x1f51d0;
                fg = active ? paper : 0x708ec6;
            }
            floatingControl(r,box,fill,edge,focus);
            icon(r,part,box.cx(),box.cy()+int(press),fg);
        }
        return;
    }
    const auto bar = translated(layout_.bar, bounds);
    r.box(bar,0xf4f7fb);
    bool vertical = plan_.vertical();
    Rect divider = vertical ?
        Rect{plan_.edge == Edge::Left ? bar.x+bar.w-1 : bar.x,bar.y,1,bar.h} :
        Rect{bar.x,plan_.edge == Edge::Top ? bar.y+bar.h-1 : bar.y,bar.w,1};
    r.box(divider,state_.busy ? signal : border);
    for (auto part : plan_.order) {
        auto box = translated(layout_[part], bounds);
        if (!box.w) continue;
        if (part == Part::Address) {
            paintAddress(r,box,bounds.x);
            continue;
        }
        bool active = enabled(part), hovered = active && hover_ == part;
        bool selected = active && focused_ == part;
        bool go = part == Part::Go;
        if (go || hovered || selected) {
            RGB base = go ? (active ? signal : 0xdce5ef) : pale;
            r.box(box,hovered ? canvas::blend(base,ink,held_ == part ? 48 : 18) : base,10);
            if (selected && !hovered)
                r.rounded(box.cx(),box.cy(),box.w-2,box.h-2,9,0,{}, {signal,255},1.5);
        }
        RGB fg = !active ? quiet : go ? paper : hovered || selected ? signal : ink;
        icon(r,part,vertical ? box.x+21 : box.cx(),box.cy(),fg);
        if (vertical) r.text(label(part),box.x+43,box.cy(),14,fg,0,true);
    }
    if (vertical) r.text("Ctrl L   ·   Address",bar.cx(),bar.y+bar.h-24,13,dim,1);
}

void Browser::paintPage(Raster& r, Rect bounds) {
    auto page = translated(pageRect(),bounds);
    auto clip = intersect(r.clip, page);
    if (!clip.w || !clip.h) return;
    if (hasFrame()) {
        // The web service supplies packed XRGB at the requested page size.
        // Do not crop-to-fill, quantize to the canvas pitch or resample type.
        for (int y=clip.y; y<clip.y+clip.h; ++y) {
            const auto* row = image_.data() + (y-page.y)*page.w + (clip.x - page.x);
            std::copy_n(row, clip.w, r.pixels.data() + y*r.W + clip.x);
        }
        return;
    }
    auto oldClip = r.clip;
    r.clip = clip;
    r.box(page,paper);
    const int x = page.cx(), y = page.cy();
    if (!state_.error.empty()) {
        const auto notice = describe(state_.error);
        r.text(notice.title,x,y-15,22,ink,1,true);
        r.text(publicWeb_ ? notice.hint : "Check the address and try again.",x,y+16,15,dim,1);
    } else if (state_.busy || !state_.url.empty()) {
        if (publicWeb_ && state_.busy) {
            r.text(stopRequested_ ? "Stopping" : "Loading",x,y-10,19,ink,1,true);
            if (enabled(Part::Stop)) r.text("Press Esc to stop",x,y+17,14,dim,1);
        } else r.text(state_.busy ? "Loading…" : "Waiting for page…",x,y,16,dim,1);
    } else {
        const bool web = publicWeb_;
        const bool boundWeb = web && !startVisible();
        const int center = y + (boundWeb && page.h >= 220 ? 20 : 0);
        if (page.h >= 220) {
            if (web) {
                r.rounded(x,center-64,88,88,44,0,{0xf1f6ff,255},{},0);
                r.rounded(x,center-64,192,45,22,-.26,{}, {0xdce7fb,255},1.2);
                r.rounded(x-74,center-32,7,7,3.5,0,{0x7d9de8,255},{},0);
                r.rounded(x+82,center-94,5,5,2.5,0,{0x10a991,255},{},0);
            }
            orbitMark(r,x,center-64);
        }
        r.text("Orbit",x,center-7,32,ink,1,true);
        if ((plan_.free || plan_.custom) && !layout_[Part::Address].w) {
            r.text("No page open",x,center+22,15,dim,1);
            r.clip = oldClip;
            return;
        }
        r.text(web ? "Type to search or open an HTTPS site" :
                     "Press Ctrl L to enter a web address",x,center+22,15,dim,1);
        if (startVisible()) {
            auto button = translated(layout_[Part::Start],bounds);
            bool hover = hover_ == Part::Start || focused_ == Part::Start;
            r.box(button,hover ? 0x204dc6 : signal,12);
            r.text(web ? "www.kernel.org" : "Open local site",button.x+19,button.cy(),15,paper,0,true);
            icon(r,Part::Go,button.x+button.w-25,button.cy(),paper);
        } else if (boundWeb) {
            r.text("Search with DuckDuckGo",x,center+47,14,dim,1);
        } else {
            r.text(std::string("Local site   ") + home,x,y+59,14,dim,1);
        }
    }
    r.clip = oldClip;
}

void Browser::draw(Raster& r, Rect bounds) {
    auto previous = r.clip;
    r.clip = intersect(intersect({0,0,r.W,r.H},previous),bounds);
    if (!ready() || !pageRect().w || bounds.w != width_ || bounds.h != height_) {
        r.box(bounds,paper);
        r.text(ready() ? "Waiting for a larger view" : "Waiting for browser controls",
               bounds.cx(),bounds.cy(),15,dim,1);
    } else {
        if (plan_.custom) {
            r.box(bounds,palette(plan_.background).background);
            for (size_t i = 0; i < layout_.panels.size(); ++i) {
                const auto& style = plan_.panels[i].style;
                const auto accent = palette(style.tone).accent;
                const auto fill = style.variant == "filled" ? accent : canvas::blend(paper,accent,14);
                styledBox(r,translated(layout_.panels[i],bounds),style,fill,
                          style.variant == "filled" ? canvas::blend(accent,paper,40) : accent);
            }
        }
        paintPage(r,bounds);
        if (!plan_.free) paintBar(r,bounds);
    }
    r.clip = previous;
}
} // namespace orbit
