#pragma once

#include "viewport_scene.hpp"
#include "native_event.hpp"
#include <array>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace canvas::native {
using Id = std::string;
enum class Role { Surface, Button, Input, Panel, Text, Ellipse, Line };
enum class Symbol { None, ArrowLeft, ArrowRight, House, Cross, Refresh, Globe, Plus, Check, Play, Star };
enum class Skin { Styled, Classic, Floating };
struct Item {
    Id id; // Empty for decorations. Stable across reflow.
    Role role=Role::Panel;
    Rect box{}; // Projected pixels relative to the host content origin.
    scene::Style style{};
    Symbol icon=Symbol::None;
    Skin skin=Skin::Styled;
    bool enabled=true, primary=false, vertical=false;
    std::string label, hint, shortHint, narrowHint, shortcut;
    std::string warning, brief, status;
    int font=15;
    Id source; // Only a typed submit button may consume an input.
    // Projected presentation properties, never application input or grants.
    bool subtle=false;
    double scale=1.;
};
struct Editor {
    std::string draft;
    size_t caret=0, anchor=0;
    std::vector<int> stops;
    uint64_t revision=1, submitted=0;
    bool edited=false, overflow=false;
    size_t limit=2048;
};
struct Surface {
    const uint32_t* pixels=nullptr;
    int width=0, height=0;
    std::string title, subtitle, detail;
    bool warning=false, waiting=false;
    Symbol icon=Symbol::None;
};
struct Shortcut {
    int key=0, mods=0;
    Id id;
};
struct View {
    std::string background="neutral";
    bool transparent=false; // Trusted floating compositions only.
    std::vector<Item> items; // Back to front. Decorative nodes never capture.
    std::map<Id,Editor> editors;
    std::map<Id,Surface> surfaces;
    Id focus, held, hover, typeToFocus;
    std::vector<Shortcut> shortcuts;
    const Item* find(const Id& id) const {
        if(!id.empty())for(const auto& i:items)if(i.id==id)return &i;
        return nullptr;
    }
};
} // namespace canvas::native
