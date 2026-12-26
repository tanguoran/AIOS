// Compile this translation unit alone to exercise the private SSE decoder offline.
#include "../src/inference.cpp"
#include "../src/context_engine.hpp"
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
    bad["function"]["name"]="canvas_inspect";
    const auto inspect=event({{"tool_calls",Json::array({bad})}},"tool_calls");
    assert(decode(inspect+done).malformedInspection&&!decode(inspect+done).malformedCanvas);
    assert(!decode(inspect).malformedInspection);
    assert(!decode(event({{"tool_calls",Json::array({bad,other})}},"tool_calls")+done).malformedInspection);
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

void thinkingPayload() {
    ai::Config cfg;
    ai::Request req;
    req.messages.push_back({{"role", "user"}, {"content", "test"}});
    req.testDropDone = true;
    const Json enabled = {{"type", "enabled"}};
    for (const auto* model : {"deepseek-flash", "deepseek-v4-pro"}) {
        cfg.model = model;
        for (const auto* suffix : {"", "/", "/v1", "/v1/"}) {
            cfg.endpoint = std::string("https://api.deepseek.com") + suffix;
            assert(ai::deepSeekThinking(cfg));
            for (bool json : {false, true}) {
                req.jsonMode = json;
                const auto body = ai::payloadFor(cfg, req);
                assert(body.at("model") == model && body.at("stream") == true);
                assert(body.at("thinking") == enabled && body.at("reasoning_effort") == "high");
                assert(body.at("messages") == req.messages && !body.contains("tools"));
                assert(body.contains("response_format") == json && !body.contains("testDropDone"));
                if (json) assert(body.at("response_format").at("type") == "json_object");
            }
        }
    }
    req.jsonMode = false;
    auto generic = [&] {
        assert(!ai::deepSeekThinking(cfg));
        const Json expected = {{"model", cfg.model}, {"messages", req.messages}, {"stream", true}};
        assert(ai::payloadFor(cfg, req) == expected);
    };
    for (const auto* base : {"https://10.0.2.2:9443", "https://api.deepseek.com.example.org",
                             "https://example.org/v1", "https://api.deepseek.com/custom",
                             "https://api.deepseek.com:9443", "http://api.deepseek.com"}) {
        cfg.endpoint = base;
        generic();
    }
    cfg.endpoint = "https://api.deepseek.com";
    for (const auto* model : {"deepseek-chat", "deepseek-flash-other", "vendor/deepseek-flash"}) {
        cfg.model = model;
        generic();
    }
}

void thinkingToolTurns() {
    ai::Config cfg;
    ai::Request req;
    ai::ContextEngine context;
    assert(context.begin("test", 1, 1));
    req.messages.push_back({{"role", "system"}, {"content", "test rule"}});
    req.messages.push_back({{"role", "user"}, {"content", "test"}});
    req.tools.push_back({{"type", "function"}, {"function", {{"name", "canvas_inspect"}}}});
    assert(context.allowMessages(req.messages, 2));
    std::atomic_bool cancel{false};
    std::string visible;
    ai::OnText show = [&](const auto& text) { visible += text; };
    auto receive = [&](const std::string& wire) {
        ai::Stream stream(show);
        for (char c : wire) assert(stream.feed({&c, 1}, cancel));
        ai::Result result;
        stream.complete(result, false);
        assert(result.error.empty() && result.detail.empty());
        return result.message;
    };
    for (const auto* id : {"first", "second"}) {
        const Json call = {{"index", 0}, {"id", id}, {"type", "function"},
                           {"function", {{"name", "canvas_inspect"}, {"arguments", "{}"}}}};
        auto message = receive(event({{"reasoning_content", "private-"}})
            + event({{"reasoning_content", id}, {"tool_calls", Json::array({call})}}, "tool_calls") + done);
        assert(visible.empty());
        req.messages.push_back(message);
        req.messages.push_back({{"role", "tool"}, {"tool_call_id", id}, {"content", "{}"}});
        assert(context.allowMessages(req.messages, 3));
        auto body = ai::payloadFor(cfg, req);
        assert(body.at("tools") == req.tools && body.at("reasoning_effort") == "high");
        assert(body.at("messages") == req.messages);
        assert(body.at("messages").at(2).at("reasoning_content") == "private-first");
        assert(body.at("messages").at(req.messages.size()-2).at("reasoning_content") ==
               std::string("private-") + id);
    }
    auto answer = receive(event({{"reasoning_content", "private-final"}})
        + event({{"content", "Done."}}, "stop") + done);
    assert(!answer.contains("reasoning_content") && answer.at("content") == visible && visible == "Done.");
    context.finish(4);
    assert(context.begin("test", 2, 5));
    assert(context.history(6).empty() && !context.allowMessages(req.messages, 6));
    req.messages.erase(req.messages.begin()+2, req.messages.end());
    assert(context.allowMessages(req.messages, 6));
    assert(ai::payloadFor(cfg, req).dump().find("private-") == std::string::npos);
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

void revisionBudget() {
    ai::TurnRecovery r;
    Json malformed={{"error","invalid_request"}};
    Json size={{"error","quality_check"},{"issue","size_limit"}};
    for(unsigned attempt=1;attempt<=ai::maxCanvasAttempts;++attempt){
        r.receipt("canvas_apply","rejected");
        assert(r.mayRevise(attempt%2?malformed:size)==(attempt<ai::maxCanvasAttempts));
        for(auto code:{"protected","approval_required","stale_scene","interaction_changed","cancelled"})
            assert(!r.mayRevise({{"error",code}}));
    }
    assert(r.firstApply=="rejected"&&r.applies==4&&!r.commits);
    r={};
    r.receipt("canvas_apply","committed");
    r.receipt("canvas_apply","rejected");
    assert(r.firstApply=="committed"&&!r.mayRevise(size));
    r={};
    r.receipt("canvas_apply","suppressed");
    assert(!r.mayRevise(size));
    r.resumed=true;
    r.receipt("canvas_apply","rejected");
    assert(!r.mayRevise(size));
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
    thinkingPayload();
    thinkingToolTurns();
    tools();
    argumentBudgets();
    dropTerminalMarker();
    receiptPolicy();
    revisionBudget();
    drawingRecovery();
    invalid();
    std::puts("Inference: config, cancellation, SSE fragments, tool budgets, diagnostics and [DONE] loss passed.");
}
