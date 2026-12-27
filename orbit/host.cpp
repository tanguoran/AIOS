#include "host.hpp"
#include "site.hpp"
#include <cstdlib>
#include "bridge.hpp"
#include "scene-view.hpp"
#include "native_frame.hpp"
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
    auto area=ui.model.runtime.discover().area;
    return {x,y,area.w-x,area.h-y};
}
}

Host::Layout Host::layout(const demo::UI& ui) const {
    Layout result;
    result.vu = bounds;
    result.visible = visible;
    result.maximized = maximized;
    result.reopen = canReopen;
    result.restore = ui.physical({36,0,14,workspace::top});
    const auto w = result.window = ui.physical(bounds);
    if(launcher){
        result.compact=true;
        result.content=w;
        result.ready=true;
        return result;
    }
    const int bar = px(ui, 5);
    result.content = SceneView::content(w,ui.unit);
    result.scene = bridgeWindow().w > 0;
    if(!result.scene)result.grip = {w.x+w.w-px(ui,3), w.y+w.h-px(ui,3), px(ui,3), px(ui,3)};
    result.close = {w.x+w.w-px(ui,6), w.y, bar, bar};
    result.hide = {result.close.x-bar, w.y, bar, bar};
    result.fit = {result.hide.x-bar, w.y, bar, bar};
    return result;
}
Host::Window Host::window() const {
    if (placing() || closing || (launcher && !submitted.empty()) || !written.vu.w || written.visible != visible ||
        written.compact != launcher.has_value() || written.maximized != maximized ||
        written.reopen != canReopen || !sameBox(written.vu, bounds))
        return {"pending"};
    const auto state = visible ? (launcher ? "collapsed" : "visible") : (canReopen || launcher ? "closed" : "hidden");
    return {state, visible ? written.vu : cp::Box{}, maximized && !launcher, bool(launcher), windowEpoch};
}
std::vector<std::string> Host::windowActions() const {
    const auto state = window().state;
    if (capture != Capture::None || state == "pending") return {};
    if (state == "closed") return {"restore"};
    if (state == "hidden") return {"restore", "close"};
    if (state == "collapsed") return {"move", "minimize", "close", "restore"};
    std::vector<std::string> actions{"close", "minimize", maximized ? "restore" : "maximize"};
    // The experimental external-widget scene owns its page rectangle as
    // part of the control declaration. Its title bar has no drag/resize.
    if (!written.scene) {
        if (!maximized) actions.emplace_back("move");
        actions.emplace_back("resize");
    }
    return actions;
}
cp::Box Host::minimumSize(const demo::UI& ui) const {
    if (launcher) return {0,0,bounds.w,bounds.h};
    const auto area = available(ui);
    return {0,0,std::min(area.w,int(std::ceil(700/ui.unit))+1),
                std::min(area.h,int(std::ceil(480/ui.unit))+6)};
}
void Host::finishPlacement(const demo::UI& ui, cp::Box previous) {
    if (sameBox(previous,bounds)) return;
    placementChanged = true;
    // At fractional scales a translation alone can change the physical
    // size by one pixel. Both clients ignore unchanged dimensions.
    if (!launcher) configure(ui);
}
std::string Host::manageWindow(demo::UI& ui, const std::string& action, cp::Box target) {
    if (ui.panel != demo::Panel::None || ui.typing || ui.reading) return "unavailable";
    const auto allowed = windowActions();
    if (std::find(allowed.begin(),allowed.end(),action) == allowed.end()) return "unavailable";
    if (action == "close" && !launcher) {
        // Both the title bar and a verified window call end the session,
        // even when minimized. Keep the frame pending until tick() has
        // detached the old client and published the empty launcher.
        cancel();
        ui.focus.clear();
        closing = true;
        closeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(12);
        if (client.connected()) client.closeRequest();
        submitted.clear();
    } else if (action == "minimize" || action == "close") {
        show(false);
    } else if (action == "restore" && visible && launcher) {
        if (!expand(ui)) return "unavailable";
    } else if (action == "restore" && !visible) {
        show(true);
        if (!visible) return "unavailable";
    } else {
        const auto previous = bounds;
        if (action == "move" || action == "resize") {
            const auto area = available(ui);
            const auto minimum = minimumSize(ui);
            if (target.x < area.x || target.y < area.y || target.w < 1 || target.h < 1 ||
                target.x > area.x+area.w-target.w || target.y > area.y+area.h-target.h ||
                (action == "move" && (target.w != bounds.w || target.h != bounds.h)) ||
                (action == "resize" && (target.w < minimum.w || target.h < minimum.h)))
                return "invalid_bounds";
            bounds = target;
            if (!launcher && !sameBox(previous,bounds)) maximized = false;
        } else {
            const bool full = action == "maximize";
            if (written.scene) {
                if (!bridgeFit(full)) return "unavailable";
                bounds = bridgeWindow();
            } else if (full) {
                normal = bounds;
                bounds = available(ui);
            } else bounds = normal;
            maximized = full;
        }
        finishPlacement(ui,previous);
    }
    return "committed";
}
bool Host::takePlacementChange() { return std::exchange(placementChanged, false); }
void Host::configure(const demo::UI& ui) {
    auto r = layout(ui).content;
    if (r.w < 1 || r.h < 1) return;
    client.configure(r.w, r.h);
    bridgeSize(r.w, r.h, ui.unit,ui.W,ui.H);
}
std::vector<cp::Box> Host::areas() const {
    if (!visible) return {};
    if(launcher)return {bounds};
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
#ifdef AIOS_CARDS
    // The isolated ten-card test starts with the browser in the system bar.
    show(false);
#else
    // Keep the external-controls scene independent. On a regular boot the
    // original blank peer is already starting, so do not queue a restart.
    if(layoutMode()!='S')collapse(ui,true);
#endif
}
int Host::fd() const {
    int bridge = bridgeFd();
    return bridge >= 0 ? bridge : client.fd();
}
bool Host::tick(demo::UI& ui) {
    const bool wasVisible = visible;
    bool changed = started && client.poll();
    const bool embedded=layoutMode()!=0;
    if(closing&&embedded&&(bridgeConnected()||attached)){
        bridgeClose();
        collapse(ui);
    }
    if (!embedded && attached && !client.connected()) {
        cancel();
        written.ready = false;
        if(closing)collapse(ui);
        else {
            canReopen = true;
            visible = false;
            placementChanged = true;
            submitted.clear();
        }
    }
    changed |= bridgeTick();
    // A close requested during initial startup waits for the first peer.
    if(closing&&!embedded&&client.connected()&&!attached)client.closeRequest();
    // Remember that the embedded peer existed even if WebKit exited before
    // the close gesture. The supervisor will be waiting for a new request.
    attached = embedded ? (attached||bridgeConnected()) : client.connected();
    if(closing&&std::chrono::steady_clock::now()>=closeDeadline){
        closing=false;
        ui.model.notice="Orbit did not confirm shutdown";
        changed=true;
    }
    const bool requested=takeWindowRequest();
    if(launcher&&(!submitted.empty()||(requested&&visible&&!canReopen))){
        if(!expand(ui)){
            submitted.clear();
            ui.model.notice="Orbit could not start";
            launcher.emplace();
        }
        changed=true;
    }
    if(!submitted.empty()&&(embedded?bridgeCanVisit():client.connected())){
        if(!(embedded?bridgeVisit(submitted):client.openAddress(submitted)))
            ui.model.notice="Orbit could not open the address";
        submitted.clear();
        changed=true;
    }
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
    if(launcher){
        std::string address;
        bool dirty=launcher->input(ev,online,address);
        if(!address.empty())submitted=std::move(address);
        return dirty;
    }
    if (written.bridge) return bridgeInput(ev);
    return surfaces.input(ev);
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
bool Host::restart(){
    // The supervisor validates both this file's owner and our launch PID.
    // Restore never spawns a shell or accepts an executable from the UI.
    char temporary[] = "/run/orbit/.request-XXXXXX";
    int fd = mkstemp(temporary);
    if (fd < 0) { std::perror("surface: reopen"); return false; }
    bool complete = dprintf(fd, "%ld\n", long(getpid())) > 0;
    close(fd);
    if (!complete || (link(temporary, "/run/orbit/reopen") && errno != EEXIST)) {
        std::perror("surface: reopen");
        unlink(temporary);
        return false;
    }
    unlink(temporary);
    // One request per disconnected session. A second F1 while the
    // supervisor is starting a new process must not queue another restart.
    canReopen = false;
    return true;
}
void Host::show(bool open) {
    cancel();
    if(open&&canReopen&&!launcher&&!client.connected()&&!restart())return;
    placementChanged |= visible != open;
    visible = open;
    requestFocus = open;
    if(!launcher||!canReopen){
        client.visibility(open);
        bridgeVisibility(open);
    }
}
bool Host::expand(const demo::UI& ui){
    if(!launcher)return false;
    const bool cold=canReopen;
    if(cold&&((layoutMode()&&!bridgePrepareVisit())||!restart()))return false;
    cancel();
    launcher.reset();
    bounds=expanded;
    configure(ui);
    if(cold||!visible)show(true);
    else requestFocus=true;
    placementChanged=true;
    return true;
}
void Host::collapse(const demo::UI& ui,bool startup){
    cancel();
    closing=false;
    attached=false;
    canReopen=!startup;
    expanded=bounds;
    if(startup){
        bounds.x=0;
        bounds.y=workspace::top;
    }
    launcher.emplace();
    bounds.w=std::clamp(42,int(std::ceil(300/ui.unit)),int(std::ceil(480/ui.unit)));
    bounds.h=std::clamp(6,int(std::ceil(44/ui.unit)),int(std::ceil(72/ui.unit)));
    visible=true;
    placementChanged=true;
    requestFocus=true;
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
    if(closing){
        // A stalled app must never capture the system toolbar or shortcuts.
        if(key)return ev.value==KEY_F1||ev.value==KEY_F2;
        const auto action=ui.hit(ev.x,ev.y).action;
        return action=="surface"||action=="external";
    }
    if (key) {
        if (capture != Capture::None && ev.value == KEY_ESC) { cancel(); return true; }
        if (ev.value == KEY_F1 || ev.value == KEY_F2) {
            if (ev.type == Raw::Key) {
                ui.focus.clear();
                if(ev.value==KEY_F1&&visible&&launcher){
                    if(!expand(ui))ui.model.notice="Orbit could not start";
                }else show(ev.value == KEY_F1);
            }
            return true;
        }
        if (!focused || !visible) return false;
        if (ev.value == KEY_ESC && (modifiers & 2)) { cancel(); return true; }
        // The new default toolbar is bound before the first question. Keep
        // the board shortcut available until an editor or page owns input.
        if (ui.cloud && ev.type==Raw::Key && ev.value==KEY_SLASH && !modifiers &&
            capture==Capture::None && (launcher?launcher->idle():written.bridge&&bridgeIdleStart())) {
            cancel();
            return false;
        }
        if (written.ready) {
            // A client frame or a local bridge change wakes tick(). Painting
            // the old surface here delays the very frame the key requested.
            redraw = false;
            const bool dirty=route({ev.type == Raw::KeyUp ? Input::KeyUp : Input::KeyDown,
                   0, 0, ev.value, modifiers | (ev.type == Raw::KeyRepeat ? 8 : 0)});
            if(launcher)redraw=dirty;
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
        !launcher && !written.scene && visible && written.ready &&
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
        if (!view.bridge && !launcher) route({type,ev.x,ev.y,ev.value,modifiers});
        else route({type,ev.x-body.x,ev.y-body.y,ev.value,modifiers});
    };
    if (ev.type == Raw::Down) {
        ui.focus.clear();
        sx = ev.x;
        sy = ev.y;
        original = bounds;
        if (!visible) capture = Capture::Restore;
        else if (view.compact&&ev.x-body.x<QuickBar::handleWidth) capture=Capture::Drag;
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
        const auto before = bounds;
        const int dx = int(std::lround((ev.x-sx)/ui.unit));
        const int dy = int(std::lround((ev.y-sy)/ui.unit));
        if (capture == Capture::Drag) {
            const auto area=ui.model.runtime.discover().area;
            bounds.x = snap(original.x+dx, initial.x, 0, area.w-bounds.w);
            bounds.y = snap(original.y+dy, initial.y, workspace::top, area.h-bounds.h);
        } else if (capture == Capture::Resize) {
            const auto limit = available(ui, bounds.x, bounds.y);
            const auto minimum = minimumSize(ui);
            const int loW = std::min(limit.w, minimum.w);
            const int loH = std::min(limit.h, minimum.h);
            bounds.w = snap(original.w+dx, 0, loW, limit.w);
            bounds.h = snap(original.h+dy, 0, loH, limit.h);
        } else if (capture == Capture::Content && (!onTop || !inside)) {
            cancel();
        } else if (capture == Capture::Content || (focused && capture == Capture::None)) {
            forward(Input::Move);
        }
        if(ui.hostCursor&&placing()&&sameBox(before,bounds))redraw=false;
        return true;
    }
    if (ev.type == Raw::Up) {
        const auto old = capture;
        capture = Capture::None;
        if (old == Capture::Content) {
            if (onTop && inside && view.ready) forward(Input::Up);
            else cancel();
        } else if (old == Capture::Hide && view.hide.contains(ev.x,ev.y) && onTop) manageWindow(ui,"minimize");
        else if (old == Capture::Close && view.close.contains(ev.x,ev.y) && onTop) manageWindow(ui,"close");
        else if (old == Capture::Restore && view.restore.contains(ev.x,ev.y) && onTop) manageWindow(ui,"restore");
        else if (old == Capture::Fit && view.fit.contains(ev.x,ev.y) && onTop)
            manageWindow(ui,maximized ? "restore" : "maximize");
        else if ((old == Capture::Resize || old == Capture::Drag) && !sameBox(original,bounds)) {
            if (!launcher) maximized = false;
            finishPlacement(ui,original);
        }
    }
    return true;
}

void Host::drawRestore(demo::UI& ui) {
    if (visible) return;
    canvas::native::FramePainter(ui).restore(staged.restore,"Orbit","F1");
    ui.hits.push_back({staged.restore,"surface"});
}

void Host::draw(demo::UI& ui) {
    const auto frame = bridgeWindow();
    if (!launcher&&frame.w&&!sameBox(frame,bounds)){
        bounds=frame;
        maximized=false;
    }
    auto& l = staged = layout(ui);
    surfaces.begin(l.content);
    if (!visible) return;
    canvas::native::FramePainter painter(ui);
    ui.hits.push_back({l.window,"surface",0,0,0,px(ui,launcher?2.7:1.6)});
    if(launcher){
        launcher->draw(ui,l.window);
        return;
    }
    painter.window(l.window,l.content,focused,[&] {
        l.bridge = bridgeDraw(ui,l.content);
        if (l.bridge) {
            l.ready = bridgeReady() && capture != Capture::Resize;
        } else {
            l.ready = surfaces.draw(ui,client,l.content);
            if (!client.pixels()) painter.surface(l.content,nullptr,0,0,"Waiting for Orbit");
        }
    });

    // Only this trusted adapter can decide which origin is safe to display.
    const auto host = l.bridge ? bridgeDomain() : client.frameLabel();
    const bool committed = online && (l.bridge ? bridgeReady() : client.ready()) && publicName(host);
    const auto notice = l.bridge ? bridgeHeaderNotice() : std::string{};
    painter.caption(l.window,l.content,l.fit,"Orbit",notice,online&&!committed,[&](int columns) {
        if (!committed) return std::string(online ? "Web   |   Temporary session" : "Local only   |   127.0.0.1:8777");
        const size_t limit = std::max(0,columns-10);
        return "HTTPS   |   " + (host.size()>limit ? "..."+host.substr(host.size()-limit) : host);
    });
    if (l.scene) {
        bridgeDrawWidgets(ui,l.content);
        for (auto box : bridgeWidgets()) {
            const auto r = ui.physical(box);
            ui.hits.push_back({r,"external",0,0,0,std::min({r.w/2,r.h/2,14})});
        }
    }
    painter.controls(l.window,l.fit,l.hide,l.close,l.grip,maximized);
}

void Host::presented(bool success) {
    surfaces.presented(success);
    if (!success) { cancel(); written = {}; return; }
    if ((written.bridge != staged.bridge || written.compact!=staged.compact) &&
        (focused || capture != Capture::None)) cancel();
    if (!staged.ready && (focused || capture == Capture::Content)) cancel();
    // Scope the epoch to container identity and geometry. Video frames,
    // repaint requests and clock ticks must not invalidate a live target.
    if (written.visible != staged.visible || written.compact != staged.compact ||
        written.maximized != staged.maximized || written.reopen != staged.reopen ||
        written.scene != staged.scene || !sameBox(written.vu,staged.vu)) ++windowEpoch;
    written = staged;
    if (visible && written.ready) {
        if (written.bridge) bridgePresented();
        if (requestFocus) { focus(true); requestFocus = false; }
    }
}
} // namespace orbit
