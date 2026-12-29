#include "protocol.hpp"
#include "workspace.hpp"
#include "text.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <set>

namespace cp {
namespace {

constexpr int maxVU = 65536;
constexpr unsigned receiptCount = 32;

bool same(Box a, Box b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

bool validArea(Box b) {
    return b.x >= -maxVU && b.x <= maxVU && b.y >= -maxVU && b.y <= maxVU &&
           b.w > 0 && b.w <= maxVU && b.h > 0 && b.h <= maxVU;
}

bool has(const std::vector<string>& choices, const string& value) {
    return std::find(choices.begin(), choices.end(), value) != choices.end();
}

bool container(const Node& n) {
    return n.type == "group" || n.type == "window" || n.type == "row" || n.type == "column";
}

bool control(const Node& n) {
    return n.type == "button" || n.type == "switch" || n.type == "slider";
}

// Also used for equality: preserve exact finite doubles in the in-memory replay key.
string extension(const Node& n) {
    string out;
    auto text=[&](const string& s){out+=std::to_string(s.size())+":"+s;};
    auto scalar=[&](double v){out.append(reinterpret_cast<const char*>(&v),sizeof(v));};
    text(n.prefab); text(n.eventTarget); text(n.eventMap);
    out+=n.internal?'1':'0';
    scalar(n.minimum);scalar(n.maximum);scalar(n.step);
    text(std::to_string(n.state.size()));
    for(auto& [name,s]:n.state){
        text(name); out+=s.boolean?'1':'0'; scalar(s.initial);scalar(s.value);
    }
    text(std::to_string(n.bindings.size()));
    for(auto& [k,v]:n.bindings){text(k);text(v);}
    for(auto& m:n.marks){
        text(m.type);text(m.key);text(m.text);text(m.fill);text(m.stroke);text(m.align);
        for(double v:{m.x,m.y,m.x2,m.y2,m.w,m.h,m.r,m.radius,m.width,m.size,
                      m.opacity,m.px,m.py,m.rotation})scalar(v);
    }
    return out;
}

using Scope=std::map<string,const Local*>;
bool linked(const Node& n,Scope& scope) {
    for(const auto& [name,v]:n.state)
        if(!scope.emplace(name,&v).second||!std::isfinite(v.value)||!std::isfinite(v.initial))return false;
    for(const auto& [port,src]:n.bindings){
        if(port=="text"&&n.type=="text"&&src=="timeA.hms")continue;
        const bool visible=port=="visible" || (port.size()>8&&port.compare(port.size()-8,8,"/visible")==0);
        if(port.rfind("mark/",0)==0){
            auto slash=port.find('/',5);
            if(slash==string::npos||slash==5)return false;
            auto key=port.substr(5,slash-5);
            if(std::none_of(n.marks.begin(),n.marks.end(),[&](auto& m){return m.key==key;}))return false;
            if(visible&&port.substr(slash)!="/visible")return false;
            if(!visible){
                if(port.substr(slash)!="/rotation")return false;
                if(src=="timeA.hour"||src=="timeA.minute"||src=="timeA.second")continue;
            }
        }else if(port!="visible" && !(port=="value"&&(n.type=="switch"||n.type=="slider")))return false;
        auto entry=scope.find(src);
        if(entry==scope.end()||entry->second->boolean!=(visible||n.type=="switch"))return false;
    }
    if(!n.eventTarget.empty()){
        auto target=scope.find(n.eventTarget);
        if(!control(n)||target==scope.end()||!n.action.empty()||!n.data.empty())return false;
        if(n.type=="button"){
            if(n.eventMap!="reset"&&(!target->second->boolean||
                (n.eventMap!="true"&&n.eventMap!="false"&&n.eventMap!="toggle")))return false;
        }else{
            auto it=n.bindings.find("value");
            if(it==n.bindings.end()||it->second!=n.eventTarget||n.eventMap!="value")return false;
            if(n.type=="slider"&&(!(n.minimum<n.maximum)||!(n.step>0)||
               target->second->initial<n.minimum||target->second->initial>n.maximum))return false;
        }
    }
    for(auto& c:n.children)if(!linked(c,scope))return false;
    for(auto& s:n.state)scope.erase(s.first);
    return true;
}

template<class T, class Predicate>
T* locate(T& n, const Predicate& matches) {
    if (matches(n)) return &n;
    for (auto& child : n.children) {
        if (auto* found = locate(child, matches)) return found;
    }
    return nullptr;
}

template<class T>
T* byId(T& n, Id id) {
    return locate(n, [id](const Node& item) { return item.id == id; });
}

// Build a bounded, unambiguous key rather than trusting a hash supplied by a peer.
// Prefix strings with their byte length. Visit children only after checking depth.
struct Key {
    const Catalog& limits;
    string bytes{};
    unsigned count = 0;

    template<class T>
    void number(T n) { bytes += std::to_string(n); bytes += ','; }

    bool field(const string& value) {
        if (value.size() > limits.maxBytes) return false;
        number(value.size());
        if (bytes.size() + value.size() > limits.maxBytes) return false;
        bytes += value;
        return true;
    }

    void box(Box b) { number(b.x); number(b.y); number(b.w); number(b.h); }

    bool node(const Node& n, unsigned depth, bool created) {
        if (depth > limits.maxDepth || (created && ++count > limits.maxNodes) ||
            n.children.size() > limits.maxNodes || n.marks.size()>128 ||
            n.bindings.size()>258 || n.state.size()>16) return false;
        if(limits.composition&&!field(extension(n)))return false;
        if (!field(n.name) || !field(n.type) || !field(n.text) || !field(n.style) ||
            !field(n.data) || !field(n.action)) return false;
        box(n.box);
        number(n.pad); number(n.gap); number(n.visible);
        number(n.id); number(n.generation); number(n.contentRevision);
        box(n.bounds); number(n.pinned); number(n.children.size());
        if (bytes.size() > limits.maxBytes) return false;
        for (const auto& child : n.children) {
            if (!node(child, depth + 1, true)) return false;
        }
        return true;
    }

    bool build(const Request& request) {
        if (request.ops.size() > limits.maxOps || !field(request.version) ||
            !field(request.purpose) || !field(request.fallback)) return false;
        number(request.base); number(request.viewport); number(request.turn);
        number(request.deadline); number(request.assist); number(request.ops.size());
        for (const auto& op : request.ops) {
            if (!field(op.kind) || op.fields.size() > 7) return false;
            number(op.target); number(op.parent); number(op.fields.size());
            std::vector<const string*> fields;
            for (const auto& name : op.fields) {
                if (name.size() > limits.maxBytes) return false;
                fields.push_back(&name);
            }
            std::sort(fields.begin(), fields.end(),
                      [](auto a, auto b) { return *a < *b; });
            for (auto name : fields) if (!field(*name)) return false;
            if (!node(op.node, 1, op.kind == "create")) return false;
        }
        return bytes.size() <= limits.maxBytes;
    }
};

// The candidate has no callbacks, attached surfaces or live subscriptions.
// Recompute membership after structural operations so deleted names can be reused.
struct Validation {
    const Catalog& limits;
    std::set<string> names{};
    unsigned count = 0;
    unsigned marks = 0;

    string check(const Node& n, unsigned depth) {
        if (depth > limits.maxDepth || ++count > limits.maxNodes) return "limit_exceeded";
        if (!has(limits.types, n.type)) return "unsupported_feature";
        if ((marks+=n.marks.size())>1024 || n.marks.size()>128) return "limit_exceeded";
        if ((n.type=="graphic")!=!n.marks.empty())return "invalid_tree";
        if (!n.name.empty() && !names.insert(n.name).second) return "invalid_tree";
        if (!aios::valid_text(n.name) || !aios::valid_text(n.text) ||
            !aios::valid_text(n.action) || !aios::valid_text(n.data) ||
            !aios::valid_text(n.style)) return "invalid_request";
        if (!n.style.empty() && !has(limits.styles, n.style)) return "unsupported_feature";
        if ((!n.data.empty() && !has(limits.data, n.data)) ||
            (!n.action.empty() && !has(limits.actions, n.action))) return "denied";
        if (!container(n) && !n.children.empty()) return "invalid_tree";
        if (n.box.x < -maxVU || n.box.x > maxVU || n.box.y < -maxVU || n.box.y > maxVU ||
            n.box.w < -1 || n.box.w > maxVU || n.box.h < -1 || n.box.h > maxVU ||
            n.pad < 0 || n.pad > maxVU || n.gap < 0 || n.gap > maxVU) return "invalid_request";
        for (const auto& child : n.children) {
            if (n.type == "row" || n.type == "column") {
                if (child.box.x || child.box.y) return "invalid_request";
            }
            auto error = check(child, depth + 1);
            if (!error.empty()) return error;
        }
        return {};
    }

    string tree(const Node& root) {
        for (const auto& child : root.children) {
            auto error = check(child, 1);
            if (!error.empty()) return error;
        }
        return {};
    }
};

// Measure each visible child once, bottom up. Reuse bounds for temporary intrinsic
// extents on the unpublished tree. Fill contributes its minimum to an auto parent.
bool measure(Node& n, bool shown) {
    n.bounds = {};
    shown = shown && n.visible;
    const bool row = n.type == "row", column = n.type == "column";
    int w = 0, h = 0, visible = 0;
    for (auto& child : n.children) {
        if (!measure(child, shown)) return false;
        if (!shown || !child.visible) continue;
        const int gap = visible++ ? n.gap : 0;
        if (row) w += gap + child.bounds.w;
        else w = std::max(w, child.box.x + child.bounds.w);
        if (column) h += gap + child.bounds.h;
        else h = std::max(h, child.box.y + child.bounds.h);
        if (w > maxVU || h > maxVU) return false;
    }
    if (!shown) return true;
    if (!container(n)) {
        // An auto label uses a conservative estimate. Explicit text shaping is
        // the renderer's job. Text never gets rasterized on a VU grid.
        for (unsigned char c : n.text) {
            if (c < 0x80) ++w;
            else if (c >= 0xc0) w += 2;
        }
        if (control(n)) w += 2;
        h = n.type == "rule" ? 1 : 3;
    }
    const int minW = control(n) ? 3 : 1;
    const int minH = control(n) ? 2 : 1;
    n.bounds.w = n.box.w > 0 ? n.box.w : std::max(minW, w + 2 * n.pad);
    n.bounds.h = n.box.h > 0 ? n.box.h : std::max(minH, h + 2 * n.pad);
    return n.bounds.w >= minW && n.bounds.h >= minH &&
           n.bounds.w <= maxVU && n.bounds.h <= maxVU;
}

bool arrange(Node& n, Box bounds) {
    n.bounds = bounds;
    if (control(n) && (bounds.w < 3 || bounds.h < 2)) return false;
    if (!container(n)) return true;
    const bool row = n.type == "row", column = n.type == "column";
    const int width = bounds.w - 2 * n.pad, height = bounds.h - 2 * n.pad;
    if (width < 0 || height < 0) return false;
    int free = row ? width : height;
    int fills = 0, visible = 0;
    if (row || column) {
        for (const auto& c : n.children) {
            if (!c.visible) continue;
            if (visible++) free -= n.gap;
            if ((row ? c.box.w : c.box.h) == -1) ++fills;
            else free -= row ? c.bounds.w : c.bounds.h;
        }
        if (free < fills) return false;
    }
    int cursor = 0;
    int remainder = fills ? free % fills : 0;
    for (auto& c : n.children) {
        if (!c.visible) continue;
        const int x = row ? cursor : c.box.x;
        const int y = column ? cursor : c.box.y;
        const auto share = [&]() { return free / fills + (remainder-- > 0); };
        const int w = c.box.w != -1 ? c.bounds.w : row ? share() : width - x;
        const int h = c.box.h != -1 ? c.bounds.h : column ? share() : height - y;
        if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > width || y + h > height)
            return false;
        if (!arrange(c, {bounds.x + n.pad + x, bounds.y + n.pad + y, w, h})) return false;
        if (row || column) cursor += (row ? w : h) + n.gap;
    }
    return true;
}

bool layout(Node& root, Box area, bool gridFrames) {
    root.box = area;
    if(!measure(root,true))return false;
    // Do this before collision/budget checks and publication. A restored
    // scene, a precise patch and a freshly measured tree take the same path.
    // Intrinsic and fill remain symbolic. Never quantize child geometry.
    if(gridFrames)for(auto& n:root.children){
        if(!n.visible)continue;
        auto& b=n.box;
        const Box requested{b.x,b.y,b.w==-1?area.w-b.x:n.bounds.w,
                                     b.h==-1?area.h-b.y:n.bounds.h};
        if(b.x<0||b.y<canvas::workspace::top||requested.w<=0||requested.h<=0||
           b.x+requested.w>area.w||b.y+requested.h>area.h)return false;
        const auto outer=canvas::workspace::frame(requested,canvas::workspace::usable(area));
        b.x=outer.x;b.y=outer.y;
        n.bounds.w=outer.w;n.bounds.h=outer.h;
        if(b.w>0)b.w=outer.w;
        if(b.h>0)b.h=outer.h;
    }
    return arrange(root,area);
}

bool equal(const Node&,const Node&);
bool sameContent(const Node& a,const Node& b) {
    return a.id == b.id && a.name == b.name && a.type == b.type &&
           a.text == b.text && a.style == b.style && a.data == b.data &&
           a.action == b.action && a.pad == b.pad && a.gap == b.gap &&
           a.visible == b.visible && a.pinned == b.pinned &&
           a.children.size() == b.children.size() && extension(a)==extension(b) &&
           std::equal(a.children.begin(), a.children.end(), b.children.begin(), equal);
}

bool equal(const Node& a,const Node& b) {
    return same(a.box,b.box)&&sameContent(a,b);
}

bool obscures(const Node& original,const Node& candidate,const std::set<Id>& released) {
    for (const auto& n : candidate.children) {
        const Box a = n.bounds;
        if (!a.w || !a.h) continue;
        const auto* old = byId(original, n.id);
        if (old && same(old->bounds, a)) continue;
        for (const auto& other : original.children) {
            if(released.count(other.id))continue;
            const Box b = other.bounds;
            if (other.id != n.id && b.w && b.h && a.x < b.x + b.w && b.x < a.x + a.w &&
                a.y < b.y + b.h && b.y < a.y + a.h) return true;
        }
    }
    return false;
}

bool readOnlyFields(const Node& n) {
    return n.id || n.generation || n.contentRevision || n.publicTitle || n.pinned || !same(n.bounds, {});
}

bool allocate(Node& n, Id& next, Receipt& result, bool topLevel=false) {
    if (readOnlyFields(n) || !next) return false;
    n.id = next++;
    n.generation = n.contentRevision = result.revision+1;
    n.publicTitle=n.type=="text"&&!n.internal&&n.prefab.empty()&&n.data.empty()&&
                  !n.bindings.count("text")&&(n.headingStyle()||(topLevel&&n.style=="label"));
    if (!n.name.empty()&&!n.internal) result.created[n.name] = n.id;
    for (auto& c : n.children) if (!allocate(c, next, result)) return false;
    return true;
}

bool detach(Node& n, Id id, Node& out) {
    for (auto it = n.children.begin(); it != n.children.end(); ++it) {
        if (it->id == id) {
            out = std::move(*it);
            n.children.erase(it);
            return true;
        }
        if (detach(*it, id, out)) return true;
    }
    return false;
}

Id pinnedBranch(const Node& root, Id id) {
    for (const auto& top : root.children) {
        if (top.pinned && byId(top, id)) return top.id;
    }
    return 0;
}

// A manually placed view can accept a content edit without releasing its
// rectangle. Never descend into private prefab implementations.
bool contentPatch(const Node& n,const Op& op,bool fillColumn=false) {
    if(op.kind!="patch"||!n.visible||n.internal||!n.prefab.empty())return false;
    if(n.id!=op.target)
        return std::any_of(n.children.begin(),n.children.end(),[&](const Node& child){
            return contentPatch(child,op,n.type=="column"&&n.box.w>0);
        });
    if(!n.action.empty()||!n.data.empty())return false;
    if(n.type=="graphic")return op.fields.size()==1&&op.fields.front()=="marks";
    if(n.type!="text")return false;
    bool changed=false;
    for(const auto& field:op.fields){
        if(field=="style"||(field=="text"&&!n.bindings.count("text")))changed=true;
        // The local fitter may widen a clipped label to its column's
        // existing inner width as part of the same text or style patch.
        else if(field!="w"||!fillColumn||op.node.box.w!=-1)return false;
    }
    return changed;
}

string patch(Node& target, const Op& op) {
    if (op.fields.empty()) return "invalid_request";
    std::set<string> seen;
    const Node& src = op.node;
    if (!src.action.empty() || !src.data.empty()) return "denied";
    if ((!src.text.empty() && !has(op.fields, "text")) ||
        (!src.style.empty() && !has(op.fields, "style")) ||
        (!src.visible && !has(op.fields, "visible")) ||
        (src.box.x && !has(op.fields, "x")) || (src.box.y && !has(op.fields, "y")) ||
        (src.box.w && !has(op.fields, "w")) || (src.box.h && !has(op.fields, "h")))
        return "invalid_request";
    for (const auto& field : op.fields) {
        if (!seen.insert(field).second) return "invalid_request";
        if (field == "text") target.text = src.text;
        else if (field == "marks" && target.type=="graphic") target.marks=src.marks;
        else if (field == "bindings") target.bindings=src.bindings;
        else if (field == "events") {target.eventTarget=src.eventTarget;target.eventMap=src.eventMap;}
        else if (field == "style") target.style = src.style;
        else if (field == "visible") target.visible = src.visible;
        else if (target.pinned) return "denied";
        else if (field == "x") target.box.x = src.box.x;
        else if (field == "y") target.box.y = src.box.y;
        else if (field == "w") target.box.w = src.box.w;
        else if (field == "h") target.box.h = src.box.h;
        else return "invalid_request";
    }
    if (target.pinned && !target.visible) return "denied";
    return {};
}

string execute(Node& root, const Op& op, Id busy, Id firstNew, Id& next, Receipt& result) {
    const auto& src = op.node;
    if (op.parent && op.kind != "move") return "invalid_request";
    if (!op.fields.empty() && op.kind != "patch") return "invalid_request";
    if (op.kind != "create" && (readOnlyFields(src) || !src.type.empty() ||
        !src.name.empty() || !src.children.empty() || src.pad || src.gap)) return "invalid_request";
    if (op.kind == "clear") {
        if (op.target || !equal(src, Node{})) return "invalid_request";
        if (busy && byId(root, busy) && !pinnedBranch(root, busy)) return "busy";
        auto& items = root.children;
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [](const Node& n) { return !n.pinned; }), items.end());
        return {};
    }
    if (!op.target && op.kind != "create") return "invalid_tree";
    auto* target = byId(root, op.target);
    if (!target || op.target >= firstNew || op.parent >= firstNew) return "stale_ref";
    const auto* captured = busy ? byId(root, busy) : nullptr;
    if (captured && op.target && (byId(*target, busy) || byId(*captured, op.target))) return "busy";
    if (op.kind == "create") {
        if (!container(*target)) return "invalid_tree";
        Node n = src;
        if (!allocate(n, next, result, !op.target)) return "denied";
        target->children.push_back(std::move(n));
    } else if (op.kind == "patch") {
        return patch(*target, op);
    } else if (op.kind == "bind") {
        if (src.action.empty() && src.data.empty()) return "invalid_request";
        if (!src.text.empty() || !src.style.empty() || !same(src.box, {}) || !src.visible)
            return "invalid_request";
        if (!src.data.empty()) target->data = src.data;
        if (!src.action.empty()) target->action = src.action;
    } else if (op.kind == "unbind") {
        if (!equal(src, Node{})) return "invalid_request";
        target->data.clear();
        target->action.clear();
    } else if (op.kind == "move" || op.kind == "remove") {
        if (target->pinned) return "denied";
        if (op.kind == "remove" && !equal(src, Node{})) return "invalid_request";
        if (op.kind == "move") {
            auto* parent = byId(root, op.parent);
            if (!parent) return "stale_ref";
            if (!container(*parent) || byId(*target, op.parent)) return "invalid_tree";
            if (pinnedBranch(root, op.target) != pinnedBranch(root, op.parent)) return "denied";
            if (captured && op.parent && (byId(*parent, busy) || byId(*captured, op.parent)))
                return "busy";
            if (!src.action.empty() || !src.data.empty()) return "denied";
            if (!src.text.empty() || !src.style.empty() || src.box.w || src.box.h || !src.visible)
                return "invalid_request";
        }
        Node detached;
        if (!detach(root, op.target, detached)) return "invalid_tree";
        if (op.kind == "move") {
            detached.box.x = src.box.x;
            detached.box.y = src.box.y;
            // Erasing from a vector can invalidate the earlier parent pointer.
            byId(root, op.parent)->children.push_back(std::move(detached));
        }
    } else {
        return "unsupported_feature";
    }
    return {};
}

} // namespace

Box project(Box vu, double pixelsPerVU) {
    if (!std::isfinite(pixelsPerVU) || pixelsPerVU <= 0 || vu.w < 0 || vu.h < 0) return {};
    const auto edge = [pixelsPerVU](double v) {
        return int(std::clamp(std::floor(v * pixelsPerVU + 0.5), -1.0e9, 1.0e9));
    };
    const int x = edge(vu.x), y = edge(vu.y);
    return {x, y, edge(double(vu.x) + vu.w) - x, edge(double(vu.y) + vu.h) - y};
}

const Node* Snapshot::get(Id id) const { return byId(root, id); }
const Node* Snapshot::find(const string& name) const {
    return name.empty() ? nullptr : locate(root, [&](const Node& n) { return n.name == name; });
}

Runtime::Runtime(Catalog allow) : catalog_(std::move(allow)) {
    const Catalog defaults;
    catalog_.version = defaults.version;
    catalog_.maxNodes = std::min(catalog_.maxNodes, defaults.maxNodes);
    catalog_.maxOps = std::min(catalog_.maxOps, defaults.maxOps);
    catalog_.maxDepth = std::min(catalog_.maxDepth, defaults.maxDepth);
    catalog_.maxBytes = std::min(catalog_.maxBytes, defaults.maxBytes);
    const auto supported = [](std::vector<string>& entries, const std::vector<string>& known) {
        if (entries.empty()) entries = known;
        else entries.erase(std::remove_if(entries.begin(), entries.end(),
                        [&](const string& name) { return !has(known, name); }), entries.end());
    };
    supported(catalog_.types, {"group", "window", "row", "column", "text", "button",
                               "switch", "slider", "bars", "rule"});
    if(catalog_.composition)catalog_.types.push_back("graphic");
    supported(catalog_.ops, {"create", "patch", "move", "bind", "unbind", "remove", "clear"});
    if (!validArea(catalog_.area)) catalog_.area = {};
    scene_.root.type = "group";
    scene_.root.box = scene_.root.bounds = catalog_.area;
    scene_.viewport = catalog_.viewport;
}

Receipt Runtime::apply(const Request& req, Id nowMs) {
    return commit(req,{},nowMs,nullptr);
}

std::vector<Id> Runtime::restore(std::vector<Node> roots) {
    if(scene_.revision||high_||busy_||!scene_.root.children.empty()||
       roots.size()>catalog_.maxNodes)return {};
    std::vector<Id> ids(roots.size());
    // A style edit cannot promote private body text into a public title
    // through a restart. Never accept IDs, frame proofs or action receipts.
    auto read=[&](auto& self, Node& n, Id& next, unsigned depth)->bool{
        if(depth>catalog_.maxDepth||!next||n.id||n.generation||n.contentRevision||
           !same(n.bounds,{})||(depth>1&&n.pinned))return false;
        n.id=next++;
        n.generation=n.contentRevision=1;
        n.publicTitle=n.publicTitle&&n.type=="text"&&!n.internal&&n.prefab.empty()&&
                      n.data.empty()&&!n.bindings.count("text");
        for(auto& c:n.children)if(!self(self,c,next,depth+1))return false;
        return true;
    };
    Node candidate=scene_.root;
    for(size_t i=0;i<roots.size();++i){
        auto& root=roots[i];
        Id next=next_;
        Scope scope;
        if(!read(read,root,next,1)||(catalog_.composition&&!linked(root,scope)))continue;
        candidate.children.push_back(std::move(root));
        if(!Validation{catalog_}.tree(candidate).empty()||!layout(candidate,catalog_.area,catalog_.gridFrames)){
            candidate.children.pop_back();
            continue;
        }
        ids[i]=candidate.children.back().id;
        next_=next;
    }
    if(!candidate.children.empty()&&layout(candidate,catalog_.area,catalog_.gridFrames)){
        scene_.root=std::move(candidate);
        ++scene_.revision;
    }
    return ids;
}

bool Runtime::arrangeFrames(const std::vector<Shift>& shifts) {
    if(shifts.empty())return true;
    if(busy_||!catalog_.gridFrames||shifts.size()>scene_.root.children.size())return false;
    const auto area=catalog_.area;
    Node candidate=scene_.root;
    std::map<Id,Box> targets;
    for(const auto& shift:shifts){
        const auto b=shift.after;
        if(!canvas::workspace::aligned(b)||b.w<=0||b.h<=0||b.x<0||b.x>area.w-b.w||
           b.y<canvas::workspace::top||b.y>area.h-b.h||
           !targets.emplace(shift.root,b).second)return false;
        auto p=std::find_if(candidate.children.begin(),candidate.children.end(),
                            [&](const Node& n){return n.id==shift.root;});
        if(p==candidate.children.end()||!p->visible||p->pinned||!same(p->bounds,shift.before)||
           b.w!=p->bounds.w||b.h!=p->bounds.h)return false;
        p->box.x=b.x;p->box.y=b.y;
    }
    if(!layout(candidate,area,true))return false;
    for(size_t i=0;i<candidate.children.size();++i){
        const auto& n=candidate.children[i];
        const auto it=targets.find(n.id);
        if(!same(n.bounds,it==targets.end()?scene_.root.children[i].bounds:it->second))return false;
    }
    scene_.root=std::move(candidate);
    ++scene_.revision;
    return true;
}

bool Runtime::markManual(Id root) {
    for(const auto& n:scene_.root.children)if(n.id==root){
        manual_.insert(root);
        return true;
    }
    return false;
}

Receipt Runtime::applyLayout(const Request& req,const std::vector<Shift>& shifts,
                             const std::vector<Id>& manualEdits) {
    return commit(req,shifts,0,&manualEdits);
}

Receipt Runtime::applySelected(const Request& req,const std::vector<Id>& selected) {
    return commit(req,{},0,nullptr,&selected);
}

Receipt Runtime::commit(const Request& req,const std::vector<Shift>& shifts,Id nowMs,
                        const std::vector<Id>* manualEdits,const std::vector<Id>* selected) {
    Receipt result;
    result.status = "rejected";
    result.revision = scene_.revision;
    auto reject = [&](string error) {
        result.error = std::move(error);
        result.created.clear();
        return result;
    };
    if (!req.request) return reject("invalid_request");
    const auto expired = [&]() {
        if (!req.deadline) return false;
        if (nowMs) return nowMs >= req.deadline;
        using namespace std::chrono;
        const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch());
        return static_cast<Id>(now.count()) >= req.deadline;
    };
    if (req.turn != turn_) return reject("cancelled");
    if (expired()) return reject("expired");
    Key key{catalog_};
    if (shifts.size()>catalog_.maxOps||(manualEdits&&manualEdits->size()>catalog_.maxNodes)||
        (selected&&selected->size()>catalog_.maxOps)||!key.build(req)) {
        // Do not cache unbounded input. A malformed submission still consumes
        // its sequence number and cannot be replaced by a smaller operation.
        if (cache_.count(req.request)) return reject("id_conflict");
        high_ = std::max(high_, req.request);
        return reject("limit_exceeded");
    }
    // A different entry point, grant or release set is never a replay.
    key.number(manualEdits!=nullptr);
    if(manualEdits){
        key.number(manualEdits->size());
        for(Id id:*manualEdits)key.number(id);
    }
    key.number(selected!=nullptr);
    if(selected){
        key.number(selected->size());
        for(Id id:*selected)key.number(id);
    }
    key.number(shifts.size());
    for(const auto& move:shifts) {
        key.number(move.root);key.box(move.before);key.box(move.after);
    }
    if (req.request <= high_) {
        auto it = cache_.find(req.request);
        if (it == cache_.end()) return reject("expired");
        if (it->second.first != key.bytes) return reject("id_conflict");
        result = it->second.second;
        result.replay = true;
        return result;
    }

    // One local event loop serializes policy changes, validation and publication.
    auto submit = [&]() -> Receipt {
        if (req.version != catalog_.version && !(catalog_.composition && req.version=="0.2"))
            return reject("unsupported_version");
        if ((req.ops.empty()&&shifts.empty()) || !aios::valid_text(req.purpose) ||
            !aios::valid_text(req.fallback)) return reject("invalid_request");
        if (req.base != scene_.revision) return reject("stale_scene");
        if (req.viewport != scene_.viewport) return reject("stale_viewport");
        if (req.assist && suppressed_) {
            result.status = "suppressed";
            return result;
        }
        Node candidate = scene_.root;
        std::set<Id> released,editable;
        if(busy_&&(selected||!shifts.empty()||(manualEdits&&!manualEdits->empty())))return reject("busy");
        // The grant is for displayed roots only. Validate the complete set
        // before editing a private copy. Do not let a descendant cross roots,
        // or allow a removal to smuggle in edits to a different window.
        if(selected){
            if(!req.assist||selected->empty()||manualEdits||!shifts.empty())return reject("denied");
            for(Id id:*selected){
                auto root=std::find_if(candidate.children.begin(),candidate.children.end(),
                                       [&](const Node& n){return n.id==id;});
                if(root==candidate.children.end()||!root->visible||root->internal||
                   !released.insert(id).second)return reject("denied");
                root->pinned=false;
            }
            const bool closing=req.ops.front().kind=="remove"&&released.count(req.ops.front().target);
            std::set<Id> touched;
            for(const auto& op:req.ops){
                auto root=std::find_if(candidate.children.begin(),candidate.children.end(),
                                       [&](const Node& n){return byId(n,op.target);});
                if(root==candidate.children.end()||!released.count(root->id)||
                   (op.parent&&!byId(*root,op.parent)))return reject("denied");
                const auto* node=byId(*root,op.target);
                if(!node->visible||node->internal||(op.kind=="remove"&&op.target==root->id)!=closing)
                    return reject("denied");
                if(op.kind=="move"&&(!op.parent||byId(*root,op.parent)->internal))return reject("denied");
                touched.insert(root->id);
            }
            if(touched!=released)return reject("denied");
        }
        if(manualEdits)for(Id id:*manualEdits){
            const auto* root=scene_.get(id);
            if(!req.assist||!manual(id)||!root||!root->visible||root->pinned||root->internal||
               !root->prefab.empty()||!editable.insert(id).second)return reject("denied");
        }
        for(const auto& m:shifts) {
            const auto* n=scene_.get(m.root);
            if(!n||!m.root||!n->visible||n->pinned||manual(m.root)||
               !same(n->bounds,m.before)||!released.insert(m.root).second||
               m.before.w!=m.after.w||m.before.h!=m.after.h||
               !validArea(m.after)||same(m.before,m.after))return reject("denied");
        }
        Id next = next_;
        for (std::size_t i = 0; i < req.ops.size(); ++i) {
            const auto& op = req.ops[i];
            result.failedOp = static_cast<int>(i);
            if (!has(catalog_.ops, op.kind)) return reject("unsupported_feature");
            if (op.kind == "clear" && req.ops.size() != 1) return reject("invalid_request");
            if(manualEdits)for(const auto& root:scene_.root.children){
                if(!root.pinned&&!manual(root.id))continue;
                if(op.parent&&byId(root,op.parent))return reject("denied");
                if(byId(root,op.target)&&(!editable.count(root.id)||!contentPatch(root,op)))
                    return reject("denied");
            }
            auto error = execute(candidate, op, busy_, next_, next, result);
            if (!error.empty()) return reject(error);
            error = Validation{catalog_}.tree(candidate);
            if (!error.empty()) return reject(error);
        }
        if(selected)for(auto& root:candidate.children)
            if(released.count(root.id))root.pinned=scene_.get(root.id)->pinned;
        // Only a trusted, position-only shift of an otherwise untouched root
        // can free an old rectangle. Preserve order, bindings and all state.
        for(const auto& m:shifts){
            auto it=std::find_if(candidate.children.begin(),candidate.children.end(),
                                 [&](const Node& n){return n.id==m.root;});
            if(it==candidate.children.end()||!equal(*it,*scene_.get(m.root)))return reject("denied");
            it->box.x+=m.after.x-m.before.x;
            it->box.y+=m.after.y-m.before.y;
        }
        // Check linked ports only on the completed batch, so an input and its
        // event can be retargeted without publishing a partially bound control.
        Scope scope;
        if(catalog_.composition&&!linked(candidate,scope))return reject("type_mismatch");
        if (!layout(candidate, catalog_.area,catalog_.gridFrames)) return reject("layout_unsatisfied");
        if (busy_) {
            auto* before = scene_.get(busy_);
            auto* after = byId(candidate, busy_);
            if (before && (!after || !same(before->bounds, after->bounds))) return reject("busy");
        }
        // Auto-sized pinned windows may also move indirectly via child edits.
        for (const auto& n : scene_.root.children) {
            if (selected&&released.count(n.id)) continue;
            if (!n.pinned&&!((req.assist||manualEdits)&&manual(n.id))) continue;
            const auto* kept = byId(candidate, n.id);
            if(!manualEdits&&!n.pinned&&!kept&&std::any_of(req.ops.begin(),req.ops.end(),[&](const Op& op){
                return op.kind=="remove"&&op.target==n.id;
            }))continue;
            if (!kept || !same(n.bounds, kept->bounds)) return reject("denied");
        }
        for(const auto& m:shifts){
            const auto a=byId(candidate,m.root)->bounds;
            if(!same(a,m.after))return reject("layout_unsatisfied");
            for(const auto& n:candidate.children) {
                const auto b=n.bounds;
                if(n.id!=m.root&&n.visible&&a.x<b.x+b.w+2&&b.x<a.x+a.w+2&&
                   a.y<b.y+b.h+2&&b.y<a.y+a.h+2)return reject("layout_unsatisfied");
            }
        }
        result.failedOp = -1;
        if (req.assist && obscures(scene_.root, candidate,released)) {
            result.status = "suppressed";
            result.created.clear();
            return result;
        }
        if (expired()) return reject("expired");
        if (equal(scene_.root, candidate)) {
            result.status = "unchanged";
            result.created.clear();
            return result;
        }
        // A later operation can remove an ancestor created under an existing
        // parent. A receipt must not advertise handles absent from the new tree.
        for (auto it = result.created.begin(); it != result.created.end();) {
            if (!byId(candidate, it->second)) it = result.created.erase(it);
            else ++it;
        }
        for(auto& n:candidate.children){
            const auto* old=scene_.get(n.id);
            if(!old||!sameContent(*old,n))n.contentRevision=scene_.revision+1;
        }
        for(auto it=manual_.begin();it!=manual_.end();){
            if(!byId(candidate,*it))it=manual_.erase(it);
            else ++it;
        }
        scene_.root = std::move(candidate);
        next_ = next;
        result.status = "committed";
        result.revision = ++scene_.revision;
        return result;
    };
    auto receipt = submit();
    high_ = req.request;
    cache_.emplace(high_, std::make_pair(std::move(key.bytes), receipt));
    if (cache_.size() > receiptCount) cache_.erase(cache_.begin());
    return receipt;
}

bool Runtime::localEvent(Id id,double value){
    if(!id||!std::isfinite(value))return false;
    const Node* target=scene_.get(id);
    if(!target||target->eventTarget.empty())return false;
    auto* owner=locate(scene_.root,[&](auto& n){return n.state.count(target->eventTarget)!=0;});
    if(!owner||!byId(*owner,id))return false;
    auto& state=owner->state.at(target->eventTarget);
    if(target->eventMap=="reset")value=state.initial;
    else if(target->eventMap=="toggle")value=!state.value;
    else if(target->eventMap=="true")value=1;
    else if(target->eventMap=="false")value=0;
    else if(target->eventMap!="value")return false;
    if(state.boolean&&value!=0&&value!=1)return false;
    if(target->type=="slider"){
        const double steps=std::round((value-target->minimum)/target->step);
        value=std::clamp(target->minimum+steps*target->step,target->minimum,target->maximum);
    }
    state.value=value;
    return true;
}

void Runtime::turn(Id current) {
    if (current > turn_) turn_ = current;
}

bool Runtime::pin(Id id, bool on) {
    for (auto& n : scene_.root.children) {
        if (n.id != id) continue;
        if (n.pinned == on) return true;
        if (busy_ && byId(n, busy_)) return false;
        n.pinned = on;
        ++scene_.revision;
        return true;
    }
    return false;
}

bool Runtime::resize(Box area) {
    if (!validArea(area)) return false;
    if (same(area, catalog_.area)) return true;
    if (busy_) return false;
    Node candidate = scene_.root;
    if (!layout(candidate, area,catalog_.gridFrames)) return false;
    scene_.root = std::move(candidate);
    catalog_.area = area;
    scene_.viewport = ++catalog_.viewport;
    return true;
}

} // namespace cp
