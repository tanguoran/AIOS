#pragma once

#include "text.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>

// A catalog belongs to one task and authorization scope. The adapter copies
// it together with the candidate scene. Expansion never executes provider code.
// The ordinary node parser still checks every expanded node, port and mark.
namespace cp {
class Prefabs {
    using J = nlohmann::json;
    using S = std::string;
    using Names = std::set<S>;
    using Scope = std::map<S, S>;

    struct Definition {
        J spec;
        Names dependencies;
        unsigned height = 1;
    };
    std::map<S, Definition> entries;
    mutable Names instantiated;

    static bool fail(S& error, const char* code = "invalid_request") {
        error = code;
        return false;
    }
    static bool only(const J& j, std::initializer_list<const char*> keys) {
        if (!j.is_object()) return false;
        for (const auto& p : j.items()) {
            if (std::find(keys.begin(), keys.end(), p.key()) == keys.end()) return false;
        }
        return true;
    }
    static const J& get(const J& obj, std::string_view key) {
        static const J missing;
        auto it = obj.find(key);
        return it == obj.end() ? missing : *it;
    }
    static S str(const J& obj, const S& key) {
        const auto& item = get(obj, key);
        return item.is_string() ? item.get<S>() : S();
    }
    static bool name(const S& s) {
        return !s.empty() && s.size() <= 24 && s.compare(0, 3, "_pf") != 0 &&
            s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == S::npos;
    }
    static bool version(const S& s) {
        size_t at = 0;
        for (int i = 0; i < 3; ++i) {
            auto start = at;
            while (at < s.size() && s[at] >= '0' && s[at] <= '9') ++at;
            if (at == start || at - start > 5 || (at - start > 1 && s[start] == '0')) return false;
            if (i < 2 && (at >= s.size() || s[at++] != '.')) return false;
        }
        return at == s.size();
    }
    static bool finite(const J& j) {
        return j.is_number() && std::isfinite(j.get<double>()) && std::abs(j.get<double>()) <= 1e6;
    }
    // Reserve the expansion marker and alpha-renamed local identifiers. Check
    // even unbound slots, so a nested child cannot forge a private boundary.
    static bool clean(const J& j, unsigned depth = 0, const char** field = nullptr) {
        if (depth > 48 || j.is_discarded() || j.is_binary()) return false;
        if (j.is_number()) return finite(j);
        if (j.is_string()) {
            const auto& s = j.get_ref<const S&>();
            return s.size() <= 160 && aios::valid_text(s) && s.compare(0, 9, "state._pf") != 0;
        }
        if (j.is_object() || j.is_array()) {
            for (const auto& p : j.items()) {
                if (p.key().size() > 80 || !aios::valid_text(p.key()) ||
                    p.key() == "_prefab" || p.key().compare(0, 3, "_pf") == 0 ||
                    (p.key() == "target" && str(j, "target").compare(0, 3, "_pf") == 0)) return false;
                if(!clean(p.value(), depth + 1, field)){
                    if(field&&p.key()=="text"&&p.value().is_string())*field="text";
                    return false;
                }
            }
        }
        return true;
    }
    static bool checkValue(const J& value, const J& rule) {
        const S type = str(rule, "type");
        if (type == "string") return value.is_string() && value.get_ref<const S&>().size() <= 160;
        if (type == "bool") return value.is_boolean();
        if (type == "enum") {
            const auto& list = get(rule, "values");
            return value.is_string() && std::find(list.begin(), list.end(), value) != list.end();
        }
        return finite(value) && (type == "number" || (type == "integer" && value.is_number_integer())) &&
            (!rule.contains("min") || value >= get(rule, "min")) &&
            (!rule.contains("max") || value <= get(rule, "max"));
    }
    static bool property(const J& r) {
        const auto t = str(r, "type");
        if (t == "number" || t == "integer") {
            if (!only(r, {"type", "min", "max", "default"}) ||
                (r.contains("min") && !finite(get(r, "min"))) ||
                (r.contains("max") && !finite(get(r, "max"))) ||
                (r.contains("min") && r.contains("max") && get(r, "min") > get(r, "max"))) return false;
        } else if (t == "enum") {
            const auto& list = get(r, "values");
            if (!only(r, {"type", "values", "default"}) || !list.is_array() ||
                list.empty() || list.size() > 16) return false;
            for (const auto& v : list) if (!v.is_string() || !name(v.get<S>())) return false;
        } else if ((t != "string" && t != "bool") || !only(r, {"type", "default"})) return false;
        return !r.contains("default") || checkValue(get(r, "default"), r);
    }
    static bool schema(const J& d) {
        for (auto field : {"inputs", "props", "slots"}) {
            if (!d.contains(field)) continue;
            const auto& map = get(d, field);
            if (!map.is_object() || map.size() > 16) return false;
            for (const auto& p : map.items()) if (!name(p.key())) return false;
        }
        for (const auto& p : get(d, "props")) if (!property(p)) return false;
        for (const auto& v : get(d, "inputs"))
            if (v != "bool" && v != "number" && v != "text" && v != "angle") return false;
        for (const auto& slot : get(d, "slots")) {
            const auto& types = get(slot, "types");
            if (!only(slot, {"types", "required"}) || !types.is_array() ||
                types.empty() || types.size() > 16 ||
                (slot.contains("required") && !get(slot, "required").is_boolean())) return false;
            for (const auto& v : types) if (!v.is_string() || !name(v.get<S>())) return false;
        }
        const auto& events = get(d, "events");
        if (d.contains("events") && (!events.is_array() || events.size() > 16)) return false;
        Names seen;
        for (const auto& v : events)
            if (!v.is_string() || !name(v.get<S>()) || !seen.insert(v.get<S>()).second) return false;
        return true;
    }
    // Check the type of each declared input at the node that consumes it.
    // The runtime checks the actual source against that same port on commit.
    static S portType(const S& type, const S& port) {
        if (port == "visible") return "bool";
        if (port == "value" && type == "switch") return "bool";
        if (port == "value" && type == "slider") return "number";
        if (port == "text" && type == "text") return "text";
        if (type == "graphic" && port.compare(0, 5, "mark/") == 0) {
            if (port.size() > 8 && port.compare(port.size() - 8, 8, "/visible") == 0) return "bool";
            if (port.size() > 9 && port.compare(port.size() - 9, 9, "/rotation") == 0) return "angle";
        }
        return {};
    }
    struct Ports {
        Names inputs, events, slots;
        std::map<std::pair<S, S>, S> forwarded;
    };
    static bool scan(const J& node, Definition& d, Ports& found, unsigned depth = 1, Names locals = {}) {
        const auto type = str(node, "type");
        if (depth > 16 || !name(type)) return false;
        if (type == "slot") {
            const auto key = str(node, "name");
            return depth > 1 && only(node, {"type", "name"}) && get(d.spec, "slots").contains(key)
                && found.slots.insert(key).second;
        }
        if (type == "prefab") {
            if (!only(node, {"name", "type", "ref", "x", "y", "w", "h", "props", "slots", "events", "bindings"}) ||
                str(node, "ref").empty() || (node.contains("props") && !get(node, "props").is_object())) return false;
            d.dependencies.insert(str(node, "ref"));
        } else {
            static const Names allowed{"text", "title", "label", "rule", "window", "group",
                                       "row", "column", "graphic", "button", "switch", "slider"};
            if (!allowed.count(type) ||
                !only(node, {"type", "name", "x", "y", "w", "h", "gap", "pad", "style", "text",
                             "min", "max", "step", "state", "bindings", "events", "children", "marks"}))
                return false;
            if (node.contains("state")) {
                auto& state = get(node, "state");
                if (!state.is_object() || state.empty() || state.size() > 16) return false;
                for (auto& p : state.items()) {
                    if (!name(p.key())) return false;
                    locals.insert(p.key());
                    if (p.value().is_boolean() || finite(p.value())) continue;
                    const auto prop = str(p.value(), "prop");
                    const auto t = str(get(get(d.spec, "props"), prop), "type");
                    if (p.value().size() != 1 || (t != "bool" && t != "number" && t != "integer")) return false;
                }
            }
        }
        if (node.contains("bindings") && !get(node, "bindings").is_object()) return false;
        for (const auto& p : get(node, "bindings").items()) {
            if (p.value().is_string()) {
                const auto src = p.value().get<S>();
                if (src == "timeA.hms" || src == "timeA.hour" || src == "timeA.minute" ||
                    src == "timeA.second") continue;
                if (src.compare(0, 6, "state.") || !locals.count(src.substr(6))) return false;
                continue;
            }
            const auto key = str(p.value(), "input");
            const S declared = str(get(d.spec, "inputs"), key);
            if (p.value().size() != 1 || declared.empty() ||
                (type != "prefab" && declared != portType(type, p.key()))) return false;
            if (type == "prefab") {
                auto inserted = found.forwarded.emplace(std::make_pair(str(node, "ref"), p.key()), declared);
                if (inserted.first->second != declared) return false;
            }
            found.inputs.insert(key);
        }
        if (node.contains("events") && !get(node, "events").is_object()) return false;
        for (const auto& p : get(node, "events")) {
            if (!p.is_object()) return false;
            if (p.contains("event")) {
                if (p.size() != 1 || !name(str(p, "event"))) return false;
                found.events.insert(str(p, "event"));
            } else if (!only(p, {"route", "target", "map"}) || str(p, "route") != "local" ||
                       !locals.count(str(p, "target"))) return false;
        }
        if (node.contains("children") && !get(node, "children").is_array()) return false;
        if (node.contains("slots") && !get(node, "slots").is_object()) return false;
        for (auto field : {"children", "slots"})
            for (const auto& child : get(node, field))
                if (!scan(child, d, found, depth + 1, locals)) return false;
        return true;
    }
    bool add(const S& owner, const J& defs, S& error) {
        error.clear();
        const bool local = owner == "local";
        if (!defs.is_array() || defs.empty()) return fail(error);
        if (defs.size() > (local ? 2u : 16u) || entries.size() + defs.size() > 32)
            return fail(error, "limit_exceeded");
        if (!clean(defs) || defs.dump().size() > (local ? maxLocalDefinitionsBytes : 65536u)) return fail(error);
        auto candidate = entries;
        for (const auto& raw : defs) {
            if (!only(raw, {"name", "version", "tree", "props", "slots", "events", "inputs", "state"}) ||
                !name(str(raw, "name")) || !schema(raw) ||
                (local ? raw.contains("version") : !version(str(raw, "version")))) return fail(error);
            S ref = owner + "/" + str(raw, "name");
            if (!local) ref += "@" + str(raw, "version");
            if (candidate.count(ref)) return fail(error, "id_conflict");
            Definition def{raw, {}};
            auto& tree = def.spec["tree"];
            if (!tree.is_object() || str(tree, "type") == "slot") return fail(error);
            if (raw.contains("state")) {
                if (tree.contains("state") || !get(raw, "state").is_object()) return fail(error);
                tree["state"] = get(raw, "state");
                def.spec.erase("state");
            }
            Ports found;
            if (!scan(tree, def, found) || found.slots.size() != get(raw, "slots").size() ||
                found.inputs.size() != get(raw, "inputs").size() || found.events.size() != get(raw, "events").size())
                return fail(error, "slot_mismatch");
            for (const auto& key : get(raw, "events"))
                if (!found.events.count(key.get<S>())) return fail(error, "slot_mismatch");
            for (const auto& required : def.dependencies) {
                if (required == ref) return fail(error, "prefab_cycle");
                if (!local && required.compare(0, 6, "local/") == 0) return fail(error, "denied");
                if (!local && required.compare(0, 5, "user/") == 0 &&
                    required.compare(0, owner.size() + 1, owner + "/") != 0) return fail(error, "denied");
                auto dep = candidate.find(required);
                if (dep == candidate.end()) {
                    // A batch may use earlier definitions only. Report a mutual
                    // dependency separately from an otherwise missing version.
                    for (const auto& other : defs) {
                        auto next = owner + "/" + str(other, "name");
                        if (!local) next += "@" + str(other, "version");
                        if (next != required || !schema(other)) continue;
                        Definition check{other, {}};
                        Ports refs;
                        if (scan(get(other, "tree"), check, refs) && check.dependencies.count(ref))
                            return fail(error, "prefab_cycle");
                    }
                    return fail(error, "missing_dependency");
                }
                for (const auto& entry : found.forwarded)
                    if (entry.first.first == required &&
                        str(get(dep->second.spec, "inputs"), entry.first.second) != entry.second)
                        return fail(error, "type_mismatch");
                def.height = std::max(def.height, dep->second.height + 1);
                if (def.height > 4) return fail(error, "limit_exceeded");
            }
            candidate.emplace(ref, std::move(def));
        }
        entries.swap(candidate);
        return true;
    }

    struct Arguments {
        J props = J::object(), inputs = J::object(), events = J::object(), slots = J::object();
    };
    struct Expansion {
        const std::map<S, Definition>& catalog;
        S& error;
        Names used{};
        unsigned count = 0, serial = 0;
        size_t bytes = 0;

        // A property can replace a scalar value, never a key, node, binding
        // descriptor or action. No interpolation in arbitrary strings.
        bool substitute(J& v, const J& props) {
            if (v.is_object() && v.contains("prop")) {
                const S key = str(v, "prop");
                if (v.size() != 1 || !props.contains(key)) return fail(error, "type_mismatch");
                v = get(props, key);
            } else if (v.is_structured()) {
                for (auto& item : v) if (!substitute(item, props)) return false;
            }
            return true;
        }
        bool materialize(J& node, const Arguments& args, Scope names = {}) {
            if (node.contains("state")) {
                auto& old = node["state"];
                if (!old.is_object()) return fail(error);
                auto values = J::object();
                for (const auto& p : old.items()) {
                    if (!name(p.key())) return fail(error);
                    const auto id = "_pf" + std::to_string(++serial);
                    values[id] = p.value();
                    names[p.key()] = id;
                }
                old = std::move(values);
            }
            for (const auto& p : node.items()) {
                const auto& key = p.key();
                if (key == "children" || key == "slots" || key == "bindings" || key == "events") continue;
                if (!substitute(p.value(), args.props)) return false;
            }
            for (auto field : {"bindings", "events"}) {
                if (!node.contains(field)) continue;
                auto& ports = node[field];
                if (!ports.is_object()) return fail(error);
                const bool input = S(field) == "bindings";
                for (auto& value : ports) {
                    const S key = str(value, input ? "input" : "event");
                    if (!key.empty()) {
                        const auto& sources = input ? args.inputs : args.events;
                        if (value.size() != 1 || !sources.contains(key)) return fail(error, "slot_mismatch");
                        value = get(sources, key);
                    } else if (input) {
                        if (!value.is_string()) return fail(error, "type_mismatch");
                        const S text = value.get<S>();
                        if (text.compare(0, 6, "timeA.") == 0) continue;
                        if (text.compare(0, 6, "state.") || !names.count(text.substr(6))) return fail(error, "denied");
                        value = "state." + names.at(text.substr(6));
                    } else {
                        S target = str(value, "target");
                        if (str(value, "route") != "local" || !names.count(target)) return fail(error, "denied");
                        value["target"] = names.at(target);
                    }
                }
            }
            // Slot contents belong to the caller. Never substitute against the
            // receiving prefab's private names or interpret a second template.
            for (auto field : {"children", "slots"}) {
                if (!node.contains(field)) continue;
                auto& children = node[field];
                for (auto it = children.begin(); it != children.end();) {
                    if (str(*it, "type") == "slot") {
                        const auto key = str(*it, "name");
                        if (!args.slots.contains(key)) {
                            it = children.erase(it);
                            continue;
                        }
                        *it = get(args.slots, key);
                    } else if (!materialize(*it, args, names)) return false;
                    ++it;
                }
            }
            return true;
        }

        bool expand(J& node, unsigned depth = 1, unsigned levels = 0) {
            if (!node.is_object()) return fail(error);
            if (depth > 16 || ++count > 512) return fail(error, "limit_exceeded");
            const auto type = str(node, "type");
            if (type == "slot") return fail(error, "slot_mismatch");
            if (type != "prefab") {
                if (node.contains("children")) {
                    if (!node["children"].is_array()) return fail(error);
                    for (auto& child : node["children"])
                        if (!expand(child, depth + 1, levels)) return false;
                }
                return true;
            }
            if (levels >= 4) return fail(error, "limit_exceeded");
            if (!only(node, {"name", "type", "ref", "x", "y", "w", "h", "props", "slots", "events", "bindings"}))
                return fail(error);
            const auto ref = str(node, "ref");
            auto target = catalog.find(ref);
            if (target == catalog.end()) return fail(error, "missing_dependency");
            const auto& def = target->second.spec;
            used.insert(ref);
            Arguments args;
            for (auto field : {"props", "slots", "events", "bindings"}) {
                if (!node.contains(field)) continue;
                if (!node[field].is_object()) return fail(error, "type_mismatch");
                for (const auto& item : node[field].items()) {
                    if (S(field) == "events") {
                        const auto& names = get(def, "events");
                        if (std::find(names.begin(), names.end(), item.key()) == names.end())
                            return fail(error, "slot_mismatch");
                    } else if (!get(def, S(field) == "bindings" ? "inputs" : field).contains(item.key()))
                        return fail(error, "slot_mismatch");
                }
            }
            for (const auto& p : get(def, "props").items()) {
                const auto& value = get(node, "props").contains(p.key())
                    ? get(get(node, "props"), p.key()) : get(p.value(), "default");
                if (!checkValue(value, p.value())) return fail(error, "type_mismatch");
                args.props[p.key()] = value;
            }
            for (const auto& p : get(def, "inputs").items()) {
                const auto& value = get(get(node, "bindings"), p.key());
                if (!value.is_string()) return fail(error, "slot_mismatch");
                const auto key = value.get<S>();
                if (key.compare(0, 6, "state.") && key.compare(0, 6, "timeA.")) return fail(error, "denied");
                args.inputs[p.key()] = value;
            }
            for (const auto& p : get(def, "events")) {
                const auto key = p.get<S>();
                const auto& event = get(get(node, "events"), key);
                if (!only(event, {"route", "target", "map"}) || str(event, "route") != "local" ||
                    str(event, "target").empty()) return fail(error, "denied");
                args.events[key] = event;
            }
            for (const auto& p : get(def, "slots").items()) {
                const auto& child = get(get(node, "slots"), p.key());
                if (child.is_null() && !get(node, "slots").contains(p.key()) && get(p.value(), "required") != true) continue;
                const auto& types = get(p.value(), "types");
                if (std::find(types.begin(), types.end(), str(child, "type")) == types.end())
                    return fail(error, "slot_mismatch");
                args.slots[p.key()] = child;
            }
            const auto& tree = get(def, "tree");
            bytes += tree.dump().size();
            if (bytes > 65536) return fail(error, "limit_exceeded");
            J result = tree;
            if (!materialize(result, args) || !expand(result, depth, levels + 1)) return false;
            for (auto key : {"x", "y", "w", "h"}) if (node.contains(key)) result[key] = node[key];
            if (node.contains("name")) result["name"] = node["name"];
            else result.erase("name");
            result["_prefab"] = ref;
            node = std::move(result);
            return true;
        }
    };

    // Only definitions can be exported. Never traverse an instance, where
    // props, binding targets, focus and received data have already resolved.
    // Lift all literal display text into new, required inputs. Refuse to
    // export unknown fields rather than guessing which values are sensitive.
    struct Template {
        J& def;
        unsigned serial = 0;
        void lift(J& text) {
            S key;
            do key = "caption" + std::to_string(++serial);
            while (get(def, "props").contains(key));
            def["props"][key] = {{"type", "string"}};
            text = {{"prop", key}};
        }
        bool normalize(J& node) {
            if (!only(node, {"type", "name", "ref", "x", "y", "w", "h", "gap", "pad",
                             "min", "max", "step", "style", "text", "props", "slots",
                             "bindings", "state", "events", "children", "marks"})) return false;
            if (str(node, "type") == "slot") return only(node, {"type", "name"});
            node.erase("name");
            if (node.contains("text") && node["text"].is_string()) lift(node["text"]);
            if (node.contains("props")) for (auto& prop : node["props"]) if (prop.is_string()) lift(prop);
            if (node.contains("marks")) {
                if (!node["marks"].is_array()) return false;
                for (auto& m : node["marks"]) {
                    if (!only(m, {"type", "key", "x", "y", "x1", "x2", "y1", "y2", "w", "h", "cx", "cy",
                                  "r", "radius", "text", "size", "align", "fill", "stroke", "width",
                                  "opacity", "pivot", "rotation"})) return false;
                    if (m.contains("text") && m["text"].is_string()) lift(m["text"]);
                }
            }
            if (node.contains("bindings")) {
                for (auto& binding : node["bindings"]) {
                    if (!binding.is_string()) continue;
                    const auto src = binding.get<S>();
                    if (!src.compare(0, 6, "state.") && name(src.substr(6))) continue;
                    if (src != "timeA.hour" && src != "timeA.minute" &&
                        src != "timeA.second" && src != "timeA.hms") return false;
                    S key;
                    do key = "source" + std::to_string(++serial);
                    while (get(def, "inputs").contains(key));
                    def["inputs"][key] = src == "timeA.hms" ? "text" : "angle";
                    binding = {{"input", key}};
                }
            }
            for (const auto& event : get(node, "events")) {
                if (event.contains("event")) continue;
                if (!only(event, {"route", "target", "map"}) ||
                    str(event, "route") != "local" || !name(str(event, "target"))) return false;
            }
            for (auto field : {"children", "slots"})
                if (node.contains(field))
                    for (auto& child : node[field]) if (!normalize(child)) return false;
            return true;
        }
    };
public:
    static constexpr std::size_t maxLocalDefinitionsBytes = 8 * 1024;

    // Task-local only. No model-facing method can register another provider.
    bool define(const J& defs, S& error) { return add("local", defs, error); }
    bool used(const S& ref) const { return instantiated.count(ref) != 0; }
    bool expand(J& node, S& error, const char** field=nullptr) const {
        error.clear();
        if (!clean(node,0,field)) return fail(error);
        auto candidate = node;
        Expansion pass{entries, error};
        if (!pass.expand(candidate)) return false;
        if (candidate.dump().size() > 65536) return fail(error, "limit_exceeded");
        instantiated.insert(pass.used.begin(), pass.used.end());
        node = std::move(candidate);
        return true;
    }
    J discover() const {
        J list = J::array();
        for (const auto& p : entries) {
            auto desc = J{{"ref", p.first}};
            const auto& spec = p.second.spec;
            // Describe a fixed instance footprint, never its private children.
            const auto& root = get(spec, "tree");
            if (get(root,"w").is_number_integer() && get(root,"h").is_number_integer()
                    && get(root,"w")>0 && get(root,"h")>0)
                desc["intrinsic_vu"] = J::array({get(root,"w"),get(root,"h")});
            for (auto key : {"props", "slots", "inputs", "events"})
                if (spec.contains(key)) desc[key] = get(spec, key);
            if (desc.contains("props")) {
                for (auto& rule : desc["props"]) if (str(rule, "type") == "string") rule.erase("default");
            }
            list.push_back(std::move(desc));
        }
        return list;
    }
    bool install(const S& owner, const J& defs, S& error) {
        if (owner != "system/aios" &&
            (owner.compare(0, 4, "app/") || !name(owner.substr(4)))) return fail(error, "denied");
        return add(owner, defs, error);
    }

    // Trusted, per-user operations only. The caller previews the sanitized
    // package, obtains confirmation, then persists it via its own Core channel.
    bool exportUser(const S& ref, const S& label, const S& ver, J& package, S& error) const {
        auto item = entries.find(ref);
        if (ref.compare(0, 6, "local/") || item == entries.end() || !used(ref) ||
            !name(label) || !version(ver)) return fail(error, "denied");
        for (const auto& dep : item->second.dependencies)
            if (!dep.compare(0, 6, "local/")) return fail(error, "missing_dependency");
        auto def = item->second.spec;
        def["name"] = label;
        def["version"] = ver;
        if (def.contains("props"))
            for (auto& p : def["props"]) if (str(p, "type") == "string") p.erase("default");
        def["tree"].erase("x");
        def["tree"].erase("y");
        Template sanitizer{def};
        if (!sanitizer.normalize(def["tree"])) return fail(error, "denied");
        auto check = *this;
        if (!check.add("user/preview", J::array({def}), error)) return false;
        package = std::move(def);
        return true;
    }
    bool restoreUser(const S& owner, const J& package, S& error) {
        if (owner.compare(0, 5, "user/") || !name(owner.substr(5)) || !clean(package) ||
            !get(package, "tree").is_object() || !schema(package) || package.contains("state") ||
            get(package, "tree").contains("x") || get(package, "tree").contains("y")) return fail(error, "denied");
        auto checked = package;
        Template sanitizer{checked};
        if (!sanitizer.normalize(checked["tree"]) || checked != package) return fail(error, "denied");
        for (const auto& p : get(package, "props"))
            if (str(p, "type") == "string" && p.contains("default")) return fail(error, "denied");
        return add(owner, J::array({package}), error);
    }
};
} // namespace cp
