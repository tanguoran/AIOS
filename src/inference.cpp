#include "inference.hpp"
#include "ai_limits.hpp"
#include "text.hpp"

#include <arpa/inet.h>
#include <curl/curl.h>
#include <openssl/evp.h>

#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

namespace ai {
namespace {

using View = std::string_view;
constexpr size_t maxBody = maxDialogueBytes;
constexpr size_t maxWire = 2 * 1024 * 1024;
// Tiny SSE deltas can carry much more framing than decoded content.
// Count the wire bytes without buffering the response or expanding field limits.
constexpr size_t maxStreamWire = 64 * 1024 * 1024;
constexpr size_t maxEvent = 512 * 1024;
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

// Validate local input before copying it or serializing with exceptions disabled.
bool validInput(const Json& value, size_t& budget, unsigned depth = 0) {
    if (depth > 32 || !budget || value.is_discarded() || value.is_binary()) return false;
    --budget;
    if (auto* s = value.get_ptr<const std::string*>()) {
        if (s->size() > budget || !aios::valid_multiline(*s)) return false;
        budget -= s->size();
    } else if (value.is_structured()) {
        for (auto it = value.begin(); it != value.end(); ++it) {
            if (value.is_object()) {
                if (it.key().size() > budget || !aios::valid_multiline(it.key())) return false;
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
            else result.prompt.tokens = promptTokens_;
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
        // DeepSeek returns usage on the last choice. Other compatible servers
        // send it as a separate event. Missing/malformed counters are optional.
        const auto& tokens = field(field(chunk, "usage"), "prompt_tokens");
        if (tokens.is_number_unsigned() && tokens > 0 && tokens <= maxBody)
            promptTokens_ = tokens.get<size_t>();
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
        if (!append(text, content_, maxAnswerBytes)) return reject("content_limit");
        if (const auto* s = text.get_ptr<const std::string*>(); s && !s->empty()) {
            if (!aios::valid_multiline(*s)) return reject("content_invalid");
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
    size_t promptTokens_ = 0;
    bool cr_ = false, finished_ = false, done_ = false;
};

struct Transfer {
    CURL* handle;
    Stream* stream;
    const std::atomic_bool& cancel;
    size_t received = 0;
    const char* error = nullptr;
    std::string rejection{};
    std::string* response=nullptr;
    // If an entire Files POST already left the device, briefly drain only
    // its receipt so a cancel can still remove this upload by exact ID.
    bool document=false,sent=false;
    std::chrono::steady_clock::time_point grace{};
    bool abort(){
        if(!cancel.load())return false;
        if(!sent)return true;
        const auto now=std::chrono::steady_clock::now();
        if(grace==decltype(grace){})grace=now+std::chrono::milliseconds(1500);
        return now>=grace;
    }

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

// Only an explicit input-size rejection can authorize reducing history.
// Do not forward the provider's error text, which can echo private input.
bool contextRejected(long status, View bytes) {
    if (status == 413) return true;
    if (status != 400 && status != 422) return false;
    const auto doc = parse(bytes);
    const auto& error = field(doc, "error");
    if (!error.is_object()) return false;
    if (field(error, "code") == "context_length_exceeded" ||
        field(error, "type") == "context_length_exceeded") return true;
    const auto* message = field(error, "message").get_ptr<const std::string*>();
    return message && message->find("maximum context length") != std::string::npos &&
           message->find("tokens") != std::string::npos;
}

size_t receive(char* data, size_t size, size_t count, void* state) {
    auto& t = *static_cast<Transfer*>(state);
    const size_t n = size * count;
    if (t.abort()) return 0;
    long status = 0;
    curl_easy_getinfo(t.handle, CURLINFO_RESPONSE_CODE, &status);
    if (!t.account(n, status)) return 0;
    if(t.response&&status>=200&&status<300)t.response->append(data,n);
    if (t.stream && (status == 400 || status == 422) && t.received <= 8192)
        t.rejection.append(data, n);
    // Never send a probe, a redirect or an HTTP error body to the application.
    if (t.stream && status == 200 && !t.stream->feed({data, n}, t.cancel)) {
        t.error = "protocol";
        return 0;
    }
    return n;
}

int progress(void* state, curl_off_t, curl_off_t, curl_off_t total, curl_off_t uploaded) {
    auto& transfer=*static_cast<Transfer*>(state);
    if(transfer.document&&total>0&&total==uploaded)transfer.sent=true;
    return transfer.abort()?1:0;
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

struct Service {
    std::string path,filename{},purpose{};
    bool remove=false;
};
Result perform(const Config& cfg, const std::string& body, Stream* stream,
               const std::atomic_bool& cancel,const Service* operation=nullptr) {
    if (cancel.load()) return {{}, "cancelled"};
    if (!validEndpoint(cfg.endpoint) || cfg.timeoutMs <= 0 || cfg.timeoutMs > maxRequestTimeoutMs
        || cfg.caFile.find('\0') != std::string::npos
        || ((stream||operation) && !validKey(cfg.key))) return {{}, "invalid_config"};
    static const auto init = curl_global_init(CURL_GLOBAL_DEFAULT);
    if (init != CURLE_OK) return {{}, "network"};
    std::string url = cfg.endpoint;
    if (url.back() != '/') url += '/';
    if(operation){
        if(url.size()>=4&&url.compare(url.size()-4,4,"/v1/")==0)url.resize(url.size()-3);
        url+=operation->path;
    }else url += stream ? "chat/completions" : "models";
    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, curl_slist_free_all);
    std::string response;
    Transfer transfer{nullptr, stream, cancel};
    if(operation){
        transfer.response=&response;
        transfer.document=!operation->purpose.empty();
    }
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
        curl_easy_setopt(h, CURLOPT_TIMEOUT_MS, operation&&operation->remove?std::min(cfg.timeoutMs,6000L):cfg.timeoutMs) ||
        curl_easy_setopt(h, CURLOPT_WRITEFUNCTION, receive) ||
        curl_easy_setopt(h, CURLOPT_WRITEDATA, &transfer) ||
        curl_easy_setopt(h, CURLOPT_XFERINFOFUNCTION, progress) ||
        curl_easy_setopt(h, CURLOPT_XFERINFODATA, &transfer) ||
        curl_easy_setopt(h, CURLOPT_NOPROGRESS, 0L)) return {{}, "network"};
    std::unique_ptr<curl_mime,decltype(&curl_mime_free)> form(nullptr,curl_mime_free);
    if (stream||operation) {
        auto add = [&](const std::string& value) {
            auto* head = curl_slist_append(headers.get(), value.c_str());
            if (!head) return false;
            headers.release();
            headers.reset(head);
            return true;
        };
        if(!add(stream?"Accept: text/event-stream":"Accept: application/json")||
           !add("Authorization: Bearer "+cfg.key)||!add("Expect:"))return {{},"network"};
        if(operation&&operation->remove){
            if(curl_easy_setopt(h,CURLOPT_CUSTOMREQUEST,"DELETE"))return {{},"network"};
        }else if(operation&&!operation->filename.empty()){
            form.reset(curl_mime_init(h));
            if(!form)return {{},"network"};
            if(!operation->purpose.empty()){
                // Files API requires the purpose part before the bytes.
                auto p=curl_mime_addpart(form.get());
                if(!p||curl_mime_name(p,"purpose")||curl_mime_data(p,operation->purpose.c_str(),CURL_ZERO_TERMINATED))
                    return {{},"network"};
            }
            auto p=curl_mime_addpart(form.get());
            if(!p||curl_mime_name(p,"file")||curl_mime_filename(p,operation->filename.c_str())||
               curl_mime_type(p,operation->purpose.empty()?"audio/wav":"application/octet-stream")||
               curl_mime_data(p,body.data(),body.size())||curl_easy_setopt(h,CURLOPT_MIMEPOST,form.get()))
                return {{},"network"};
        }else if(!add("Content-Type: application/json")||
                 curl_easy_setopt(h,CURLOPT_POSTFIELDSIZE,static_cast<long>(body.size()))||
                 curl_easy_setopt(h,CURLOPT_POSTFIELDS,body.data()))return {{},"network"};
        if(curl_easy_setopt(h,CURLOPT_HTTPHEADER,headers.get()))return {{},"network"};
    }
    const auto code = curl_easy_perform(h);
    Result result;
    curl_easy_getinfo(h, CURLINFO_RESPONSE_CODE, &result.status);
    if (cancel.load()&&!(transfer.document&&code==CURLE_OK)) result.error = "cancelled";
    else if (transfer.error) result.error = transfer.error;
    else if (code != CURLE_OK) result.error = transportError(code);
    else if (stream ? result.status != 200 :
             ((operation || result.status != 401) && (result.status < 200 || result.status >= 300))) {
        result.error = "http";
        if (stream && contextRejected(result.status, transfer.received <= 8192 ? View(transfer.rejection) : View{}))
            result.detail = "context_limit";
    }else if(operation){
        result.message=parse(response);
        if(!result.message.is_object()){result.message={};result.error="protocol";}
    }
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

bool supportsCloudTools(const Config& cfg){
    // Custom compatible gateways are selected explicitly by the user and
    // require their own key. Never fall back to another credential or host.
    return cfg.model=="deepseek-flash"&&validEndpoint(cfg.endpoint)&&validKey(cfg.key);
}

namespace {
std::string oneLine(const Json& item,const char* key,size_t limit){
    auto* p=field(item,key).get_ptr<const std::string*>();
    if(!p)return {};
    auto s=p->substr(0,limit);
    if(p->size()>limit)while(!s.empty()&&((*p)[s.size()]&0xc0)==0x80)s.pop_back();
    for(auto& c:s)if(c=='\n'||c=='\t'||c=='\r')c=' ';
    if(!aios::valid_text(s)||s.find_first_not_of(' ')==std::string::npos)return {};
    return s;
}
bool reference(View id){
    if(id.size()<=9||id.size()>128||id.substr(0,9)!="file-api-")return false;
    return std::all_of(id.begin()+9,id.end(),[](char c){return alnum(c)||c=='_'||c=='-';});
}
bool source(View url){
    if(url.substr(0,8)=="https://")url.remove_prefix(8);
    else if(url.substr(0,7)=="http://")url.remove_prefix(7);
    else return false;
    return url.size()<=1024&&url.find_first_of(" \t\r\n\\<>\"")==View::npos&&aios::valid_text(url)&&
           validHost(url.substr(0,url.find_first_of("/?#")));
}
std::string mime(View bytes){
    if(bytes.substr(0,8)=="\x89PNG\r\n\x1a\n")return "png";
    if(bytes.substr(0,3)=="\xff\xd8\xff")return "jpeg";
    if(bytes.substr(0,6)=="GIF89a"||bytes.substr(0,6)=="GIF87a")return "gif";
    if(bytes.size()>=12&&bytes.substr(0,4)=="RIFF"&&bytes.substr(8,4)=="WEBP")return "webp";
    return {};
}
}

Result CloudAPIBackend::service(const Config& cfg,const MediaInput& input,const std::atomic_bool& cancel){
    if(cancel)return {{},"cancelled"};
    if(!supportsCloudTools(cfg))return {{},"unsupported"};
    const auto& data=input.data;
    Service task;
    std::string json;
    switch(input.kind){
        case MediaInput::Search:
            if(data.empty()||data.size()>maxLookupQuery||!aios::valid_text(data)||
               data.find_first_not_of(' ')==std::string::npos)return {{},"invalid_query"};
            task.path="v1/tools/search";
            json=Json{{"query",data},{"type","text"},{"count",5},{"need_content",false}}.dump();
            break;
        case MediaInput::Transcribe:
            if(data.size()<44||data.size()>8*1024*1024||data.compare(0,4,"RIFF")||data.compare(8,4,"WAVE"))
                return {{},"audio_format"};
            task={"v1/tools/asr","speech.wav"};
            break;
        case MediaInput::Prepare:{
            auto kind=mediaFormat(input.ext);
            if(kind==FileType::Unsupported||data.empty()||data.size()>maxDocumentBytes)return {{},"file_format"};
            if(kind==FileType::Image){
                auto format=mime(data);
                if(format.empty()||data.size()>maxImageBytes)return {{},"image_format"};
                std::string encoded="data:image/"+format+";base64,";
                const auto offset=encoded.size();
                encoded.resize(offset+4*((data.size()+2)/3)+1);
                const int count=EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()+offset),
                        reinterpret_cast<const unsigned char*>(data.data()),int(data.size()));
                if(count<=0)return {{},"image_format"};
                encoded.resize(offset+count);
                Json out=Json::object();
                out["image"]=std::move(encoded);
                return {std::move(out),{}};
            }
            task={"files","attachment."+input.ext,kind==FileType::Text?"user_data":"rich_layout_recognition"};
            break;
        }
        case MediaInput::Erase:
            if(!reference(data))return {{},"invalid_file_id"};
            task={"files/"+data,{},{},true};
            break;
    }
    auto result=perform(cfg,json.empty()?data:json,nullptr,cancel,&task);
    if(!result.error.empty())return result;
    auto raw=std::exchange(result.message,Json::object());
    if(input.kind==MediaInput::Search){
        const auto& items=field(raw,"results");
        if(!items.is_array())return {{},"protocol"};
        auto list=Json::array();
        for(const auto& item:items){
            const auto* url=field(item,"url").get_ptr<const std::string*>();
            if(!url||!source(*url))continue;
            auto title=oneLine(item,"title",240);
            auto summary=oneLine(item,"summary",2800);
            if(summary.empty())summary=oneLine(item,"snippet",1400);
            if(title.empty()||summary.empty())continue;
            list.push_back({{"title",title},{"url",*url},{"summary",summary}});
            if(list.size()>=5)break;
        }
        result.message["results"]=std::move(list);
    }else if(input.kind==MediaInput::Transcribe){
        auto* s=field(raw,"text").get_ptr<const std::string*>();
        auto line=oneLine(raw,"text",maxQuestionBytes);
        if(!s||s->size()>maxQuestionBytes||line.empty())return {{},"no_speech"};
        result.message["text"]=std::move(line);
    }else{
        auto id=oneLine(raw,"id",129);
        if(!reference(id))return {{},"protocol"};
        if(input.kind==MediaInput::Erase){
            if(id!=data||field(raw,"deleted")!=true)return {{},"delete_unconfirmed"};
        }else result.message["id"]=id;
    }
    return result;
}

static std::string payloadFor(const Config& cfg, const Request& req, PromptSize& size) {
    Json payload = {{"model", cfg.model}, {"stream", true}};
    if (deepSeekThinking(cfg)) {
        payload["thinking"] = {{"type", "enabled"}};
        payload["reasoning_effort"] = "high";
    }
    if (!req.tools.empty()) payload["tools"] = req.tools;
    if (req.jsonMode) payload["response_format"] = {{"type", "json_object"}};
    // Serialize the mandatory messages first. Preserve every tool ID and its
    // result, even when a new schema or a large tool reply displaces history.
    auto body = payload.dump();
    body.pop_back();
    body += ",\"messages\":[";
    body += req.messages.front().dump();
    std::string tail;
    for (size_t i=1; i<req.messages.size(); ++i) {
        tail += ',';
        if(i==1&&req.attachment){
            // Attach only to the validated current user message. The model
            // cannot choose a path, provider ID, media URL or past message.
            const auto& a=*req.attachment;
            auto user=req.messages[i];
            auto blocks=Json::array();
            blocks.push_back({{"type","text"},{"text",user.at("content")}});
            if(!a.fileId.empty())blocks.push_back({{"type","file"},{"file_id",a.fileId}});
            else blocks.push_back({{"type","image_url"},{"image_url",{{"url",a.image}}}});
            user["content"]=std::move(blocks);
            tail+=user.dump();
        }else tail += req.messages[i].dump();
    }
    tail += "]}";
    size = {};
    size.bytes = body.size() + tail.size();
    const auto inlineSize=req.attachment?req.attachment->image.size():0;
    size.weight = size.bytes-inlineSize;
    const auto budget = req.window.budget(deepSeekThinking(cfg));
    const auto cap = std::min(maxBody, req.window.byteLimit)+inlineSize;
    auto first = req.history.end();
    while (first != req.history.begin()) {
        const auto& turn = **(first-1);
        if (size.bytes + turn.wire().size() > cap || size.weight + turn.weight > budget) break;
        size.bytes += turn.wire().size();
        size.weight += turn.weight;
        ++size.pairs;
        --first;
    }
    body.reserve(size.bytes);
    for (; first != req.history.end(); ++first) body += (*first)->wire();
    body += tail;
    return body;
}

Result CloudAPIBackend::generate(const Config& cfg, const Request& req, const OnText& text,
                                 const std::atomic_bool& cancel) {
    if (cancel.load()) return {{}, "cancelled"};
    if (!validModel(cfg.model)) return {{}, "invalid_config"};
    size_t budget = maxBody;
    if (!req.messages.is_array() || req.messages.empty() || !req.tools.is_array()
        || (!req.history.empty() && (req.messages.size()<2 || field(req.messages[0],"role")!="system"
            || field(req.messages[1],"role")!="user" || std::find(req.history.begin(),req.history.end(),nullptr)!=req.history.end()))
        || !validInput(req.messages, budget) || !validInput(req.tools, budget))
        return {{}, "invalid_request"};
    PromptSize size;
    if(req.attachment){
        const auto& a=*req.attachment;
        if(!supportsCloudTools(cfg)||req.messages.size()<2||field(req.messages[1],"role")!="user"||
           !field(req.messages[1],"content").is_string()||a.image.empty()==a.fileId.empty()||
           (!a.fileId.empty()&&!reference(a.fileId))||(!a.image.empty()&&
             (a.image.rfind("data:image/",0)||a.image.size()>24*1024*1024)))return {{},"invalid_attachment"};
    }
    auto body = payloadFor(cfg, req, size);
    if (body.size() > maxBody+(req.attachment?req.attachment->image.size():0))return {{},"limit"};
    Stream stream(text, req.testDropDone);
    auto result = perform(cfg, body, &stream, cancel);
    result.prompt = size;
    stream.complete(result, req.jsonMode);
    return result;
}

} // namespace ai
