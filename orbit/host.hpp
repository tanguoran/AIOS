#pragma once

#include "surface.hpp"
#include "quickbar.hpp"
#include "display.hpp"
#include "protocol.hpp"
#include "raster.hpp"
#include <chrono>
#include <optional>

namespace demo { struct UI; }

namespace orbit {
// One local compositor owns physical display/input. Neither this connection nor
// its private pixels are copied into Canvas candidates, previews or model tools.
class Host {
    using Rect = canvas::Rect;
    enum class Capture { None, Content, Drag, Resize, Hide, Restore, Fit, Close };
    Server client;
    std::optional<QuickBar> launcher;
    cp::Box expanded{};
    std::string submitted;
    std::chrono::steady_clock::time_point closeDeadline{};
    bool restart();
    void collapse(const demo::UI& ui);
    cp::Box bounds{2,12,117,72}, original{}, normal{};
    struct Layout {
        cp::Box vu{};
        Rect window{}, content{}, grip{}, hide{}, fit{}, close{}, restore{};
        bool compact = false, bridge = false, ready = false, visible = false, scene = false;
    } staged{}, written{};
    Capture capture = Capture::None;
    int sx = 0, sy = 0, modifiers = 0;
    unsigned heldMods = 0;
    bool visible = true, focused = false, maximized = false, requestFocus = true;
    bool started = false, closing = false, canReopen = false, attached = false;
    bool online = false, placementChanged = false;
    Layout layout(const demo::UI& ui) const;
    void configure(const demo::UI& ui);
    void show(bool open);
    bool route(const Input& ev);
    void focus(bool enabled);
    void modifier(int key, bool down);
public:
    // Only the trusted window frame, independent of page or control readiness.
    struct Window {
        std::string state;
        cp::Box bounds{};
    };
    Window window() const;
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
    void closeConfirmed();
    std::vector<cp::Box> areas() const;
};
} // namespace orbit
