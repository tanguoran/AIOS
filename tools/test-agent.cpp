#include "agent_turn.hpp"
#include "context_engine.hpp"
#include <cassert>
#include <cstdio>

int main(){
    using namespace ai;
    // Preserve aliases by full identity across reads, not position or
    // ordinal. Replacing, withdrawing or editing a root retires its alias.
    AgentTurn live;
    cp::Node a,b;
    a.id=42;a.generation=3;a.contentRevision=1;
    b.id=43;b.generation=4;b.contentRevision=1;
    live.refresh(7,true);
    const auto first=live.offer(7,a),second=live.offer(7,b);
    assert(first!=second);
    ++live.rounds;
    live.refresh(7,true);
    assert(live.offer(7,b)==second&&live.offer(7,a)==first);
    ++live.rounds;
    live.refresh(7,true);
    ++a.contentRevision;
    auto updated=live.offer(7,a);
    assert(updated!=first&&!live.candidates.count(first));
    ++live.rounds;
    live.refresh(7,true);
    ++a.generation;
    assert(live.offer(7,a)!=updated&&live.offer(7,b)!=second);
    live.refresh(8,true);
    assert(live.offer(8,b)!=second&&live.previous.empty());
    ++live.rounds;
    live.refresh(8,false);
    assert(live.previous.empty());

    AgentTurn turn;
    turn.deciding=true;
    Intent intent;
    PresentationPlan plan;
    BoardDismissal grant;
    auto decide=[&](const Json& choice){
        return turn.accept(choice,"请打开百科",0,intent,plan,grant);
    };
    assert(turn.prompt().find("orbit_open")==std::string::npos);
    assert(turn.prompt().find("canvas_layout")==std::string::npos);
    assert(!decide({{"action","canvas"}}));
    assert(!decide({{"action","inspect"}}));
    assert(!decide({{"action","canvas_layout"}}));
    assert(!decide({{"action","orbit_layout"}}));
    assert(!decide({{"action","answer"},{"targets",{"d4_1"}}}));
    assert(!decide({{"action","retrieve"},{"query","  "}}));
    assert(!decide({{"action","retrieve"},{"query","a\nb"}}));
    assert(!decide({{"action","retrieve"},{"query",std::string(ai::maxLookupQuery+1,'a')}}));
    assert(decide({{"action","retrieve"},{"query","时钟"}}));
    assert(turn.deciding&&!grant.requested);
    assert(!decide({{"action","retrieve"},{"query","时钟"}}));
    assert(decide({{"action","retrieve"},{"query","window"}}));
    assert(decide({{"action","retrieve"},{"query","layout"}}));
    assert(decide({{"action","retrieve"},{"query",std::string(ai::maxLookupQuery,'b')}}));
    assert(!decide({{"action","retrieve"},{"query","inspect"}}));
    assert(turn.prompt().find("retrieve:")==std::string::npos);
    turn.navigation="homepage";
    assert(!decide({{"action","orbit_open"}}));
    assert(!decide({{"action","orbit_open"},{"site","unrelated"}}));
    assert(decide({{"action","orbit_open"},{"site","百科"},{"hostname","example.org"}}));
    assert(!turn.deciding&&!decide({{"action","answer"}}));

    turn={};
    turn.deciding=turn.canvas=true;
    turn.maxBatch=2;
    turn.candidates={{"d1",{11,1,1}},{"d2",{12,2,2}},{"d3",{13,3,3}}};
    auto dismiss=[&](Json refs){return decide({{"action","dismiss"},{"targets",refs}});};
    assert(!dismiss({"d1","d2","d3"}));
    Json board={{"complete",true},{"frame_ready",true},
        {"windows",Json::array({{{"ref","d1"}},{{"ref","d2"}},{{"ref","d3"},{"pinned",true}}})}};
    auto partial=turn;
    board["complete"]=false;
    Json projection={{"board",board}};
    partial.bind(projection);
    assert(!projection["board"]["windows"][0].contains("ref"));
    assert(partial.candidates.empty());
    board["complete"]=true;
    projection["board"]=board;
    turn.bind(projection);
    assert(!dismiss({"d1","d3"})&&!dismiss({"d1","d1"})&&!dismiss({11})&&!dismiss({"d0"}));
    assert(!grant.requested&&grant.targets.empty()&&!turn.rounds);
    assert(dismiss({"d2","d1"})&&grant.targets.size()==2&&turn.candidates.empty());
    assert(!grant.accepts(Json::array({{{"targets",{"d1"}}}})));
    assert(grant.accepts(Json::array({{{"targets",{"d1","d2"}}}})));

    turn={};
    turn.deciding=turn.canvas=true;
    turn.layout=true;
    const auto offered=turn;
    Json window={{"title","Sample"},{"protected",true},{"layout_provider","Sample"}};
    projection["board"]["windows"]=Json::array({window});
    turn.bind(projection);
    assert(turn.prompt().find("{\"action\":\"canvas_layout\"}")!=std::string::npos);
    assert(turn.prompt().find("layout_provider")!=std::string::npos);
    assert(turn.prompt().find("Orbit")==std::string::npos&&turn.prompt().find("tabA")==std::string::npos);
    assert(!decide({{"action","orbit_layout"}}));
    assert(!decide({{"action","canvas_layout"},{"open","targetA"}}));
    assert(!decide({{"action","canvas_layout"},{"targets",{"Sample"}}}));
    assert(decide({{"action","canvas_layout"}})&&turn.action=="canvas_layout");
    turn=offered;
    turn.prefabOnly=true;
    turn.bind(projection);
    assert(turn.prompt().find("Only the offered prefabs")!=std::string::npos);
    assert(turn.prompt().find("optional prefabs")==std::string::npos);
    assert(decide({{"action","canvas_layout"}}));
    // A title alone cannot grant layout. There must be one unambiguous
    // provider on the current, fully projected frame.
    for(const std::string hidden:{"absent","duplicate","partial","pending"}){
        turn=offered;
        auto filtered=projection;
        auto& state=filtered["board"];
        if(hidden=="absent")state["windows"][0].erase("layout_provider");
        if(hidden=="duplicate")state["windows"].push_back(window);
        if(hidden=="partial")state["complete"]=false;
        if(hidden=="pending")state["frame_ready"]=false;
        turn.bind(filtered);
        assert(!turn.layout&&turn.prompt().find("canvas_layout")==std::string::npos);
        assert(!decide({{"action","canvas_layout"}}));
    }
    turn=offered;
    assert(!turn.correctFormat({{"action","dismiss"},{"targets",{"forged"}}}));
    assert(turn.correctFormat({{"action","canvas"},{"extra","no"}}));
    assert(!turn.correctFormat({{"action","canvas"}})&&!decide({{"action","canvas_layout"}}));
    turn.maxBatch=2;
    turn.candidates={{"d1",{11,1,1}},{"d2",{12,2,2}}};
    assert(!decide({{"action","canvas"},{"relation","update"}}));
    assert(decide({{"action","canvas"},{"relation","update"},{"targets",{"d1"}}})&&turn.rounds==2);
    cp::Snapshot scene;
    auto& root=scene.root.children.emplace_back();
    root.id=11;root.generation=root.contentRevision=1;
    root.children.emplace_back().id=13;
    scene.root.children.emplace_back().id=12;
    Json op={{"kind","patch"},{"target",13}};
    Json args={{"ops",Json::array({op})}};
    assert(turn.allowsWrites(args,scene));
    args["ops"][0]["target"]=12;
    assert(!turn.allowsWrites(args,scene));
    args["ops"][0]=op;
    scene.root.children[0].contentRevision=2;
    assert(!turn.allowsWrites(args,scene));
    AgentKnowledge index;
    index.capabilities(false,false,false,"");
    assert(index.search({"canvas clock"})["results"].empty());
    assert(index.search({"layout"})["results"].empty());
    AgentKnowledge layout;
    layout.capabilities(true,false,true,"");
    const auto evidence=layout.search({"layout"});
    assert(evidence.at("results").size()==1&&evidence.at("results")[0]["source"]=="canvas.layout");
    assert(evidence.dump().find("canvas_layout")!=std::string::npos&&evidence.dump().find("Orbit")==std::string::npos);
    index.capabilities(true,true,false,"");
    index.add("board.window.1",42,"Clock 时钟");
    auto result=index.search({"时钟 clock"});
    assert(result["results"].size()==2&&result["results"][0]["source"]=="canvas.clock");
    assert(result["results"][1]["revision"]==42);
    index.add("board.window.2",43,"clock "+std::string(AgentKnowledge::maxBytes,'a'));
    for(unsigned i=0;i<20;++i)index.add("task.receipt",i,"clock");
    auto ranked=index.search({"CLOCK"});
    assert(ranked.dump().size()<=AgentKnowledge::maxBytes);
    assert(ranked.at("results").size()==AgentKnowledge::maxResults);
    assert(index.search({"CLOCK"})==ranked&&!ranked.dump().empty());

    ContextEngine context;
    context.begin("a",1,1);
    context.record("shown",1,1,2,42,11);
    context.prepare(Json::object(),"decision",3);
    assert(context.receipts(4).empty());
    context.finish(5);
    context.select(42);
    context.command("share once",6);
    context.begin("b",2,7);
    context.prepare(Json::object(),"decision",8);
    auto events=context.receipts(9);
    assert(events.size()==1&&events[0]["status"]=="shown"&&events[0].size()==4);
    context.command("revoke",10);
    assert(context.receipts(11).empty());
    std::puts("PASS agent decisions, scoped retrieval, evidence bounds and atomic grants");
}
