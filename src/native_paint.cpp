#include "native_paint.hpp"
#include "surface_group.hpp"

namespace canvas::native {
namespace {
constexpr RGB ink = 0x142a48, dim = 0x536780, signal = 0x295de6, pale = 0xe6edff;
constexpr RGB quiet = 0x9daec3, paper = 0xffffff, border = 0xd5dfec, amber = 0xb45121;
// Only the shell and themeable native controls use this palette. The source
// of an App Surface is copied unchanged, including images, video and pages.
struct ControlColors {
    RGB ink,dim,signal,pale,quiet,paper,border,amber;
};
constexpr ControlColors light{ink,dim,signal,pale,quiet,paper,border,amber};
constexpr ControlColors dark{0xe6efff,0xa7bdd8,0x4b83f7,0x32476a,0x788fab,0x202e42,0x465b77,0xffba8c};
constexpr double tau = 6.283185307179586;

Rect intersect(Rect a, Rect b) {
    int x = std::max(a.x,b.x), y = std::max(a.y,b.y);
    return {x, y, std::max(0,std::min(a.x+a.w,b.x+b.w)-x),
                  std::max(0,std::min(a.y+a.h,b.y+b.h)-y)};
}

struct Palette {
    RGB accent, background;
};

Palette palette(const std::string& tone,bool night=false) {
    if(night){
        if(tone=="blue")return {0x91b6ff,0x234171};
        if(tone=="teal")return {0x6ddbcc,0x104043};
        if(tone=="amber")return {0xffc47e,0x583c20};
        if(tone=="rose")return {0xff92b3,0x502839};
        if(tone=="ink")return {0xe2ecff,0x17263d};
        return {0xc4d5ee,0x2d4058};
    }
    if (tone == "blue") return {0x2159da,0xe4edff};
    if (tone == "teal") return {0x00746c,0xdaf3ee};
    if (tone == "amber") return {0x995007,0xffefd7};
    if (tone == "rose") return {0xb12c59,0xffe6ed};
    if (tone == "ink") return {0x172944,0x101d31};
    return {0x475c77,0xeff3f8};
}

// Use the same pixel radius as input, with all strokes inside the declared box.
void styledBox(Raster& r, Rect box, const scene::Style& style, RGB fill, RGB stroke, bool focus = false) {
    const int radius = style.radius(box);
    r.box(box,stroke,radius);
    auto inset = [&](int d, RGB color) {
        r.box({box.x+d,box.y+d,box.w-2*d,box.h-2*d},color,std::max(0,radius-d));
    };
    if (focus) inset(2,paper);
    inset(focus ? 4 : 1,fill);
}

void floatingBox(Raster& r, Rect box, RGB fill, RGB edge, bool focus) {
    const int radius = std::min({box.w/2,box.h/2,14});
    const int stroke = focus ? 2 : 1;
    r.rounded(box.x+box.w*.5,box.y+box.h*.5,box.w-stroke,box.h-stroke,
              radius-stroke*.5,0,{fill,255},{edge,255},stroke);
}

// Match the atlas and fallback used by Raster::text. Editors use byte offsets,
// so each UTF-8 sequence contributes exactly one advance to the stop table.
int measure(const Raster& r, const std::string& text, int size = 12, bool bold = true,
            std::vector<int>* stops = nullptr) {
    if (stops) stops->assign(text.size()+1,0);
    double advance = 0;
    for (size_t i=0; i<text.size();) {
        const size_t start = i;
        unsigned cp = static_cast<unsigned char>(text[i++]);
        if (cp>=128) {
            int count = cp<224 ? 1 : cp<240 ? 2 : 3;
            cp &= (1u<<(6-count))-1;
            while (count-- && i<text.size()) cp = cp*64+(text[i++]&63);
        }
        auto glyph = r.type.find((cp>65535 ? '?' : cp)+65536u*bold);
        if (glyph == r.type.end()) glyph = r.type.find('?');
        if (glyph != r.type.end()) advance += glyph->second.advance*size/(48.*64.);
        if (stops) std::fill(stops->begin()+start+1,stops->begin()+i+1,int(std::lround(advance)));
    }
    return int(std::ceil(advance));
}

void symbol(Raster& r, Symbol shape, int x, int y, RGB color, double scale = 1.) {
    auto line = [&](double a, double b, double c, double d, double width = 1.85) {
        r.segment(x+a*scale,y+b*scale,x+c*scale,y+d*scale,width*scale,{color,255});
    };
    switch (shape) {
    case Symbol::ArrowLeft:
    case Symbol::ArrowRight: {
        const int direction = shape == Symbol::ArrowLeft ? -1 : 1;
        line(-8,0,8,0);
        line(direction,-7,8*direction,0);
        line(direction,7,8*direction,0);
        break;
    }
    case Symbol::House:
        line(-9,-1,0,-9); line(0,-9,9,-1);
        line(-7,-2,-7,8); line(7,-2,7,8);
        line(-7,8,-2,8); line(7,8,2,8);
        line(-2,8,-2,2); line(-2,2,2,2); line(2,2,2,8);
        break;
    case Symbol::Cross:
        line(-6,-6,6,6); line(-6,6,6,-6);
        break;
    case Symbol::Refresh:
        for (int i=2; i<29; ++i) {
            double a = i*tau/32, b = (i+1)*tau/32;
            line(8*std::cos(a),8*std::sin(a),8*std::cos(b),8*std::sin(b));
        }
        line(7,-10,7,-4); line(7,-4,1,-4);
        break;
    case Symbol::Globe:
        r.rounded(x,y,16*scale,16*scale,8*scale,0,{}, {color,255},1.5*scale);
        r.rounded(x,y,7*scale,16*scale,3.5*scale,0,{}, {color,255},1.3*scale);
        line(-8,0,8,0,1.4);
        break;
    case Symbol::Plus:
        line(-7,0,7,0); line(0,-7,0,7);
        break;
    case Symbol::Check:
        line(-8,0,-3,5); line(-3,5,8,-6);
        break;
    case Symbol::Play:
        line(-5,-8,8,0); line(8,0,-5,8); line(-5,8,-5,-8);
        break;
    case Symbol::Star: {
        double px=0, py=-9;
        for (int i=1; i<=10; ++i) {
            const double a = i*tau/10, radius = i%2 ? 4.2 : 9;
            const double nx = radius*std::sin(a), ny = -radius*std::cos(a);
            line(px,py,nx,ny,1.5);
            px=nx; py=ny;
        }
        break;
    }
    case Symbol::None: break;
    }
}

void button(Raster& r, Rect box, const Item& item, const View& view) {
    const auto& [ink,dim,signal,pale,quiet,paper,border,amber]=r.darkChrome?dark:light;
    const bool active = item.enabled && !item.id.empty();
    const bool hover = active && view.hover == item.id;
    const bool press = hover && view.held == item.id;
    const bool focus = active && view.focus == item.id;
    if (item.skin == Skin::Classic) {
        if (item.primary && !item.label.empty() && !item.vertical && box.w>=128) {
            r.box(box,!active ? border : hover || focus ? 0x204dc6 : signal,12);
            r.text(item.label,box.x+19,box.cy(),15,0xffffff,0,true);
            symbol(r,item.icon,box.x+box.w-25,box.cy(),0xffffff);
            return;
        }
        if (item.primary || hover || focus) {
            RGB base = item.primary ? (active ? signal : 0xdce5ef) : pale;
            r.box(box,hover ? blend(base,ink,press ? 48 : 18) : base,10);
            if (focus && !hover)
                r.rounded(box.cx(),box.cy(),box.w-2,box.h-2,9,0,{}, {signal,255},1.5);
        }
        RGB fg = !active ? quiet : item.primary ? 0xffffff : hover || focus ? signal : ink;
        symbol(r,item.icon,item.vertical ? box.x+21 : box.cx(),box.cy(),fg);
        if (item.vertical) r.text(item.label,box.x+43,box.cy(),14,fg,0,true);
        return;
    }
    if (item.skin == Skin::Floating) {
        RGB fill = !active ? (r.darkChrome?0x29394d:0xf7faff) : press ? (r.darkChrome?0x384c68:0xd6e4ff) : hover ? pale : paper;
        RGB edge = focus ? signal : hover ? 0x93b1f3 : r.darkChrome?border:0xc2d2e8;
        RGB fg = !active ? quiet : hover || focus ? signal : ink;
        if (item.primary) {
            fill = !active ? (r.darkChrome?0x2a4063:0xd8e5ff) : press ? 0x153dba : hover ? 0x204bd0 : signal;
            edge = !active ? 0xb9cef8 : focus ? 0x142f91 : 0x1f51d0;
            fg = active ? 0xffffff : 0x708ec6;
        }
        floatingBox(r,box,fill,edge,focus);
        symbol(r,item.icon,box.cx(),box.cy()+int(press),fg);
        return;
    }

    const auto accent = palette(item.style.tone,r.darkChrome).accent;
    const bool filled = item.style.variant == "filled";
    if (item.subtle && item.style.display=="icon" && item.icon!=Symbol::None) {
        // Quiet actions sit directly on the row, while an explicitly filled
        // action keeps its own accent. Keep focus visible in both cases.
        const auto radius=item.style.radius(box);
        RGB fg=active ? accent : quiet;
        if (focus) r.box(box,signal,radius);
        const int inset=focus ? std::max(2,int(std::lround(2*item.scale))) : 0;
        if (filled || hover || focus) {
            const auto fill=filled ? !active ? blend(paper,accent,63) :
                press ? blend(accent,ink,58) : hover ? blend(accent,paper,22) : accent :
                blend(paper,accent,press ? 51 : hover ? 27 : 12);
            r.box({box.x+inset,box.y+inset,box.w-2*inset,box.h-2*inset},fill,std::max(0,radius-inset));
            if (filled) fg=active ? paper : blend(dim,accent,72);
            if (filled && focus)
                r.rounded(box.x+box.w*.5,box.y+box.h*.5,box.w-2*inset,box.h-2*inset,
                          std::max(0,radius-inset),0,{}, {paper,255},item.scale);
        }
        symbol(r,item.icon,box.cx(),box.cy()+int(press),fg,item.scale);
        return;
    }
    // Keep the declared tones distinguishable even when every action is disabled.
    const auto fill = !active ? blend(paper,accent,filled ? 82 : 38) :
        filled ? blend(accent,press ? 0 : paper,press ? 54 : hover ? 24 : 0) :
        blend(paper,accent,press ? 52 : hover ? 26 : 0);
    const auto edge = !active ? blend(paper,accent,filled ? 142 : 114) :
        focus ? ink : filled ? blend(accent,paper,56) : accent;
    const auto fg = !active ? (filled ? blend(ink,accent,124) : blend(dim,accent,60)) :
        filled ? paper : accent;
    styledBox(r,box,item.style,fill,edge,focus);
    int contentWidth = 20;
    if ((item.style.display == "label" || item.icon == Symbol::None) && !item.label.empty()) {
        const int width = measure(r,item.label);
        const int size = width*14 <= (box.w-16)*12 ? 14 : 12;
        contentWidth = (width*size+11)/12;
        r.text(item.label,box.cx(),box.cy()+int(press),size,fg,1,true);
    } else symbol(r,item.icon,box.cx(),box.cy()+int(press),fg);
    // Non-color cue where it fits, without shifting the action label.
    if (!active && box.w >= contentWidth+56) {
        const auto x = box.cx()-contentWidth/2-13, y = box.cy();
        r.rounded(x,y,11,11,5.5,0,{}, {fg,255},1.4);
        r.segment(x-4,y-4,x+4,y+4,1.4,{fg,255});
    }
}

void input(Raster& r, Rect box, int origin, const Item& item, View& view) {
    const auto& [ink,dim,signal,pale,quiet,paper,border,amber]=r.darkChrome?dark:light;
    auto it = view.editors.find(item.id);
    const bool editing = item.enabled && it != view.editors.end() && view.focus == item.id;
    const bool hover = item.enabled && view.hover == item.id;
    const bool warning = !item.warning.empty();
    const bool floating = item.skin == Skin::Floating;
    auto px=[&](int n){return int(std::lround(n*item.scale));};
    const int size = floating ? 16 : item.subtle ? px(box.h<px(40)?14:15) : box.h == 32 ? 14 : 15;
    int left = box.x + px(12), right = box.x + box.w - px(12);
    if (item.skin == Skin::Styled) {
        const auto accent = palette(item.style.tone,r.darkChrome).accent;
        const auto edge = warning ? amber : editing ? accent : item.subtle ?
            blend(paper,accent,hover ? 127 : 49) : hover ? accent : blend(accent,paper,88);
        const auto fill = warning || item.style.variant == "outline" ? paper :
            blend(paper,accent,item.subtle ? 9 : 26);
        styledBox(r,box,item.style,fill,edge,editing);
        if (item.icon != Symbol::None && box.w >= px(288)) {
            symbol(r,item.icon,left+px(10),box.cy(),warning ? amber : accent,item.scale);
            left += px(30);
        }
    } else if (floating) {
        const RGB edge = warning ? amber : editing ? signal : hover ? 0x93b1f3 : r.darkChrome?border:0xc2d2e8;
        floatingBox(r,box,paper,edge,editing);
        if (item.icon != Symbol::None && (!warning || box.w >= 240)) {
            symbol(r,item.icon,left+10,box.cy(),warning ? amber : editing ? signal : dim);
            left += 30;
        }
        right -= 4;
    } else {
        r.rounded(box.cx(),box.cy(),box.w-2,box.h-2,10,0,{paper,255},
                  {warning ? amber : editing ? signal : border,255},editing ? 2 : 1);
    }
    if (warning) {
        const auto& text = item.brief.empty() || measure(r,item.warning,px(12))+px(104) <= right-left ?
                           item.warning : item.brief;
        r.text(text,right,box.cy(),px(12),amber,2,true);
        right -= measure(r,text,px(12))+px(10);
    } else if (!editing && !item.status.empty()) {
        r.text(item.status,right,box.cy(),px(12),signal,2,true);
        right -= std::max(px(72),measure(r,item.status,px(12))+px(10));
    } else if (!editing && !item.shortcut.empty() && box.w >= px(floating ? 360 : 300)) {
        const int width = std::max(px(52),measure(r,item.shortcut,px(12),false)+px(12));
        r.box({right-width+2,box.cy()-px(10),width,px(20)},r.darkChrome?0x30405c:0xf1f5fa,px(5));
        r.text(item.shortcut,right-width/2+2,box.cy(),px(12),dim,1);
        right -= width+px(6);
    }

    const auto clip = r.clip;
    r.clip = intersect(clip,{left-1,box.y+2,right-left+2,box.h-4});
    int caret = left, anchor = left, offset = 0;
    if (it != view.editors.end()) {
        auto& editor = it->second;
        measure(r,editor.draft,size,false,&editor.stops);
        caret += editor.stops[std::min(editor.caret,editor.draft.size())];
        anchor += editor.stops[std::min(editor.anchor,editor.draft.size())];
        if (editing) offset = std::max(0,caret-right+px(2));
        for (auto& stop : editor.stops) stop += left-origin-offset;
        if (editing && caret != anchor)
            r.box({std::min(caret,anchor)-offset,box.cy()-px(11),std::abs(caret-anchor),px(22)},r.darkChrome?0x385692:0xc7dbff,2);
        r.text(editor.draft,left-offset,box.cy(),size,item.enabled ? ink : dim);
    }
    if (it == view.editors.end() || it->second.draft.empty()) {
        const auto& hint = right-left < px(192) && !item.narrowHint.empty() ? item.narrowHint :
            (floating || right-left < px(336)) && !item.shortHint.empty() ? item.shortHint : item.hint;
        r.text(hint,left+2,box.cy(),size,dim);
    }
    if (editing) r.box({caret-offset,box.cy()-px(10),px(2),px(20)},signal,1);
    r.clip = clip;
}

void surface(Raster& r, Rect box, const Item& item, const View& view) {
    const auto& [ink,dim,signal,pale,quiet,paper,border,amber]=r.darkChrome?dark:light;
    const auto it = view.surfaces.find(item.id);
    if (it == view.surfaces.end()) {
        r.box(box,paper);
        return;
    }
    const auto& source = it->second;
    // Stale buffers must never be sampled at a new size. Use only the
    // intersection of the current frame, the host clip and the target box.
    if (source.pixels && source.width == box.w && source.height == box.h) {
        canvas::surface::blit(r,box,r.clip,source.pixels,source.width,source.height);
        return;
    }

    r.box(box,paper);
    const int x=box.cx(), y=box.cy();
    if (source.warning) {
        r.text(source.title,x,y-15,22,ink,1,true);
        r.text(source.subtitle,x,y+16,15,dim,1);
    } else if (source.waiting) {
        r.text(source.title,x,y-10,19,ink,1,true);
        r.text(source.subtitle,x,y+17,14,dim,1);
    } else if (source.icon == Symbol::None && source.subtitle.empty() && source.detail.empty()) {
        r.text(source.title,x,y,16,dim,1);
    } else {
        const int center = y+(!source.detail.empty() && box.h>=220 ? 20 : 0);
        if (source.icon != Symbol::None && box.h>=220) {
            r.rounded(x,center-64,88,88,44,0,{r.darkChrome?0x293f62u:0xf1f6ffu,255},{},0);
            r.rounded(x,center-64,60,60,30,0,{signal,255},{},0);
            symbol(r,source.icon,x,center-64,0xffffff,2.25);
        }
        r.text(source.title,x,center-7,32,ink,1,true);
        r.text(source.subtitle,x,center+22,15,dim,1);
        r.text(source.detail,x,center+47,14,dim,1);
    }
}

// An ellipse can have unequal axes. Draw an antialiased span on each row
// and inset the inside by one pixel for outline-only decoration.
void ellipse(Raster& r, Rect box, RGB color, bool filled) {
    const double rx = box.w*.5, ry = box.h*.5;
    for (int y=r.clip.y; y<r.clip.y+r.clip.h; ++y) {
        const double dy = y+.5-box.y-ry;
        const auto span = [dy](double w, double h) {
            return std::abs(dy)>=h || w<=0 ? 0. : w*std::sqrt(1.-dy*dy/(h*h));
        };
        const double outer=span(rx,ry), inner=filled ? 0. : span(rx-1,ry-1);
        for (int x=r.clip.x; x<r.clip.x+r.clip.w; ++x) {
            const double dx=std::abs(x+.5-box.x-rx);
            const auto coverage = [dx](double half) {
                return std::max(0.,std::min(half,dx+.5)-std::max(-half,dx-.5));
            };
            r.dot(x,y,color,int(std::lround(255*(coverage(outer)-coverage(inner)))));
        }
    }
}

// Only inspect the local canvas decoration beneath a label. These nodes
// are composited before any untrusted surface is present. Use the supplied
// tone when legible, otherwise pick a contrasting foreground.
RGB readable(RGB color,RGB base){
    auto luminance=[](RGB rgb){
        auto channel=[](unsigned n){
            const double s=(n&255)/255.;
            return s<=.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
        };
        return .2126*channel(rgb>>16)+.7152*channel(rgb>>8)+.0722*channel(rgb);
    };
    const auto a=luminance(color),b=luminance(base);
    if((std::max(a,b)+.05)>=4.5*(std::min(a,b)+.05))return color;
    return b<=.18?paper:0;
}
void decorate(Raster& r, Rect box, const Item& item) {
    const auto accent = palette(item.style.tone,r.darkChrome).accent;
    const auto& [ink,dim,signal,pale,quiet,paper,border,amber]=r.darkChrome?dark:light;
    const auto filled = item.style.variant == "filled";
    const auto classic = item.skin == Skin::Classic;
    switch (item.role) {
    case Role::Panel:
        if (classic) r.box(box,r.darkChrome?0x18253a:0xf4f7fb);
        else if (item.subtle && item.style.shape=="round") {
            r.rounded(box.cx(),box.cy(),box.w-1,box.h-1,box.h/2.,0,
                      {blend(paper,accent,6),255},{blend(paper,accent,32),255},1);
        }
        else if (item.subtle) {
            r.box(box,blend(paper,accent,9));
            r.box({box.x,box.y+box.h-1,box.w,1},blend(paper,accent,36));
        }
        else styledBox(r,box,item.style,filled ? accent : blend(paper,accent,14),
                       filled ? blend(accent,paper,40) : accent);
        break;
    case Role::Text: {
        const auto bg=r.pixels[size_t(r.clip.cy())*r.W+r.clip.cx()];
        r.text(item.label,box.cx(),box.cy(),std::clamp(item.font,8,128),
               readable(classic ? dim : accent,bg),1,item.primary);
        break;
    }
    case Role::Line:
        r.box(box,classic ? item.primary ? signal : border : accent);
        break;
    case Role::Ellipse:
        ellipse(r,box,accent,filled);
        break;
    default: break;
    }
}
} // namespace

void paint(Raster& r, Rect bounds, View& view, bool external) {
    const Rect previous = r.clip;
    const auto screen = intersect(previous,{0,0,r.W,r.H});
    const auto clip = external ? screen : intersect(screen,bounds);
    r.clip = clip;
    if (!external && !view.transparent) r.box(bounds,palette(view.background).background);
    for (const auto& item : view.items) {
        if (external != (item.skin == Skin::Floating)) continue;
        const auto& local = item.box;
        if (local.w<=0 || local.h<=0) continue;
        const Rect box{bounds.x+local.x,bounds.y+local.y,local.w,local.h};
        if (external && (item.role == Role::Input || item.role == Role::Button)) {
            r.clip = clip;
            r.shade({box.x,box.y+2,box.w,box.h},6,28);
        }
        r.clip = intersect(clip,box);
        if (!r.clip.w || !r.clip.h) continue;
        switch (item.role) {
        case Role::Surface: surface(r,box,item,view); break;
        case Role::Input: input(r,box,bounds.x,item,view); break;
        case Role::Button: button(r,box,item,view); break;
        default: decorate(r,box,item); break;
        }
    }
    r.clip = previous;
}
} // namespace canvas::native
