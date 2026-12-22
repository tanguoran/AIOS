#include "controls.hpp"
#include "scene.hpp"
#include <nlohmann/json.hpp>
#include <set>

namespace orbit {
namespace {
using Json = nlohmann::json;

constexpr char prefab[] = "app/orbit/NavigationBar@1.0.0";

Json parsePlan(const std::string& bytes) {
    if (bytes.empty() || bytes.size() > 4096 || bytes.find('\0') != std::string::npos)
        return {};
    // No user strings are allowed in a plan. Bound the parser stack before
    // calling the DOM parser, including on malformed or repeated objects.
    if (std::count(bytes.begin(), bytes.end(), '{') > 26 ||
        std::count(bytes.begin(), bytes.end(), '[') > 1) return {};
    bool duplicate = false;
    std::vector<std::set<std::string>> keys;
    auto result = Json::parse(bytes, [&](int, Json::parse_event_t event, Json& value) {
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::key && !keys.empty() &&
            !keys.back().insert(value.get<std::string>()).second) duplicate = true;
        if (event == Json::parse_event_t::object_end && !keys.empty()) keys.pop_back();
        return true;
    }, false);
    if (duplicate || !result.is_object()) return {};
    return result;
}

std::string field(const Json& obj, const char* name) {
    auto i = obj.find(name);
    return i != obj.end() && i->is_string() ? i->get<std::string>() : "";
}

// Only these aliases are offered for this tab. No declaration supplies an
// executable destination, a URL, a draft value or a capability credential.
using Kind = canvas::scene::Kind;
struct Port {
    const char* alias;
    Kind kind;
    Part part;
};
constexpr Port ports[] = {
    {"tabA.page", Kind::Surface, Part::Page},
    {"tabA.address", Kind::TextInput, Part::Address},
    {"tabA.go", Kind::Button, Part::Go},
    {"tabA.back", Kind::Button, Part::Back},
    {"tabA.forward", Kind::Button, Part::Forward},
    {"tabA.reload", Kind::Button, Part::Reload},
    {"tabA.stop", Kind::Button, Part::Stop}
};

bool compileScene(const Json& decl, Controls& plan, std::string& error,
                  canvas::scene::Viewport minimum) {
    std::vector<canvas::scene::Node> nodes;
    canvas::scene::Scene local;
    const bool custom=decl.contains("width")||decl.contains("height");
    if(custom){
        constexpr canvas::scene::Limits limits={12,320,180};
        error=canvas::scene::compileViewport(decl,limits,local);
        if(error.empty())error=canvas::scene::validateProjection(local,limits,minimum.width,minimum.height);
        nodes=std::move(local.nodes);
    }else error=canvas::scene::compile(decl,{std::size(ports),72,48},nodes);
    if(!error.empty())return false;
    Controls next;
    next.free = !custom;
    next.custom = custom;
    next.background = local.background;
    next.viewport = local.viewport;
    auto box = [&](Part part) -> canvas::Rect& { return next.boxes[static_cast<size_t>(part)]; };
    for (const auto& node : nodes) {
        if(node.kind==Kind::Panel){
            next.panels.push_back(node);
            continue;
        }
        auto port = std::find_if(std::begin(ports), std::end(ports), [&](const Port& p) {
            return node.kind == p.kind && node.binding == p.alias;
        });
        if (port == std::end(ports)) { error = "invalid_binding"; return false; }
        if (box(port->part).w) { error = "duplicate_route"; return false; }
        box(port->part) = node.box;
        next.styles[size_t(port->part)]=node.style;
        if (port->part != Part::Page) next.order.push_back(port->part);
    }
    if (!box(Part::Page).w) { error = "missing_surface"; return false; }
    if (box(Part::Go).w && !box(Part::Address).w) { error = "missing_input"; return false; }
    if(custom)next.declaration=decl.dump();
    plan = std::move(next);
    return true;
}

Part bindControl(const Json& item) {
    if (!item.is_object()) return Part::None;
    auto type = field(item, "type");
    if (type == "surface" && item.size() == 2 && field(item, "source") == "Web.PageView")
        return Part::Page;
    if (type == "text_input" && item.size() == 3 && field(item, "id") == "address" &&
        field(item, "submit") == "Web.Navigate") return Part::Address;
    if (type != "button") return Part::None;
    auto action = field(item, "action");
    if (item.size() == 3 && action == "Web.Navigate" && field(item, "source") == "address")
        return Part::Go;
    if (item.size() == 2) {
        if (action == "Web.Back") return Part::Back;
        if (action == "Web.Forward") return Part::Forward;
        if (action == "Web.Reload") return Part::Reload;
        if (action == "Web.Stop") return Part::Stop;
    }
    return Part::None;
}
} // namespace

std::string sceneParameters(){
    auto bindings=Json::array();
    for(const auto& port:ports)bindings.push_back(port.alias);
    auto params=canvas::scene::parameters(bindings,12);
    params["properties"]["ref"]={{"type","string"},{"enum",{prefab}}};
    params["properties"]["variant"]={{"type","string"},{"enum",{"compact","normal"}}};
    return params.dump();
}

std::string schema(char mode) {
    if (mode == 'S')
        return R"(Compose an independent Canvas scene. The ui object has ONLY "version":"0.3" and "nodes": an array. Each node has exactly six keys: type, bind, x, y, w, h. Choose absolute integer VU boxes including all borders. Require x>=0, y>=6, x+w<=160, y+h<=100.
One surface with bind="tabA.page" (window including title, minimum 72x48). Optional text_input with bind="tabA.address" (minimum 30x5, Enter submits). Optional button nodes (minimum 5x5), each bound via bind to one of tabA.go, tabA.back, tabA.forward, tabA.reload, tabA.stop. tabA.go submits tabA.address and requires that input. Use each binding at most once.
Place the controls anywhere OUTSIDE the surface with at least 1 VU gap to it. No overlaps. Keep controls clear of the input orb x=[77,83), y=[92,98). Check all sums. No extra fields, URLs, text or scripts.)";
    if (mode == 'B')
        return R"(Only the Orbit prefab is available. Return an object with exactly three keys: tab="tabA", ref="app/orbit/NavigationBar@1.0.0", variant="compact" or "normal". No other fields. Never set an internal binding or URL.)";
    if (mode != 'A') return {};
    return R"(Choose a free Canvas 0.3 scene or the optional prebound navigation prefab. Use a free scene for custom UI. For the prefab use exactly {"version":"0.3","ref":"app/orbit/NavigationBar@1.0.0","variant":"normal"} or variant compact.
A free scene has version "0.3", integer width and height for the design viewport, optional background tone and nodes (1 to 12). Coordinates are LOCAL to the window's content, origin (0,0). Set each node's type,x,y,w,h. Use integer units, positive sizes and keep x+w<=width and y+h<=height. The whole composition scales with the window.
Include one surface with bind=tabA.page. The page can fill the entire viewport. All controls optional. Add text_input bound to tabA.address for the live address field (Enter submits). A button binds to one of tabA.back, tabA.forward, tabA.reload, tabA.stop or tabA.go. Each binding occurs at most once. Go uses the address field and needs it in the scene. Do not overlap bound rectangles. Array order sets focus order. For decorative backing groups, add non-interactive panel nodes without bind under the controls.
Optional style object on controls and panels only: tone=neutral|blue|teal|amber|rose|ink, shape=soft|round|square, variant=filled|outline. Only buttons may set display=icon|label, with trusted action text. No other fields, arbitrary text, URL, scripts or input values. Use distinct visual groups and leave the page as much space as possible.)";
}

bool compileControls(char mode, const std::string& json, Controls& plan, std::string& error,
                     canvas::scene::Viewport minimum) {
    error.clear();
    auto reject = [&](const char* why) { error = why; return false; };
    Controls candidate;
    if (mode == 'C') {
        if (!json.empty()) return reject("private_mode");
        candidate.order = {Part::Back, Part::Forward, Part::Reload, Part::Stop, Part::Home,
                           Part::Address, Part::Go};
    } else {
        auto decl = parsePlan(json);
        if (!decl.is_object()) return reject("invalid_declaration");
        if (mode == 'S') {
            if(decl.contains("width")||decl.contains("height"))return reject("invalid_scene");
            return compileScene(decl, plan, error, minimum);
        }
        const bool local=mode=='A'&&decl.contains("version");
        if(local){
            if(field(decl,"version")!="0.3")return reject("invalid_scene");
            if(!decl.contains("ref")){
                if(!decl.contains("width")||!decl.contains("height"))return reject("invalid_geometry");
                return compileScene(decl,plan,error,minimum);
            }
        }else if (field(decl, "tab") != "tabA") return reject("invalid_tab");
        if (mode == 'B'||local) {
            if (decl.size() != 3 || field(decl, "ref") != prefab) return reject("private_prefab");
            auto variant = field(decl, "variant");
            if (variant != "compact" && variant != "normal") return reject("invalid_variant");
            candidate.prefab = true;
            candidate.compact = variant == "compact";
            candidate.order = {Part::Back, Part::Forward, Part::Reload, Part::Stop,
                               Part::Address, Part::Go};
        } else if (mode == 'A') {
            auto layout = field(decl, "layout");
            if (layout == "bottom") candidate.edge = Edge::Bottom;
            else if (layout == "left") candidate.edge = Edge::Left;
            else if (layout == "right") candidate.edge = Edge::Right;
            else if (layout != "top") return reject("invalid_layout");
            auto controls = decl.find("controls");
            if (decl.size() != 3 || controls == decl.end() || !controls->is_array() ||
                controls->size() < 4 || controls->size() > 7) return reject("missing_controls");
            std::set<Part> seen;
            for (const auto& item : *controls) {
                auto part = bindControl(item);
                if (part == Part::None) return reject("invalid_binding");
                if (!seen.insert(part).second) return reject("duplicate_route");
                if (part != Part::Page) candidate.order.push_back(part);
            }
            for (auto required : {Part::Back,Part::Address,Part::Go,Part::Page})
                if (!seen.count(required)) return reject("missing_controls");
            if (seen.count(Part::Reload) != seen.count(Part::Stop))
                return reject("incomplete_pair");
        } else return reject("invalid_mode");
    }
    plan = std::move(candidate);
    return true;
}

Part Layout::hit(int x, int y) const {
    for (size_t i = 1; i < rects.size(); ++i)
        if (rects[i].contains(x, y)) return static_cast<Part>(i);
    return Part::None;
}

Layout placeControls(const Controls& plan, int width, int height, bool busy) {
    Layout layout;
    if (plan.free) return layout; // Free scenes are projected by the compositor.
    if(plan.custom){
        auto project=[&](Part part){
            layout[part]=plan.viewport.project(plan.boxes[size_t(part)],width,height);
        };
        project(Part::Page);
        for(auto part:plan.order)project(part);
        for(const auto& panel:plan.panels)
            layout.panels.push_back(plan.viewport.project(panel.box,width,height));
        return layout;
    }
    const bool vertical = plan.vertical();
    if (plan.order.empty() || width < (vertical ? 512 : 400) || height < (vertical ? 320 : 240))
        return layout;
    constexpr int vu = 8;
    const int button = (plan.compact || width < 544 ? 4 : 5) * vu;
    const int padding = vu;
    const int bar = vertical ? 27 * vu : button + 2 * padding;
    const bool end = plan.edge == Edge::Bottom || plan.edge == Edge::Right;
    if (vertical) {
        layout.bar = {end ? width - bar : 0, 0, bar, height};
        layout[Part::Page] = {end ? 0 : bar, 0, width - bar, height};
    } else {
        layout.bar = {0, end ? height - bar : 0, width, bar};
        layout[Part::Page] = {0, end ? 0 : bar, width, height - bar};
    }
    // The surface takes the remaining area. Reload and Stop are mutually
    // exclusive, and keep their model-selected positions while visible.
    int x = layout.bar.x + padding, y = layout.bar.y + padding;
    auto visible = [busy](Part part) {
        return part != (busy ? Part::Reload : Part::Stop);
    };
    const int buttons = int(std::count_if(plan.order.begin(),plan.order.end(),visible)) - 1;
    const int address = width - 2 * padding - buttons * (button + vu);
    for (Part part : plan.order) {
        if (!visible(part)) continue;
        int span = vertical ? bar - 2 * padding : part == Part::Address ? address : button;
        layout[part] = {x, y, span, button};
        if (vertical) y += button + vu;
        else x += span + vu;
    }
    return layout;
}
} // namespace orbit
