#pragma once

#include <cstdint>

namespace canvas {

struct Input {
#ifdef AIOS_ORBIT
    // The browser needs the physical key state, not a synthesized character.
    enum Type { Move, Down, Up, Wheel, Key, KeyUp, KeyRepeat, Cancel, RightDown, RightUp };
#else
    enum Type { Move, Down, Up, Wheel, Key, RightDown, RightUp };
#endif
    Type type;
    int x;
    int y;
    int value;
};

class Display {
public:
    Display() = default;
    ~Display();
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;

    bool open();
    // Start after dropping privileges. The worker handles evdev only.
    bool bufferInput();
    int width() const;
    int height() const;

    // True only after every row was written. This does not confirm scanout.
    // Full frame, row-major 0x00RRGGBB. The caller retains the buffer.
    bool present(const uint32_t* pixels);

    // Zero polls once, negative waits indefinitely. Keys include autorepeat.
    bool next(Input& ev, int timeoutMs);
    // Inspect only already queued events. Never wait for a batch.
    bool peek(Input& ev) const;
    // Advance through adjacent moves only. Never cross a key or button edge.
    void coalesceMoves(Input& move);
#ifdef AIOS_ORBIT
    // A surface packet wakes the compositor even if evdev is idle.
    bool next(Input& ev, int timeoutMs, int wakeFd);
    bool next(Input& ev, int timeoutMs, const int* wakeFds, int count);
#endif

private:
    struct State;
    State* state_ = nullptr;
};

} // namespace canvas
