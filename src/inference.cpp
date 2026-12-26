#include "inference.hpp"
#include "ai_limits.hpp"
#include "text.hpp"

#include <arpa/inet.h>
#include <curl/curl.h>

#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string_view>

namespace ai {
namespace {

using View = std::string_view;
constexpr size_t maxBody = 256 * 1024;
constexpr size_t maxWire = 2 * 1024 * 1024;
// Tiny SSE deltas can carry much more framing than decoded content.
// Count the wire bytes without buffering the response or expanding field limits.
constexpr size_t maxStreamWire = 8 * 1024 * 1024;
constexpr size_t maxEvent = 64 * 1024;
constexpr size_t maxCalls = 8;

bool alnum(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

bool validHost(View host) {
    if (host.empty() || host.size() > 253) return false;
    if (host.front() == '[' && host.back() == ']') {
        in6_addr addr{};
        return inet_pton(AF_INET6, std::string(host.substr(1, host.size() - 2)).c_str(), &addr) == 1;
    }
    in_addr addr{};
    if (inet_pton(AF_INET, std::string(host).c_str(), &addr) == 1) return true;
    // Keep numeric shorthand, octal and hexadecimal addresses out of DNS names.
    for (;;) {
        const auto dot = host.find('.');
        const View label = host.substr(0, dot);
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-')
            return false;
        for (char c : label) if (!alnum(c) && c != '-') return false;
        if (dot == View::npos) return !(label.front() >= '0' && label.front() <= '9');
        host.remove_prefix(dot + 1);
    }
}

bool validKey(View key) {
    if (key.empty() || key.size() > 1024) return false;
    for (unsigned char c : key) if (c <= 0x20 || c >= 0x7f) return false;
    return true;
}

// Bound nesting before constructing a DOM, including JSON encoded inside arguments.
Json parse(View bytes) {
    unsigned depth = 0;
    bool quoted = false, escape = false;
    for (char c : bytes) {
        if (c == '\0') return {};
        if (escape) escape = false;
        else if (quoted && c == '\\') escape = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && (c == '[' || c == '{')) {
            if (++depth > 32) return {};
        } else if (!quoted && (c == ']' || c == '}')) {
            if (!depth) return {};
            --depth;
        }
    }
    return Json::parse(bytes, nullptr, false);
}

// Never use throwing conversions on untrusted JSON. Null deltas are common.
const Json& field(const Json& item, const char* key) {
    static const Json absent;
    const auto it = item.find(key);
    return it == item.end() ? absent : *it;
}

bool append(const Json& part, std::string& out, size_t limit) {
    if (part.is_null()) return true;
    const auto* text = part.get_ptr<const std::string*>();
    if (!text || text->size() > limit - out.size()) return false;
    out += *text;
    return true;
}

bool printable(View text) {
    for (;;) {
        const auto end = text.find_first_of("\t\r\n");
        if (!aios::valid_text(text.substr(0, end))) return false;
        if (end == View::npos) return true;
        text.remove_prefix(end + 1);
    }
}

// Validate local input before copying it or serializing with exceptions disabled.
bool validInput(const Json& value, size_t& budget, unsigned depth = 0) {
    if (depth > 32 || !budget || value.is_discarded() || value.is_binary()) return false;
    --budget;
    if (auto* s = value.get_ptr<const std::string*>()) {
        if (s->size() > budget || !printable(*s)) return false;
        budget -= s->size();
    } else if (value.is_structured()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (value.is_object()) {
                if (it.key().size() > budget || !printable(it.key())) return false;
                budget -= it.key().size();
            }
            if (!validInput(*it, budget, depth + 1)) return false;
        }
    } else if (value.is_number_float() && !std::isfinite(value.get<double>())) return false;
    return true;
}

struct Call {
    std::string id, name, arguments;
};

class Stream {
public:
    explicit Stream(const OnText& callback, bool dropDone = false)
        : show_(callback), dropDone_(dropDone) {}

    // Preserve a transport failure or cancellation even if the stream is incomplete.
    void complete(Result& result, bool jsonMode) {
        if (result.error.empty()) {
            result.message = finish(jsonMode);
            if (result.message.is_null()) result.error = "protocol";
        }
        if (result.error == "protocol") {
            result.detail = detail_;
            if (done_ && finished_ && count_ == 1 && detail_ == "args_json") {
                result.malformedCanvas = calls_[0].name == "canvas_apply";
                result.malformedInspection = calls_[0].name == "canvas_inspect";
            }
        }
        result.testDropped = dropped_;
    }

    bool feed(View bytes, const std::atomic_bool& cancel) {
        if (!detail_.empty()) return false;
        for (char c : bytes) {
            if (c == '\n' && cr_) { cr_ = false; continue; }
            cr_ = c == '\r';
            if (!cr_ && c != '\n') {
                if (line_.size() == maxEvent) return reject("event_limit");
                if (c == '\0') return reject("event_format");
                line_ += c;
                continue;
            }
            if (cancel.load() || !line()) return false;
            line_.clear();
        }
        return true;
    }

    Json finish(bool jsonMode) {
        if (!detail_.empty()) return {};
        if (!data_.empty() || !line_.empty()) return invalid("truncated_event");
        if (!finished_) return invalid("missing_finish");
        if (!done_) return invalid("missing_done");
        Json message = {{"role", "assistant"}, {"content", content_}};
        if (!count_) {
            if (content_.find_first_not_of(" \t\r\n") == std::string::npos) return invalid("empty_content");
            if (jsonMode && !parse(content_).is_object()) return invalid("output_json");
            return message;
        }
        if (content_.empty()) message["content"] = nullptr;
        if (!reasoning_.empty()) message["reasoning_content"] = reasoning_;
        Json calls = Json::array();
        for (size_t i = 0; i < count_; ++i) {
            const auto& c = calls_[i];
            if (c.id.empty() || !aios::valid_text(c.id)) return invalid("tool_id");
            if (c.name.empty() || !aios::valid_text(c.name)) return invalid("tool_meta");
            if (!parse(c.arguments).is_object()) return invalid("args_json");
            for (size_t j = 0; j < i; ++j) if (calls_[j].id == c.id) return invalid("tool_id");
            calls.push_back({{"id", c.id}, {"type", "function"},
                             {"function", {{"name", c.name}, {"arguments", c.arguments}}}});
        }
        message["tool_calls"] = std::move(calls);
        return message;
    }

private:
    // Only static code literals reach this path. A failed stream cannot be resumed.
    bool reject(View reason) {
        detail_ = reason;
        return false;
    }

    Json invalid(View reason) {
        reject(reason);
        return {};
    }

    bool line() {
        if (line_.empty()) {
            if (data_.empty()) return true;
            data_.pop_back();
            const bool ok = event();
            data_.clear();
            return ok;
        }
        View text(line_);
        if (text.substr(0, 5) != "data:") return true; // Comments and SSE metadata.
        text.remove_prefix(5);
        if (!text.empty() && text.front() == ' ') text.remove_prefix(1);
        if (data_.size() + text.size() + 1 > maxEvent) return reject("event_limit");
        data_.append(text);
        data_ += '\n';
        return true;
    }

    bool tool(const Json& item) {
        const auto& index = field(item, "index");
        const auto& type = field(item, "type");
        if (!index.is_number_unsigned() || (!type.is_null() && type != "function"))
            return reject("tool_meta");
        const auto n = index.get<std::uint64_t>();
        if (n >= maxCalls) return reject("tool_count");
        if (count_ <= n) count_ = n + 1;
        auto& target = calls_[n];
        const auto& fn = field(item, "function");
        if (!append(field(item, "id"), target.id, 256)) return reject("tool_id");
        if ((!fn.is_null() && !fn.is_object()) || !append(field(fn, "name"), target.name, 128))
            return reject("tool_meta");
        const auto& part = field(fn, "arguments");
        if (part.is_null()) return true;
        const auto* bytes = part.get_ptr<const std::string*>();
        if (!bytes) return reject("args_json");
        if (bytes->size() > maxToolArguments - target.arguments.size()) return reject("args_limit");
        if (bytes->size() > maxBatchArguments - argumentBytes_) return reject("batch_limit");
        argumentBytes_ += bytes->size();
        target.arguments += *bytes;
        return true;
    }

    bool event() {
        if (done_ || dropped_) return reject("extra_event");
        if (data_ == "[DONE]") {
            if (!finished_) return reject("missing_finish");
            // Omit the actual terminal marker for the local recovery experiment.
            // A naturally missing marker never counts as an injected failure.
            if (dropDone_) dropped_ = true;
            else done_ = true;
            return true;
        }
        const auto chunk = parse(data_);
        if (!chunk.is_object()) return reject("event_json");
        if (!field(chunk, "error").is_null()) return reject("provider_error");
        const auto& choices = field(chunk, "choices");
        if (!choices.is_array()) return reject("event_format");
        if (choices.empty()) return true; // Optional usage-only event.
        if (finished_) return reject("extra_event");
        if (choices.size() != 1) return reject("event_format");
        const auto& choice = choices.front();
        const auto& index = field(choice, "index");
        if (!index.is_null() && index != 0) return reject("event_format");
        const auto& delta = field(choice, "delta");
        const auto& role = field(delta, "role");
        if (!delta.is_object() || (!role.is_null() && role != "assistant")) return reject("event_format");
        const auto& parts = field(delta, "tool_calls");
        if (!parts.is_null() && !parts.is_array()) return reject("tool_meta");
        for (const auto& part : parts) if (!tool(part)) return false;
        const auto& reason = field(choice, "finish_reason");
        if (!reason.is_null()) {
            if (reason == "length") return reject("finish_length");
            if (reason != (count_ ? "tool_calls" : "stop")) return reject("finish_reason");
            finished_ = true;
        }
        const auto& text = field(delta, "content");
        const auto& reasoning = field(delta, "reasoning_content");
        if ((!text.is_null() && !text.is_string()) || (!reasoning.is_null() && !reasoning.is_string()))
            return reject("event_format");
        if (!append(reasoning, reasoning_, maxEvent)) return reject("reasoning_limit");
        if (!append(text, content_, maxEvent)) return reject("content_limit");
        if (const auto* s = text.get_ptr<const std::string*>(); s && !s->empty()) {
            if (!printable(*s)) return reject("content_invalid");
            // Some providers leak their internal tool envelope into prose
            // when a tool-free continuation follows a call. Never display
            // it, even when the delimiter spans multiple SSE events.
            constexpr View envelope="<｜｜DSML｜｜";
            View fresh=View(content_).substr(sent_);
            if(fresh.find(envelope)!=View::npos)return reject("tool_markup");
            size_t end=fresh.size();
            if(!finished_)for(size_t n=std::min(end,envelope.size()-1);n>0;--n){
                if(fresh.substr(end-n)==envelope.substr(0,n)){end-=n;break;}
            }
            if(show_&&end)show_(std::string(fresh.substr(0,end)));
            sent_+=end;
        }
        if(finished_&&sent_<content_.size()){
            if(show_)show_(content_.substr(sent_));
            sent_=content_.size();
        }
        return true;
    }

    const OnText& show_;
    const bool dropDone_;
    bool dropped_ = false;
    View detail_;
    std::string line_, data_, reasoning_, content_;
    std::array<Call, maxCalls> calls_;
    size_t count_ = 0;
    size_t argumentBytes_ = 0;
    size_t sent_ = 0;
    bool cr_ = false, finished_ = false, done_ = false;
};

struct Transfer {
    CURL* handle;
    Stream* stream;
    const std::atomic_bool& cancel;
    size_t received = 0;
    const char* error = nullptr;

    bool account(size_t bytes, long status) {
        const size_t cap = stream && status == 200 ? maxStreamWire : maxWire;
        if (received > cap || bytes > cap - received) {
            error = "limit";
            return false;
        }
        received += bytes;
        return true;
    }
};

size_t receive(char* data, size_t size, size_t count, void* state) {
    auto& t = *static_cast<Transfer*>(state);
    const size_t n = size * count;
    if (t.cancel.load()) return 0;
    long status = 0;
    curl_easy_getinfo(t.handle, CURLINFO_RESPONSE_CODE, &status);
    if (!t.account(n, status)) return 0;
    // Never send a probe, a redirect or an HTTP error body to the application.
    if (t.stream && status == 200 && !t.stream->feed({data, n}, t.cancel)) {
        t.error = "protocol";
        return 0;
    }
    return n;
}

int progress(void* state, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
    return static_cast<Transfer*>(state)->cancel.load() ? 1 : 0;
}

const char* transportError(CURLcode code) {
    switch (code) {
    case CURLE_OPERATION_TIMEDOUT: return "timeout";
    case CURLE_PEER_FAILED_VERIFICATION:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_SSL_CACERT_BADFILE:
    case CURLE_SSL_CERTPROBLEM: return "tls";
    default: return "network";
    }
}

Result perform(const Config& cfg, const std::string& body, Stream* stream,
               const std::atomic_bool& cancel) {
    if (cancel.load()) return {{}, "cancelled"};
    if (!validEndpoint(cfg.endpoint) || cfg.timeoutMs <= 0 || cfg.timeoutMs > 300000
        || cfg.caFile.find('\0') != std::string::npos
        || (stream && !validKey(cfg.key))) return {{}, "invalid_config"};
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (init != CURLE_OK) return {{}, "network"};
    std::string url = cfg.endpoint;
    if (url.back() != '/') url += '/';
    url += stream ? "chat/completions" : "models";
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    Transfer transfer{nullptr, stream, cancel};
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> easy(curl_easy_init(), curl_easy_cleanup);
    auto* h = easy.get();
    if (!h) return {{}, "network"};
    transfer.handle = h;
    // The guest builds curl without any proxy code. Disable ambient proxies on hosts.
    const auto proxy = curl_easy_setopt(h, CURLOPT_PROXY, "");
    if (proxy != CURLE_OK && proxy != CURLE_NOT_BUILT_IN && proxy != CURLE_UNKNOWN_OPTION)
        return {{}, "network"};
    if (curl_easy_setopt(h, CURLOPT_URL, url.c_str()) ||
        curl_easy_setopt(h, CURLOPT_PROTOCOLS_STR, "https") ||
        curl_easy_setopt(h, CURLOPT_FOLLOWLOCATION, 0L) ||
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYPEER, 1L) ||
        curl_easy_setopt(h, CURLOPT_SSL_VERIFYHOST, 2L) ||
        (!cfg.caFile.empty() && curl_easy_setopt(h, CURLOPT_CAINFO, cfg.caFile.c_str())) ||
        curl_easy_setopt(h, CURLOPT_NOSIGNAL, 1L) ||
        curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, cfg.timeoutMs) ||
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, receive) ||
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &transfer) ||
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, progress) ||
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &transfer) ||
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L)) return {{}, "network"};
    if (stream) {
        auto add = [&](const std::string& value) {
            auto* head = curl_slist_append(headers.get(), value.c_str());
            if (!head) return false;
            headers.release();
            headers.reset(head);
            return true;
        };
        if (!add("Content-Type: application/json") || !add("Accept: text/event-stream")
            || !add("Authorization: Bearer " + cfg.key)
            || curl_easy_setopt(h, CURLOPT_HTTPHEADER, headers.get())
            || curl_easy_setopt(h, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()))
            || curl_easy_setopt(h, CURLOPT_POSTFIELDS, body.data())) return {{}, "network"};
    }
    const auto code = curl_easy_perform(h);
    Result result;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &result.status);
    if (cancel.load()) result.error = "cancelled";
    else if (transfer.error) result.error = transfer.error;
    else if (code != CURLE_OK) result.error = transportError(code);
    else if (stream ? result.status != 200 :
             (result.status != 401 && (result.status < 200 || result.status >= 300)))
        result.error = "http";
    return result;
}

} // namespace

bool validEndpoint(const std::string& endpoint) {
    View url(endpoint);
    if (url.size() > 512 || url.substr(0, 8) != "https://" || url.find('\0') != View::npos)
        return false;
    url.remove_prefix(8);
    View host = url.substr(0, url.find('/'));
    url.remove_prefix(host.size());
    const auto colon = host.rfind(':');
    if (colon != View::npos && host.back() != ']') {
        const auto port = host.substr(colon + 1);
        unsigned value = 0;
        const auto end = port.data() + port.size();
        auto rc = std::from_chars(port.data(), end, value);
        if (rc.ec != std::errc{} || rc.ptr != end || value == 0 || value > 65535) return false;
        host = host.substr(0, colon);
    }
    if (!validHost(host)) return false;
    while (url.size() > 1) {
        url.remove_prefix(1);
        const auto segment = url.substr(0, url.find('/'));
        if (segment.empty() || segment == "." || segment == "..") return false;
        for (char c : segment) if (!alnum(c) && View("-._~").find(c) == View::npos) return false;
        url.remove_prefix(segment.size());
    }
    return true;
}

bool validModel(const std::string& model) {
    if (model.empty() || model.size() > 128 || !alnum(model.front())) return false;
    for (char c : model) if (!alnum(c) && View("-._:/").find(c) == View::npos) return false;
    return true;
}

Result probe(const Config& cfg, const std::atomic_bool& cancel) {
    return perform(cfg, {}, nullptr, cancel);
}

bool deepSeekThinking(const Config& cfg) {
    if (cfg.model != "deepseek-flash" && cfg.model != "deepseek-v4-pro") return false;
    View base = cfg.endpoint;
    if (!base.empty() && base.back() == '/') base.remove_suffix(1);
    return base == "https://api.deepseek.com" || base == "https://api.deepseek.com/v1";
}

static Json payloadFor(const Config& cfg, const Request& req) {
    Json payload = {{"model", cfg.model}, {"messages", req.messages}, {"stream", true}};
    if (deepSeekThinking(cfg)) {
        payload["thinking"] = {{"type", "enabled"}};
        payload["reasoning_effort"] = "high";
    }
    if (!req.tools.empty()) payload["tools"] = req.tools;
    if (req.jsonMode) payload["response_format"] = {{"type", "json_object"}};
    return payload;
}

Result CloudAPIBackend::generate(const Config& cfg, const Request& req, const OnText& text,
                                 const std::atomic_bool& cancel) {
    if (cancel.load()) return {{}, "cancelled"};
    if (!validModel(cfg.model)) return {{}, "invalid_config"};
    size_t budget = maxBody;
    if (!req.messages.is_array() || req.messages.empty() || !req.tools.is_array()
        || !validInput(req.messages, budget) || !validInput(req.tools, budget))
        return {{}, "invalid_request"};
    auto body = payloadFor(cfg, req).dump(-1, ' ', false, Json::error_handler_t::replace);
    if (body.size() > maxBody) return {{}, "limit"};
    Stream stream(text, req.testDropDone);
    auto result = perform(cfg, body, &stream, cancel);
    stream.complete(result, req.jsonMode);
    return result;
}

} // namespace ai
