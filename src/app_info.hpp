#pragma once
// Read-only package metadata for the Canvas file card. The installer socket
// and descriptor transfer belong to the service, not to the renderer.
#include "linux_catalog.h"
#include <cstdint>

namespace apps {
constexpr unsigned capacity=GUI_COUNT-GUI_USER;
struct Info {
    char name[65]{},version[65]{},arch[16]{};
    uint64_t bytes=0;
};
} // namespace apps
