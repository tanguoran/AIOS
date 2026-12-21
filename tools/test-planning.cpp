#include "presentation_plan.hpp"
#include <cassert>
#include <cstdio>

int main(){
    using namespace ai;
    Intent intent;
    auto plan=PresentationPlan::make("东京在日本哪里",intent,42,false,true);
    assert(plan.anchor==42&&plan.schematic&&plan.primary&&intent.review&&plan.relation=="nearby");
    intent={};
    auto quiet=PresentationPlan::make("Compare the maps",intent,42,false,false);
    assert(quiet.textOnly&&intent.textOnly&&!quiet.anchor&&!intent.review);
    intent={};
    auto uncertain=PresentationPlan::make("那个地方在哪儿",intent,0,true,true);
    assert(uncertain.clarify&&uncertain.textOnly&&!uncertain.primary);
    intent={};
    auto compare=PresentationPlan::make("比较这两组耗时",intent,42,false,true);
    assert(compare.primary&&compare.relation=="compare");
    intent={};
    auto fact=PresentationPlan::make("What does ISP stand for?",intent,0,false,true);
    assert(!fact.primary&&!intent.review);
    assert(!PresentationPlan::make("什么是开关电源？",intent,0,false,true).needsControl);
    intent={};
    auto exact=PresentationPlan::make("在原图上标出位置",intent,7,false,true);
    assert(exact.needsGraphic&&exact.needsMarker&&exact.relation=="update");
    intent={};
    auto check=PresentationPlan::make("帮我逐项核对清单",intent,0,false,true);
    assert(check.relation=="steps"&&check.needsControl);

    LayoutPolicy rights;
    rights.anchor=42;
    rights.editable={42};
    Json data={{"relation","compare"}};
    assert(plan.suggest(data,rights)&&rights.relation=="compare"&&data.empty());
    data["relation"]="move_other_tasks";
    assert(!plan.suggest(data,rights)&&rights.movable.empty());
    ViewAliases refs(3);
    Json receipt=Json::parse(R"({"occupied":[{}],"ai_nodes":[{"id":42,"parent":0},{"id":43,"parent":42},{"id":77,"parent":0},{"id":78,"parent":77}]})");
    refs.project(receipt,rights);
    assert(!receipt.contains("occupied")&&receipt.at("ai_nodes").size()==2);
    auto target=receipt.at("ai_nodes")[1].at("id");
    assert(target!=43&&receipt.at("ai_nodes")[1].at("parent")==receipt.at("recent_root"));
    Json lookup={{"ops",Json::array({{{"target",target}}})}};
    ViewAliases next(4);
    assert(!next.resolve(lookup));
    assert(refs.resolve(lookup)&&lookup.at("ops")[0].at("target")==43);
    assert(!refs.resolve(lookup));
    std::puts("PASS presentation constraints, relation hints, filtered receipts and expired aliases");
}
