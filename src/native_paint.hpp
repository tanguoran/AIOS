#pragma once

#include "native_view.hpp"

namespace canvas::native {
// Paint projected items back to front. The external pass uses the same local
// origin but keeps the caller's clip, so floating controls can sit outside it.
// Only glyph positions needed for local input are written back into the view.
void paint(Raster& raster, Rect bounds, View& view, bool external = false);
} // namespace canvas::native
