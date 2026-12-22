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
    BoardMentions drawing("Where is Diagram?");
    drawing.add(3,"Diagram");
    Intent hints;
    auto location=PresentationPlan::make(drawing.resolve(),hints,3,false,true,true);
    assert(!location.needsGraphic&&!location.schematic&&!hints.review);
    for(auto text:{"remove memo"," REMOVE  MeMo ","please remove the memo widget from the whiteboard.",
                   "close Team Notes","delete memo card","移除 MEMO","请把白板上的 MEMO 卡片移除",
                   "把 Team Notes 从画布上删掉","帮我关闭 MEMO 窗口。"}){
        auto rule=boardRemoval(text);
        assert(rule.accepts(1)&&!rule.accepts(2));
        BoardMentions names(rule.name);
        names.add(7,"MEMO");
        names.add(8,"Team Notes");
        assert(names.resolve()=="\1"&&names.order.size()==1);
    }
    for(auto text:{"do not remove memo","remove Memos","remove MemoPro","remove all widgets","remove it",
                   "remove memo and Clock","delete memo from disk","how to remove memo","remove memo?",
                   "remove Orbit","不要删除 MEMO","移除 MEMO 里的时钟","能否删掉 MEMO？","把 memo 和 clock 移除"}){
        BoardMentions names(boardRemoval(text).name);
        names.add(7,"MEMO");
        names.add(8,"Clock");
        names.add(9,"Orbit");
        names.add(10,"all widgets");
        names.add(11,"memo and Clock");
        assert(names.resolve()!="\1");
    }
    for(auto text:{"remove that hi","remove that hi。","remove this Hi card","close the 'hi' widget",
                   "dismiss \"hi\"","请把那个 hi 移除","移除这张「hi」卡片"}){
        const auto rule=boardRemoval(text);
        assert(!rule.selected&&rule.matches("hi","content")&&rule.accepts(1)&&!rule.accepts(2));
        assert(!rule.matches("high","content")&&!rule.matches("Clock","clock"));
    }
    for(auto text:{"do not remove that hi","remove that hi?","remove that hi and Clock","remove that Orbit",
                   "不要移除那个hi","how to remove this hi"}){
        const auto rule=boardRemoval(text);
        assert(!rule.selected&&!rule.matches("hi","content"));
    }
    for(auto text:{"remove it","remove this one","close the selected card","移除它","关掉选中的窗口"})
        assert(boardRemoval(text).selected);
    for(auto text:{"remove all clocks","remove the clocks","close every clock window",
                   "please remove all clock widgets from the whiteboard.","dismiss clocks",
                   "移除所有时钟","请把白板上的时钟都移除","删除全部的时钟组件","关掉所有钟表"}){
        auto group=boardRemoval(text);
        assert(group.matches("JST Clock","clock")&&group.matches("Clock","clock"));
        assert(!group.matches("Memo","content")&&!group.matches("Clockwork","content"));
        assert(!group.accepts(0)&&group.accepts(1)&&group.accepts(2)&&group.accepts(3));
    }
    for(auto text:{"remove both clocks","close the two clocks","把这两个时钟都关掉"}){
        auto pair=boardRemoval(text);
        assert(pair.matches("JST Clock","clock")&&!pair.accepts(1)&&pair.accepts(2)&&!pair.accepts(3));
    }
    assert(boardRemoval("remove all memos").matches("MEMO","content"));
    assert(boardRemoval("remove all reports").matches("Report","content"));
    // The command authorizes choosing one window. Resolving the meaning
    // of a title in a different language is the provider's responsibility.
    auto description=boardRemoval("remove the recipe");
    assert(description.canDescribe()&&!description.matches("青椒肉丝","controls"));
    for(auto text:{"close the itinerary","dismiss my countdown","移除这张食谱","请把天气卡片关掉"})
        assert(boardRemoval(text).canDescribe());
    for(auto text:{"do not remove the recipe","remove the recipe?","remove this one","remove that",
                   "remove all recipes","close both recipes","remove 'recipe'","remove everything",
                   "remove the last step","remove the title","remove the recipe if possible",
                   "remove the switch on the recipe","delete the recipe from disk","remove the browser",
                   "移除菜谱里的步骤","不要删除食谱","移除这张「食谱」卡片","删除所有食谱"})
        assert(!boardRemoval(text).canDescribe());
    assert(!boardRemoval("remove clock").accepts(2));
    for(auto text:{"do not remove all clocks","remove all clocks except JST Clock",
                   "remove all clocks and Orbit","remove all clocks?","不要移除所有时钟","移除所有时钟和卡片"})
        assert(!boardRemoval(text).matches("Clock","clock"));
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
    auto choice=grant;
    choice.chooseOne=true;
    const auto schema=choice.tool()["function"]["parameters"];
    assert(schema.at("required")==Json::array({"targets"}));
    assert(schema.at("properties").at("targets").at("maxItems")==1);
    auto selected=choice.resolve(Json::parse(R"([{"targets":["d5_2"]}])"));
    assert(selected.size()==1&&selected[0].root==12);
    for(auto args:{R"([{}])",R"([{"targets":[]}])",R"([{"targets":["d4_2"]}])",
                   R"([{"targets":["d5_1","d5_2"]}])",R"([{"targets":["d5_1"]},{"targets":["d5_2"]}])",
                   R"([{"targets":["d5_1"],"title":"Memo"}])",R"([{"targets":[12]}])"})
        assert(choice.resolve(Json::parse(args)).empty());
    auto board=Json::parse(R"({"frame_ready":true,"complete":true,"windows":[{"title":"Memo","dismiss_ref":"d5_1"},{"title":"青椒肉丝","dismiss_ref":"d5_2"},{"title":"Orbit"}]})");
    assert(choice.allPresented(board));
    for(auto field:{"frame_ready","complete"}){
        auto copy=board;copy[field]=false;
        assert(!choice.allPresented(copy));
    }
    for(auto field:{"pinned","obscured"}){
        auto copy=board;copy["windows"][0][field]=true;
        assert(!choice.allPresented(copy));
    }
    board["windows"][0].erase("dismiss_ref");
    assert(!choice.allPresented(board));
    choice.targets.erase("d5_1");
    assert(choice.allPresented(board)&&!choice.accepts(empty));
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
    rights.restrictEdits=true;
    rights.rendered={42,43};
    Json data={{"relation","compare"}};
    assert(plan.suggest(data,rights)&&rights.relation=="compare"&&data.empty());
    data["relation"]="move_other_tasks";
    assert(!plan.suggest(data,rights)&&rights.movable.empty());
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
    std::puts("PASS presentation constraints, relation hints, filtered receipts and expired aliases");
}
