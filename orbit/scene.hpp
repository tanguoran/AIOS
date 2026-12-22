#pragma once

#include "viewport_compile.hpp"
#include "workspace.hpp"
#include <nlohmann/json.hpp>

// Canvas 0.3 experiment: one flat scene in absolute VU. Geometry is independent
// of the provider. A separate adapter must resolve every binding before commit.
namespace canvas::scene {
inline std::string compile(const nlohmann::json& decl, Limits limits, std::vector<Node>& result,
                           Viewport desktop={160,100}) {
    namespace ws = workspace;
    constexpr int r = ws::orbRadius;
    const Rect orb{desktop.width/2-r, desktop.height-5-r, 2*r, 2*r};
    if (!decl.is_object() || decl.size() != 2 || !decl.contains("version") ||
        decl.at("version") != "0.3") return "invalid_scene";
    const auto nodes = decl.find("nodes");
    if (nodes == decl.end() || !nodes->is_array() || nodes->empty() ||
        nodes->size() > limits.nodes) return "invalid_nodes";
    std::vector<Node> next;
    for (const auto& item : *nodes) {
        if (!item.is_object() || item.size() != 6 || !item.contains("type") ||
            !item.contains("bind") || !item.at("bind").is_string()) return "invalid_node";
        const auto& type = item.at("type");
        Kind kind;
        if (type == "surface") kind = Kind::Surface;
        else if (type == "text_input") kind = Kind::TextInput;
        else if (type == "button") kind = Kind::Button;
        else return "invalid_type";
        const bool surface = kind == Kind::Surface;
        const int minW = surface ? limits.surfaceWidth : kind == Kind::TextInput ? 30 : 5;
        const int minH = surface ? limits.surfaceHeight : 5;
        Rect box{};
        if (!integer(item, "x", 0, desktop.width, box.x) ||
            !integer(item, "y", ws::top, desktop.height, box.y) ||
            !integer(item, "w", minW, desktop.width-box.x, box.w) ||
            !integer(item, "h", minH, desktop.height-box.y, box.h)) return "invalid_geometry";
        if (!surface && intersects(box, orb)) return "input_obscured";
        for (const auto& prev : next) {
            const int gap = surface || prev.kind == Kind::Surface ? 1 : 0;
            if (intersects(box, prev.box, gap)) return "node_overlap";
        }
        next.push_back({kind, item.at("bind").get<std::string>(), box});
    }
    result = std::move(next);
    return {};
}
} // namespace canvas::scene
