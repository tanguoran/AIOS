#pragma once
#include "native_view.hpp"
#include <set>
#include <nlohmann/json.hpp>

namespace canvas::native {
using Json=nlohmann::json;
using Flags=std::set<Id>;
enum class Access { Bind, Prefab };
enum class Dock { Top, Bottom, Left, Right };

// Only the local catalog knows a port's owner and input source. A model
// declaration cannot add a route, change an owner or write into an editor.
struct Port {
    Id owner;
    Item item;
    bool exposed=true;
    std::string description;
};
struct Slot {
    Id id;
    Id when;
    scene::Style style{};
    Slot(Id id,Id when={},scene::Style style={}):id(std::move(id)),when(std::move(when)),style(std::move(style)){}
};
// A provider may offer named, prebound rows. Metrics are logical pixels at
// the minimum scale. Canvas owns sizing, projection, painting and input.
struct RowMetrics {
    int control=40, inset=8, padding=8, gap=8;
    int height() const {return control+2*padding;}
    int width(int cells) const {return 2*inset+(cells-1)*(control+gap)+180;}
};
struct RowVariant {
    Id name;
    std::string description;
    RowMetrics metrics;
    std::string tone;
    std::vector<Slot> slots;
};
struct Prefab {
    Id ref;
    Id content; // Optional protected surface in a full view or a content prefab.
    std::vector<Slot> slots;
    Id emptyAction;
    Id stretch;
    std::string description;
    std::vector<RowVariant> variants{};
    bool hasRow() const {return !slots.empty()||!variants.empty();}
};
struct Catalog {
    std::vector<Port> ports;
    std::vector<Prefab> prefabs;
    std::map<Id,Id> conditions; // condition -> mutually exclusive condition
    scene::Limits limits{12,320,180};
    uint64_t generation=1; // Bump on any identity or grant change.
    const Port* port(const Id& id) const;
    const Prefab* prefab(const Id& ref) const;
    Json parameters(Access) const;
    std::string contract(Access) const;
    std::string hint(scene::Viewport grid,scene::Viewport minimum) const;
};
struct Layer {
    Item item;
    Id when;
    bool overlay=false;
    std::vector<Slot> slots; // Nonempty for a prebound flow.
    Id stretch;
    bool compact=false;
    RowMetrics metrics{};
};
struct Plan {
    const Catalog* authority=nullptr;
    uint64_t generation=0;
    bool validFor(const Catalog& c) const{return &c==authority&&generation==c.generation;}
    scene::Viewport grid;
    std::string background="neutral";
    std::vector<Layer> layers;
    // A full preset uses an intrinsic-size flow and a flexible content slot.
    bool docked=false;
    Dock edge=Dock::Top;
    Id emptyAction;
    std::string declaration;
    std::vector<Item> project(const Catalog&,int width,int height,const Flags&) const;
};

Json parseDeclaration(const std::string&);
std::string compile(const Catalog&,Access,const Json&,scene::Viewport minimum,Plan&,Json* diagnostic=nullptr);
std::string expand(const Catalog&,const Prefab&,bool compact,Dock,Plan&);
// For a collapsed native view. Reuse the installed editor and submit ports,
// while leaving the decorative handle to the outer window's drag controller.
inline constexpr int dragHandleWidth=32;
std::vector<Item> compactInputRow(int width,int height,Item field,Item action);
bool repairable(const std::string&);
} // namespace canvas::native
