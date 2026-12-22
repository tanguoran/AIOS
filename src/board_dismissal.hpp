#pragma once

#include "ai_tools.hpp"
#include "result_verification.hpp"
#include <map>
#include <set>

namespace ai {

// One turn, one set of displayed roots, one transaction. The provider can
// echo these references in a list or partition the list across tool calls.
struct BoardDismissal {
    bool requested=false, ambiguous=false;
    size_t matched=0, pinned=0;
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
    bool accepts(const Json& arguments)const{
        if(targets.empty()||!arguments.is_array()||arguments.empty()||arguments.size()>targets.size())
            return false;
        std::set<std::string> seen;
        for(const auto& args:arguments){
            if(!args.is_object())return false;
            // Compatibility with the original single-window tool.
            if(args.empty())return targets.size()==1&&arguments.size()==1;
            if(args.size()!=1||!args.contains("targets"))return false;
            const auto& refs=args.at("targets");
            if(!refs.is_array()||refs.empty()||refs.size()>targets.size())return false;
            for(const auto& ref:refs){
                if(!ref.is_string())return false;
                const auto& name=ref.get_ref<const std::string&>();
                if(!targets.count(name)||!seen.insert(name).second)return false;
            }
        }
        return seen.size()==targets.size();
    }
};
} // namespace ai
