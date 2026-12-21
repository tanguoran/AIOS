#pragma once

#include <cstddef>

namespace ai {
// UTF-8 bytes per tool argument object, shared by transport and local validation.
inline constexpr std::size_t maxToolArguments = 32 * 1024;
inline constexpr std::size_t maxBatchArguments = 64 * 1024;
} // namespace ai
