#pragma once

#include "ai_tools.hpp"
#include "result_verification.hpp"
#include <map>
#include <set>

namespace ai {

// Exact matches form an atomic set. For a description, the model must
// explicitly choose just one of the displayed, publicly titled candidates.
struct BoardDismissal {
    bool requested=false, ambiguous=false, chooseOne=false, alreadyClosed=false;
    size_t matched=0, pinned=0;
    std::map<std::string,ViewIdentity> targets;
    std::vector<cp::Id> removed;

    void offer(cp::Id turn,const cp::Node& root){
        auto ref="d"+std::to_string(turn)+"_"+std::to_string(targets.size()+1);
        targets.emplace(ref,ViewIdentity::from(root));
    }
    bool allPresented(const Json& board)const{
        if(!board.is_object()||!board.value("complete",false)||!board.value("frame_ready",false)||
           !board.contains("windows")||!board.at("windows").is_array())return false;
        std::set<std::string> seen;
        for(const auto& view:board.at("windows")){
            if(!view.contains("dismiss_ref"))continue;
            auto ref=view.value("dismiss_ref",std::string{});
            if(!view.contains("title")||view.value("pinned",false)||view.value("obscured",false)||
               !targets.count(ref)||!seen.insert(ref).second)return false;
        }
        return !seen.empty()&&seen.size()==targets.size();
    }
    Json references()const{
        auto refs=Json::array();
        for(const auto& entry:targets)refs.push_back(entry.first);
        return refs;
    }
    Json tool()const{
        Json list={{"type","array"},{"items",{{"type","string"},{"enum",references()}}},
                   {"uniqueItems",true},{"minItems",1},{"maxItems",chooseOne?1:targets.size()}};
        Json schema={{"type","object"},{"properties",{{"targets",list}}},{"additionalProperties",false}};
        if(chooseOne||targets.size()>1)schema["required"]={"targets"};
        return {{"type","function"},{"function",{
            {"name","canvas_dismiss"},
            {"description",chooseOne?
                           "Close one matching whiteboard window. Pass only its dismiss_ref in targets. "
                           "If the description does not identify a unique window, ask the user instead.":
                           "Close the entire authorized set of whiteboard views in one atomic action. "
                           "Copy all board.dismiss_targets into targets. No stored data is deleted."},
            {"parameters",schema}}}};
    }
    // Return only the identities that may be submitted. An invalid batch
    // must never leave a partially validated list for the caller to use.
    std::vector<ViewIdentity> resolve(const Json& arguments)const{
        if(targets.empty()||!arguments.is_array()||arguments.empty()||arguments.size()>targets.size())
            return {};
        if(chooseOne&&arguments.size()!=1)return {};
        std::set<std::string> seen;
        for(const auto& args:arguments){
            if(!args.is_object())return {};
            // Compatibility with the original single-window tool.
            if(!chooseOne&&args.empty()&&targets.size()==1&&arguments.size()==1)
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
        if(seen.size()!=(chooseOne?1:targets.size()))return {};
        std::vector<ViewIdentity> result;
        for(const auto& ref:seen)result.push_back(targets.at(ref));
        return result;
    }
    bool accepts(const Json& arguments)const{return !resolve(arguments).empty();}
};
} // namespace ai
