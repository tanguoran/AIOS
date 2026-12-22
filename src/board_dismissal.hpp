#pragma once

#include "ai_tools.hpp"
#include "result_verification.hpp"
#include <map>
#include <set>

namespace ai {

// A decision can narrow the frame's candidates to one atomic batch. Only
// this batch reaches the executor, which must present the complete set.
struct BoardDismissal {
    bool requested=false;
    std::map<std::string,ViewIdentity> targets;
    std::vector<cp::Id> removed;

    Json references()const{
        auto refs=Json::array();
        for(const auto& entry:targets)refs.push_back(entry.first);
        return refs;
    }
    Json tool()const{
        Json list={{"type","array"},{"items",{{"type","string"},{"enum",references()}}},
                   {"uniqueItems",true},{"minItems",1},{"maxItems",targets.size()}};
        Json schema={{"type","object"},{"properties",{{"targets",list}}},{"additionalProperties",false}};
        if(targets.size()>1)schema["required"]={"targets"};
        return {{"type","function"},{"function",{
            {"name","canvas_dismiss"},
            {"description","Close the entire authorized set of whiteboard views in one atomic action. "
                           "Copy all board.dismiss_targets into targets. No stored data is deleted."},
            {"parameters",schema}}}};
    }
    // Return only the identities that may be submitted. An invalid batch
    // must never leave a partially validated list for the caller to use.
    std::vector<ViewIdentity> resolve(const Json& arguments)const{
        if(targets.empty()||!arguments.is_array()||arguments.empty()||arguments.size()>targets.size())
            return {};
        std::set<std::string> seen;
        for(const auto& args:arguments){
            if(!args.is_object())return {};
            // Compatibility with the original single-window tool.
            if(args.empty()&&targets.size()==1&&arguments.size()==1)
                return {targets.begin()->second};
            if(args.size()!=1||!args.contains("targets"))return {};
            const auto& refs=args.at("targets");
            if(!refs.is_array()||refs.empty()||refs.size()>targets.size())return {};
            for(const auto& ref:refs){
                if(!ref.is_string())return {};
                const auto& name=ref.get_ref<const std::string&>();
                if(!targets.count(name)||!seen.insert(name).second)return {};
            }
        }
        if(seen.size()!=targets.size())return {};
        std::vector<ViewIdentity> result;
        for(const auto& ref:seen)result.push_back(targets.at(ref));
        return result;
    }
    bool accepts(const Json& arguments)const{return !resolve(arguments).empty();}
};
} // namespace ai
