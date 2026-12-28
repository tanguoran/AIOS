// Design check for the proposed catalog only. No filesystem backend or inference.
#include "capability_registry.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <set>

using aios::mcp::Json;

int main() {
    std::ifstream input("/test-file-tools.json");
    const auto catalog=Json::parse(input,nullptr,false);
    assert(catalog.is_array() && catalog.size()==9);
    std::set<std::string> expected={"roots","browse","search","stat","read","show","plan","apply","status"};
    Json local=Json::array();
    for (const auto& tool:catalog) {
        const auto name=tool.at("name").get<std::string>();
        const std::string prefix="system_files_";
        assert(name.find(prefix)==0 && expected.erase(name.substr(prefix.size()))==1);
        const bool mutating=name=="system_files_show" || name=="system_files_apply";
        assert(tool.at("annotations").at("readOnlyHint")==!mutating);
        const auto& schema=tool.at("inputSchema");
        assert(schema.at("additionalProperties")==false);
        for (const auto& key:{"path","owner","uid","grant","confirmed","command"})
            assert(!schema.at("properties").contains(key));
        if (name=="system_files_roots" || name=="system_files_show") local.push_back(tool);
    }
    assert(expected.empty() && local.size()==2);
    bool authorized=true;
    unsigned calls=0;
    auto fixture=[&](const std::string& name,const Json& args)->Json {
        ++calls;
        if (name=="system_files_show" && args==Json{{"mode","home"}})
            return {{"status","ok"},{"visible",true}};
        if (name=="system_files_browse" && authorized && args==Json{{"folder_ref","project"}})
            return {{"status","ok"},{"items",Json::array({"review"})}};
        return {{"status","rejected"},{"error","scope_denied"}};
    };
    ai::CapabilityRegistry granted, limited;
    assert(granted.attach("system.files",catalog,fixture));
    assert(limited.attach("system.files",local,fixture));
    assert(granted.list()==catalog && limited.list()==local && calls==0);
    const auto functions=granted.functions();
    for (size_t i=0;i<catalog.size();++i) {
        const auto& fn=functions.at(i).at("function");
        assert(fn.at("name")==catalog.at(i).at("name"));
        assert(fn.at("parameters")==catalog.at(i).at("inputSchema"));
    }
    const Json query={{"folder_ref","project"}};
    assert(limited.invoke("system_files_show",{{"mode","home"}}).at("visible")==true);
    assert(limited.invoke("system_files_browse",query).at("error")=="unknown_tool" && calls==1);
    assert(granted.invoke("system_files_browse",query).at("status")=="ok" && calls==2);
    authorized=false;
    assert(granted.invoke("system_files_browse",query).at("error")=="scope_denied" && calls==3);
    std::puts("FILES proposed MCP=9 UI-only=2 adapter=equal synthetic-revocation=denied");
}
