#pragma once

#include <cstddef>

namespace ai {
// Application input and complete visible answer, in UTF-8 bytes. The serial
// console has a separate line discipline and the UI scrolls through complete answers.
inline constexpr std::size_t maxQuestionBytes = 16 * 1024;
inline constexpr std::size_t maxAnswerBytes = 256 * 1024;
inline constexpr long long turnTimeoutMs = 10 * 60 * 1000;
inline constexpr long requestTimeoutMs = 180000;
inline constexpr long maxRequestTimeoutMs = 300000;
// UTF-8 bytes per tool argument object, shared by transport and local validation.
inline constexpr std::size_t maxToolArguments = 64 * 1024;
inline constexpr std::size_t maxBatchArguments = 128 * 1024;
inline constexpr std::size_t maxLookupQuery = 512;
inline constexpr std::size_t maxLookups = 4;
// One original composition and up to three revised transactions per turn.
inline constexpr unsigned maxCanvasAttempts = 4;
} // namespace ai
