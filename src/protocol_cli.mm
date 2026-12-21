// Host-only JSON Lines adapter. Each process owns a private, unrendered scene.
#import <Foundation/Foundation.h>
#include "protocol.hpp"
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <utility>

namespace {
using Dict = NSDictionary<NSString*, id>*;
constexpr size_t lineLimit = 65536;

bool only(Dict obj, NSArray<NSString*>* fields) {
    if (![obj isKindOfClass:NSDictionary.class]) return false;
    for (NSString* key in obj) if (![fields containsObject:key]) return false;
    return true;
}

bool text(NSString* s, std::string& out) {
    if (![s isKindOfClass:NSString.class] || !s.UTF8String) return false;
    out.assign(s.UTF8String);
    return out.size() == [s lengthOfBytesUsingEncoding:NSUTF8StringEncoding];
}

bool boolean(id v) {
    return v && CFGetTypeID((__bridge CFTypeRef)v) == CFBooleanGetTypeID();
}

template<class T>
bool integer(NSNumber* v, T& out) {
    if (![v isKindOfClass:NSNumber.class] || boolean(v) ||
        CFNumberIsFloatType((__bridge CFNumberRef)v)) return false;
    // IDs fit losslessly in the conventional JSON safe-integer range.
    auto n = v.longLongValue;
    if (n != v.doubleValue || n < (std::is_signed_v<T> ? -65536LL : 0LL) ||
        n > (std::is_signed_v<T> ? 65536LL : 9007199254740991LL)) return false;
    out = static_cast<T>(n);
    return true;
}

bool properties(Dict obj, cp::Node& node) {
    if (id visible = obj[@"visible"]) {
        if (!boolean(visible)) return false;
        node.visible = [visible boolValue];
    }
    return (!obj[@"x"] || integer(obj[@"x"], node.box.x)) &&
           (!obj[@"y"] || integer(obj[@"y"], node.box.y)) &&
           (!obj[@"w"] || integer(obj[@"w"], node.box.w)) &&
           (!obj[@"h"] || integer(obj[@"h"], node.box.h)) &&
           (!obj[@"text"] || text(obj[@"text"], node.text)) &&
           (!obj[@"style"] || text(obj[@"style"], node.style));
}

bool bindings(Dict obj, cp::Node& node) {
    return (!obj[@"data"] || text(obj[@"data"], node.data)) &&
           (!obj[@"action"] || text(obj[@"action"], node.action));
}

bool subtree(Dict obj, cp::Node& node, const cp::Catalog& limits, unsigned& count, unsigned depth) {
    if (depth > limits.maxDepth || ++count > limits.maxNodes ||
        !only(obj, @[@"type", @"name", @"x", @"y", @"w", @"h", @"pad", @"gap",
                     @"text", @"style", @"data", @"action", @"visible", @"children"]) ||
        !text(obj[@"type"], node.type) || (obj[@"name"] && !text(obj[@"name"], node.name)) ||
        !properties(obj, node) || !bindings(obj, node) ||
        (obj[@"pad"] && !integer(obj[@"pad"], node.pad)) ||
        (obj[@"gap"] && !integer(obj[@"gap"], node.gap))) return false;
    if (NSArray* children = obj[@"children"]) {
        if (![children isKindOfClass:NSArray.class]) return false;
        for (Dict child in children)
            if (!subtree(child, node.children.emplace_back(), limits, count, depth + 1)) return false;
    }
    return true;
}

bool operation(Dict obj, cp::Op& op, const cp::Catalog& limits, unsigned& count) {
    if (![obj isKindOfClass:NSDictionary.class] || !text(obj[@"kind"], op.kind)) return false;
    if (op.kind == "clear") return only(obj, @[@"kind"]);
    if (!integer(obj[@"target"], op.target)) return false;
    if (op.kind == "create")
        return only(obj, @[@"kind", @"target", @"node"]) &&
               subtree(obj[@"node"], op.node, limits, count, 1);
    if (op.kind == "patch") {
        Dict set = obj[@"set"];
        NSArray* fields = @[@"x", @"y", @"w", @"h", @"text", @"style", @"visible"];
        if (!only(obj, @[@"kind", @"target", @"set"]) || !only(set, fields) ||
            !set.count || !properties(set, op.node)) return false;
        // Stable field order keeps a retried request independent of JSON key order.
        for (NSString* field in fields)
            if (set[field]) op.fields.emplace_back(field.UTF8String);
        return true;
    }
    if (op.kind == "move")
        return only(obj, @[@"kind", @"target", @"parent", @"x", @"y"]) &&
               integer(obj[@"parent"], op.parent) && integer(obj[@"x"], op.node.box.x) &&
               integer(obj[@"y"], op.node.box.y);
    if (op.kind == "bind")
        return only(obj, @[@"kind", @"target", @"data", @"action"]) &&
               (obj[@"data"] || obj[@"action"]) && bindings(obj, op.node);
    return (op.kind == "unbind" || op.kind == "remove") && only(obj, @[@"kind", @"target"]);
}

NSString* string(const std::string& s) { return [NSString stringWithUTF8String:s.c_str()]; }

NSArray* names(const std::vector<std::string>& values) {
    auto result = [NSMutableArray array];
    for (const auto& v : values) [result addObject:string(v)];
    return result;
}

Dict box(cp::Box b) { return @{@"x":@(b.x), @"y":@(b.y), @"w":@(b.w), @"h":@(b.h)}; }

Dict inspect(const cp::Node& n) {
    auto children = [NSMutableArray array];
    for (const auto& child : n.children) [children addObject:inspect(child)];
    return @{@"id":@(n.id), @"name":string(n.name), @"type":string(n.type),
             @"box":box(n.box), @"bounds":box(n.bounds), @"children":children,
             @"text":string(n.text), @"style":string(n.style), @"data":string(n.data),
             @"action":string(n.action), @"visible":@(n.visible), @"pad":@(n.pad), @"gap":@(n.gap)};
}

Dict reject(NSString* error) { return @{@"status":@"rejected", @"error":error}; }

Dict dispatch(Dict obj, cp::Runtime& runtime) {
    const auto& c = runtime.discover();
    if (![obj isKindOfClass:NSDictionary.class] || ![obj[@"tool"] isKindOfClass:NSString.class])
        return reject(@"invalid_request");
    NSString* tool = obj[@"tool"];
    if ([tool isEqualToString:@"canvas.discover"] && only(obj, @[@"tool"])) {
        return @{@"status":@"ok", @"version":string(c.version), @"viewport_rev":@(c.viewport),
                 @"area":box(c.area), @"types":names(c.types), @"ops":names(c.ops),
                 @"styles":names(c.styles), @"data":names(c.data), @"actions":names(c.actions),
                 @"limits":@{@"ops":@(c.maxOps), @"nodes":@(c.maxNodes),
                             @"depth":@(c.maxDepth), @"bytes":@(c.maxBytes)}};
    }
    if ([tool isEqualToString:@"canvas.inspect"] && only(obj, @[@"tool"])) {
        auto s = runtime.inspect();
        return @{@"status":@"ok", @"scene_rev":@(s.revision), @"viewport_rev":@(s.viewport),
                 @"root":inspect(s.root)};
    }
    cp::Request r;
    r.assist = true;
    NSArray* ops = obj[@"ops"];
    if (![tool isEqualToString:@"canvas.apply"] ||
        !only(obj, @[@"tool", @"version", @"request_id", @"base_rev", @"viewport_rev",
                     @"purpose", @"fallback", @"ops"]) ||
        (obj[@"version"] && !text(obj[@"version"], r.version)) ||
        !integer(obj[@"request_id"], r.request) || !r.request ||
        !integer(obj[@"base_rev"], r.base) || !integer(obj[@"viewport_rev"], r.viewport) ||
        !text(obj[@"purpose"], r.purpose) || !text(obj[@"fallback"], r.fallback) ||
        ![ops isKindOfClass:NSArray.class] || !ops.count) return reject(@"invalid_request");
    if (ops.count > c.maxOps) return reject(@"limit_exceeded");
    unsigned count = 0;
    for (Dict op in ops) {
        if (!operation(op, r.ops.emplace_back(), c, count)) return reject(@"invalid_request");
    }
    auto result = runtime.apply(r);
    auto created = [NSMutableDictionary dictionary];
    for (const auto& [name, handle] : result.created) created[string(name)] = @(handle);
    return @{@"request_id":@(r.request), @"status":string(result.status),
             @"scene_rev":@(result.revision), @"created":created, @"replay":@(result.replay),
             @"failed_op":@(result.failedOp), @"error":string(result.error)};
}

bool respond(const char* line, size_t size, cp::Runtime& runtime) {
    Dict reply;
    if (size > lineLimit) {
        reply = reject(@"limit_exceeded");
    } else if (std::memchr(line, 0, size)) {
        // Do not allow Foundation to silently interpret a binary line as UTF-16.
        reply = reject(@"invalid_json");
    } else {
        NSData* bytes = [NSData dataWithBytes:line length:size];
        id obj = [NSJSONSerialization JSONObjectWithData:bytes options:0 error:nullptr];
        reply = obj ? dispatch(obj, runtime) : reject(@"invalid_json");
    }
    auto data = [NSJSONSerialization dataWithJSONObject:reply options:NSJSONWritingSortedKeys
                                                 error:nullptr];
    return data && std::fwrite(data.bytes, 1, data.length, stdout) == data.length &&
           std::putchar('\n') != EOF && std::fflush(stdout) == 0;
}
} // namespace

int main() {
    cp::Catalog catalog;
    // These are inert references from the guest's clock demo, never real handles.
    catalog.styles = {"sky", "caption", "clock", "toggle", "glass"};
    catalog.data = {"time.jst", "alarm.workday"};
    catalog.actions = {"alarm", "settings"};
    cp::Runtime runtime(std::move(catalog));
    char line[lineLimit];
    size_t size = 0;
    for (;;) {
        int ch = std::getchar();
        if (ch == EOF && !size) break;
        if (ch == '\n' || ch == EOF) {
            @autoreleasepool {
                if (!respond(line, size, runtime)) return 1;
            }
            size = 0;
        } else if (size < lineLimit) {
            line[size++] = static_cast<char>(ch);
        } else {
            // Drain one oversized line without growing memory or executing its tail.
            size = lineLimit + 1;
        }
    }
    return std::ferror(stdin) ? 1 : 0;
}
