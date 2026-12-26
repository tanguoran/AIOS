#pragma once
#include "native_event.hpp"
#include <cstddef>
#include <cstdint>

namespace canvas {
// A source belongs to its host. Detach it from the compositor before destroying
// it. The host authenticates the peer and chooses the generation on each bind.
struct SurfaceFrame {
    uint64_t generation = 0, configuration = 0, number = 0;
    // Borrowed packed XRGB8888, valid until the next producer poll. Never keep
    // this pointer in a hit map, a transition cache or a model-visible object.
    const uint32_t* pixels = nullptr;
    size_t count = 0;
    int width = 0, height = 0;
    bool current = false;
};

class SurfaceSource {
public:
    virtual ~SurfaceSource() = default;
    virtual bool configure(int width, int height) = 0;
    virtual SurfaceFrame snapshot() const = 0;
    // Receipt for the exact frame copied to the display. Transport buffer
    // release happens independently once the source owns a private snapshot.
    virtual void presented(uint64_t number) = 0;
    virtual bool input(const native::Input&) = 0;
    virtual void visibility(bool visible) = 0;
    virtual void closeRequest() = 0;
};
} // namespace canvas
