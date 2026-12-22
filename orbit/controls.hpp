#pragma once

#include "api.hpp"
#include "native_binding.hpp"
#include <array>

namespace orbit {

// An action can occur at most once in a compiled scene. The address field
// and its Go button share a single submit route and one local draft.
enum class Part { None, Back, Forward, Reload, Stop, Home, Address, Go, Page, Start };

const canvas::native::Catalog& catalog();
const std::string& portId(Part part);
Part resolve(const std::string& id);
struct Controls {
    canvas::native::Plan plan;
    std::vector<Part> order;
    bool compact = false;
    bool free = false;
    bool custom = false, prefab = false;
    // Validated layout metadata only, excluding all editor and surface state.
    std::string declaration;
    // Local design boxes for A. Only the external experiment uses absolute
    // Canvas VU with a trusted outer frame included in the page box.
    std::array<canvas::Rect, 10> boxes{};
};

struct Layout {
    std::array<canvas::Rect, 10> rects{};
    canvas::Rect bar{};
    std::vector<canvas::Rect> panels;
    canvas::Rect operator[](Part part) const { return rects[static_cast<size_t>(part)]; }
    canvas::Rect& operator[](Part part) { return rects[static_cast<size_t>(part)]; }
    Part hit(int x, int y) const;
};

// These contracts never contain a page URL or an execution credential.
std::string schema(char mode,canvas::scene::Viewport desktop={160,100});
std::string sceneParameters(char mode='A');
inline constexpr canvas::scene::Viewport minimumViewport{700,480};
bool compileControls(char mode, const std::string& json, Controls& plan, std::string& error,
                     canvas::scene::Viewport minimum=minimumViewport,
                     canvas::native::Json* diagnostic=nullptr,canvas::scene::Viewport desktop={160,100});


} // namespace orbit
