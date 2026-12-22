#include "presentation_plan.hpp"
#include "board_query.hpp"
#include "board_dismissal.hpp"
#include "turn_recovery.hpp"
#include <cassert>
#include <cstdio>

int main(){
    using namespace ai;
    BoardMentions pair("Can you see Team Notes and Clock?");
    pair.add(9,"Clock");
    pair.add(8,"Team");
    pair.add(7,"Team Notes");
    pair.resolve();
    assert(pair.order.size()==2&&pair.order.at(7)==1&&pair.order.at(9)==2);
    BoardMentions duplicate("Where is Memos?");
    duplicate.add(7,"Memos");
    duplicate.add(8,"Memo");
    duplicate.add(9,"Memos");
    duplicate.resolve();
    assert(duplicate.order.size()==2&&duplicate.order.at(7)==1&&duplicate.order.at(9)==1);
    BoardMentions unmatched("What is a Clockwork mechanism?");
    unmatched.add(4,"Clock");
    unmatched.resolve();
    assert(unmatched.order.empty());
    BoardDismissal grant;
    grant.targets["d5_1"]={11,1,3};
    auto empty=Json::array({Json::object()});
    assert(grant.accepts(empty));
    grant.targets["d5_2"]={12,1,3};
    assert(!grant.accepts(empty));
    assert(grant.accepts(Json::parse(R"([{"targets":["d5_2","d5_1"]}])")));
    assert(grant.accepts(Json::parse(R"([{"targets":["d5_1"]},{"targets":["d5_2"]}])")));
    for(auto args:{R"([])",R"([{"targets":["d5_1"]}])",R"([{"targets":["d5_1","d5_1"]}])",
                   R"([{"targets":["d5_1"]},{"targets":["d5_1","d5_2"]}])",
                   R"([{"targets":["d5_1"]},{"targets":["d4_2"]}])",
                   R"([{"targets":[11,12]}])",R"([{"targets":["d5_1","d5_2"],"extra":true}])",
                   R"([{"targets":["d5_1"]},{}])",R"([null])",R"([{"targets":"all"}])"})
        assert(!grant.accepts(Json::parse(args)));
    for(auto name:{"canvas_dismiss","canvas_apply","system_time"}){
        Request request;
        request.tools=Json::array({{{"function",{{"name",name}}}}});
        auto parallel=Json::array({request.tools.at(0),request.tools.at(0)});
        TurnRecovery recovery;
        recovery.resumed=true;
        assert(recovery.allows(request,parallel)==(std::string(name)!="system_time"));
        recovery.receipt(name,"rejected");
        assert(!recovery.allows(request,parallel));
    }
    using demo::TimeDisplay;
    Intent intent;
    PresentationPlan plan;
    auto decide=[&](const Json& decision){
        return PresentationPlan::fromDecision(decision,intent,42,plan);
    };
    const auto canvas=Json{{"action","canvas"}};
    assert(!plan.goal().required);
    assert(decide(canvas)&&plan.primary&&plan.anchor==42&&intent.review&&!intent.textOnly);
    assert(!intent.precise&&!intent.effect&&!plan.requiresNew&&!plan.explicitEdit);
    assert(plan.relation=="independent"&&plan.goal().required);
    ResultVerification verification;
    verification.begin(7,{},plan.goal());
    assert(verification.action());
    const auto board=PresentationPlan::boardPrompt();
    assert(board.find("board.windows")!=std::string::npos&&board.find("frame_ready")!=std::string::npos);
    assert(board.find("canvas_apply")==std::string::npos);
    assert(board.find("Orbit")==std::string::npos&&board.find("application surfaces")!=std::string::npos);
    for(const auto& name:PresentationPlan::goals()){
        assert(decide({{"action","canvas"},{"goal",name}}));
        const auto g=plan.goal();
        assert(g.required&&g.time==intent.time&&!intent.precise);
        const auto time=name=="live_time"?TimeDisplay::Live:name=="digital_clock"?TimeDisplay::Digital:
                        name=="analog_clock"?TimeDisplay::Analog:TimeDisplay::None;
        assert(g.time==time);
        assert(g.control==(name=="control"||name=="effect")&&intent.effect==(name=="effect"));
        assert(g.schematic==(name=="schematic")&&plan.schematic==g.schematic);
        assert(g.marker==(name=="marker"||name=="red_marker")&&g.red==(name=="red_marker"));
        assert(g.graphic==(g.marker||g.schematic||name=="graphic"||name=="analog_clock"));
        if(time!=TimeDisplay::None){
            const auto binding=time==TimeDisplay::Analog?"timeA.minute":"timeA.hms";
            assert(plan.prompt().find(binding)!=std::string::npos);
        }
    }
    for(const auto& relation:PresentationPlan::relations()){
        assert(decide({{"action","canvas"},{"relation",relation}}));
        assert(plan.relation==relation&&plan.explicitEdit==(relation=="update"));
    }
    for(const auto& sizing:PresentationPlan::sizes()){
        assert(decide({{"action","canvas"},{"sizing",sizing}}));
        assert(intent.precise==(sizing=="exact"));
    }
    assert(decide(Json::parse(R"({"action":"canvas","goal":"red_marker","relation":"compare","sizing":"exact","new_view":true})")));
    assert(plan.requiresNew&&plan.goal().requiresNew&&intent.precise&&plan.goal().red);
    VisibleView dot;
    dot.marker=true;
    assert(plan.goal().missing(dot));
    dot.red=true;
    assert(!plan.goal().missing(dot));
    // Invalid or cross-capability data never leaks a partially decoded plan
    // into a retry. The anchor can only come from the local session.
    for(const auto& args:{"null","[]","{}",R"({"action":true})",R"({"action":"dismiss"})",
        R"({"goal":"graphic"})",R"({"action":"canvas","anchor":17})",
        R"({"action":"canvas","goal":"script"})",R"({"action":"canvas","goal":null})",
        R"({"action":"canvas","goal":["control"]})",R"({"action":"canvas","sizing":"precise"})",
        R"({"action":"canvas","sizing":true})",R"({"action":"canvas","new_view":1})",
        R"({"action":"canvas","new_view":"true"})",R"({"action":"canvas","relation":"move"})",
        R"({"action":"canvas","relation":{}})",R"({"action":"canvas","relation":"update","new_view":true})",
        R"({"action":"canvas","goal":"default","targets":["d7_1"]})",
        R"({"action":"canvas","sizing":"fit","text":"override"})"}){
        assert(!PresentationPlan::fromDecision(Json::parse(args),intent,99,plan));
        assert(plan.anchor==42&&plan.relation=="compare"&&plan.goal().red&&intent.precise);
    }
    assert(decide({{"action","canvas"},{"new_view",false},{"relation","nearby"}}));
    assert(!plan.goal().red&&!plan.goal().requiresNew&&!intent.precise);

    LayoutPolicy rights;
    rights.anchor=42;
    rights.editable={42};
    rights.restrictEdits=true;
    rights.rendered={42,43};
    Json data={{"relation","compare"}};
    assert(plan.suggest(data,rights)&&rights.relation=="compare"&&data.empty());
    data["relation"]="move_other_tasks";
    assert(!plan.suggest(data,rights)&&rights.movable.empty());
    data["relation"]="update";
    assert(!plan.suggest(data,rights));
    assert(decide({{"action","canvas"},{"relation","update"}}));
    rights.relation=plan.relation;
    data["relation"]="update";
    assert(plan.suggest(data,rights)&&rights.relation=="update"&&data.empty());
    ViewAliases refs(3);
    Json receipt=Json::parse(R"({"occupied":[{}],"ai_nodes":[{"id":42,"parent":0},{"id":43,"parent":42},{"id":77,"parent":0},{"id":78,"parent":77}]})");
    receipt["ai_nodes"].insert(receipt["ai_nodes"].begin()+2,Json{{"id",44},{"parent",42}});
    refs.project(receipt,rights,{{43,1},{44,2},{78,3}});
    assert(!receipt["ai_nodes"][0].contains("mention")&&receipt["ai_nodes"][1].at("mention")==1);
    assert(receipt.at("ai_nodes_scope")=="editable_only");
    assert(!receipt.contains("occupied")&&receipt.at("ai_nodes").size()==2);
    auto target=receipt.at("ai_nodes")[1].at("id");
    assert(target!=43&&receipt.at("ai_nodes")[1].at("parent")==receipt.at("recent_root"));
    Json lookup={{"ops",Json::array({{{"target",target}}})}};
    ViewAliases next(4);
    assert(!next.resolve(lookup));
    assert(refs.resolve(lookup)&&lookup.at("ops")[0].at("target")==43);
    assert(!refs.resolve(lookup));
    std::puts("PASS model canvas decisions, display requirements, filtered receipts and expired aliases");
}
