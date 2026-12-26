#include "mcp.hpp"

#include <cstdlib>
#include <iostream>

namespace {
namespace mcp = aios::mcp;
using mcp::Json;
using std::string;

#define CHECK(test) do { if (!(test)) { std::cerr << "MCP test failed on line " << __LINE__ \
    << ": " #test << '\n'; std::exit(1); } } while (false)

Json echoTool(const string& name) {
    return {{"name",name},{"description","Return a test string."},
        {"inputSchema",{{"type","object"},{"properties",{{"message",{{"type","string"}}}}},
                        {"required",{"message"}},{"additionalProperties",false}}}};
}

Json echo(const string& name, const Json& args) {
    if (args.size() != 1 || !args.contains("message") || !args.at("message").is_string())
        return mcp::result({{"status","rejected"},{"error","expected_message"}},true);
    return mcp::result({{"tool",name},{"message",args.at("message")}});
}

void checkRouting() {
    mcp::Host host;
    unsigned system = 0, app = 0;
    auto service = [&](const string& n,const Json& args) { ++system; return echo(n,args); };
    auto orbit = [&](const string& n,const Json& args) { ++app; return echo(n,args); };
    auto a = echoTool("system_echo"), b = echoTool("orbit_echo");
    CHECK(host.add("system.test",Json::array({a}),service));
    CHECK(!host.add("system.test",Json::array({b}),orbit));
    CHECK(!host.add("app.orbit",Json::array({b,a}),orbit));
    CHECK(!host.add("app.orbit",Json::array({b,b}),orbit));
    CHECK(!host.add("app.orbit",Json::array({echoTool("bad name")}),orbit));
    auto invalid = b;
    invalid["inputSchema"]["$schema"] = "unsupported";
    CHECK(!host.add("app.orbit",Json::array({invalid}),orbit));
    invalid = b;
    invalid["inputSchema"]["required"] = {"message","message"};
    CHECK(!host.add("app.orbit",Json::array({invalid}),orbit));
    CHECK(host.add("app.orbit",Json::array({b}),orbit));
    CHECK(host.list() == Json::array({a,b}));
    CHECK(system == 0 && app == 0);
    const Json args = {{"message","two\nlines"}};
    CHECK(host.call("orbit_echo",args) == echo("orbit_echo",args));
    CHECK(host.call("system_echo",args) == echo("system_echo",args));
    CHECK(host.call("system_admin",args).at("isError") == true);
    CHECK(host.call("system_echo",Json::array()).at("isError") == true);
    CHECK(host.call("orbit_echo",{{"message",string(ai::maxBatchArguments,'a')}}).at("isError") == true);
    CHECK(system == 1 && app == 1);
    CHECK(host.call("orbit_echo",Json::object()).at("structuredContent").at("error") == "expected_message");
    host = {};
    CHECK(host.list().empty() && host.call("orbit_echo",args).at("isError") == true && app == 2);
}

void checkTransport() {
    unsigned calls = 0;
    mcp::Server server("system.test",Json::array({echoTool("echo")}),
        [&](const string& n,const Json& args){ ++calls; return echo(n,args); });
    bool mismatch = false;
    mcp::Client client([&](const string& msg) {
        auto reply = server.receive(msg);
        if (!mismatch) return reply;
        auto value = Json::parse(reply);
        value["id"] = 0;
        return value.dump();
    });
    CHECK(!client.ping() && !client.list().is_array());
    CHECK(client.connect("system.test") && !client.connect("system.test"));
    CHECK(client.ping() && client.list().size()==1);
    const auto notification = R"({"jsonrpc":"2.0","method":"tools/call","params":{"name":"echo"}})";
    CHECK(server.receive(notification).empty() && calls == 0);
    const auto packet = R"({"jsonrpc":"2.0","id":"x","method":"tools/call","params":{"name":"echo"}})";
    CHECK(Json::parse(server.receive(packet)).at("result").at("isError") == true);
    CHECK(Json::parse(server.receive(packet)).at("error").at("code") == -32600);
    CHECK(calls == 1);
    mismatch = true;
    auto reply = client.call("echo",{{"message","ok"}});
    CHECK(reply.at("isError") == true && reply.at("structuredContent").at("status") == "unknown");
    CHECK(calls == 2);
    mcp::Client wrong([](const string&) {
        return R"({"jsonrpc":"2.0","id":1,"result":{"protocolVersion":"wrong","serverInfo":{"name":"system.test","version":"1"},"capabilities":{"tools":{}}}})";
    });
    CHECK(!wrong.connect("system.test"));
    mcp::Client missing([](const string&) { return string{}; });
    CHECK(!missing.connect("system.test"));
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 2 && string(argv[1]) == "--stdio") {
        mcp::Server server("aios.test",Json::array({echoTool("echo")}),echo);
        return mcp::serveStdio(server,std::cin,std::cout);
    }
    if (argc != 1) return 2;
    checkRouting();
    checkTransport();
    std::cout << "PASS MCP lifecycle, isolated tool discovery, routing, replay and response checks\n";
}
