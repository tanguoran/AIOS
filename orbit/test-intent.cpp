#include "controls.hpp"
#include "intent.hpp"
#include <cassert>
#include <cstdio>

namespace {
using orbit::WebIntent;
using std::string;

// Host parser fixtures only. Never send these declarations to a guest or model.
const string freeUI = R"({"tab":"tabA","layout":"left","controls":[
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
        if (mode == 'A') assert(controls.edge == orbit::Edge::Left);
        if (mode == 'B') assert(controls.compact);
    }
}

void explicitSite() {
    WebIntent request;
    string question = "请打开 HTTPS://EXAMPLE.ORG/Read/FAQ?topic=Memory#Page，在左侧放工具栏";
    assert(request.prepare(question).empty());
    assert(request.relevant && request.layout && request.target == WebIntent::Literal);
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
    checkUI(request, 'B', prefabUI.substr(0, prefabUI.size()-1) + R"(,"events":{}})", false);
    checkUI(request, 'B', prefabUI.substr(0, prefabUI.size()-1) + R"(,"url":"https://example.org/"})", false);
    auto privateSource = freeUI;
    const string field = R"("source":"address")";
    privateSource.replace(privateSource.find(field), field.size(), R"("source":"cookie")");
    checkUI(request, 'A', privateSource, false);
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
    reject(request, R"({"ui":{"controls":[{"type":"button","type":"surface"}]},"open":"targetA"})");
    reject(request, envelope("null", alias) + "{}");
    reject(request, envelope("null", alias) + string(1, '\0'));
    reject(request, string(4097, ' '));
    reject(request, envelope("null", alias), false);
}

void navigationOnly() {
    WebIntent request;
    WebIntent::Plan plan;
    string question = "Visit Example.ORG.";
    assert(request.prepare(question).empty());
    assert(request.relevant && !request.layout && request.target == WebIntent::Literal);
    assert(question == "Visit targetA.");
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
    assert(request.validate(envelope("null", R"("WWW.DEBIAN.ORG")"), true, plan).empty());
    assert(plan.ui.empty() && plan.url == "https://www.debian.org/");
    for (auto bad : {R"("https://www.debian.org")", R"("www.debian.org/path")",
                     R"("www.debian.org?x=1")", R"("www.debian.org:443")",
                     R"("192.168.1.1")", R"("router.local")", R"("xn--test.org")",
                     R"("foo.bar.baz.www.debian.org")", R"("targetA")"})
        reject(request, envelope("null", bad));
}

void layoutOnly() {
    WebIntent request;
    for (string text : {"只改工具栏，把地址栏放在底部", "不要打开 example.org，浏览器改成紧凑布局",
                        "浏览器工具栏放左侧，网址 example.org",
                        "Do not visit example.org. Move the toolbar to the left.",
                        "Keep the current page, layout only. Open example.org"}) {
        assert(request.prepare(text).empty());
        assert(request.relevant && request.layout && request.target == WebIntent::None);
        assert(request.address.empty() && text.find("example.org") == string::npos);
        reject(request, envelope(freeUI, alias));
        reject(request, envelope(prefabUI, R"("www.debian.org")"));
        WebIntent::Plan plan;
        for (const string* ui : {&freeUI, &prefabUI}) {
            assert(request.validate(envelope(*ui, "null"), true, plan).empty());
            assert(!plan.ui.empty() && plan.url.empty());
        }
    }
    string other = "What is the time?";
    assert(request.prepare(other).empty());
    assert(!request.relevant && !request.layout && request.target == WebIntent::None);
}

void browserQuestions() {
    for (bool publicWeb : {false, true}) {
        WebIntent request;
        for (string text : {"Where is Orbit?", "Is Orbit open on the whiteboard?",
                            "Can you see the browser?", "Where is the Orbit toolbar?",
                            "go back in Orbit", "浏览器还在白板上吗", "Orbit 的地址栏在哪儿？",
                            "不要打开浏览器", "How do I open Orbit?"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(!request.relevant && !request.needsBinding(false) && !request.needsBinding(true));
            assert(request.target == WebIntent::None && request.address.empty());
        }
        string question = "Is https://example.org/path?q=private in Orbit?";
        assert(request.prepare(question, publicWeb).empty());
        assert(question == "Is targetA in Orbit?" && request.address.empty() && !request.relevant);
        for (string text : {"Open Orbit", "Please launch the browser", "帮我打开浏览器", "我想用浏览器读网页"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(request.needsBinding(false) && !request.needsBinding(true));
            assert(request.target == WebIntent::None);
        }
        for (string text : {"Move the Orbit toolbar to the left",
                            "我想用浏览器读网页，地址栏和前进、后退、刷新都放在底部。",
                            "我想用浏览器读网页，导航栏紧凑一点，多留些地方给正文。"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(request.needsBinding(false) && request.needsBinding(true));
            assert(request.layout && request.target == WebIntent::None);
        }
        string site = "Open https://example.org/path in Orbit";
        assert(request.prepare(site, publicWeb).empty() && site == "Open targetA in Orbit");
        assert(request.needsBinding(false) && request.needsBinding(true) == publicWeb);
        assert(request.target == (publicWeb ? WebIntent::Literal : WebIntent::None));
        assert(publicWeb || request.address.empty());
    }
}

void toolbarEdits() {
    for (bool publicWeb : {false, true}) {
        WebIntent request;
        for (string text : {"change the layout", "Please adjust the layout.", "Could you change layout?",
                            "change the layout again", "Change the Orbit layout", "change the layout of Orbit",
                            "调整布局", "请帮我改一下布局。", "换个布局", "调整浏览器的布局",
                            "把浏览器导航栏换到左侧竖排，地址栏放最上面，保留前进、后退和刷新。别重新加载网页。",
                            "Put the address bar and buttons at the bottom", "Move the toolbar to the right"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(request.layoutTopic && request.layout && request.relevant);
            assert(request.needsBinding(true) && request.needsBinding(false));
            assert(request.address.empty() && request.target == WebIntent::None);
            reject(request, envelope(freeUI, alias));
        }
        for (string text : {"Do not change the Orbit layout", "Don't rearrange the Orbit toolbar",
                            "How do I change the Orbit layout?", "How to move the address bar?",
                            "How do I change the layout?", "请不要调整浏览器布局", "如何把地址栏放在下面"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(request.layoutTopic && !request.layout && !request.relevant);
            assert(!request.needsBinding(true) && !request.needsBinding(false));
        }
        for (string text : {"change the layout of Memo", "Change the Clock layout", "调整时钟的布局",
                            "change the whiteboard layout", "change the page layout in Orbit",
                            "更改白板布局", "修改浏览器里的网页正文布局", "change the layout of Notes in Orbit",
                            "Where is Orbit?", "Where is the Orbit toolbar?", "Orbit 在哪儿？"}) {
            assert(request.prepare(text, publicWeb).empty());
            assert(!request.layoutTopic && !request.layout && !request.relevant);
        }
        string site = "Move the Orbit toolbar to the left without opening https://example.org/private";
        assert(request.prepare(site, publicWeb).empty());
        assert(request.layout && request.target == WebIntent::None && request.address.empty());
        assert(site.find("targetA") != string::npos && site.find("private") == string::npos);
    }
    // orbit_layout receives the raw UI object, never a navigation envelope.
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
                        "Open https://example.org/path,https://example.com/",
                        "访问 http://example.org/", "Open user@example.org",
                        "打开 https://example.org/中文?q=SECRET", "Open https://example.org/dir(a)?token=private",
                        "Open https://example.org:8443/", "Open https://user:pw@example.org/",
                        "打开 example.org 和 www.debian.org", "Visit file:///etc/hosts",
                        "Open javascript:alert(1)", "Open data:text/plain,test"}) {
        WebIntent request;
        assert(!request.prepare(text).empty());
        assert(request.target == WebIntent::None);
        reject(request, envelope("null", alias));
    }
}
} // namespace

int main() {
    explicitSite();
    navigationOnly();
    layoutOnly();
    browserQuestions();
    toolbarEdits();
    unsafeSites();
    std::puts("PASS Orbit Web intent, redaction, target authorization and A/B binding boundaries");
}
