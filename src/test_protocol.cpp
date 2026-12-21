#include "protocol.hpp"

#include <climits>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace {
using namespace cp;

void check(bool ok, const char* expression, int line) {
    if (!ok) {
        std::fprintf(stderr, "Canvas protocol check failed at line %d: %s\n", line, expression);
        std::exit(1);
    }
}
#define CHECK(expr) check((expr), #expr, __LINE__)

Node make(string name, string type, Box box = {}) {
    Node n;
    n.name = std::move(name);
    n.type = std::move(type);
    n.box = box;
    return n;
}

Op operation(string kind, Id target = 0, Node payload = {}) {
    Op op;
    op.kind = std::move(kind);
    op.target = target;
    op.node = std::move(payload);
    return op;
}

Op create(Node tree, Id parent = 0) { return operation("create", parent, std::move(tree)); }

Op patch(Id target, string text) {
    auto op = operation("patch", target);
    op.node.text = std::move(text);
    op.fields = {"text"};
    return op;
}

struct Client {
    Runtime runtime;
    Id next = 1, turn = 1;
    explicit Client(Catalog options = {}) : runtime(std::move(options)) {}

    Request request(std::vector<Op> operations) {
        Request req;
        req.request = next++;
        req.base = runtime.inspect().revision;
        req.viewport = runtime.discover().viewport;
        req.ops = std::move(operations);
        req.turn = turn;
        return req;
    }

    Receipt apply(std::vector<Op> operations) { return runtime.apply(request(std::move(operations))); }

    void reject(std::vector<Op> operations, const string& error) {
        auto rev = runtime.inspect().revision;
        auto result = apply(std::move(operations));
        CHECK(result.status == "rejected" && result.error == error);
        CHECK(result.created.empty() && runtime.inspect().revision == rev);
    }
};

Catalog catalog() {
    Catalog allow;
    allow.styles = {"muted", "accent"};
    allow.data = {"time.jst", "alarm.workday"};
    allow.actions = {"alarm", "settings"};
    return allow;
}

Node clockCard() {
    auto card = make("card", "column", {121, 3, 36, 20});
    card.pad = 2;
    card.gap = 1;
    auto city = make("city", "text", {0, 0, -1, 3});
    city.text = u8"\u4e1c\u4eac JST";
    auto time = make("time", "text", {0, 0, -1, 6});
    time.data = "time.jst";
    auto actions = make("actions", "row", {0, 0, -1, 5});
    actions.gap = 2;
    auto alarm = make("alarm", "switch", {0, 0, 20, -1});
    alarm.data = "alarm.workday";
    alarm.action = "alarm";
    auto settings = make("settings", "button", {0, 0, 10, -1});
    settings.action = "settings";
    actions.children = {alarm, settings};
    card.children = {city, time, actions};
    return card;
}

void clockAndRetry() {
    auto c = Client(catalog());
    auto& rt = c.runtime;
    const auto& caps = rt.discover();
    CHECK(caps.version == "0.1" && caps.types.size() == 10 && caps.ops.size() == 7);
    CHECK(caps.area.w == 160 && caps.area.h == 100 && caps.maxNodes == 512);
    CHECK(rt.inspect().root.id == 0 && rt.inspect().revision == 0);
    auto req = c.request({create(clockCard())});
    auto first = rt.apply(req);
    CHECK(first.status == "committed" && first.revision == 1 && first.created.size() == 6);
    const Id card = first.created.at("card");
    const Id alarm = first.created.at("alarm");
    const auto snap = rt.inspect();
    CHECK(snap.get(card) == snap.find("card"));
    auto setting = snap.find("settings")->bounds;
    CHECK(setting.x == 145 && setting.y == 16 && setting.w == 10 && setting.h == 5);
    CHECK(snap.get(alarm)->bounds.y == setting.y);
    auto small = project(snap.get(card)->bounds, 8);
    auto large = project(snap.get(card)->bounds, 16);
    CHECK(small.x == 968 && small.y == 24 && small.w == 288 && small.h == 160);
    CHECK(large.x == 1936 && large.y == 48 && large.w == 576 && large.h == 320);
    auto movement = operation("move", card);
    movement.node.box = {36, 20, 0, 0};
    CHECK(c.apply({movement}).revision == 2);
    CHECK(rt.inspect().get(card)->bounds.x == 36);
    CHECK(snap.get(card)->bounds.x == 121);
    auto hide = operation("patch", alarm);
    hide.fields = {"visible"};
    hide.node.visible = false;
    auto change = c.request({hide, operation("unbind", alarm)});
    change.base = 1;
    CHECK(rt.apply(change).error == "stale_scene");
    change = c.request({hide, operation("unbind", alarm)});
    CHECK(rt.apply(change).revision == 3);
    auto current = rt.inspect();
    CHECK(!current.get(alarm)->visible && current.get(alarm)->bounds.w == 0);
    CHECK(current.get(alarm)->action.empty() && current.get(alarm)->data.empty());
    CHECK(current.get(card)->bounds.x == 36);
    auto retry = rt.apply(change);
    CHECK(retry.replay && retry.status == "committed" && retry.revision == 3);
    change.ops[0].node.visible = true;
    CHECK(rt.apply(change).error == "id_conflict");
    auto original = rt.apply(req);
    CHECK(original.replay && original.revision == 1 && original.created == first.created);
    CHECK(rt.inspect().revision == 3 && !rt.inspect().get(alarm)->visible);
    CHECK(c.apply({hide}).status == "unchanged");
    auto bind = operation("bind", alarm);
    bind.node.action = "alarm";
    bind.node.data = "alarm.workday";
    CHECK(c.apply({bind}).status == "committed");
    CHECK(rt.inspect().get(alarm)->data == "alarm.workday");
    auto remove = c.request({operation("remove", card)});
    CHECK(rt.apply(remove).status == "committed");
    CHECK(!rt.inspect().get(card) && !rt.inspect().get(alarm));
    CHECK(c.apply({create(clockCard())}).created.at("card") > alarm);
    c.reject({operation("remove", alarm)}, "stale_ref");
    for (int i = 0; i < 33; ++i) c.apply({operation("clear")});
    CHECK(rt.apply(remove).error == "expired");
}

void invalidAndAtomic() {
    Client c(catalog());
    auto& rt = c.runtime;
    auto first = c.apply({create(clockCard())});
    auto card = first.created.at("card"), actions = first.created.at("actions");
    auto loop = operation("move", card);
    loop.parent = actions;
    auto failed = c.apply({create(make("new", "button")), loop});
    CHECK(failed.error == "invalid_tree" && failed.failedOp == 1 && failed.created.empty());
    CHECK(rt.inspect().revision == 1 && !rt.inspect().find("new"));
    c.reject({create(make("card", "text"))}, "invalid_tree");
    c.reject({create(make("new", "text"), first.created.at("alarm"))}, "invalid_tree");
    c.reject({operation("remove", 0)}, "invalid_tree");
    c.reject({operation("clear"), create(make("new", "button"))}, "invalid_request");
    c.reject({operation("execute", card)}, "unsupported_feature");
    c.reject({create(make("evil", "shell"))}, "unsupported_feature");
    c.reject({}, "invalid_request");
    auto malicious = make("malicious", "button");
    malicious.action = "system.poweroff";
    c.reject({patch(card, "changed"), create(malicious)}, "denied");
    CHECK(rt.inspect().get(card)->text.empty());
    malicious.action.clear();
    malicious.data = "/etc/passwd";
    c.reject({create(malicious)}, "denied");
    malicious.data.clear();
    malicious.style = "trusted";
    c.reject({create(malicious)}, "unsupported_feature");
    malicious.style.clear();
    malicious.pinned = true;
    c.reject({create(malicious)}, "denied");
    malicious.pinned = false;
    malicious.id = 1111;
    c.reject({create(malicious)}, "denied");
    c.reject({patch(card, "click\x1b[m")}, "invalid_request");
    c.reject({patch(card, "\xf0\x80\x80")}, "invalid_request");
    auto forged = patch(card, "abc");
    forged.fields = {"pinned"};
    c.reject({forged}, "invalid_request");
    auto request = c.request({operation("clear")});
    request.version = "1.0";
    CHECK(rt.apply(request).error == "unsupported_version");
    request = c.request({operation("clear")});
    request.request = 0;
    CHECK(rt.apply(request).error == "invalid_request");
    CHECK(rt.inspect().revision == 1);
}

void layoutAndLimits() {
    const auto left = project({0, 0, 1, 2}, 8.5);
    const auto right = project({1, 0, 1, 2}, 8.5);
    CHECK(left.w == 9 && right.x == 9 && right.w == 8);
    CHECK(!left.contains(9, 0) && right.contains(9, 0));
    CHECK(project({-1, 0, 1, 1}, 8.5).x == -8);
    CHECK(project({INT_MAX, INT_MIN, INT_MAX, 2}, 1e90).w == 0);
    auto row = make("row", "row", {0, 0, -1, 5});
    row.gap = 1;
    row.children = {make("a", "text", {0, 0, -1, -1}), make("b", "text", {0, 0, -1, -1})};
    Client c;
    auto& rt = c.runtime;
    CHECK(c.apply({create(row)}).status == "committed");
    auto snap = rt.inspect();
    CHECK(snap.find("a")->bounds.w == 80 && snap.find("b")->bounds.w == 79);
    CHECK(snap.find("b")->bounds.x == 81 && snap.find("b")->bounds.h == 5);
    auto stale = c.request({operation("clear")});
    CHECK(rt.resize({5, 7, 100, 90}));
    CHECK(rt.discover().viewport == 2 && rt.inspect().revision == 1);
    CHECK(rt.inspect().find("b")->bounds.x == 56);
    CHECK(rt.apply(stale).error == "stale_viewport");
    CHECK(!rt.resize({0, 0, 2, 2}) && rt.inspect().viewport == 2);
    c.reject({create(make("outside", "window", {96, 0, 5, 50}))}, "layout_unsatisfied");
    c.reject({create(make("tiny", "switch", {0, 0, 2, 1}))}, "layout_unsatisfied");
    c.reject({create(make("overflow", "window", {INT_MAX, INT_MIN, 0, 0}))}, "invalid_request");
    c.reject({patch(snap.find("a")->id, string(65536, 'A'))}, "limit_exceeded");
    c.reject(std::vector<Op>(65, operation("clear")), "limit_exceeded");
    auto many = make("many", "group");
    many.children.resize(512, make("", "text"));
    c.reject({create(many)}, "limit_exceeded");
    auto deep = make("", "group");
    for (int i = 0; i < 16; ++i) {
        Node parent = make("", "group");
        parent.children.push_back(std::move(deep));
        deep = std::move(parent);
    }
    c.reject({create(deep)}, "limit_exceeded");
    Catalog tiny;
    tiny.maxNodes = 3;
    Client small(tiny);
    CHECK(small.apply({create(row)}).status == "committed");
    small.reject({create(make("extra", "text"))}, "limit_exceeded");
}

void policyAndCapture() {
    Client c(catalog());
    auto& rt = c.runtime;
    auto req = c.request({create(clockCard())});
    req.assist = true;
    rt.suppress(true);
    CHECK(rt.apply(req).status == "suppressed");
    rt.suppress(false);
    CHECK(rt.apply(req).replay && rt.inspect().revision == 0);
    auto deadline = c.request({create(clockCard())});
    deadline.deadline = 25;
    CHECK(rt.apply(deadline, 25).error == "expired");
    auto stopped = c.request({create(clockCard())});
    rt.turn(++c.turn);
    rt.turn(1);
    CHECK(rt.apply(stopped).error == "cancelled");
    CHECK(rt.apply(req).error == "cancelled");
    auto first = c.apply({create(clockCard()), create(make("notes", "window", {5, 15, 50, 60}))});
    auto card = first.created.at("card"), alarm = first.created.at("alarm");
    auto notes = first.created.at("notes");
    auto blocked = c.request({create(make("overlay", "window", {4, 10, 20, 20}))});
    blocked.assist = true;
    auto result = rt.apply(blocked);
    CHECK(result.status == "suppressed" && result.created.empty() && !rt.inspect().find("overlay"));
    auto adjacent = c.request({create(make("safe", "text", {55, 15, 30, 5}))});
    adjacent.assist = true;
    CHECK(rt.apply(adjacent).status == "committed");
    rt.busy(alarm);
    c.reject({operation("move", card)}, "busy");
    c.reject({operation("remove", card)}, "busy");
    c.reject({patch(alarm, "later")}, "busy");
    c.reject({operation("clear")}, "busy");
    CHECK(!rt.pin(card, true) && !rt.resize({0, 0, 160, 99}));
    CHECK(c.apply({patch(notes, "description")}).status == "committed");
    rt.busy(0);
    CHECK(c.apply({operation("move", card)}).status == "committed");
    CHECK(rt.inspect().root.children.back().id == card);
    CHECK(rt.pin(card, true) && !rt.pin(alarm, true));
    auto pinned = rt.inspect();
    CHECK(rt.pin(card, true) && rt.inspect().revision == pinned.revision);
    c.reject({operation("move", card)}, "denied");
    c.reject({operation("remove", card)}, "denied");
    c.reject({operation("move", alarm)}, "denied");
    auto hide = operation("patch", card);
    hide.fields = {"visible"};
    hide.node.visible = false;
    c.reject({hide}, "denied");
    CHECK(c.apply({patch(alarm, "new label")}).status == "committed");
    CHECK(c.apply({operation("clear")}).status == "committed");
    auto after = rt.inspect();
    CHECK(after.get(card)->pinned && after.get(alarm) && !after.get(notes));
    CHECK(rt.pin(card, false));
    CHECK(c.apply({operation("clear")}).status == "committed");
    CHECK(rt.inspect().root.children.empty());
}

void structureAndFingerprint() {
    auto c = Client(catalog());
    auto& rt = c.runtime;
    auto panel = make("panel", "window", {16, 20, 40, 20});
    auto add = c.apply({create(make("label", "text")), create(panel)});
    const auto label = add.created.at("label"), window = add.created.at("panel");
    auto move = operation("move", label);
    move.parent = window;
    move.node.box.x = 1;
    move.node.box.y = 3;
    CHECK(c.apply({move}).status == "committed");
    CHECK(rt.inspect().root.children.size() == 1);
    CHECK(rt.inspect().get(label)->bounds.x == 17 && rt.inspect().get(label)->bounds.y == 23);
    auto edit = patch(label, "Hello");
    edit.node.style = "muted";
    edit.fields.push_back("style");
    auto req = c.request({edit});
    req.purpose = "a,b";
    req.fallback = "c";
    CHECK(rt.apply(req).status == "committed");
    std::swap(req.ops[0].fields[0], req.ops[0].fields[1]);
    CHECK(rt.apply(req).replay);
    req.purpose = "a";
    req.fallback = "b,c";
    CHECK(rt.apply(req).error == "id_conflict");
    auto before = rt.inspect();
    auto invalidLayout = operation("patch", window);
    invalidLayout.fields = {"w"};
    invalidLayout.node.box.w = 2;
    c.reject({patch(label, "too long"), invalidLayout}, "layout_unsatisfied");
    CHECK(rt.inspect().get(label)->text == before.get(label)->text);
    auto removeParent = c.apply({create(make("temporary", "rule"), window), operation("remove", window)});
    CHECK(removeParent.status == "committed" && removeParent.created.empty());
    CHECK(!rt.inspect().get(label));
    auto overdue = c.request({create(panel)});
    overdue.deadline = 1;
    CHECK(rt.apply(overdue).error == "expired");
    auto tooBig = c.request({create(panel)});
    tooBig.purpose.assign(65537, 'x');
    CHECK(rt.apply(tooBig).error == "limit_exceeded");
    tooBig.purpose = "";
    CHECK(rt.apply(tooBig).error == "expired");
}
} // namespace

int main() {
    clockAndRetry();
    invalidAndAtomic();
    layoutAndLimits();
    policyAndCapture();
    structureAndFingerprint();
    std::puts("Canvas Protocol 0.1: layout, transactions, replay and local policy passed.");
}
