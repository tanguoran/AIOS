#include "context_engine.hpp"

#include <cassert>
#include <chrono>
#include <iostream>

using ai::ContextEngine;
using ai::Json;
using Validity=ContextEngine::Validity;
using std::string;

namespace {
Json sample() {
    return {{"scene_rev",4},{"viewport_rev",2},{"catalog_rev",1},{"selection_rev",3},
            {"interaction",8},{"target_rev",7},{"frame_ready",true},{"display_revision",4},
            {"area_vu",{0,6,160,94}},{"grid_vu",{2,6,3}},
            {"positions",Json::array({{{"direction","left"},{"vu",{32,26}}}})}};
}
Json request(const string& question) {
    auto list=Json::array({{{"role","system"},{"content","fixed rule"}}});
    list.push_back({{"role","user"},{"content",question}});
    return list;
}

void permissions() {
    ContextEngine remote, other, local(ContextEngine::Destination::Local);
    const string secret="unexpected content must stay out of the system block";
    assert(remote.begin(secret,1,10));
    assert(local.begin(secret,1,10));
    auto plain=remote.prepare(sample(),"first",11);
    assert(plain["coverage"]=="unavailable" && !plain.contains("layout"));
    assert(local.prepare(sample(),"first",11)==plain);
    remote.finish(15);
    local.finish(15);
    local.command("share once",16);
    remote.command("share once",16);
    remote.discard(); // Rejected question.
    assert(remote.begin(secret,2,20) && !remote.shared());
    assert(local.begin(secret,2,20) && local.shared());
    auto projected=local.prepare(sample(),"first",21);
    assert(projected["layout"]==sample() && projected.dump().find(secret)==string::npos);
    assert(local.command("explain",22).find("destination=local")!=string::npos);
    assert(remote.command("status",22).find("destination=remote")!=string::npos);
    assert(local.prepare(sample(),"tools",23,false).count("layout")==0);
    assert(!other.shared() && other.history(23).empty() && other.task()==0);
    local.remember(secret,"inferred from private context",24);
    local.finish(24);
    assert(local.begin("new",3,25) && !local.shared() && local.history(25).empty());
    remote.finish(24);
    remote.command("share next",25);
    assert(!remote.begin(string(ContextEngine::maxQuestion+1,'z'),3,26));
    assert(remote.begin("safe",4,27) && !remote.shared());
    assert(!remote.prepare(sample(),"first",120027).is_null());
    assert(!remote.prepare(sample(),"last",26+ai::turnTimeoutMs).is_null());
    assert(remote.prepare(sample(),"expired",27+ai::turnTimeoutMs).is_null());
}

void historyAndRecovery() {
    ContextEngine e;
    for (unsigned i=1; i<=4; ++i) {
        string q="question "+std::to_string(i);
        e.begin(q,i,i);
        auto msgs=request(q);
        assert(e.allowMessages(msgs,i,e.history(i)));
        e.remember(q,"approved",i);
        e.finish(i);
    }
    assert(e.historySize()==4);
    e.command("share once",6);
    e.begin("turn",5,7);
    auto msgs=request("turn");
    const auto prior=e.history(7);
    assert(prior.size()==4 && prior.front()->wire().find("question 1")!=string::npos);
    auto forged=prior;
    forged[0]=std::make_shared<const ai::DialogueTurn>("question 1","approved");
    assert(!e.allowMessages(msgs,7,forged));
    auto gap=prior;
    gap.erase(gap.begin()+1);
    assert(!e.allowMessages(msgs,7,gap));
    auto changed=msgs;
    changed[1]["content"]="replaced";
    assert(!e.allowMessages(changed,7));
    changed[0]["role"]=true;
    assert(!e.allowMessages(changed,7));
    auto first=e.prepare(sample(),"first",7);
    assert(e.allowMessages(msgs,7,prior));
    msgs.push_back({{"role","assistant"},{"content","draft"}});
    msgs.push_back({{"role","user"},{"content","[AIOS visual review] Local presentation check"}});
    assert(e.allowMessages(msgs,8,ai::Dialogue(prior.begin()+1,prior.end())));
    auto review=e.prepare(sample(),"review",8);
    assert(first["snapshot"]!=review["snapshot"]);
    Json call={{"id","c1"},{"function",{{"name","canvas_inspect"},{"arguments","{}"}}}};
    msgs.push_back({{"role","assistant"},{"tool_calls",Json::array({call})}});
    assert(!e.allowMessages(msgs,9));
    msgs.push_back({{"role","tool"},{"tool_call_id","wrong"},{"content","{}"}});
    assert(!e.allowMessages(msgs,9));
    msgs.back()["tool_call_id"]="c1";
    assert(e.allowMessages(msgs,9));
    const auto before=msgs;
    auto layout=sample();
    layout["scene_rev"]=5;
    auto tools=e.prepare(layout,"tools",9);
    assert(tools["layout"]["scene_rev"]==5 && first["layout"]["scene_rev"]==4);
    e.record("suppressed",2,0,10);
    auto resume=e.prepare(layout,"recovery",11);
    assert(resume["receipt"]["commits"]==0 && resume["receipt"]["status"]=="suppressed");
    assert(msgs==before && e.allowMessages(msgs,12));
    assert(e.prepare(layout,"closing",12)["snapshot"]!=resume["snapshot"]);
    e.command("revoke",13);
    assert(!e.allowMessages(msgs,14,prior) && e.prepare(layout,"tools",14).is_null());
    assert(!e.canvasAllowed() && !e.covered() && !e.shared() && !e.historySize());
    e.remember("turn","late",14);
    e.finish(15);
    e.begin("text only",6,16);
    assert(!e.canvasAllowed() && e.history(17).empty());
    auto blocked=request("text only");
    assert(!e.allowMessages(blocked,17,prior));
    assert(e.allowMessages(blocked,17));
    auto controls=call;
    controls["function"]["name"]="canvas_layout";
    blocked.push_back({{"role","assistant"},{"tool_calls",Json::array({controls})}});
    blocked.push_back({{"role","tool"},{"tool_call_id","c1"},{"content","{}"}});
    assert(!e.allowMessages(blocked,17));
    e.finish(18);
    e.command("default",19);
    assert(e.canvasAllowed());
    e.begin("turn",7,20);
    auto stale=request("turn");
    stale.push_back({{"role","assistant"},{"tool_calls",Json::array({call})}});
    stale.push_back({{"role","tool"},{"tool_call_id","c1"},{"content","retired"}});
    assert(!e.allowMessages(stale,20));
    e.finish(20);
    e.begin("fresh",8,20);
    e.remember("fresh","answer",21);
    e.finish(22);
    e.begin("later",9,23);
    assert(e.history(24).size()==1);
    assert(e.history(1800025).empty()); // The active request itself has timed out.
    assert(e.begin("next day",10,86400000));
    assert(e.history(86400001).size()==1);
}

void sessionHistory() {
    ContextEngine e;
    const string prompt(ContextEngine::maxQuestion,'q');
    assert(e.begin(prompt,1,1));
    e.remember(prompt,"start\n"+string(32768,'x'),2);
    e.finish(3);
    // Many identical follow-ups, well past both the former three-pair
    // limit and the number of live canvas task records.
    for(unsigned i=2;i<=1000;++i){
        auto now=static_cast<long long>(i)*3600000;
        assert(e.begin("继续",i,now));
        assert(e.historySize()==i-1);
        e.remember("继续","第 "+std::to_string(i)+" 次",now+1);
        e.finish(now+2);
    }
    const long long now=1001LL*3600000;
    assert(e.begin("继续",1001,now));
    auto h=e.history(now);
    assert(h.size()==1000 && e.allowMessages(request("继续"),now,h));
    assert(h.front()->wire().find(prompt)!=string::npos);
    assert(h.back()->wire().find("第 1000 次")!=string::npos);
    e.remember("继续",string(ai::maxAnswerBytes+1,'x'),now);
    e.remember("继续","\xff",now);
    assert(e.historySize()==1000);
    e.observePrompt({1,500,400,100},now);
    e.limitPrompt({1,500,400,0},true,now);
    assert(e.historyWindow().byteLimit==499);
    e.forget();
    assert(!e.historySize() && e.historyWindow().byteLimit==ai::maxDialogueBytes);
    assert(!e.historyWindow().sampleTokens);
    assert(e.begin("继续",1002,now+1) && !e.allowMessages(request("继续"),now+1,h));

    // Force the in-memory byte guard, including JSON escapes. Eviction
    // must happen at a full, most-recent pair boundary.
    const string large(ai::maxAnswerBytes,'"');
    for(unsigned i=1;i<=40;++i){
        auto q="large-"+std::to_string(i);
        assert(e.begin(q,i,now+i));
        e.remember(q,large,now+i);
    }
    assert(e.begin("verify",50,now+51));
    h=e.history(now+52);
    size_t bytes=0;
    for(const auto& p:h)bytes+=p->wire().size();
    assert(bytes<=ai::maxDialogueBytes && bytes+large.size()*2+100>ai::maxDialogueBytes);
    assert(h.back()->wire().find("large-40")!=string::npos && h.size()<40);
    assert(e.allowMessages(request("verify"),now+52,h));
    std::cout<<"PASS 1000 dialogue turns, long answers, session reset and byte eviction\n";
}

void referencesAndVersions() {
    ContextEngine e;
    e.command("share session",1);
    e.begin("Tokyo time",1,2);
    const auto firstTask=e.task();
    e.record("committed",1,1,3,71,4);
    assert(e.owns(71) && e.related(71) && !e.repeatRoot());
    e.record("shown",1,1,4,71,4);
    assert(e.repeatRoot()==71 && e.repeatRevision()==4);
    string ref=e.alias(71);
    assert(!ref.empty() && e.alias(71)==ref && e.alias(88).empty());
    auto layout=sample();
    layout["views"]=Json::array({{{"ref",ref},{"role","time"},{"bounds",{38,27,30,41}},{"protected",true}}});
    e.prepare(layout,"first",5);
    assert(e.validate(layout)==Validity::Current);
    auto changed=layout;
    changed["scene_rev"]=5;
    assert(e.validate(changed)==Validity::Remeasure);
    changed["selection_rev"]=4;
    assert(e.validate(changed)==Validity::Stale);
    changed=layout;
    changed.erase("target_rev");
    assert(e.validate(changed)==Validity::Stale);
    assert(e.read(ref,"role")=="time");
    assert(e.read(ref,"private").is_null());
    e.prepare(layout,"recovery",6);
    assert(e.read(ref,"role").is_null());
    e.remember("Tokyo time","answer based on layout",7);
    e.finish(8);
    assert(e.read(ref,"role").is_null());
    e.begin("Tokyo time",2,9);
    assert(e.shared() && e.task()==firstTask && e.repeatRoot()==71);
    assert(e.history(10).size()==1 && e.alias(71)!=ref);
    e.finish(11);
    e.begin("Where is Tokyo in Japan?",3,12);
    assert(e.task()!=firstTask && !e.related(71) && !e.owns(71) && !e.anchor());
    assert(!e.shared() && e.history(13).empty());
    e.record("reused",0,0,14,71,4);
    assert(!e.owns(71));
    e.finish(15);
    e.begin("Camera preview delay",4,16);
    e.record("committed",1,1,17,72,5);
    e.finish(18);
    e.begin("What about this one?",5,19);
    assert(!e.owns(71) && !e.owns(72) && e.anchor()==0);
    e.finish(20);
    e.select(71);
    e.command("share session",20);
    assert(e.access()=="session");
    e.begin("Explain this",6,21);
    assert(e.anchor()==71 && e.owns(71) && e.task()==firstTask && e.shared());
    e.sync(std::vector<unsigned>{72});
    assert(!e.covered() && !e.owns(71) && e.validate(layout)==Validity::Stale);
    e.finish(22);
    e.select(88);
    e.begin("Explain this",7,23);
    assert(e.anchor()==88 && !e.owns(88) && !e.shared());
    e.finish(24);
    e.forget(); // Destination/configuration change.
    assert(!e.historySize() && !e.task() && !e.covered());
    e.begin("Tokyo time",8,25);
    assert(!e.shared() && !e.repeatRoot());
    e.finish(26);
    e.begin("东京时间",9,27);
    e.record("shown",1,1,28,91,7);
    e.finish(29);
    e.begin("东京在日本哪里",10,30);
    assert(!e.anchor() && !e.owns(91));
}

void movedWindow() {
    ContextEngine e;
    auto layout=sample();
    layout["browser"]={{"state","visible"},{"protected",true},{"bounds",{29,18,117,72}}};
    layout["views"]=Json::array({{{"ref","v1"},{"selected",true},{"protected",true},
                                  {"bounds",{5,9,21,18}}}});
    layout["positions"]={{"options",string(ContextEngine::budget,'x')}};
    assert(e.begin("check",1,1));
    assert(!e.prepare(layout,"initial",2).contains("layout"));
    e.finish(3);
    e.command("share once",4);
    assert(e.begin("check",2,5));
    auto out=e.prepare(layout,"initial",6);
    assert(out["coverage"]=="partial"&&out.dump().size()<=ContextEngine::budget);
    assert(out["layout"]["browser"]==layout["browser"]&&out["layout"]["views"]==layout["views"]);
    layout["interaction"]=9;
    layout["browser"]={{"state","hidden"},{"protected",true}};
    assert(e.validate(layout)==Validity::Stale);
    auto next=e.prepare(layout,"tool",7);
    assert(next["layout"]["browser"]==layout["browser"]);
    layout["frame_ready"]=false;
    auto pending=e.prepare(layout,"tool",7);
    assert(pending["coverage"]=="partial"&&pending["layout"]["frame_ready"]==false);
    for(auto key:{"views","positions","browser"})assert(!pending["layout"].contains(key));
    layout["frame_ready"]=true;
    auto fresh=e.prepare(layout,"final",8);
    assert(fresh["snapshot"]!=pending["snapshot"]&&fresh["layout"]["views"]==layout["views"]);
    e.finish(8);
    e.select(12);
    e.command("share once",9);
    e.discard(true); // Discard the grant while retaining the pointer.
    assert(e.begin("check",3,9));
    assert(e.anchor()==12&&!e.shared());
    assert(!e.prepare(layout,"initial",10).contains("layout"));
}

void checkBoardBudget(Json projection) {
    const auto total=projection.dump().size();
    assert(projection.erase("board")==1);
    const auto base=projection.dump().size();
    assert(base<=ContextEngine::budget && total-base<=ContextEngine::boardBudget);
}

void busyBoard() {
    ContextEngine e;
    auto layout=sample();
    Json board={{"complete",true},{"frame_ready",true},{"revision",8},{"windows",Json::array()}};
    assert(e.begin("What windows are visible?",1,1));
    for (int i=0;i<96;++i) {
        auto ref="d1_0_"+std::to_string(i+1);
        board["windows"].push_back({{"role","content"},{"ref",ref},{"title","笔记 \""+std::to_string(i)+"\""},
            {"bounds",{(i%6)*26,6+(i/6)*22,25,21}},{"manual",true},{"position_locked",true},{"editable",true}});
        if (i!=11 && i!=23 && i!=95) continue;
        auto out=e.prepare(layout,"decision",2,true,board);
        assert(out["coverage"]=="board" && out["board"]==board && !out.contains("layout"));
        if(i==95)assert(out.dump().size()>8192);
        assert(e.read(ref,"role").is_null());
        checkBoardBudget(out);
    }
    e.finish(3);
    e.command("share once",4);
    assert(e.begin("Compare the notes",2,5));
    e.record("shown",1,1,6,42,8);
    auto old=e.alias(42);
    layout["views"]=Json::array({{{"ref",old},{"role","content"},{"bounds",{0,6,25,21}}}});
    auto shared=e.prepare(layout,"decision",7,true,board);
    assert(shared["coverage"]=="complete" && shared["board"]==board && shared["layout"]==layout);
    assert(shared["receipt"]["status"]=="shown" && e.read(old,"role")=="content");
    checkBoardBudget(shared);
    // A large layout must not borrow the board's unused allowance.
    layout["positions"]={{"options",string(ContextEngine::budget,'x')}};
    auto partial=e.prepare(layout,"tool",8,true,board);
    assert(partial["coverage"]=="partial" && partial["board"]==board && !partial["layout"].contains("positions"));
    checkBoardBudget(partial);
    e.command("revoke",9);
    assert(e.read(old,"role").is_null() && e.prepare(layout,"final",10,true,board).is_null());
    e.finish(11);
    assert(e.begin("Check again",3,12));
    auto off=e.prepare(layout,"decision",13,true,board);
    assert(off["coverage"]=="unavailable" && !off.contains("board") && !off.contains("layout"));
    assert(off.dump().size()<=ContextEngine::budget && e.read(old,"role").is_null());
}

void liveBoard() {
    ContextEngine e;
    auto layout=sample();
    Json window={{"role","browser"},{"title","Orbit"},{"protected",true},{"bounds",{29,18,117,72}}};
    Json board={{"complete",true},{"frame_ready",true},{"windows",Json::array({window})}};
    assert(e.begin("what is on whiteboard",1,1));
    auto first=e.prepare(layout,"initial",2,true,board);
    assert(first["coverage"]=="board"&&first["board"]==board&&!first.contains("layout"));
    board["windows"][0]["bounds"]={2,12,117,72};
    auto moved=e.prepare(layout,"tool",3,false,board);
    assert(moved["board"]==board&&moved["snapshot"]!=first["snapshot"]);
    assert(moved["board"]!=first["board"]&&!moved.contains("layout"));
    auto busy=board;
    auto& app=busy["windows"][0];
    app.erase("protected");
    app["actions"]={"close","minimize"};
    app["ref"]="w1_3";
    app["scene"]=string(ContextEngine::boardBudget,'x');
    busy["windows"].push_back({{"role","clock"},{"ref","d1_1_2"},{"dismissible",true}});
    auto compact=e.prepare(layout,"tool",3,false,busy);
    checkBoardBudget(compact);
    const auto& rows=compact.at("board").at("windows");
    assert(compact.at("board").at("complete")==true&&rows.size()==2);
    assert(rows[0].at("actions")==busy["windows"][0]["actions"]&&rows[0].at("ref")=="w1_3"&&
           !rows[0].contains("scene")&&rows[0].at("scene_omitted")==true&&rows[1].at("ref")=="d1_1_2");
    for(int i=0;i<600;++i)board["windows"].push_back(window);
    auto clipped=e.prepare(layout,"tool",4,true,board);
    auto& list=clipped["board"]["windows"];
    checkBoardBudget(clipped);
    assert(clipped["coverage"]=="partial");
    assert(clipped["board"]["complete"]==false&&list.front()==board["windows"].front());
    assert(list.size()<board["windows"].size()&&list.back()==window&&board["complete"]==true);
    e.finish(5);
    e.command("share once",6);
    assert(e.begin("remove memo",2,7,0,{{23,1}})&&e.anchor()==23);
    auto shared=e.prepare(layout,"initial",8,true,board);
    checkBoardBudget(shared);
    assert(shared["coverage"]=="partial"&&shared.contains("task")&&shared["board"]==clipped["board"]);
    assert(shared["layout"]==layout);
    auto oversized=board;
    oversized["dismiss_targets"]=Json::array({string(ContextEngine::boardBudget,'x')});
    auto fallback=e.prepare(layout,"decision",8,true,oversized);
    checkBoardBudget(fallback);
    assert(fallback["coverage"]=="partial"&&fallback["board"]["complete"]==false&&
           fallback["board"]["windows"].empty()&&!fallback["board"].contains("dismiss_targets"));
    e.dismissed(23);
    e.sync(std::vector<unsigned>{});
    assert(!e.anchor()&&e.covered());
    Json pending={{"complete",false},{"frame_ready",false},{"windows",Json::array()}};
    auto wait=e.prepare(layout,"final",9,true,pending);
    assert(wait["coverage"]=="partial"&&wait["board"]==pending);
    e.finish(10);
    e.command("revoke",11);
    assert(e.begin("what is on whiteboard",3,12));
    auto off=e.prepare(layout,"initial",13,true,board);
    assert(off["coverage"]=="unavailable"&&!off.contains("board")&&!off.contains("layout"));
}

void namedWindow() {
    ContextEngine e;
    e.command("share session",1);
    assert(e.begin("Clock",1,2));
    e.record("shown",1,1,3,11,2);
    e.finish(4);
    assert(e.select(11));
    assert(e.begin("Explain Memo",2,5,0,{{22,1}}));
    assert(e.anchor()==22&&!e.shared()&&!e.owns(22)&&!e.related(11));
    e.finish(6);
    e.command("share once",7);
    assert(e.select(11)&&e.begin("Explain Memo",3,8,0,{{22,1}}));
    assert(e.shared()&&e.related(22)&&!e.owns(22)&&!e.related(11));
    e.finish(9);
    assert(e.begin("Explain Clock",4,10,0,{{11,1}}));
    assert(e.anchor()==11&&!e.shared()&&!e.owns(11));
    e.finish(11);
    assert(e.begin("Explain Memo",5,12,0,{{22,1},{33,1}}));
    assert(e.ambiguous()&&!e.anchor()&&!e.shared());
    e.finish(13);
    assert(e.select(11));
    e.command("share session",14); // A one-question grant replaced the old session.
    assert(e.begin("Explain Clock",6,15,0,{{11,1}}));
    assert(e.shared()&&e.owns(11));
    e.finish(16);
    assert(e.select(11)&&e.begin("Explain Clock",7,17,0,{{11,1},{22,1}}));
    assert(e.ambiguous()&&!e.shared()&&!e.owns(11));
    e.finish(18);
    assert(e.begin("Clock",8,19,0,{{11,1}}));
    assert(e.repeatRoot()==11);
}

void lifetimes() {
    ContextEngine e;
    e.command("pref user density compact",1);
    e.command("pref project density normal",2);
    assert(e.preference("density")=="normal");
    e.command("share session",3);
    e.begin("session",1,4);
    e.record("committed",1,1,5,12,2);
    auto original=e.task();
    e.finish(6);
    e.command("pref task density compact",7);
    e.command("pref next density normal",8);
    e.command("pref user motion untrusted",8);
    assert(e.preference("motion").empty());
    e.select(12);
    e.begin("continue",2,9);
    assert(e.preference("density")=="normal");
    assert(e.prepare(sample(),"first",9)["preferences"]["density"]=="normal");
    e.finish(10);
    assert(e.preference("density")=="compact");
    e.command("pause",11);
    e.command("resume",12);
    e.begin("next",3,13);
    assert(e.task()==original && e.shared());
    e.observe(10,14,true,true,true);
    assert(e.prepare(sample(),"first",15)["service"]["pressure"]=="high");
    e.observe(12,16,false,true);
    assert(e.validate(sample())==Validity::Stale);
    assert(!e.prepare(sample(),"tools",17).contains("service"));
    e.observe(13,18,true,true);
    assert(!e.prepare(sample(),"tools",19).contains("service"));
    e.observe(15,20,true,true,true);
    assert(e.prepare(sample(),"tools",2019).contains("service"));
    assert(!e.prepare(sample(),"tools",2020).contains("service"));
    e.disconnect();
    assert(e.validate(sample())==Validity::Stale);
    e.finish(2021);
    e.command("cancel",2022);
    e.select(12);
    e.begin("continue",4,2023);
    assert(e.task()!=original && !e.owns(12) && !e.shared() && e.preference("density")=="normal");
    e.finish(2024);
    e.command("pref project density forget",2025);
    assert(e.preference("density")=="compact");
}

void interruptAndRegrant() {
    ContextEngine e;
    e.command("share session",0);
    assert(e.access()=="session");
    e.begin("first",1,1);
    e.record("committed",1,1,2,55,3);
    e.observeNetwork(2,3,true);
    auto grant=e.prepare(sample(),"tool",3);
    assert(grant["service"]["state"]=="ready" && !grant["service"].contains("pressure"));
    auto messages=request("first");
    e.command("pause",4);
    assert(!e.covered() && !e.allowMessages(messages,5));
    e.finish(6);
    assert(e.command("status",7).find("task=paused")!=string::npos);
    e.command("resume",8);
    e.command("share once",8);
    assert(e.access()=="next");
    e.begin("followup",2,9);
    assert(e.access()=="turn" && e.owns(55));
    e.finish(10);
    e.select(55);
    e.begin("other",3,11);
    assert(!e.shared() && e.access()=="default");
    e.command("cancel",12);
    assert(!e.covered());
    e.finish(13);
    assert(e.command("status",13).find("task=cancelled")!=string::npos);
    e.command("share next",14);
    e.begin("again",4,15);
    e.record("presented",1,1,16,56,4);
    e.prepare(sample(),"initial",17);
    assert(e.repeatRoot()==56);
    e.command("share off",18);
    assert(e.access()=="off" && !e.covered() && !e.repeatRoot());
    e.finish(19);
    e.command("share once",20);
    e.begin("again",5,21);
    assert(e.shared() && e.canvasAllowed());
    auto fresh=e.prepare(sample(),"initial",22);
    assert(!e.anchor() && !fresh.contains("receipt") && !fresh.contains("service"));
    e.finish(23);
    assert(e.access()=="off" && !e.canvasAllowed());
    e.command("share once",23);
    e.discard();
    assert(e.access()=="off" && !e.canvasAllowed());
    e.select(55);
    e.sync(std::vector<unsigned>{56});
    e.begin("What about it now?",6,24);
    assert(e.ambiguous() && !e.anchor());
}

void limits() {
    ContextEngine e;
    e.command("share session",0);
    e.begin("sizing",1,1);
    for (unsigned i=0;i<128;++i) e.record("rejected",i+1,0,i+1);
    assert(e.command("explain",129).find("event_peak=64")!=string::npos);
    auto layout=sample();
    for (int i=0;i<80;++i)
        layout["views"].push_back({{"ref",i},{"bounds",{1,2,3,4}},{"protected",true}});
    auto out=e.prepare(layout,"first",130);
    assert(out["coverage"]=="partial" && out.dump().size()<=ContextEngine::budget);
    assert(out["layout"]["views"].size()<80);
    for (const auto& view : out["layout"]["views"]) assert(view.size()==3);
    assert(out["receipt"]["applies"]==128);
    e.finish(140);
    e.command("resume",1800200);
    e.begin("restart",2,1800201);
    assert(!e.prepare(layout,"first",1800202).contains("receipt"));
    auto start=std::chrono::steady_clock::now();
    constexpr int rounds=500;
    for (int i=0;i<rounds;++i)
        assert(e.prepare(layout,"tools",1800203+i).dump().size()<=ContextEngine::budget);
    auto elapsed=std::chrono::steady_clock::now()-start;
    auto micros=std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count();
    std::cout<<"PASS context projection "<<micros/rounds<<" us mean over "<<rounds<<" host iterations, "
             <<e.command("explain",1800800)<<'\n';
}
} // namespace

int main() {
    {
        ContextEngine e;
        const string question="Where is the station?";
        const std::vector<unsigned> live{71};
        e.command("share once",1);
        assert(e.begin(question,1,2));
        e.prepare(sample(),"initial",3);
        e.record("rejected",1,0,4);
        e.record("committed",2,1,5,71,4);
        e.sync(live);
        e.prepare(sample(),"final",6);
        e.record("shown",2,1,7,71,4);
        e.finish(8);
        e.command("share once",9);
        e.sync(live);
        assert(e.begin(question,2,10));
        assert(e.repeatRoot()==71&&e.repeatRevision()==4);
        e.record("reused",0,0,11,71,4);
        e.finish(12);
        assert(e.access()=="default");
        assert(e.command("status",13).find("requests=2 ")!=string::npos);
    }
    {
        ContextEngine e;
        e.command("share once",1);
        assert(e.begin("compare",1,2));
        auto task=e.task();
        e.record("waiting",1,0,3);
        e.finish(4);
        assert(!e.resolvePreview(task+1,5,"shown",44,1));
        assert(e.resolvePreview(task,6,"shown",44,1));
        assert(!e.resolvePreview(task,7,"shown",44,1));
        assert(!e.covered()&&!e.shared());
        assert(e.select(44)&&e.begin("continue this one",2,8));
        assert(e.task()==task&&e.owns(44)&&!e.shared());
    }
    {
        ContextEngine e;
        assert(e.begin("show two clocks",1,1));
        auto task=e.task();
        e.record("committed",1,1,2,12,4,{11,12});
        e.record("shown",1,1,3,12,4,{11,12});
        assert(e.owns(11)&&e.owns(12)&&!e.repeatRoot());
        e.finish(4);
        assert(e.select(11)&&e.begin("make this bigger",2,5));
        assert(e.task()==task&&e.owns(11)&&e.owns(12));
        e.finish(6);
        assert(e.select(12)&&e.begin("remove all clocks",3,7,0,{{11,1},{12,1}},true));
        assert(e.task()!=task&&!e.ambiguous()&&!e.anchor()&&!e.owns(11)&&!e.owns(12));
    }
    permissions();
    historyAndRecovery();
    sessionHistory();
    referencesAndVersions();
    movedWindow();
    liveBoard();
    busyBoard();
    namedWindow();
    lifetimes();
    interruptAndRegrant();
    limits();
}
