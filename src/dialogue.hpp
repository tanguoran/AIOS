#pragma once

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ai {

// Guard the guest's memory and the actual JSON POST independently of model
// tokens. There is no turn quota.
inline constexpr std::size_t maxDialogueBytes = 16 * 1024 * 1024;

// Freeze only two text messages, never a provider message, tool result or
// reasoning field. Encode once on admission so a long chat does not rebuild a
// multi-megabyte JSON tree on the compositor thread before every tool call.
class DialogueTurn {
    std::string encoded;
public:
    const std::size_t weight;
    DialogueTurn(const std::string& question, const std::string& answer)
        : weight(question.size() + answer.size() + 12) {
        encoded = nlohmann::json::array({{{"role","user"},{"content",question}},
                                         {{"role","assistant"},{"content",answer}}}).dump();
        // Always inserted after the system message. All text is JSON-escaped.
        encoded.front() = ',';
        encoded.pop_back();
    }
    const std::string& wire() const { return encoded; }
};
using Dialogue = std::vector<std::shared_ptr<const DialogueTurn>>;

struct PromptSize {
    std::size_t pairs = 0, bytes = 0, weight = 0, tokens = 0;
};

struct DialogueWindow {
    // A sample from this destination only. Text bytes plus a small role
    // allowance are a relative weight, never treated as an exact token count.
    std::size_t sampleWeight = 0, sampleTokens = 0;
    std::size_t byteLimit = maxDialogueBytes, weightLimit = maxDialogueBytes;

    std::size_t budget(bool deepSeekHigh) const {
        if (!deepSeekHigh || !sampleTokens || !sampleWeight) return weightLimit;
        // DeepSeek's 1M window includes the default 64K high-thinking output.
        constexpr std::uint64_t inputTokens = (1024 - 64) * 1024;
        return std::min<std::uint64_t>(weightLimit, inputTokens * sampleWeight / sampleTokens);
    }
    void observe(const PromptSize& size) {
        if (size.tokens && size.weight) {
            sampleWeight = size.weight;
            sampleTokens = size.tokens;
        }
    }
    void rejected(const PromptSize& size, bool transport) {
        if (transport && size.bytes) byteLimit = std::min(byteLimit, size.bytes - 1);
        if (!transport && size.weight) weightLimit = std::min(weightLimit, size.weight - 1);
    }
};
} // namespace ai
