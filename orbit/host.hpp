#pragma once

#include "surface.hpp"
#include "surface_group.hpp"
#include "quickbar.hpp"
#include "display.hpp"
#include "protocol.hpp"
#include "raster.hpp"
#include <chrono>
#include <cstdint>
#include <optional>

namespace demo { struct UI; }

namespace orbit {
// One local compositor owns physical display/input. Neither this connection nor
// its private pixels are copied into Canvas candidates, previews or model tools.
class Host {
    using Rect = canvas::Rect;
    enum class Capture { None, Content, Drag, Resize, Hide, Restore, Fit, Close };
    Server client;
    canvas::SurfaceGroup surfaces;
    std::optional<QuickBar> launcher;
    cp::Box expanded{};
    std::string submitted;
    std::chrono::steady_clock::time_point closeDeadline{};
    bool restart();
    void collapse(const demo::UI& ui, bool startup=false);
    bool expand(const demo::UI& ui);
    cp::Box bounds{3,12,117,72}, original{}, normal{};
    struct Layout {
        cp::Box vu{};
        Rect window{}, content{}, grip{}, hide{}, fit{}, close{}, restore{};
        bool compact = false, bridge = false, ready = false, visible = false, scene = false;
        bool maximized = false, reopen = false;
    } staged{}, written{};
    std::uint64_t windowEpoch = 0;
    Capture capture = Capture::None;
    int sx = 0, sy = 0;
    bool visible = true, focused = false, maximized = false, requestFocus = true;
    bool started = false, closing = false, canReopen = false, attached = false;
    bool online = false, placementChanged = false;
    Layout layout(const demo::UI& ui) const;
    void configure(const demo::UI& ui);
    void finishPlacement(const demo::UI& ui, cp::Box previous);
    void show(bool open);
    bool route(const Input& ev);
    void focus(bool enabled);
public:
    // Only the trusted window frame, independent of page or control readiness.
    struct Window {
        std::string state;
        cp::Box bounds{};
        bool maximized = false, launcher = false;
        std::uint64_t epoch = 0;
    };
    const char* windowTitle() const { return "Orbit"; }
    const char* windowRole() const { return "browser"; }
    Window window() const;
    std::vector<std::string> windowActions() const;
    cp::Box minimumSize(const demo::UI& ui) const;
    cp::Box normalBounds() const {return normal;}
    void arrangeFrame(const demo::UI& ui,cp::Box box,cp::Box restore,bool full){
        const auto old=bounds;
        bounds=box;normal=restore;maximized=full;
        finishPlacement(ui,old);
    }
    // Actions apply to the trusted frame only. Close ends a live session,
    // while minimize preserves it for restore.
    std::string manageWindow(demo::UI& ui, const std::string& action, cp::Box target = {});
    std::string inputFocus() const {
        if(!visible||!focused||!written.ready||!written.visible||closing)return {};
        return (launcher?"quick/":"orbit/")+std::to_string(windowEpoch);
    }
    bool transfer(const Input& e){return !inputFocus().empty()&&e.transfer()&&route(e);}
    bool closingSession() const { return closing; }
    bool compact() const { return launcher.has_value(); }
    bool captured() const { return capture != Capture::None; }
    bool full() const { return maximized && !launcher; }
    void activate() { requestFocus=true; }
    bool placing() const { return capture == Capture::Drag || capture == Capture::Resize; }
    bool takePlacementChange();
    void start(demo::UI&);
    int fd() const;
    bool tick(demo::UI&);
    void draw(demo::UI&);
    void drawRestore(demo::UI&);
    void presented(bool success);
    bool input(demo::UI&, const canvas::Input&, bool& redraw);
    void cancel();
    std::vector<cp::Box> areas() const;
};
} // namespace orbit
