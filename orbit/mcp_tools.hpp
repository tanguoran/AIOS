#pragma once
#include "controls.hpp"

namespace orbit {

// Pure projection from the app's public control catalog. Deliberately not a
// Session: no tab state, editor value, navigation target or action handle.
struct McpView {
    using Json=nlohmann::json;
    char mode=0;
    std::string layout;
    bool bound=false, displayed=false;
    canvas::scene::Viewport viewport{};

    bool available() const {
        return (mode=='A'||mode=='B')&&viewport.width>0&&viewport.height>0;
    }
    Json tools() const {
        if(!available())return Json::array();
        const Json none={{"type","object"},{"properties",Json::object()},{"additionalProperties",false}};
        const Json hints={{"readOnlyHint",true}};
        return Json::array({
            {{"name","orbit_status"},
             {"description","Read Orbit's binding mode, current layout, control display receipt and "
                            "viewport in VU. No page data. Does not navigate or change controls."},
             {"inputSchema",none},{"annotations",hints}},
            {{"name","orbit_controls"},
             {"description","List Orbit Canvas 0.3 prefabs, variants and any publicly bindable control "
                            "ports. Read-only. Use canvas_layout for authorized layout changes."},
             {"inputSchema",none},{"annotations",hints}}
        });
    }
    // canvas_layout already carries the full schema. Supply only the choice
    // criteria and layout constraints that the schema cannot communicate.
    std::string layoutGuide(canvas::scene::Viewport minimum) const {
        if(!available())return {};
        std::string text="Orbit layout="+layout+". ";
        for(const auto& p:catalog().prefabs){
            if(p.content.empty()||p.variants.empty())continue;
            text+="For a preset use exactly {\"version\":\"0.3\",\"ref\":\""+p.ref+
                "\",\"variant\":\""+p.variants.front().name+"\"}. Choose variant: ";
            for(const auto& v:p.variants)text+=v.name+" ("+v.description+"). ";
        }
        text+="Custom scenes use version 0.3, integer width, height and nodes. "
              "Include one page, avoid overlap, never supply input values, scripts or URLs. "
              "Embedded prefab rows need a separate page and cannot be styled. ";
        text+=mode=='B'?"Use prebound prefabs and decorations only. Never bind private ports.":
            "Use each binding once. tabA.page is a surface, tabA.address a text_input, other ports "
            "buttons. tabA.go requires tabA.address. Floating controls require overlay=true.";
        return text+catalog().hint(viewport,minimum);
    }
    Json call(const std::string& name,const Json& args) const {
        if(!available())return {{"status","rejected"},{"error","stale"}};
        if(!args.is_object()||!args.empty())return {{"status","rejected"},{"error","invalid_arguments"}};
        Json result={{"status","ok"},{"mode",std::string(1,mode)}};
        if(name=="orbit_status"){
            result["layout"]=layout;
            result["bound"]=bound;
            result["controls_displayed"]=bound&&displayed;
            result["viewport_vu"]={{"width",viewport.width},{"height",viewport.height}};
        }else if(name=="orbit_controls"){
            result["version"]="0.3";
            auto& prefabs=result["prefabs"]=Json::array();
            for(const auto& p:catalog().prefabs){
                Json item={{"ref",p.ref},{"description",p.description},
                           {"full_view",!p.content.empty()&&p.hasRow()}};
                if(p.variants.empty()&&p.hasRow())item["variants"]={"normal","compact"};
                for(const auto& variant:p.variants)item["variants"].push_back(variant.name);
                prefabs.push_back(std::move(item));
            }
            // Prebound apps never export internal port IDs, even when the
            // same binary also supports free bindings in another mode.
            if(mode=='A'){
                auto& ports=result["ports"]=Json::array();
                for(const auto& port:catalog().ports)if(port.exposed)ports.push_back(port.item.id);
            }
        }else return {{"status","rejected"},{"error","unknown_tool"}};
        return result;
    }
};
} // namespace orbit
