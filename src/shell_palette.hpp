#pragma once
#include "raster.hpp"

namespace canvas {
// The display owner chooses these roles before painting shell controls.
// Geometry, image pixels, WebKit surfaces and authored colors are untouched.
struct ShellPalette {
    RGB ink,dim,muted,blue,pale,edge,green,paper,field,hover,primary;
};
inline constexpr ShellPalette lightShell{0x17253e,0x53657e,0x60758c,0x315eee,0xeff4ff,0xe2e9f2,
    0x118073,0xffffff,0xf4f7fc,0xdce8ff,0x315eee};
inline constexpr ShellPalette darkShell{0xedf2fc,0xb0c1d9,0x9fb4d1,0x8eb2ff,0x293a55,0x354861,
    0x59d5ae,0x202d40,0x172436,0x344c71,0x3261dc};
inline const ShellPalette& chrome(bool dark){return dark?darkShell:lightShell;}
} // namespace canvas
