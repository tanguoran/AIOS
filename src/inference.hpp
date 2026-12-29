#pragma once

#include "ai_limits.hpp"
#include "dialogue.hpp"
#include "cloud_media.hpp"

#include <atomic>
#include <functional>
#include <string>
#include <nlohmann/json.hpp>

namespace ai {

using Json = nlohmann::json;

struct Config {
    std::string endpoint = "https://api.deepseek.com";
    std::string model = "deepseek-flash";
    std::string key, caFile;
    long timeoutMs = requestTimeoutMs;
};

struct Request {
    Json messages = Json::array();
    Json tools = Json::array();
    bool jsonMode = false;
    // Local decoder test only. Never serialized into the request body.
    bool testDropDone = false;
    // History is an immutable, separately authorized prefix. Only the
    // current turn may contain protocol messages or live tool references.
    Dialogue history{};
    DialogueWindow window{};
    std::shared_ptr<const Attachment> attachment{};
};

struct Result {
    // Only consume message on success. Never print the whole assistant message.
    Json message;
    std::string error;
    long status = 0;
    // Fixed local diagnostic only. Never copy an upstream message or payload here.
    std::string detail{};
    bool testDropped = false;
    // Single, completed tool response with unusable canvas arguments. The
    // bytes are discarded, never logged or repaired by the decoder.
    bool malformedCanvas = false;
    bool malformedInspection = false;
    PromptSize prompt{};
};

// Called synchronously for visible text only. Deltas are provisional until success.
using OnText = std::function<void(const std::string&)>;

class IInferenceBackend {
public:
    virtual ~IInferenceBackend() = default;
    virtual Result service(const Config&,const MediaInput&,const std::atomic_bool&){
        return {{},"unsupported"};
    }
    virtual Result generate(const Config&, const Request&, const OnText&,
                            const std::atomic_bool& cancel) = 0;
};

class CloudAPIBackend final : public IInferenceBackend {
public:
    Result service(const Config&,const MediaInput&,const std::atomic_bool&) override;
    Result generate(const Config&, const Request&, const OnText&,
                    const std::atomic_bool& cancel) override;
};

bool validEndpoint(const std::string&);
bool validModel(const std::string&);
bool deepSeekThinking(const Config&);
bool supportsCloudTools(const Config&);
// Unauthenticated GET /models. HTTP 401 also confirms the verified TLS path.
Result probe(const Config&, const std::atomic_bool& cancel);

} // namespace ai
