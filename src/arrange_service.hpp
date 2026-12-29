#pragma once
#include "arrange_types.hpp"
#include "window_manager.hpp"
#include <optional>

namespace demo {struct UI; namespace folder {class Controller;}}
namespace canvas::arrange {
// A short-lived capability addresses a window by its real identity. Neither
// mutable z order nor two identical rectangles can alias a target.
struct Item {
    wm::Key key;
    wm::Placement placement;
    Tile tile;
    cp::Id version=0;
};
struct State {
    Box area{};
    vector<Item> items;
    const char* error=nullptr;
    int index(wm::Key key) const;
    bool matches(const State&) const;
};
struct Result {
    const char* error=nullptr;
    int count=0,moved=0,resized=0;
    bool changed() const {return moved||resized;}
};
class Service {
    demo::UI& ui;
    demo::folder::Controller& folders;
    struct History {State before,after; Options options;};
    std::optional<History> last;
    State target;
    cp::Id serial=0;
    bool publish(const State&,const State&);
public:
    Service(demo::UI& ui,demo::folder::Controller& folders):ui(ui),folders(folders){}
    State read() const;
    bool canUndo(const State& now) const {return last&&last->after.matches(now);}
    Result run(Options,bool undo=false,const State* offered=nullptr);
    bool verified() const;
};
} // namespace canvas::arrange
