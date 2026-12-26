#pragma once

#include "ai_limits.hpp"

#include <nlohmann/json.hpp>
#include <cstdint>
#include <functional>
#include <istream>
#include <map>
#include <memory>
#include <ostream>
#include <set>
#include <string>
#include <utility>
#include <vector>

// MCP 2025-11-25: synchronous tools, one immutable catalog per local session.
// No ambient access to the shell, network, model, credentials or client state.
namespace aios::mcp {
using Json = nlohmann::json;
using Handler = std::function<Json(const std::string&, const Json&)>;
using Transport = std::function<std::string(const std::string&)>;
inline constexpr char protocolVersion[] = "2025-11-25";
inline constexpr std::size_t maxWire = 256 * 1024;
inline constexpr std::size_t maxTools = 64;

inline Json result(const Json& payload, bool failed = false) {
    Json out = {{"isError",failed},{"content",Json::array({
        {{"type","text"},{"text",payload.is_string() ? payload.get<std::string>() : payload.dump()}}
    })}};
    if (payload.is_object()) out["structuredContent"] = payload;
    return out;
}

namespace detail {
inline const Json& field(const Json& object, const char* key) {
    static const Json missing;
    auto it = object.find(key);
    return it == object.end() ? missing : *it;
}

inline bool nameOK(const std::string& name) {
    return !name.empty() && name.size() <= 128 && name.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_.-") == std::string::npos;
}

// The model adapter and stdio must agree on the target and every argument.
// Bound depth before DOM construction and reject repeated keys at any depth.
inline Json decode(const std::string& bytes) {
    constexpr auto invalid = Json::value_t::discarded;
    if (bytes.empty() || bytes.size() > maxWire) return Json(invalid);
    int depth = 0;
    bool quoted = false, escape = false;
    for (char c : bytes) {
        if (!c || c == '\n' || c == '\r') return Json(invalid);
        if (escape) escape = false;
        else if (quoted && c == '\\') escape = true;
        else if (c == '"') quoted = !quoted;
        else if (!quoted && (c == '{' || c == '[')) { if (++depth > 48) return Json(invalid); }
        else if (!quoted && (c == '}' || c == ']')) { if (--depth < 0) return Json(invalid); }
    }
    using Event = Json::parse_event_t;
    std::vector<std::set<std::string>> keys;
    bool duplicate = false;
    auto message = Json::parse(bytes, [&](int, Event event, Json& value) {
        if (event == Event::object_start) keys.emplace_back();
        if (event == Event::object_end && !keys.empty()) keys.pop_back();
        if (event == Event::key && !keys.empty() &&
            !keys.back().insert(value.get_ref<const std::string&>()).second) duplicate = true;
        return true;
    }, false);
    if (duplicate) return Json(invalid);
    return message;
}

// Only the registered native provider can interpret the operation's schema
// and validate the arguments against live state and grants before effects.
inline bool catalogOK(const Json& tools) {
    if (!tools.is_array() || tools.size() > maxTools) return false;
    std::set<std::string> names;
    for (const auto& tool : tools) {
        const auto& name = field(tool,"name");
        const auto& schema = field(tool,"inputSchema");
        if (!name.is_string() || !nameOK(name.get_ref<const std::string&>()) ||
            !names.insert(name.get<std::string>()).second ||
            (tool.contains("description") && !tool.at("description").is_string()) ||
            field(schema,"type") != "object" ||
            (schema.contains("properties") && !schema.at("properties").is_object()) ||
            (schema.contains("$schema") &&
             schema.at("$schema") != "https://json-schema.org/draft/2020-12/schema")) return false;
        if (schema.contains("required")) {
            if (!schema.at("required").is_array()) return false;
            std::set<std::string> required;
            for (const auto& key : schema.at("required"))
                if (!key.is_string() || !required.insert(key.get<std::string>()).second) return false;
        }
    }
    return true;
}

inline bool callResult(const Json& reply) {
    const auto& content = field(reply,"content");
    return content.is_array() && content.size() == 1 && field(content.front(),"type") == "text" &&
        field(content.front(),"text").is_string() &&
        (!reply.contains("isError") || reply.at("isError").is_boolean()) &&
        (!reply.contains("structuredContent") || reply.at("structuredContent").is_object());
}

inline std::string error(const Json& id, int code, const char* message) {
    Json reply = {{"jsonrpc","2.0"},{"error",{{"code",code},{"message",message}}}};
    if (id.is_number_integer() || id.is_string()) reply["id"] = id;
    return reply.dump();
}
} // namespace detail

class Server {
    enum class Phase { New, Negotiated, Ready };
    Phase phase = Phase::New;
    std::string identity;
    Json catalog;
    Handler invoke;
    std::set<std::string> used;
public:
    Server(std::string name, Json tools, Handler handler)
        : identity(std::move(name)), catalog(std::move(tools)), invoke(std::move(handler)) {}

    // One UTF-8 JSON-RPC message. An empty response means a notification.
    std::string receive(const std::string& line) {
        using detail::error;
        using detail::field;
        const auto msg = detail::decode(line);
        if (msg.is_discarded()) return error({},-32700,"Parse error");
        const auto& id = field(msg,"id");
        const auto& method = field(msg,"method");
        const auto& params = field(msg,"params");
        if (msg.contains("id") && !id.is_number_integer() &&
            (!id.is_string() || id.get_ref<const std::string&>().size() > 128))
            return error({},-32600,"Invalid request ID");
        if (field(msg,"jsonrpc") != "2.0" || !method.is_string() ||
            msg.contains("result") || msg.contains("error"))
            return error(id,-32600,"Invalid Request");
        const bool goodParams = !msg.contains("params") || params.is_object();
        if (!msg.contains("id")) {
            if (method == "notifications/initialized" && goodParams && phase == Phase::Negotiated)
                phase = Phase::Ready;
            return {};
        }
        if (used.size() >= 4096 || !used.insert(id.dump()).second)
            return error(id,-32600,"Request ID refused");
        if (!goodParams) return error(id,-32602,"Invalid params");
        Json body = Json::object();
        if (method == "initialize") {
            const auto& info = field(params,"clientInfo");
            if (phase != Phase::New) return error(id,-32600,"Already initialized");
            if (!field(params,"protocolVersion").is_string() || !field(params,"capabilities").is_object() ||
                !field(info,"name").is_string() || !field(info,"version").is_string())
                return error(id,-32602,"Invalid initialize parameters");
            if (!invoke || !detail::nameOK(identity) || !detail::catalogOK(catalog))
                return error(id,-32603,"Invalid server catalog");
            body = {{"protocolVersion",protocolVersion},{"capabilities",{{"tools",Json::object()}}},
                    {"serverInfo",{{"name",identity},{"version","0.0.6"}}}};
            phase = Phase::Negotiated;
        } else if (method == "ping") {
            // Empty object, including during negotiation.
        } else if (phase != Phase::Ready) {
            return error(id,-32002,"Not initialized");
        } else if (method == "tools/list") {
            if (params.contains("cursor")) return error(id,-32602,"Unknown cursor");
            body["tools"] = catalog;
        } else if (method == "tools/call") {
            const auto& name = field(params,"name");
            if (!name.is_string() || params.contains("task") ||
                (params.contains("arguments") && !params.at("arguments").is_object()))
                return error(id,-32602,"Invalid call parameters");
            bool found = false;
            for (const auto& tool : catalog) if (tool.at("name") == name) { found = true; break; }
            if (!found) return error(id,-32602,"Unknown tool");
            const auto empty = Json::object();
            const auto& args = params.contains("arguments") ? params.at("arguments") : empty;
            if (args.dump().size() > ai::maxBatchArguments) return error(id,-32602,"Arguments too large");
            body = invoke(name.get_ref<const std::string&>(), args);
            if (!detail::callResult(body)) return error(id,-32603,"Invalid tool result");
        } else return error(id,-32601,"Method not found");
        Json reply = {{"jsonrpc","2.0"},{"id",id}};
        reply["result"] = std::move(body);
        auto bytes = reply.dump();
        if (bytes.size() > maxWire) return error(id,-32603,"Response too large");
        return bytes;
    }
};

// Stdio is opt-in. The stream contains no logging and a bad line cannot
// consume the next request. Drop overlong frames without allocating them.
inline int serveStdio(Server& server, std::istream& in, std::ostream& out) {
    std::string line;
    for (char c; in.get(c);) {
        if (c != '\n') {
            if (line.size() <= maxWire) line += c;
            continue;
        }
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto reply = server.receive(line);
        if (!reply.empty() && !(out << reply << '\n' << std::flush)) return 1;
        line.clear();
    }
    return in.eof() ? 0 : 1;
}

class Client {
    Transport exchange;
    std::uint64_t serial = 0;
    bool ready = false;
    Json request(const char* method, const Json& params) {
        Json msg = {{"jsonrpc","2.0"},{"id",++serial},{"method",method},{"params",params}};
        auto line = msg.dump();
        if (line.size() > maxWire) return {};
        auto reply = detail::decode(exchange(line));
        const auto& id = detail::field(reply,"id");
        if (detail::field(reply,"jsonrpc") != "2.0" || !id.is_number_unsigned() ||
            id != serial || reply.contains("method") || reply.contains("error") ||
            !detail::field(reply,"result").is_object()) return {};
        return std::move(reply.at("result"));
    }
public:
    explicit Client(Transport transport) : exchange(std::move(transport)) {}
    Client(const Client&) = delete;
    Client(Client&&) = default;
    bool connect(const std::string& expected) {
        if (serial || !exchange) return false;
        const auto init = request("initialize", {{"protocolVersion",protocolVersion},
            {"clientInfo",{{"name","aios"},{"version","0.0.6"}}},{"capabilities",Json::object()}});
        using detail::field;
        if (field(init,"protocolVersion") != protocolVersion || field(field(init,"serverInfo"),"name") != expected ||
            !field(field(init,"serverInfo"),"version").is_string() ||
            !field(field(init,"capabilities"),"tools").is_object()) return false;
        ready = exchange(R"({"jsonrpc":"2.0","method":"notifications/initialized"})").empty();
        return ready;
    }
    bool ping() { return ready && request("ping", Json::object()).is_object(); }
    Json list() {
        if (!ready) return {};
        auto reply = request("tools/list", Json::object());
        if (reply.contains("nextCursor") || !detail::catalogOK(detail::field(reply,"tools"))) return {};
        return std::move(reply.at("tools"));
    }
    Json call(const std::string& name, const Json& args) {
        if (!ready || !args.is_object() || args.dump().size() > ai::maxBatchArguments)
            return result({{"status","rejected"},{"error","invalid_tool_arguments"}},true);
        auto reply = request("tools/call", {{"name",name},{"arguments",args}});
        // Never replay a call after a lost, mismatched or malformed response.
        if (!detail::callResult(reply))
            return result({{"status","unknown"},{"error","mcp_protocol"}},true);
        return reply;
    }
};

class Host {
    std::map<std::string,Client> clients;
    std::map<std::string,std::string> owners;
    Json catalog = Json::array();
public:
    bool add(const std::string& id, Json tools, Handler handler) {
        if (clients.count(id) || clients.size() >= maxTools) return false;
        auto server = std::make_shared<Server>(id,std::move(tools),std::move(handler));
        Client client([server](const std::string& line) { return server->receive(line); });
        if (!client.connect(id)) return false;
        auto list = client.list();
        if (!list.is_array() || catalog.size()+list.size() > maxTools) return false;
        for (const auto& tool : list) if (owners.count(tool.at("name").get<std::string>())) return false;
        clients.emplace(id,std::move(client));
        for (auto& tool : list) {
            owners.emplace(tool.at("name").get<std::string>(),id);
            catalog.push_back(std::move(tool));
        }
        return true;
    }
    const Json& list() const { return catalog; }
    Json call(const std::string& name, const Json& args) {
        auto route = owners.find(name);
        if (route == owners.end()) return result({{"status","rejected"},{"error","unknown_tool"}},true);
        return clients.at(route->second).call(name,args);
    }
};
} // namespace aios::mcp
