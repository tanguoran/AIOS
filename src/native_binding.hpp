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
    Slot(Id id,Id when={}):id(std::move(id)),when(std::move(when)){}
};
struct Prefab {
    Id ref;
    Id content; // Optional protected surface in a full view or a content prefab.
    std::vector<Slot> slots;
    Id emptyAction;
    Id stretch;
    std::string description;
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
bool repairable(const std::string&);
} // namespace canvas::native
