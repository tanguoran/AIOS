#pragma once

// Integer VU coordinates. The bottom edge is exclusive. Floating controls
// overlay the workspace and never reserve a row in the scene's layout.
namespace canvas::workspace {
inline constexpr int top = 6;
inline constexpr int bottom = 100;
inline constexpr int width = 160;
inline constexpr int height = bottom - top;
inline constexpr int gridX = 2;
inline constexpr int gridStep = 3;
inline constexpr int orbX = width / 2;
inline constexpr int orbY = 95;
inline constexpr int orbRadius = 3;
} // namespace canvas::workspace
