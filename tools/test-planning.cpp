#include "presentation_plan.hpp"
#include "board_query.hpp"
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
    BoardMentions drawing("Where is Diagram?");
    drawing.add(3,"Diagram");
    Intent hints;
    auto location=PresentationPlan::make(drawing.resolve(),hints,3,false,true,true);
    assert(!location.needsGraphic&&!location.schematic&&!hints.review);
    for(auto text:{"remove memo"," REMOVE  MeMo ","please remove the memo widget from the whiteboard.",
                   "close Team Notes","delete memo card","移除 MEMO","请把白板上的 MEMO 卡片移除",
                   "把 Team Notes 从画布上删掉","帮我关闭 MEMO 窗口。"}){
        BoardMentions names(boardRemoval(text));
        names.add(7,"MEMO");
        names.add(8,"Team Notes");
        assert(names.resolve()=="\1"&&names.order.size()==1);
    }
    for(auto text:{"do not remove memo","remove Memos","remove MemoPro","remove all widgets","remove it",
                   "remove memo and Clock","delete memo from disk","how to remove memo","remove memo?",
                   "remove Orbit","不要删除 MEMO","移除 MEMO 里的时钟","能否删掉 MEMO？","把 memo 和 clock 移除"}){
        BoardMentions names(boardRemoval(text));
        names.add(7,"MEMO");
        names.add(8,"Clock");
        names.add(9,"Orbit");
        names.add(10,"all widgets");
        names.add(11,"memo and Clock");
        assert(names.resolve()!="\1");
    }
    Intent intent;
    intent.time=demo::TimeDisplay::Live;
    auto live=PresentationPlan::make("show me a \1",intent,8,false,true,true);
    assert(live.primary&&intent.review&&live.goal("").required);
    assert(live.goal("").time==demo::TimeDisplay::Live&&live.prompt().find("timeA.hms")!=std::string::npos);
    intent.time=demo::TimeDisplay::Analog;
    auto analog=PresentationPlan::make("show me an analog clock",intent,0,false,true);
    assert(analog.goal("").graphic&&analog.goal("").time==demo::TimeDisplay::Analog);
    auto blocked=PresentationPlan::make("show me an analog clock",intent,0,false,false);
    assert(blocked.textOnly&&!blocked.goal("").required&&blocked.goal("").time==demo::TimeDisplay::None);
    intent={};
    auto plan=PresentationPlan::make("东京在日本哪里",intent,42,false,true);
    assert(plan.anchor==42&&plan.schematic&&plan.primary&&intent.review&&plan.relation=="nearby");
    for(auto question:{"Where is Orbit?", "浏览器在哪里？", "Where is MEMO?"}){
        intent={};
        auto position=PresentationPlan::make(question,intent,0,false,true,question==std::string("Where is MEMO?"));
        assert(!position.schematic&&!position.primary&&!intent.review);
        assert(position.prompt().find("board.windows")!=std::string::npos);
    }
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
    assert(receipt.at("ai_nodes_scope")=="editable_only");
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
