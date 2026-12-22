#include "host.hpp"
#include "site.hpp"
#include <cstdlib>
#include "bridge.hpp"
#include "scene-view.hpp"
#include "protocol_ui.hpp"
#include "workspace.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <unistd.h>
#include <utility>

namespace orbit {
namespace {
using Rect = canvas::Rect;
namespace workspace = canvas::workspace;
constexpr cp::Box initial{2, 12, 117, 72};
bool sameBox(cp::Box a, cp::Box b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
constexpr canvas::RGB blue = 0x315eee, green = 0x128375, dim = 0x526781;
constexpr canvas::RGB paper = 0xffffff, ink = 0x142440, line = 0xcfdae9;
int snap(int value, int origin, int low, int high) {
    // Keep the original grid phase in the interior and allow flush edges.
    if (value <= low) return low;
    if (value >= high) return high;
    const int step = int(std::lround((value - origin) / 3.0));
    return std::clamp(origin + 3*step, low, high);
}
int px(const demo::UI& ui, double value) {
    return std::max(1, int(std::lround(ui.unit * value)));
}
cp::Box available(const demo::UI& ui, int x = 0, int y = workspace::top) {
    // Only the content occupies a shared buffer. Account for the exact
    // physical insets used by layout(), including fractional VU scales.
    const int maxW = (surfaceMaxWidth + 2*px(ui,.5)) / ui.unit;
    const int maxH = (surfaceMaxHeight + px(ui,5) + px(ui,1)) / ui.unit;
    return {x, y, std::min(workspace::width-x, maxW), std::min(workspace::bottom-y, maxH)};
}
void compose(canvas::Raster& dst, Rect r, const uint32_t* src, int width, int height) {
    if (!src || width < 1 || height < 1 || r.w < 1 || r.h < 1 ||
        r.x < 0 || r.y < 0 || r.x > dst.W-r.w || r.y > dst.H-r.h) return;
    // Resizing is a preview, and never changes the client's viewport until
    // release. Use the same full rectangle for sampling and hit conversion.
    for (int y = 0; y < r.h; ++y) {
        const auto* from = src + (y * height / r.h) * width;
        auto* to = dst.pixels.data() + (r.y + y) * dst.W + r.x;
        if (width == r.w) std::copy_n(from, width, to);
        else for (int x = 0; x < r.w; ++x) to[x] = from[x * width / r.w];
    }
}
}

Host::Layout Host::layout(const demo::UI& ui) const {
    Layout result;
    result.vu = bounds;
    result.visible = visible;
    result.restore = ui.physical({36,0,14,workspace::top});
    const auto w = result.window = ui.physical(bounds);
    const int bar = px(ui, 5);
    result.content = SceneView::content(w,ui.unit);
    result.scene = bridgeWindow().w > 0;
    if (result.scene) return result;
    result.grip = {w.x+w.w-px(ui,3), w.y+w.h-px(ui,3), px(ui,3), px(ui,3)};
    result.hide = {w.x+w.w-px(ui,6), w.y, bar, bar};
    if (client.connected()) {
        result.close = result.hide;
        result.hide.x -= bar;
    }
    result.fit = {result.hide.x-bar, w.y, bar, bar};
    return result;
}
Host::Window Host::window() const {
    if (placing() || !written.vu.w || written.visible != visible || !sameBox(written.vu, bounds))
        return {"pending"};
    if (!written.visible) return {canReopen ? "closed" : "hidden"};
    return {"visible", written.vu};
}
bool Host::takePlacementChange() { return std::exchange(placementChanged, false); }
void Host::configure(const demo::UI& ui) {
    auto r = layout(ui).content;
    if (r.w < 1 || r.h < 1) return;
    client.configure(r.w, r.h);
    bridgeSize(r.w, r.h, ui.unit);
}
std::vector<cp::Box> Host::areas() const {
    if (!visible) return {};
    const auto frame = bridgeWindow();
    if (!frame.w) return {bounds};
    std::vector<cp::Box> occupied{frame};
    for (auto box : bridgeWidgets()) occupied.push_back(box);
    return occupied;
}
void Host::start(demo::UI& ui) {
    const char* mode = std::getenv("AIOS_ORBIT_MODE");
    online = (mode && *mode=='W') || std::getenv("AIOS_ORBIT_PUBLIC");
    const auto limit = available(ui, initial.x, initial.y);
    bounds.w = std::min(initial.w, limit.w);
    bounds.h = std::min(initial.h, limit.h);
    started = client.listen("/run/orbit/app.sock", 1001);
    if (!started) std::perror("surface: listen");
    ui.appHost = this;
    configure(ui);
}
int Host::fd() const {
    int bridge = bridgeFd();
    return bridge >= 0 ? bridge : client.fd();
}
bool Host::tick(demo::UI& ui) {
    const bool wasVisible = visible;
    bool changed = started && client.poll();
    if (attached && !client.connected()) {
        cancel();
        written.ready = false;
        if (ui.panel == demo::Panel::OrbitClose) ui.panel = demo::Panel::None;
        closing = false;
        canReopen = true;
        visible = false;
        placementChanged = true;
    }
    attached = client.connected();
    changed |= bridgeTick();
    if (ui.panel != demo::Panel::None || ui.typing || ui.reading) {
        if (capture != Capture::None || focused) {
            cancel();
            changed = true;
        }
        requestFocus = false;
    }
    return (changed && visible) || wasVisible != visible;
}
bool Host::route(const Input& ev) {
    if (written.bridge) return bridgeInput(ev);
    return client.input(ev);
}
void Host::focus(bool enabled) {
    if (enabled == focused) return;
    if (enabled && (!written.ready || !written.visible)) return;
    if (!enabled) route({Input::Cancel});
    route({Input::Focus, 0, 0, enabled ? 1 : 0});
    focused = enabled;
}
void Host::cancel() {
    if (capture == Capture::Drag || capture == Capture::Resize) bounds = original;
    capture = Capture::None;
    requestFocus = false;
    focus(false);
    heldMods = modifiers = 0;
}
void Host::show(bool open) {
    cancel();
    if (open && canReopen && !client.connected()) {
        // The supervisor validates both this file's owner and our launch PID.
        // Restore never spawns a shell or accepts an executable from the UI.
        char temporary[] = "/run/orbit/.request-XXXXXX";
        int fd = mkstemp(temporary);
        if (fd < 0) { std::perror("surface: reopen"); return; }
        bool complete = dprintf(fd, "%ld\n", long(getpid())) > 0;
        close(fd);
        if (!complete || (link(temporary, "/run/orbit/reopen") && errno != EEXIST)) {
            std::perror("surface: reopen");
            unlink(temporary);
            return;
        }
        unlink(temporary);
        // One request per disconnected session. A second F1 while the
        // supervisor is starting a new process must not queue another restart.
        canReopen = false;
    }
    placementChanged |= visible != open;
    visible = open;
    requestFocus = open;
    client.visibility(open);
    bridgeVisibility(open);
}
void Host::closeConfirmed() {
    if (!client.connected() || !written.visible || written.bridge || closing) return;
    cancel();
    closing = true;
    client.closeRequest();
}
void Host::modifier(int key, bool down) {
    unsigned bit;
    switch (key) {
    case KEY_LEFTSHIFT: bit = 1; break;
    case KEY_RIGHTSHIFT: bit = 2; break;
    case KEY_LEFTCTRL: bit = 4; break;
    case KEY_RIGHTCTRL: bit = 8; break;
    case KEY_LEFTALT: bit = 16; break;
    case KEY_RIGHTALT: bit = 32; break;
    default: return;
    }
    if (down) heldMods |= bit;
    else heldMods &= ~bit;
    modifiers = int(bool(heldMods & 3)) | (int(bool(heldMods & 12)) << 1) |
                (int(bool(heldMods & 48)) << 2);
}

bool Host::input(demo::UI& ui, const canvas::Input& ev, bool& redraw) {
    using Raw = canvas::Input;
    if (ev.type == Raw::Cancel) { cancel(); return true; }
    const bool key = ev.type == Raw::Key || ev.type == Raw::KeyUp || ev.type == Raw::KeyRepeat;
    if (key) modifier(ev.value, ev.type != Raw::KeyUp);
    if (ui.panel != demo::Panel::None || ui.typing || ui.reading) return false;
    if (key) {
        if (capture != Capture::None && ev.value == KEY_ESC) { cancel(); return true; }
        if (ev.value == KEY_F1 || ev.value == KEY_F2) {
            if (ev.type == Raw::Key) {
                ui.focus.clear();
                show(ev.value == KEY_F1);
            }
            return true;
        }
        if (!focused || !visible || closing) return false;
        if (ev.value == KEY_ESC && (modifiers & 2)) { cancel(); return true; }
        if (written.ready) {
            // A client frame or a local bridge change wakes tick(). Painting
            // the old surface here delays the very frame the key requested.
            redraw = false;
            route({ev.type == Raw::KeyUp ? Input::KeyUp : Input::KeyDown,
                   0, 0, ev.value, modifiers | (ev.type == Raw::KeyRepeat ? 8 : 0)});
        }
        return true;
    }

    const auto hit = ui.hit(ev.x, ev.y);
    const bool widget = written.scene && written.visible && written.ready && hit.action == "external";
    const bool onTop = hit.action == "surface" || widget;
    if (capture == Capture::None && !onTop) {
        if (ev.type == Raw::Down) cancel();
        return false;
    }
    if (ev.type == Raw::Move && ui.hostCursor && capture == Capture::None &&
        !written.scene && visible && written.ready &&
        written.content.contains(ui.mx,ui.my) && written.content.contains(ev.x,ev.y) &&
        !written.grip.contains(ui.mx,ui.my) && !written.grip.contains(ev.x,ev.y) &&
        ui.hit(ui.mx,ui.my).action == "surface")
        redraw = false;
    ui.mx = ev.x;
    ui.my = ev.y;
    if (closing) return true;
    auto& view = written;
    auto body = view.content;
    const bool inside = widget || body.contains(ev.x,ev.y);
    auto forward = [&](Input::Type type) {
        if (!view.ready || !visible || !view.visible || !inside || !onTop) return;
        route({type, ev.x - body.x, ev.y - body.y, ev.value, modifiers});
    };
    if (ev.type == Raw::Down) {
        ui.focus.clear();
        sx = ev.x;
        sy = ev.y;
        original = bounds;
        if (!visible) capture = Capture::Restore;
        else if (view.close.contains(ev.x,ev.y)) capture = Capture::Close;
        else if (view.hide.contains(ev.x,ev.y)) capture = Capture::Hide;
        else if (view.fit.contains(ev.x,ev.y)) capture = Capture::Fit;
        else if (view.grip.contains(ev.x,ev.y)) capture = Capture::Resize;
        else if (!inside) capture = view.scene ? Capture::None : Capture::Drag;
        else if (view.ready) {
            capture = Capture::Content;
            focus(true);
            forward(Input::Down);
        }
        if (capture != Capture::Content) focus(false);
        return true;
    }
    if (ev.type == Raw::Wheel) {
        if (capture == Capture::None && view.ready && body.contains(ev.x,ev.y)) {
            focus(true);
            forward(Input::Wheel);
        }
        return true;
    }
    if (ev.type == Raw::Move) {
        const int dx = int(std::lround((ev.x-sx)/ui.unit));
        const int dy = int(std::lround((ev.y-sy)/ui.unit));
        if (capture == Capture::Drag) {
            bounds.x = snap(original.x+dx, initial.x, 0, workspace::width-bounds.w);
            bounds.y = snap(original.y+dy, initial.y, workspace::top, workspace::bottom-bounds.h);
        } else if (capture == Capture::Resize) {
            const auto limit = available(ui, bounds.x, bounds.y);
            const int loW = std::min(limit.w, int(std::ceil(700/ui.unit))+1);
            const int loH = std::min(limit.h, int(std::ceil(480/ui.unit))+6);
            bounds.w = snap(original.w+dx, 0, loW, limit.w);
            bounds.h = snap(original.h+dy, 0, loH, limit.h);
        } else if (capture == Capture::Content && (!onTop || !inside)) {
            cancel();
        } else if (capture == Capture::Content || (focused && capture == Capture::None)) {
            forward(Input::Move);
        }
        return true;
    }
    if (ev.type == Raw::Up) {
        const auto old = capture;
        capture = Capture::None;
        if (old == Capture::Content) {
            if (onTop && inside && view.ready) forward(Input::Up);
            else cancel();
        } else if (old == Capture::Hide && view.hide.contains(ev.x,ev.y) && onTop) show(false);
        else if (old == Capture::Close && view.close.contains(ev.x,ev.y) && onTop &&
                 client.connected() && !view.bridge) ui.panel = demo::Panel::OrbitClose;
        else if (old == Capture::Restore && view.restore.contains(ev.x,ev.y) && onTop) show(true);
        else if (old == Capture::Fit && view.fit.contains(ev.x,ev.y) && onTop) {
            if (maximized) bounds = normal;
            else {
                normal = bounds;
                bounds = available(ui);
            }
            maximized = !maximized;
        } else if (old == Capture::Resize || old == Capture::Drag) {
            maximized = false;
        }
        if ((old == Capture::Resize || old == Capture::Drag || old == Capture::Fit) &&
            !sameBox(original, bounds)) {
            placementChanged = true;
            // At fractional scales a translation alone can change the physical
            // size by one pixel. Both clients ignore unchanged dimensions.
            configure(ui);
        }
    }
    return true;
}

void Host::drawRestore(demo::UI& ui) {
    if (visible) return;
    const auto r = staged.restore;
    const auto u = [&](double n) { return px(ui,n); };
    const bool hover = r.contains(ui.mx,ui.my);
    const auto fill = hover ? 0xd6e6ff : 0xeaf2ff;
    const int cy = r.cy(), x = r.x + u(2.6), radius = u(1);
    ui.box({r.x+u(.4),r.y+u(.9),r.w-2*u(.4),r.h-2*u(.9)},fill,u(2.1));
    ui.box({x-radius,cy-radius,2*radius,2*radius},blue,radius);
    const int inner = u(.52);
    ui.box({x-inner,cy-inner,2*inner,2*inner},fill,inner);
    ui.text("Orbit",r.x+u(4.25),cy,u(1.75),0x204da7,0,true);
    ui.text("F1",r.x+r.w-u(1.65),cy,u(1.55),dim,2);
    ui.hits.push_back({r,"surface"});
}

void Host::draw(demo::UI& ui) {
    const auto frame = bridgeWindow();
    if (frame.w) bounds = frame;
    auto& l = staged = layout(ui);
    if (!visible) return;
    const auto w = l.window;
    auto u = [&](double n) { return px(ui,n); };
    auto hover = [&](Rect r) { return r.contains(ui.mx,ui.my); };
    ui.shade({w.x,w.y+u(1),w.w,w.h},u(3),34);
    ui.box(w,focused ? 0x9dbaf9 : 0xb4c6dc,u(2));
    ui.box({w.x+1,w.y+1,w.w-2,w.h-2},paper,u(1.9));
    ui.hits.push_back({w,"surface"});
    const Rect oldClip = ui.clip;
    ui.clip = l.content;
    ui.box(l.content,0xf1f5fc);
    // This is the only application-provided region. Keep it below all trusted
    // decoration, system controls, modal prompts and the compositor's cursor.
    l.bridge = bridgeDraw(ui,l.content);
    if (l.bridge) l.ready = bridgeReady() && capture != Capture::Resize;
    else if (client.pixels()) {
        compose(ui,l.content,client.pixels(),client.width(),client.height());
        l.ready = client.ready() && client.width() == l.content.w && client.height() == l.content.h;
    } else {
        ui.text("Waiting for Orbit", l.content.cx(),l.content.cy(),u(2),dim,1);
    }
    ui.clip = oldClip;
    auto headerY = w.y + u(2.5);
    ui.line(w.x+2,l.content.y-1,w.x+w.w-3,l.content.y-1,line,1);
    const int x = w.x+u(3);
    ui.box({x-u(1.18),headerY-u(1.18),u(2.36),u(2.36)},blue,u(1.18));
    ui.box({x-u(.66),headerY-u(.66),u(1.32),u(1.32)},paper,u(.66));
    ui.text("Orbit",w.x+u(5.4),headerY,u(2.12),ink,0,true);
    ui.line(w.x+u(13.7),headerY-u(.9),w.x+u(13.7),headerY+u(.9),line,1);
    const int left=w.x+u(17.4), right=(l.scene?w.x+w.w:l.fit.x)-u(1);
    int space=std::max(0,right-left);
    if (l.bridge) {
        const auto notice=bridgeHeaderNotice();
        if (!notice.empty()) {
            space=std::max(0,space-u(ui.textWidthVU(notice,1.65,true)+3));
            ui.text(notice,right-u(1),headerY,u(1.65),0xb45121,2,true);
        }
    }
    auto host=l.bridge?bridgeDomain():client.frameLabel();
    const bool committed=online && (l.bridge?bridgeReady():client.ready()) && publicName(host);
    ui.box({w.x+u(15.6),headerY-u(.39),u(.78),u(.78)},online&&!committed?blue:green,u(.39));
    std::string label=online?"Web   |   Temporary session":"Local only   |   127.0.0.1:8777";
    if(committed){
        size_t limit=std::max(0,space/u(1.9)-10);
        if(host.size()>limit)host="..."+host.substr(host.size()-limit);
        label="HTTPS   |   "+host;
    }
    ui.clip={left,w.y,space,l.content.y-w.y};
    ui.text(label,left,headerY,u(1.78),dim);
    ui.clip=oldClip;
    if (l.scene) {
        // Only WebKit pixels are clipped to the page. Each independent control
        // owns its displayed shape, never the space between it and the window.
        bridgeDrawWidgets(ui,l.content);
        for (auto box : bridgeWidgets()) {
            const auto r = ui.physical(box);
            ui.hits.push_back({r,"external",0,0,0,std::min({r.w/2,r.h/2,14})});
        }
        return;
    }
    const int cy = l.fit.cy();
    if (l.close.w && !l.bridge) {
        if (hover(l.close)) ui.box(l.close,0xffeded,u(1));
        int q = u(.65), x0 = l.close.cx();
        for (int sign : {-1,1})
            ui.line(x0-q,cy-q*sign,x0+q,cy+q*sign,hover(l.close) ? 0xbc3645 : dim,1.7);
    }
    if (hover(l.hide)) ui.box(l.hide,0xe9f0fd,u(1));
    if (hover(l.fit)) ui.box(l.fit,0xe9f0fd,u(1));
    ui.line(l.hide.cx()-u(.8),cy,l.hide.cx()+u(.8),cy,dim,1.8);
    auto k = u(.74);
    ui.box({l.fit.cx()-k,cy-k,2*k,2*k},dim,2);
    ui.box({l.fit.cx()-k+2,cy-k+2,2*k-4,2*k-4},hover(l.fit)?0xe9f0fd:paper,1);
    const int ex = w.x+w.w-u(.68), ey = w.y+w.h-u(.68);
    for (int n = 1; n <= 3; ++n) {
        int d = u(.56*n);
        ui.line(ex-d,ey,ex,ey-d,hover(l.grip)?blue:dim,1.5);
    }
}

void Host::presented(bool success) {
    if (!success) { cancel(); written = {}; return; }
    if (written.bridge != staged.bridge && (focused || capture != Capture::None)) cancel();
    if (!staged.ready && (focused || capture == Capture::Content)) cancel();
    written = staged;
    if (visible && written.ready) {
        if (written.bridge) bridgePresented();
        else client.presented();
        if (requestFocus) { focus(true); requestFocus = false; }
    }
}
} // namespace orbit
