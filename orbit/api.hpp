#pragma once

#include "native_event.hpp"
#include <cstdint>
#include <functional>
#include <string>

namespace orbit {
using Input=canvas::native::Input;
struct State {
    std::string url, error;
    bool busy = false, canBack = false, canForward = false;
};
}
