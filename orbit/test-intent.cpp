#include "controls.hpp"
#include "intent.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>

namespace {
using orbit::WebIntent;
using std::string;

// Host parser fixtures only. Never send these declarations to a guest or model.
const string freeUI = R"({"version":"0.3","width":100,"height":60,"nodes":[
    {"type":"text_input","bind":"tabA.address","x":1,"y":1,"w":28,"h":6},
    {"type":"button","bind":"tabA.back","x":1,"y":9,"w":12,"h":6},
    {"type":"button","bind":"tabA.go","x":17,"y":9,"w":12,"h":6},
    {"type":"surface","bind":"tabA.page","x":30,"y":0,"w":70,"h":60}]})";
const string oldToolbar = R"({"tab":"tabA","layout":"left","controls":[
    {"type":"text_input","id":"address","submit":"Web.Navigate"},
    {"type":"button","action":"Web.Back"},
    {"type":"button","action":"Web.Navigate","source":"address"},
    {"type":"surface","source":"Web.PageView"}]})";
const string prefabUI = R"({"tab":"tabA","ref":"app/orbit/NavigationBar@1.0.0","variant":"compact"})";
const string alias = R"("targetA")";

string envelope(const string& ui, const string& open) {
    return R"({"ui":)" + ui + R"(,"open":)" + open + "}";
}

void reject(const WebIntent& request, const string& bytes, bool bound = true) {
    WebIntent::Plan result{"stale", "https://example.org/"};
    assert(!request.validate(bytes, bound, result).empty());
    assert(result.ui.empty() && result.url.empty());
}

void checkUI(const WebIntent& request, char mode, const string& ui, bool allowed) {
    WebIntent::Plan plan;
    assert(request.validate(envelope(ui, alias), false, plan).empty());
    orbit::Controls controls;
    string error;
    // The envelope has no knowledge of the selected capability catalog.
    // Neither UI nor navigation is actionable before this second check.
    assert(orbit::compileControls(mode, plan.ui, controls, error) == allowed);
    assert(error.empty() == allowed);
    if (allowed) {
        assert(plan.url == request.address);
        const auto items=controls.plan.project(orbit::catalog(),700,480,{"idle"});
        const auto surface=std::find_if(items.begin(),items.end(),[](const auto& item) {
            return item.id=="tabA.page";
        });
        assert(surface!=items.end());
        if (mode == 'A') assert(controls.custom && surface->box.x==210 && surface->box.w==490);
        if (mode == 'B') assert(controls.prefab && surface->box.y==48 && surface->box.h==432);
    }
}

void explicitSite() {
    WebIntent request;
    string question = "请打开 HTTPS://EXAMPLE.ORG/Read/FAQ?topic=Memory#Page，在左侧放工具栏";
    assert(request.prepare(question).empty());
    assert(request.target == WebIntent::Literal);
    assert(request.address == "https://example.org/Read/FAQ?topic=Memory#Page");
    assert(question == "请打开 targetA，在左侧放工具栏");
    for (char mode : {'A','B'}) {
        auto prompt = request.contract(mode, false);
        assert(prompt.find("targetA") != string::npos);
        assert(prompt.find("example.org") == string::npos && prompt.find("Memory") == string::npos);
    }
    checkUI(request, 'A', freeUI, true);
    checkUI(request, 'B', prefabUI, true);
    checkUI(request, 'A', prefabUI, false);
    checkUI(request, 'B', freeUI, false);
    checkUI(request, 'A', oldToolbar, false);
    checkUI(request, 'B', oldToolbar, false);
    checkUI(request, 'B', prefabUI.substr(0, prefabUI.size()-1) + R"(,"events":{}})", false);
    checkUI(request, 'B', prefabUI.substr(0, prefabUI.size()-1) + R"(,"url":"https://example.org/"})", false);
    auto privateSource = freeUI;
    const string field = R"("bind":"tabA.address")";
    privateSource.replace(privateSource.find(field), field.size(), R"("bind":"tabA.cookie")");
    checkUI(request, 'A', privateSource, false);
    const auto go=freeUI.find(R"("bind":"tabA.go")");
    auto overridden=freeUI;
    overridden.insert(go,R"("source":"cookie",)");
    checkUI(request, 'A', overridden, false);
    checkUI(request, 'A', freeUI.substr(0, freeUI.size()-1) + R"(,"script":"run"})", false);

    for (auto bad : {R"("targetB")", R"("targetA/path")", R"("https://example.org/")",
                     "\"javascript:alert(1)\"", R"({"ref":"targetA"})", "true", "42"})
        reject(request, envelope(freeUI, bad));
    reject(request, envelope(R"("tabA")", alias));
    reject(request, envelope(freeUI, R"("targetA\u0000")"));
    reject(request, R"({"ui":null,"open":"targetA","open":null})");
    reject(request, R"({"ui":null,"open":null,"\u006fpen":"targetA"})");
    reject(request, R"({"ui":null,"open":"targetA","script":"run"})");
    reject(request, R"({"ui":{"tab":"tabA","tab":"tabA"},"open":"targetA"})");
    reject(request, R"({"ui":{"version":"0.3","nodes":[{"type":"button","type":"surface"}]},"open":"targetA"})",false);
    reject(request, envelope("null", alias) + "{}");
    reject(request, envelope("null", alias) + string(1, '\0'));
    reject(request, string(4097, ' '));
    WebIntent::Plan rejected;
    assert(request.validate(envelope("null",alias),false,rejected)=="missing_initial_ui");
    assert(rejected.ui.empty()&&rejected.url.empty());
    assert(request.validate(envelope("null","null"),false,rejected)=="no_plan");
    assert(request.validate(envelope("null",R"("targetB")"),false,rejected)=="unapproved_target");
    string layout="Use app/orbit/NavigationBar@1.0.0 or tabA.address with tabA.go.";
    auto original=layout;
    assert(request.prepare(layout,true,'A').empty()&&layout==original&&request.address.empty());
    layout="Use app/orbit/Page@1.0.0 with https://example.org/hidden";
    assert(request.prepare(layout,true,'B').empty()&&layout=="Use app/orbit/Page@1.0.0 with targetA");
    layout="tabA.address";
    assert(request.prepare(layout,true,'B').empty()&&layout=="targetA");
    layout="tabA.address/private";
    assert(request.prepare(layout,true,'A').empty()&&layout=="targetA");
    layout="app/orbit/Page@1.0.0/unlisted";
    assert(!request.prepare(layout,true,'A').empty());
}

void firstCustomBinding() {
    // Enough style objects to exceed the old toolbar-only envelope budget.
    const string ui=R"({"version":"0.3","width":100,"height":60,"nodes":[
        {"type":"panel","x":0,"y":0,"w":100,"h":60,"style":{"tone":"ink"}},
        {"type":"text_input","bind":"tabA.address","x":10,"y":0,"w":70,"h":6,"style":{"shape":"round"}},
        {"type":"button","bind":"tabA.go","x":81,"y":0,"w":18,"h":6,"style":{"display":"label"}},
        {"type":"button","bind":"tabA.back","x":0,"y":0,"w":8,"h":6,"style":{"tone":"blue"}},
        {"type":"surface","bind":"tabA.page","x":0,"y":6,"w":100,"h":54}
    ]})";
    const string prefab=R"({"version":"0.3","ref":"app/orbit/NavigationBar@1.0.0","variant":"normal"})";
    string question="Open example.org/read?private=1";
    WebIntent request;
    assert(request.prepare(question).empty() && question=="Open targetA");
    for (const auto& declaration : {ui,prefab}) {
        WebIntent::Plan result;
        assert(request.validate(envelope(declaration,alias),false,result).empty());
        assert(result.url==request.address && result.ui.find("private")==string::npos);
        orbit::Controls plan;
        string error;
        assert(orbit::compileControls('A',result.ui,plan,error));
        assert(plan.custom==(declaration==ui) && plan.prefab==(declaration==prefab));
        assert(orbit::compileControls('B',result.ui,plan,error)==(declaration==prefab));
        assert(!orbit::compileControls('S',result.ui,plan,error));
        reject(request,envelope(declaration,alias));  // Already bound.
        reject(request,envelope(declaration,R"("example.org")"),false);
    }
    // Duplicate keys must be refused before the nested object is serialized.
    auto duplicate=ui;
    duplicate.insert(duplicate.find("\"tone\""),R"("\u0074one":"blue",)");
    reject(request,envelope(duplicate,alias),false);
}

void navigationOnly() {
    WebIntent request;
    WebIntent::Plan plan;
    string question = "Visit Example.ORG.";
    assert(request.prepare(question).empty());
    assert(request.target == WebIntent::Literal);
    assert(question == "Visit targetA.");
    assert(request.bindHostname("") && !request.bindHostname("example.org"));
    assert(request.validate(envelope("null", alias), true, plan).empty());
    assert(plan.ui.empty() && plan.url == "https://example.org/");
    reject(request, envelope(freeUI, alias));
    reject(request, envelope(prefabUI, alias));
    reject(request, envelope("null", "null"));

    // The same public alias must resolve to the new turn's local address.
    question = "打开 www.kernel.org?view=All";
    assert(request.prepare(question).empty() && question == "打开 targetA");
    assert(request.validate(envelope("null", alias), true, plan).empty());
    assert(plan.ui.empty() && plan.url == "https://www.kernel.org/?view=All");

    question = "打开 Debian 官网";
    assert(request.prepare(question).empty());
    assert(request.target == WebIntent::Homepage && request.address.empty());
    reject(request, envelope("null", R"("WWW.DEBIAN.ORG")"));
    for (auto bad : {"", "https://www.debian.org", "www.debian.org/path", "www.debian.org?x=1",
                     "www.debian.org:443", "user@www.debian.org", "localhost", "192.168.1.1",
                     "router.local", "xn--test.org", "x.XN--test.org", "example.中国", "targetA",
                     "foo.bar.baz.www.debian.org"})
        assert(!request.bindHostname(bad));
    assert(request.bindHostname("WWW.DEBIAN.ORG"));
    assert(!request.bindHostname("example.org"));
    assert(request.contract('A', true).find("WWW.DEBIAN.ORG") != string::npos);
    assert(request.validate(envelope("null", R"("WWW.DEBIAN.ORG")"), true, plan).empty());
    assert(plan.ui.empty() && plan.url == "https://www.debian.org/");
    assert(request.validate(envelope(freeUI, "null"), false, plan).empty());
    assert(!plan.ui.empty() && plan.url.empty());
    for (auto bad : {R"("example.org")", R"("www.debian.org")", R"("debian.org")",
                     R"("https://www.debian.org")", R"("www.debian.org/path")",
                     R"("www.debian.org?x=1")", R"("www.debian.org:443")",
                     R"("192.168.1.1")", R"("router.local")", R"("xn--test.org")",
                     R"("foo.bar.baz.www.debian.org")", R"("targetA")"})
        reject(request, envelope("null", bad));
    assert(request.prepare(question).empty());
    reject(request, envelope("null", R"("WWW.DEBIAN.ORG")"));
    assert(request.prepare(question, false).empty());
    assert(request.bindHostname("") && !request.bindHostname("example.org"));
}

void discoveryOnly() {
    // The same per-turn capability is available for a question, a negation
    // and an imperative. Only the agent can ask the bridge to start a plan.
    for (bool publicWeb : {false, true}) {
        WebIntent request;
        for (string text : {"Where is Orbit?", "Is Orbit open on the whiteboard?",
                            "Can you see the browser?", "Where is the Orbit toolbar?",
                            "go back in Orbit", "浏览器还在白板上吗", "Orbit 的地址栏在哪儿？",
                            "不要打开浏览器", "How do I open Orbit?", "Open Orbit",
                            "Please launch the browser", "帮我打开浏览器", "我想用浏览器读网页",
                            "change the layout", "请帮我改一下布局。", "Move the toolbar to the right",
                            "Only change the whiteboard layout", "Don't change Orbit",
                            "请不要调整浏览器布局", "How to move the address bar?",
                            "Put the browser controls wherever they are easiest to reach",
                            "What is 3.14?", "3.14", "请解释 3.14 的含义", "Compare -3.14 and 0.25.",
                            "What changed in v0.0.6?", "The probability is 0.75%",
                            "Calculate (25+35)*1.08", "1.08*60-2.5", "0.5/1.25+3.4-0.2",
                            "请计算(2.5+7.5)*1.08的结果"}) {
            const string original = text;
            assert(request.prepare(text, publicWeb).empty() && text == original);
            assert(request.target == (publicWeb ? WebIntent::Homepage : WebIntent::None));
            assert(request.address.empty());
            reject(request, envelope("null", alias));
            if (!publicWeb) reject(request, envelope("null", R"("example.org")"));
        }
        for (string text : {"Is https://example.org/path?q=private in Orbit?",
                            "Why is example.org/path?q=private different?",
                            "不要打开 example.org/path?q=private，浏览器改成紧凑布局",
                            "Move the toolbar without opening example.org/path?q=private",
                            "example.org/path?q=private", "Compare 3.14 with example.org/path?q=private",
                            "Open https://example.org/path?q=private"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(text.find("targetA") != string::npos && text.find("example.org") == string::npos);
            assert(text.find("private") == string::npos);
            assert(request.target == (publicWeb ? WebIntent::Literal : WebIntent::None));
            if (publicWeb) assert(request.address == "https://example.org/path?q=private");
            else {
                assert(request.address.empty());
                reject(request, envelope("null", alias));
            }
            reject(request, envelope("null", R"("example.org")"));
        }
        string next = "What is on the whiteboard?";
        assert(request.prepare(next, publicWeb).empty() && request.address.empty());
        reject(request, envelope("null", alias));
    }
}

void sceneBinding() {
    WebIntent request;
    WebIntent::Plan plan;
    // The experimental 0.3 planner can configure an already-bound surface
    // without a destination. Daily A/B navigation cannot smuggle a relayout.
    const string scene = R"({"version":"0.3","nodes":[{"type":"surface","bind":"tabA.page","x":9,"y":9,"w":100,"h":60}]})";
    assert(request.contract('S', true).find("open MUST be null") != string::npos);
    assert(request.validate(envelope(scene, "null"), true, plan, true).empty());
    assert(!plan.ui.empty() && plan.url.empty());
    orbit::Controls controls;
    string error;
    assert(orbit::compileControls('S', plan.ui, controls, error));
    reject(request, envelope(scene, "null"));
    assert(!request.validate(envelope(scene, alias), true, plan, true).empty());
    string question = "Open example.org";
    assert(request.prepare(question).empty());
    assert(request.validate(envelope(scene, alias), true, plan, true).empty());
    assert(!plan.ui.empty() && plan.url == "https://example.org/");
    reject(request, envelope(scene, alias));
}

void toolbarEdits() {
    // A layout operation receives the raw UI object, never a navigation envelope.
    for (char mode : {'A', 'B'}) {
        const auto& ui = mode == 'A' ? freeUI : prefabUI;
        orbit::Controls plan;
        string error;
        assert(orbit::compileControls(mode, ui, plan, error));
        for (const auto& bad : {envelope(ui, "null"), envelope(ui, alias),
                                ui.substr(0, ui.size()-1) + R"(,"open":"targetA"})",
                                ui.substr(0, ui.size()-1) + R"(,"tab":"tabA"})"})
            assert(!orbit::compileControls(mode, bad, plan, error));
    }
}

void unsafeSites() {
    for (string text : {"打开 127.0.0.1", "打开 10.1.2.3", "打开 https://192.168.1.100/",
                        "在浏览器打开 localhost", "打开 localhost", "打开 localhost:8080",
                        "Open 127.0.0.1/2", "Open https://user@example.org/private",
                        "Open https://example.org/path,https://example.com/",
                        "访问 http://example.org/", "Open user@example.org",
                        "打开 https://example.org/中文?q=SECRET", "Open https://example.org/dir(a)?token=private",
                        "Open https://example.org:8443/", "Open https://user:pw@example.org/",
                        "打开 example.org 和 www.debian.org", "Visit file:///etc/hosts",
                        "Open javascript:alert(1)", "Open data:text/plain,test"}) {
        WebIntent request;
        assert(!request.prepare(text).empty());
        assert(request.target == WebIntent::None && request.address.empty());
        reject(request, envelope("null", alias));
    }
}
} // namespace

int main() {
    explicitSite();
    firstCustomBinding();
    navigationOnly();
    discoveryOnly();
    sceneBinding();
    toolbarEdits();
    unsafeSites();
    std::puts("PASS Orbit redaction, target isolation, A/B navigation and scene binding boundaries");
}
