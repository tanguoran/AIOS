#include "presentation_plan.hpp"
#include "board_query.hpp"
#include <cassert>
#include <cstdio>

int main(){
    using namespace ai;
    for(auto text:{"浏览器还在白板上吗？","你能看到我刚拖动的浏览器吗","你还能看到白板上的浏览器吗？","Where is Orbit?",
                   "Is the browser still on the canvas?"})
        assert(boardQuery(text)==BoardQuery::Browser);
    for(auto text:{"白板上有什么？","目前画布上有哪些容器","What's on the whiteboard?"})
        assert(boardQuery(text)==BoardQuery::Inventory);
    for(auto text:{"打开浏览器","浏览器在哪里下载","浏览器里有什么","浏览器在哪，帮我打开网站",
                   "Where is the browser toolbar?","Show me the browser history","Open orbit.example"})
        assert(boardQuery(text)==BoardQuery::None);
    for(auto text:{"Do you see a memos widget on the whiteboard?","Where is Memos?",
                   "白板上还有 Memos 吗？","你能看到刚才拖动的 Memos 卡片吗？","Memos 在哪里？"}){
        BoardMentions names(text);
        names.add(7,"Memos");
        names.add(9,"Memos");
        names.add(8,"Memo");
        assert(boardQuery(names.resolve())==BoardQuery::Named);
        assert(names.order.size()==2&&names.order.at(7)==1&&names.order.at(9)==1);
    }
    BoardMentions pair("Can you see Team Notes and Clock?");
    pair.add(9,"Clock");
    pair.add(8,"Team");
    pair.add(7,"Team Notes");
    assert(boardQuery(pair.resolve())==BoardQuery::Named);
    assert(pair.order.size()==2&&pair.order.at(7)==1&&pair.order.at(9)==2);
    for(auto text:{"Where is Tokyo?","Where is MemosPro?","Edit Memos","Read my Memos",
                   "把 Memos 移到右边","Memos 在哪里下载","Can you see Memos and open a page?"}){
        BoardMentions names(text);
        names.add(7,"Memos");
        assert(boardQuery(names.resolve())==BoardQuery::None);
    }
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
