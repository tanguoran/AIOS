#pragma once

#include <cstdint>
#include <functional>
#include <string>

namespace orbit {
struct Input {
    enum Type : int { Move, Down, Up, Wheel, KeyDown, KeyUp, Focus, Cancel };
    Type type = Move;
    int x = 0, y = 0, value = 0, mods = 0;
};
struct State {
    std::string url, error;
    bool busy = false, canBack = false, canForward = false;
};
}
