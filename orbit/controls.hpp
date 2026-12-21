#pragma once

#include "api.hpp"
#include "raster.hpp"
#include <array>

namespace orbit {

// An action can occur at most once in a compiled scene. The address field
// and its Go button share a single submit route and one local draft.
enum class Part { None, Back, Forward, Reload, Stop, Home, Address, Go, Page, Start };
enum class Edge { Top, Bottom, Left, Right };

struct Controls {
    std::vector<Part> order;
    Edge edge = Edge::Top;
    bool compact = false;
    bool free = false;
    // Absolute Canvas VU. The page includes its trusted outer frame.
    std::array<canvas::Rect, 10> boxes{};
    bool vertical() const { return edge == Edge::Left || edge == Edge::Right; }
};

struct Layout {
    std::array<canvas::Rect, 10> rects{};
    canvas::Rect bar{};
    canvas::Rect operator[](Part part) const { return rects[static_cast<size_t>(part)]; }
    canvas::Rect& operator[](Part part) { return rects[static_cast<size_t>(part)]; }
    Part hit(int x, int y) const;
};

// These contracts never contain a page URL or an execution credential.
std::string schema(char mode);
bool compileControls(char mode, const std::string& json, Controls& plan, std::string& error);
Layout placeControls(const Controls& plan, int width, int height, bool busy);

} // namespace orbit
