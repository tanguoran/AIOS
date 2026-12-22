// Compile this translation unit alone to exercise the private SSE decoder offline.
#include "../src/inference.cpp"
#include "../src/turn_recovery.hpp"

#include <cassert>
#include <cstdio>

using ai::Json;

namespace {

std::string event(const Json& delta, const Json& reason = nullptr) {
    Json choice = {{"index", 0}, {"delta", delta}, {"finish_reason", reason}};
    Json data = {{"choices", Json::array({choice})}};
    return "data: " + data.dump() + "\r\n\r\n";
}

const std::string done = "data: [DONE]\n\n";

ai::Result decode(const std::string& wire, bool json = false, bool dropDone = false) {
    std::atomic_bool cancel{false};
    ai::OnText none;
    ai::Stream stream(none, dropDone);
    ai::Result result;
    result.status = 200;
    if (!stream.feed(wire, cancel)) result.error = "protocol";
    stream.complete(result, json);
    return result;
}

void rejected(const std::string& wire, const char* detail, bool json = false) {
    auto result = decode(wire, json);
    assert(result.error == "protocol" && result.detail == detail && result.status == 200);
    assert(result.message.is_null() && !result.testDropped);
}

void dropTerminalMarker() {
    const auto sentence = event({{"content", "Finished."}}, "stop");
    const auto wire = sentence + done;
    auto result = decode(wire, false, true);
    assert(result.error == "protocol" && result.detail == "missing_done");
    assert(result.testDropped && result.message.is_null());
    result = decode(wire);
    assert(result.error.empty() && result.detail.empty() && !result.testDropped);
    assert(result.message.at("content") == "Finished.");
    result = decode(sentence, false, true);
    assert(result.detail == "missing_done" && !result.testDropped);
    result = decode(done, false, true);
    assert(result.detail == "missing_finish" && !result.testDropped);
    result = decode(sentence + "data: [DO", false, true);
    assert(result.detail == "truncated_event" && !result.testDropped);
    result = decode(event({{"content","cut"}}, "length") + done, false, true);
    assert(result.detail == "finish_length" && !result.testDropped);
    ai::OnText none;
    ai::Stream cancelled(none, true);
    ai::Result stopped{{}, "cancelled", 200};
    cancelled.complete(stopped, false);
    assert(stopped.error == "cancelled" && stopped.detail.empty() && !stopped.testDropped);
}

void receiptPolicy() {
    ai::Request req;
    req.tools.push_back({{"function", {{"name","canvas_inspect"}}}});
    ai::TurnRecovery ledger;
    ledger.receipt("canvas_inspect","ok");
    assert(!ledger.hasFinalReceipt(req));
    ledger.receipt("canvas_apply","suppressed");
    req.tools.clear();
    assert(ledger.hasFinalReceipt(req));
    assert(!ledger.commits && ledger.lastApply=="suppressed");
    ledger=ai::TurnRecovery{};
    ledger.receipt("canvas_apply","committed");
    assert(ledger.hasFinalReceipt(req) && ledger.applies==1 && ledger.commits==1);
    assert(!ai::TurnRecovery::repairable({{}, "protocol",200,"provider_error"}));
    assert(!ai::TurnRecovery::repairable({{}, "http",401,"missing_done"}));
    assert(ai::TurnRecovery::repairable({{}, "protocol",200,"tool_markup"}));
}

void drawingRecovery(){
    Json bad={{"index",0},{"id","bad"},{"type","function"},
              {"function",{{"name","canvas_apply"},{"arguments","{\"ops\":["}}}};
    Json other={{"index",1},{"id","second"},{"type","function"},
                {"function",{{"name","system_time"},{"arguments","{}"}}}};
    auto one=event({{"tool_calls",Json::array({bad})}},"tool_calls");
    const auto result=decode(one+done);
    assert(result.detail=="args_json"&&result.malformedCanvas&&result.message.is_null());
    assert(!decode(one).malformedCanvas);
    assert(!decode(event({{"tool_calls",Json::array({bad,other})}},"tool_calls")+done).malformedCanvas);
    bad["function"]["name"]="canvas_dismiss";
    assert(!decode(event({{"tool_calls",Json::array({bad})}},"tool_calls")+done).malformedCanvas);
    ai::Request base;
    base.messages.push_back({{"role","system"},{"content","initial"}});
    for(auto name:{"canvas_inspect","canvas_apply","system_status","system_time"})
        base.tools.push_back({{"function",{{"name",name}}}});
    for(auto prior:{"none","committed","rejected","suppressed","withdrawn","ok"}){
        auto req=base;
        ai::TurnRecovery ledger;
        if(std::string(prior)!="none")ledger.receipt("canvas_inspect","ok");
        if(std::string(prior)=="withdrawn")req.tools.clear();
        else if(std::string(prior)!="none"&&std::string(prior)!="ok")ledger.receipt("canvas_apply",prior);
        ledger.resume(req,true);
        assert(ledger.canvasProposal==(std::string(prior)=="ok"));
        if(ledger.canvasProposal){
            assert(req.tools.size()==1&&req.tools[0]["function"]["name"]=="canvas_apply");
            assert(!ledger.allows(req,Json::array({other})));
        }
    }
}

void wireBudgets() {
    std::atomic_bool cancel{false};
    ai::OnText none;
    ai::Stream stream(none);
    ai::Transfer response{nullptr, &stream, cancel};
    const std::string heartbeat = ":" + std::string(1022, ' ') + "\n";
    for (size_t i = 0; i < 2049; ++i) {
        assert(response.account(heartbeat.size(), 200));
        assert(stream.feed(heartbeat, cancel));
    }
    assert(response.received > ai::maxWire);
    auto tail = event({{"content","ok"}}, "stop") + done;
    assert(response.account(tail.size(), 200) && stream.feed(tail, cancel));
    assert(stream.finish(false).at("content") == "ok");
    assert(response.account(8*1024*1024 - response.received, 200));
    assert(!response.account(1, 200) && std::string(response.error) == "limit");
    ai::Transfer probe{nullptr, nullptr, cancel}, error{nullptr, &stream, cancel};
    assert(probe.account(2*1024*1024, 200) && !probe.account(1, 200));
    assert(error.account(2*1024*1024, 401) && !error.account(1, 401));
}

void fragments() {
    std::atomic_bool cancel{false};
    std::string visible;
    ai::OnText show = [&](const std::string& s) { visible += s; };
    const std::string wire = ": heartbeat\r\n\r\n"
        + event({{"role", "assistant"}, {"content", nullptr}, {"reasoning_content", "private"}})
        + event({{"content", "你好"}}) + event({{"content", "!\n"}}, "stop")
        + "data: {\"choices\":\ndata: []}\n\n" + done;
    // Exercise splits inside UTF-8, CRLF, JSON escapes and the terminal marker.
    for (size_t i = 0; i <= wire.size(); ++i) {
        visible.clear();
        ai::Stream stream(show);
        assert(stream.feed(wire.substr(0, i), cancel));
        assert(stream.feed(wire.substr(i), cancel));
        const auto result = stream.finish(false);
        assert(visible == "你好!\n" && result.at("content") == visible);
        assert(!result.contains("reasoning_content"));
    }
    const std::string json = event({{"content", "{\"time\":\"12:00\"}"}}, "stop") + done;
    ai::Stream stream(show);
    assert(stream.feed(json, cancel) && stream.finish(true).is_object());
    ai::OnText stop = [&](const std::string&) { cancel.store(true); };
    ai::Stream interrupted(stop);
    assert(!interrupted.feed(wire, cancel));
    assert(interrupted.finish(false).is_null());
}

void tools() {
    Json a = {{"id", "call_"}, {"index", 0}, {"type", "function"},
              {"function", {{"name", "sys"}, {"arguments", "{\"x\":"}}}};
    Json b = {{"id", "call_b"}, {"index", 1}, {"type", "function"},
              {"function", {{"name", "other"}, {"arguments", "{}"}}}};
    Json more = {{"id", "a"}, {"index", 0}, {"type", nullptr},
                 {"function", {{"name", "tem"}, {"arguments", "42}"}}}};
    const std::string wire =
        event({{"reasoning_content", "part"}, {"tool_calls", Json::array({a, b})}})
        + event({{"reasoning_content", "2"}, {"tool_calls", Json::array({more})}}, "tool_calls")
        + done;
    ai::OnText invisible = [](const std::string&) { assert(false); };
    ai::Stream stream(invisible);
    std::atomic_bool cancel{false};
    for (char c : wire) assert(stream.feed({&c, 1}, cancel));
    const auto result = stream.finish(false);
    const auto& list = result.at("tool_calls");
    assert(list.size() == 2 && list.at(0).at("id") == "call_a" && list.at(1).at("id") == "call_b");
    assert(list.at(0).at("function").at("name") == "system");
    assert(list.at(0).at("function").at("arguments") == "{\"x\":42}");
    assert(result.at("reasoning_content") == "part2" && result.at("content").is_null());
    rejected(event({{"tool_calls", Json::array({a})}}, "tool_calls") + done, "args_json");
    rejected(event({{"tool_calls", Json::array({b})}}, "tool_calls") + done, "tool_id");
    b["index"] = 0;
    Json duplicate = b;
    duplicate["index"] = 1;
    rejected(event({{"tool_calls", Json::array({b, duplicate})}}, "tool_calls") + done, "tool_id");
    for (auto index : Json::parse(R"([-1,1.5,8,4294967296,null,true,{},[],"bad"])")) {
        b["index"] = index;
        rejected(event({{"tool_calls", Json::array({b})}}, "tool_calls") + done,
                 index.is_number_unsigned() ? "tool_count" : "tool_meta");
    }
}

void argumentBudgets() {
    // Split a single UTF-8 argument object across two tool deltas.
    auto call = [](unsigned index, size_t size) {
        const std::string prefix = "{\"q\":\"测";
        const std::string rest = std::string(size - prefix.size() - 2, 'x') + "\"}";
        Json start = {{"id", "c" + std::to_string(index)}, {"index", index}, {"type", "function"},
                      {"function", {{"name", "example_query"}, {"arguments", prefix}}}};
        Json more = {{"index", index}, {"function", {{"arguments", rest}}}};
        return event({{"tool_calls", Json::array({start})}})
             + event({{"tool_calls", Json::array({more})}});
    };
    const auto end = event(Json::object(), "tool_calls") + done;
    const auto first = call(0, 32768);
    const auto full = first + call(1, 32768);
    auto result = decode(full + end);
    assert(result.error.empty() && result.detail.empty());
    assert(result.message.at("tool_calls").size() == 2);
    for (const auto& item : result.message.at("tool_calls"))
        assert(item.at("function").at("arguments").get_ref<const std::string&>().size() == 32768);
    rejected(call(0, 32769) + end, "args_limit");
    rejected(first + call(1, 32757) + call(2, 12) + end, "batch_limit");
}

void invalid() {
    {
        std::atomic_bool cancel{false};
        std::string seen;
        ai::OnText capture=[&](const std::string& s){seen+=s;};
        ai::Stream bad(capture);
        assert(bad.feed(event({{"content","ok <｜"}}),cancel));
        assert(!bad.feed(event({{"content","｜DSML｜｜ calls>"}}),cancel));
        assert(seen=="ok ");
        assert(!bad.feed(done, cancel));
        ai::Result failure{{}, "protocol", 200};
        bad.complete(failure, false);
        assert(failure.detail == "tool_markup" && failure.message.is_null());
        ai::Stream normal(capture);
        assert(normal.feed(event({{"content","2 <"}})+event({{"content"," 3"}},"stop")+done,cancel));
        assert(normal.finish(false).at("content")=="2 < 3"&&seen=="ok 2 < 3");
    }
    rejected(done, "missing_finish");
    rejected(event({{"role","assistant"}}, "stop"), "missing_done");
    rejected("data: {\"choices\":false}\n\n" + done, "event_format");
    rejected("data: {\"choices\":[{\"delta\":{\"content\":\"\xff\"}}]}\n\n" + done, "event_json");
    rejected("data: " + std::string(10000, '[') + "\n\n" + done, "event_json");
    rejected("data: " + std::string(65536, 'x'), "event_limit");
    rejected("data: {\"error\":{\"message\":\"private\"}}\n\n", "provider_error");
    rejected(event({{"content", "cut"}}, "stop"), "missing_done");
    rejected(event({{"content", "cut"}}, "length") + done, "finish_length");
    rejected(event({{"content", "text"}}, "private") + done, "finish_reason");
    rejected(event({{"content", "\x1b[2J"}}, "stop") + done, "content_invalid");
    rejected(event({{"content", false}}, "stop") + done, "event_format");
    rejected(event({{"content", ""}}, "stop") + done, "empty_content");
    rejected(event({{"content", " \t\n "}}, "stop") + done, "empty_content");
    rejected(event({{"content", "[]"}}, "stop") + done, "output_json", true);
    rejected(event({{"content", "missing finish"}}) + done, "missing_finish");
    rejected(event({{"content", "extra"}}, "stop") + done + done, "extra_event");
    const auto part = std::string(32769, 'x');
    const auto text = event({{"content", part}});
    const auto reasoning = event({{"reasoning_content", part}});
    rejected(text + text, "content_limit");
    rejected(reasoning + reasoning, "reasoning_limit");
}

void config() {
    for (auto s : {"https://api.deepseek.com", "https://example.org/v1/",
                   "https://10.0.2.2:9443", "https://[::1]:443/openai/v1"})
        assert(ai::validEndpoint(s));
    for (auto s : {"http://example.org", "https:///v1", "https://user@a", "https://a:0",
                   "https://a:65536", "https://a/../b", "https://a/%0a", "https://a/b?token=x",
                   "https://a/#", "https://a\n", "https://a//v1", "https://0x7f000001",
                   "https://127.1", "https://a\\@b", "https://[::1", "https://a..b"})
        assert(!ai::validEndpoint(s));
    assert(ai::validModel("vendor/model-r1:free"));
    assert(!ai::validModel("") && !ai::validModel("m\n") && !ai::validModel("bad model"));

    ai::Config cfg;
    ai::Request req;
    std::atomic_bool cancel{true};
    ai::CloudAPIBackend backend;
    assert(ai::probe(cfg, cancel).error == "cancelled");
    assert(backend.generate(cfg, req, {}, cancel).error == "cancelled");
    cancel.store(false);
    assert(backend.generate(cfg, req, {}, cancel).error == "invalid_request");
    req.messages.push_back({{"role", "user"}, {"content", "\xff"}});
    assert(backend.generate(cfg, req, {}, cancel).error == "invalid_request");
    req.messages.at(0)["content"] = "test";
    assert(backend.generate(cfg, req, {}, cancel).error == "invalid_config");
    cfg.key = "\r\n";
    assert(backend.generate(cfg, req, {}, cancel).error == "invalid_config");
}

} // namespace

int main() {
    wireBudgets();
    config();
    fragments();
    tools();
    argumentBudgets();
    dropTerminalMarker();
    receiptPolicy();
    drawingRecovery();
    invalid();
    std::puts("Inference: config, cancellation, SSE fragments, tool budgets, diagnostics and [DONE] loss passed.");
}
