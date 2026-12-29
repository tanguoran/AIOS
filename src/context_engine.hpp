#pragma once

#include "ai_limits.hpp"
#include "dialogue.hpp"
#include "text.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace ai {
using Json = nlohmann::json;

// A trusted event-loop instance belongs to one authenticated workspace and
// one configured destination. Never hand this object to a model worker.
class ContextEngine {
    using Id = std::uint64_t;
    using Time = long long;
    using Text = std::string;
    using Preferences = std::map<Text, Text>;
    static constexpr Time retention = 30 * 60 * 1000;
    static constexpr std::size_t maxTasks = 64, maxEvents = 64;

    struct Event {
        Time time;
        Text status;
        unsigned applies, commits;
    };
    struct Task {
        Id id = 0, revision = 1;
        Text state = "active";
        std::map<Id, Id> roots; // Owned root -> instance generation.
        Preferences prefs;
        std::deque<Event> events;
        Text shownQuestion;
        Id shownRoot=0, shownRevision=0;
        Time shownAt=0;
        bool ended() const { return state == "cancelled" || state == "done"; }
    };
    struct Pair {
        std::shared_ptr<const DialogueTurn> text;
        Id task; // Nonzero when a response depends on an expanded grant.
        Id policy;
    };
    enum class Grant { None, Once, Session };

    std::map<Id, Task> tasks;
    std::deque<Pair> pairs;
    std::size_t historyBytes = 0;
    DialogueWindow window;
    Preferences userPrefs, projectPrefs, nextPrefs, turnPrefs;
    Id counter = 0, policy = 1, turnPolicy = 0, taskId = 0, turn = 0;
    Id selection = 0, focus = 0, resumeId = 0, sessionTask = 0;
    Grant pending = Grant::None;
    bool denied = false, granted = false, uncertain = false, stale = false, lostSelection = false;
    bool firstSend = true;
    Time started = 0;
    Text submitted;
    std::map<Id, Text> aliases;
    unsigned reads = 0;
    Json published, versions;
    Id sentRevision = 0, sentSource = 0;
    std::size_t bytes = 0, peak = 0, eventPeak = 0;
    Text categories = "none", lastPurpose = "none";
    Id projections = 0;

    // The optional service sample is already an aggregate. Never take an IP,
    // process list or arbitrary value. A sequence gap requires a new baseline.
    struct Sample {
        Id seq = 0, task = 0;
        Time at = 0;
        bool valid = false, pressured = false, available = false, networkOnly = false;
    } service;
    Id sourceEpoch = 0;

    static bool oneOf(const Text& value, std::initializer_list<const char*> choices) {
        return std::find(choices.begin(), choices.end(), value) != choices.end();
    }
    Id ownerOf(Id root) const {
        for (const auto& entry : tasks) {
            const auto& t=entry.second;
            if (!t.ended() && t.state!="paused" && t.roots.count(root)) return t.id;
        }
        return 0;
    }
    void expire(Time now) {
        for (auto& entry : tasks) {
            auto& events=entry.second.events;
            while (!events.empty() && now-events.front().time>=retention) events.pop_front();
            if (now-entry.second.shownAt>=retention) entry.second.shownQuestion.clear();
        }
    }
    bool eligible(const Pair& pair) const {
        return !pair.task || (shared() && pair.task==taskId && pair.policy==policy);
    }
    void retireSharedHistory() {
        pairs.erase(std::remove_if(pairs.begin(),pairs.end(),[&](const Pair& pair){
            if (!pair.task) return false;
            historyBytes-=pair.text->wire().size();
            return true;
        }),pairs.end());
    }
    void resetGrant(bool block) {
        ++policy;
        denied=block;
        pending=Grant::None;
        granted=false;
        sessionTask=0;
        aliases.clear();
        published=Json();
        pairs.clear();
        historyBytes=0;
        window={};
        service={};
        if (block) {
            // Drop all derived associations, not just the wire projection.
            // A later opt-in must not resurrect a revoked receipt or anchor.
            taskId=focus=0;
            tasks.clear();
            turnPrefs.clear();
            submitted.clear();
        }
    }
    bool current(Time now) const {
        return covered() && now>=started && now-started<turnTimeoutMs;
    }
    static Json projectBoard(const Json& board) {
        // Count the JSON member itself, including its leading comma. Never
        // split a window or discard its flags to make the next record fit.
        constexpr auto limit=boardBudget-(sizeof(",\"board\":")-1);
        if (board.dump().size()<=limit) return board;
        Json state=board;
        // Keep window identities, actions and state ahead of the optional
        // composition. A large app scene must not evict unrelated grants.
        for(auto& row:state.at("windows"))
            if(row.erase("scene"))row["scene_omitted"]=true;
        if(state.dump().size()<=limit)return state;
        if(state.erase("fit")&&state.dump().size()<=limit)return state;
        state["complete"]=false;
        auto rows=std::move(state["windows"]);
        auto& visible=state["windows"]=Json::array();
        auto used=state.dump().size();
        if (used>limit) return {{"complete",false},{"frame_ready",false},{"windows",Json::array()}};
        for (auto& row:rows) {
            const auto cost=row.dump().size()+(visible.empty()?0:1);
            if (cost>limit-used) break;
            visible.push_back(std::move(row));
            used+=cost;
        }
        return state;
    }
    Text setPreference(const Text& args) {
        std::istringstream in(args);
        Text scope,key,value,extra;
        if (!(in>>scope>>key>>value) || (in>>extra)) return "Invalid context preference.";
        Preferences* p=nullptr;
        if (scope=="user") p=&userPrefs;
        if (scope=="project") p=&projectPrefs;
        if (scope=="turn" || scope=="next") p=&nextPrefs;
        if (scope=="task" && taskId && !tasks.at(taskId).ended()) p=&tasks.at(taskId).prefs;
        if (!p || !oneOf(key,{"visuals","density","motion"})) return "Invalid context preference.";
        if (value=="forget") p->erase(key);
        else if ((key=="visuals" && oneOf(value,{"on","off"})) ||
                 (key=="motion" && oneOf(value,{"normal","reduced"})) ||
                 (key=="density" && oneOf(value,{"normal","compact"}))) (*p)[key]=value;
        else return "Invalid context preference.";
        ++policy;
        return "Context preference updated.";
    }

public:
    enum class Destination { Remote, Local };
    enum class Validity { Current, Remeasure, Stale };
    static constexpr std::size_t maxQuestion=maxQuestionBytes, budget=4096, boardBudget=32768;
    explicit ContextEngine(Destination d=Destination::Remote): destination(d) {}
    ContextEngine(const ContextEngine&)=delete;
    ContextEngine& operator=(const ContextEngine&)=delete;

    // Forget also serves as a configuration boundary on model/endpoint changes.
    // Confirmed local preferences and an explicit refusal survive a chat reset.
    void forget() {
        resetGrant(denied);
        tasks.clear();
        taskId=selection=focus=resumeId=turn=0;
        service={};
        submitted.clear();
        turnPrefs.clear();
        nextPrefs.clear();
        lostSelection=false;
        bytes=peak=projections=eventPeak=0;
        categories=lastPurpose="none";
    }
    void discard(bool keepSelection=false) {
        pending=Grant::None;
        nextPrefs.clear();
        resumeId=0;
        if(!keepSelection){
            selection=0;
            lostSelection=false;
        }
    }
    bool select(Id root) {
        if (turn) return false;
        selection=root;
        lostSelection=false;
        return true;
    }
    // An explicitly authorized dismissal retires its own anchor. Other
    // disappearances still invalidate the turn in sync().
    void dismissed(Id root) {
        if (focus==root) focus=0;
        if (selection==root) selection=0;
    }
    template<class Collection> void sync(const Collection& liveRoots) {
        auto gone=[&](Id id) {
            return id && std::find(liveRoots.begin(),liveRoots.end(),id)==liveRoots.end();
        };
        if (gone(selection)) {selection=0; lostSelection=true;}
        if (gone(focus)) { stale=true; focus=0; }
        for (auto& entry : tasks) {
            auto& t=entry.second;
            for (auto it=t.roots.begin();it!=t.roots.end();) {
                if (gone(it->first)) {
                    aliases.erase(it->first);
                    if (t.shownRoot==it->first) t.shownQuestion.clear();
                    it=t.roots.erase(it);
                    ++t.revision;
                } else ++it;
            }
        }
    }
    bool begin(const Text& question,Id number,Time now,Id selected=0,
               const std::map<Id,std::size_t>& named={},bool group=false) {
        if (turn) finish(now);
        if (!number || question.empty() || question.size()>maxQuestion || !aios::valid_text(question)) {
            discard();
            return false;
        }
        expire(now);
        turn=number;
        started=now;
        submitted=question;
        turnPolicy=policy;
        reads=0;
        firstSend=true;
        stale=uncertain=false;
        focus=selected ? selected : selection;
        std::set<std::size_t> ordinals;
        for (const auto& match:named) ordinals.insert(match.second);
        // Explicit names outrank an unrelated click. Two views with the
        // same caption cannot be disambiguated by an old pointer selection.
        if (!named.empty() && !named.count(focus)) focus=0;
        taskId=focus ? 0 : resumeId;
        if (group) {
            // A group may span several tasks. Never inherit the last
            // pointed window's history or a task-wide sharing grant.
            focus=taskId=0;
        } else if (ordinals.size()!=named.size()) {
            uncertain=true;
            focus=taskId=0;
        } else if (focus) {
            taskId=ownerOf(focus);
        } else if (lostSelection && named.empty()) {
            uncertain=true;
            taskId=0;
        } else if (!taskId || !named.empty()) {
            taskId=0;
            for (const auto& entry : tasks) {
                const auto& t=entry.second;
                if (t.ended() || t.state=="paused" || t.shownQuestion!=question) continue;
                if (!named.empty() && !named.count(t.shownRoot)) continue;
                if (taskId) {
                    uncertain=true;
                    focus=taskId=0;
                    break;
                }
                taskId=t.id;
                focus=t.shownRoot;
            }
            if (!taskId && !uncertain) {
                // A literal label match is read-only. A model decides what
                // the question means, without inheriting another task's grant.
                if (named.size()==1) focus=named.begin()->first;
                else if (!named.empty()) uncertain=true;
            }
        }
        if (!taskId) {
            if (tasks.size()>=maxTasks) {
                auto oldest=tasks.begin();
                if (oldest->first==sessionTask) {
                    sessionTask=0;
                    retireSharedHistory();
                }
                tasks.erase(oldest);
            }
            taskId=++counter;
            auto& t=tasks[taskId];
            t.id=taskId;
        }
        auto& t=tasks.at(taskId);
        ++t.revision;
        t.state=uncertain ? "waiting" : "active";
        if (pending==Grant::Session) sessionTask=taskId;
        granted=pending==Grant::Once || taskId==sessionTask;
        turnPrefs=std::move(nextPrefs);
        discard();
        return true;
    }
    void finish(Time now) {
        expire(now);
        turn=focus=0;
        granted=uncertain=false;
        turnPrefs.clear();
        submitted.clear();
        aliases.clear();
        published=versions=Json();
        sentRevision=0;
    }
    Id task() const {return taskId;}
    Id anchor() const {return focus;}
    Id repeatRoot() const {
        if (!covered()) return 0;
        const auto& t=tasks.at(taskId);
        return t.shownQuestion==submitted && (!focus || focus==t.shownRoot) &&
            owns(t.shownRoot) ? t.shownRoot : 0;
    }
    Id repeatRevision() const {return repeatRoot() ? tasks.at(taskId).shownRevision : 0;}
    bool ambiguous() const {return uncertain;}
    bool covered() const {return turn && !stale && policy==turnPolicy;}
    bool shared() const {return covered() && granted;}
    // An explicit exception applies only to the authorized task or turn.
    // The more restrictive base policy survives expiry and failed questions.
    bool restricted() const {return denied && !shared();}
    bool canvasAllowed() const {return !restricted() && preference("visuals")!="off";}
    Text access() const {
        if (pending==Grant::Once) return "next";
        if (pending==Grant::Session || (sessionTask && sessionTask==(selection ? ownerOf(selection) : taskId)))
            return "session";
        return shared() ? "turn" : denied ? "off" : "default";
    }
    bool owns(Id root) const {
        return covered() && tasks.at(taskId).roots.count(root);
    }
    bool related(Id root) const {
        return covered() && root && (focus==root || owns(root));
    }
    Text alias(Id root) {
        if (!related(root)) return {};
        auto& name=aliases[root];
        if (name.empty()) name="v"+std::to_string(++counter);
        return name;
    }
    Text preference(const Text& key) const {
        const Preferences* layers[]={turn ? &turnPrefs : &nextPrefs,
            taskId ? &tasks.at(taskId).prefs : nullptr,&projectPrefs,&userPrefs};
        for (auto p : layers) if (p && p->count(key)) return p->at(key);
        return {};
    }

    // Called only by the trusted local control channel, never by a tool.
    Text command(const Text& cmd,Time now) {
        expire(now);
        if (cmd=="revoke" || cmd=="share off") {
            resetGrant(true);
            discard();
            return "Context revoked. Canvas tools disabled.";
        }
        if (cmd=="status" || cmd=="explain" || cmd.empty()) {
            return Text("Context destination=")+(destination==Destination::Remote ? "remote" : "local")+
                " share="+access()+" task="+(taskId ? tasks.at(taskId).state : "none")+
                " purpose="+lastPurpose+" fields="+categories+" bytes="+std::to_string(bytes)+
                " peak_bytes="+std::to_string(peak)+" requests="+std::to_string(projections)+
                " event_peak="+std::to_string(eventPeak)+" selected="+std::to_string(selection)+
                " turns="+std::to_string(pairs.size());
        }
        if (turn && cmd!="pause" && cmd!="cancel") return "Busy. Cancel the active turn first.";
        if (cmd=="default") {
            resetGrant(false);
            return "Default context policy restored.";
        }
        if (oneOf(cmd,{"share once","share next","share session"})) {
            const auto scope=selection ? ownerOf(selection) : taskId;
            if (cmd=="share session" && scope && !tasks.at(scope).ended()) {
                if (sessionTask && scope!=sessionTask) {
                    ++policy;
                    retireSharedHistory();
                }
                pending=Grant::None;
                sessionTask=scope;
                return selection ? "Context shared with this destination for the selected task." :
                    "Context shared with this destination for the current task.";
            }
            if (sessionTask) {
                sessionTask=0;
                ++policy;
                retireSharedHistory();
            }
            pending=cmd=="share session" ? Grant::Session : Grant::Once;
            return "Context shared with this destination for the next "+
                Text(pending==Grant::Session ? "task." : "question.");
        }
        if (cmd.rfind("pref ",0)==0) return setPreference(cmd.substr(5));
        if (taskId && !tasks.at(taskId).ended() && oneOf(cmd,{"pause","resume","done","cancel"})) {
            auto& t=tasks.at(taskId);
            if (turn) {
                stale=true;
                aliases.clear();
                published=Json();
                granted=false;
            }
            ++t.revision;
            t.state=cmd=="pause" ? "paused" : cmd=="resume" ? "active" :
                cmd=="done" ? "done" : "cancelled";
            discard();
            if (cmd=="resume") resumeId=t.id;
            if (t.ended()) {
                if (sessionTask==taskId) {
                    sessionTask=0;
                    retireSharedHistory();
                }
                t.prefs.clear();
                t.shownQuestion.clear();
                t.events.clear();
                t.roots.clear();
            }
            return "Context task "+t.state+".";
        }
        return "Use context status|explain|share once|share session|revoke|default|pref|pause|resume|done|cancel.";
    }

    // Only local receipts may update task evidence. A weak link to another
    // task does not become ownership merely because a view was reused.
    void record(const Text& status,unsigned applies,unsigned commits,Time now,Id root=0,Id generation=0,
                const std::vector<Id>& created={}) {
        if (!covered() || now<started || commits>applies ||
            !oneOf(status,{"committed","shown","presented","reused","pending","unverified",
                "suppressed","rejected","denied","unavailable","blocked","failed","waiting",
                "partial","cancelled","not_submitted","not_shown","unchanged","stale",
                "invalidated","unconfirmed","text"})) return;
        auto& t=tasks.at(taskId);
        ++t.revision;
        if (root && commits && oneOf(status,{"committed","shown","presented"})) {
            auto claim=[&](Id id){
                for (const auto& entry : tasks)
                    if (entry.first!=taskId && entry.second.roots.count(id)) return;
                if (id) t.roots[id]=generation ? generation : id;
            };
            claim(root);
            for (auto id:created) claim(id);
            if (!focus) focus=root;
            if (status=="committed") t.shownQuestion.clear();
            // A single-root reuse check cannot prove a whole batch is present.
            if (created.size()<=1 && owns(root) && (status=="shown" || status=="presented")) {
                t.shownRoot=root;
                t.shownRevision=generation;
                t.shownQuestion=submitted;
                t.shownAt=now;
            }
        }
        if (status=="waiting") t.state="waiting";
        if (oneOf(status,{"blocked","unavailable","failed","not_submitted"})) t.state="blocked";
        if (status=="committed" || status=="presented" || status=="shown") t.state="active";
        expire(now);
        if (t.events.size()==maxEvents) t.events.pop_front();
        t.events.push_back({now,status,applies,commits});
        eventPeak=std::max(eventPeak,t.events.size());
    }
    // A preview is accepted by the user after its originating worker has
    // exited. Resolve the waiting task without resurrecting any model grant.
    bool resolvePreview(Id expected,Time now,const Text& outcome,Id root=0,Id revision=0){
        if(!expected||turn||taskId!=expected||!tasks.count(expected)||
           tasks.at(expected).state!="waiting"||
           !oneOf(outcome,{"declined","invalidated","shown","partial","unconfirmed"}))return false;
        auto& t=tasks.at(expected);
        if(root&&revision){
            if(ownerOf(root)&&ownerOf(root)!=expected)return false;
            t.roots[root]=revision;
        }
        ++t.revision;
        t.state=outcome=="shown"?"active":"blocked";
        expire(now);
        if(t.events.size()==maxEvents)t.events.pop_front();
        t.events.push_back({now,outcome,1,root?1u:0u});
        eventPeak=std::max(eventPeak,t.events.size());
        return true;
    }
    std::size_t historySize() const {return pairs.size();}
    const DialogueWindow& historyWindow() const {return window;}
    void observePrompt(const PromptSize& size,Time now) {
        if(current(now) && !restricted()) window.observe(size);
    }
    void limitPrompt(const PromptSize& size,bool transport,Time now) {
        if(current(now) && !restricted()) window.rejected(size,transport);
    }
    void remember(const Text& question,const Text& answer,Time now) {
        if (!current(now) || restricted() || submitted!=question || answer.empty() ||
            answer.size()>maxAnswerBytes || !aios::valid_multiline(answer)) return;
        // A reply derived from a one-turn projection loses its forwarding
        // authority at turn end. Never downgrade it into ordinary history.
        if (shared() && sessionTask!=taskId) return;
        auto pair=std::make_shared<const DialogueTurn>(question,answer);
        historyBytes+=pair->wire().size();
        pairs.push_back({std::move(pair),shared()?taskId:0,policy});
        while(historyBytes>maxDialogueBytes){
            historyBytes-=pairs.front().text->wire().size();
            pairs.pop_front();
        }
    }
    Dialogue history(Time now) const {
        Dialogue out;
        if (!current(now) || restricted()) return out;
        out.reserve(pairs.size());
        for (const auto& pair : pairs) if (eligible(pair)) out.push_back(pair.text);
        return out;
    }

    // The caller keeps the original protocol records. Validate them as a
    // whole before *every* send. Never salvage an orphan call or rewrite an ID.
    bool allowMessages(const Json& list,Time now,const Dialogue& prior={}) {
        if (!current(now) || !list.is_array() || list.size()<2 ||
            !list[0].contains("role") || list[0]["role"]!="system") return false;
        // The only allowed reduction is a suffix of complete approved pairs.
        // Compare identity, including for identical questions in different turns.
        if (!prior.empty() && restricted()) return false;
        auto cursor=prior.size();
        for (auto p=pairs.rbegin();cursor && p!=pairs.rend();++p)
            if (eligible(*p) && prior[--cursor]!=p->text) return false;
        if (cursor) return false;
        std::size_t i=1;
        if (list[i]!=Json{{"role","user"},{"content",submitted}}) return false;
        // Even if the user repeats a question verbatim, a new turn can never
        // start with a previous turn's tool arguments, results or review.
        if (firstSend && i+1!=list.size()) return false;
        bool review=false;
        for (++i; i<list.size();) {
            const auto& message=list[i++];
            if (!message.contains("role") || message["role"]!="assistant") return false;
            if (!message.contains("tool_calls")) {
                if (review || i>=list.size() || !list[i].contains("role") ||
                    list[i]["role"]!="user" || !list[i].contains("content") ||
                    !list[i]["content"].is_string() ||
                    list[i]["content"].get_ref<const Text&>().rfind("[AIOS visual review]",0)!=0)
                    return false;
                review=true;
                ++i;
                continue;
            }
            const auto& calls=message["tool_calls"];
            if (!calls.is_array() || calls.empty()) return false;
            std::set<Text> ids;
            for (const auto& call : calls) {
                if (!call.is_object() || !call.contains("id") || !call["id"].is_string() ||
                    !call.contains("function") || !call["function"].contains("name") ||
                    !call["function"]["name"].is_string() ||
                    i>=list.size() || !list[i].is_object()) return false;
                const auto& id=call["id"].get_ref<const Text&>();
                const auto& reply=list[i++];
                if (id.empty() || !ids.insert(id).second || !reply.contains("role") ||
                    reply["role"]!="tool" || !reply.contains("tool_call_id") ||
                    reply["tool_call_id"]!=id) return false;
                const auto& name=call["function"]["name"].get_ref<const Text&>();
                if (restricted() && (name.rfind("canvas_",0)==0 || name=="system_objects_list" ||
                                     name=="system_object_apply" || name=="terminal_style" || name=="linux_app" || name=="dock_card" ||
                                     name.rfind("system_settings_",0)==0)) return false;
            }
        }
        firstSend=false;
        return true;
    }

    // A provider can publish a complete sample or consecutive events. An
    // invalidation never launches inference, and deltas cannot repair a gap.
    void observe(Id sequence,Time now,bool pressured,bool available,bool baseline=false) {
        if (!covered()) return;
        if (!baseline && service.valid && sequence<=service.seq) return;
        ++sourceEpoch;
        if (!baseline && (!service.valid || service.task!=taskId || sequence!=service.seq+1)) {
            service.valid=false;
            return;
        }
        service={sequence,taskId,now,true,pressured,available};
    }
    void observeNetwork(Id sequence,Time now,bool available) {
        observe(sequence,now,false,available,true);
        if (covered()) service.networkOnly=true;
    }
    void disconnect() {service.valid=false; ++sourceEpoch;}

    // safeLayout is generated by the trusted L6 adapter, not parsed from tool
    // arguments. It contains fixed enums, local aliases and integer geometry
    // only. Never put arbitrary scene text, raw node IDs or app objects here.
    Json prepare(const Json& safeLayout,const Text& phase,Time now,bool visual=true,
                 const Json& board=nullptr) {
        if (!current(now)) return Json();
        expire(now);
        const auto& t=tasks.at(taskId);
        sentRevision=t.revision;
        sentSource=sourceEpoch;
        versions=Json::object();
        for (auto key : {"scene_rev","viewport_rev","catalog_rev","interaction","selection_rev","target_rev"})
            if (safeLayout.contains(key)) versions[key]=safeLayout[key];
        lastPurpose=oneOf(phase,{"decision","first","initial","tool","tools","continue","review","recovery",
            "resume","final","closing","answer","visual","followup","retry"}) ? phase : "answer";
        ++projections;
        Json out={{"schema","aios.context/0.1"},{"snapshot","s"+std::to_string(++counter)},
                  {"phase",lastPurpose},{"coverage","unavailable"}};
        categories="mode";
        bool clipped=false;
        auto fits=[&](Json& parent,const char* key,const Json& part) {
            parent[key]=part;
            if (out.dump().size()<=budget) return true;
            parent.erase(key);
            clipped=true;
            return false;
        };
        if (shared()) {
            out["coverage"]="complete";
            out["task"]={{"state",t.state},{"rev",t.revision},{"ambiguous",uncertain}};
            categories="task";
            if (!t.events.empty()) {
                const auto& event=t.events.back();
                out["receipt"]={{"status",event.status},{"applies",event.applies},{"commits",event.commits}};
                categories+=",receipt";
            }
            if (visual && canvasAllowed()) {
                if (!safeLayout.is_object() || safeLayout.empty()) clipped=true;
                else {
                    Json base=safeLayout;
                    base.erase("views");
                    base.erase("positions");
                    const bool pendingFrame=!base.value("frame_ready",true);
                    if (pendingFrame) {
                        clipped=true;
                        base.erase("browser");
                    }
                    if (fits(out,"layout",base)) {
                        categories+=",layout";
                        auto& layout=out["layout"];
                        // Give a selection priority over placement suggestions
                        // without displacing those suggestions on other turns.
                        auto views=safeLayout.find("views");
                        bool selected=views!=safeLayout.end()&&views->is_array()&&!views->empty()&&
                            views->front().is_object()&&(views->front().value("selected",false)||
                                                       views->front().contains("mention"));
                        for (auto key : {selected?"views":"positions",selected?"positions":"views"}) {
                            if (pendingFrame || !safeLayout.contains(key)) continue;
                            const auto& items=safeLayout[key];
                            if (!items.is_array()) {fits(layout,key,items);continue;}
                            if (!fits(layout,key,Json::array())) continue;
                            auto& accepted=layout[key];
                            for (const auto& entry : items) {
                                accepted.push_back(entry);
                                if (out.dump().size()<=budget) continue;
                                accepted.erase(accepted.end()-1);
                                clipped=true;
                                break;
                            }
                        }
                    }
                }
            }
            if (service.valid && service.task==taskId && now>=service.at && now-service.at<2000) {
                Json fact={{"kind","measured"},{"age_ms",now-service.at},{"ttl_ms",2000}};
                if (service.networkOnly) {
                    fact["source"]="network";
                    fact["state"]=service.available ? "ready" : "unknown";
                } else {
                    fact["source"]="service";
                    fact["available"]=service.available;
                    fact["pressure"]=service.pressured ? "high" : "normal";
                }
                if (fits(out,"service",fact)) categories+=",service";
            }
            Json prefs=Json::object();
            if (visual) for (auto key : {"density","visuals","motion"}) {
                auto value=preference(key);
                if (!value.empty()) prefs[key]=value;
            }
            if (!prefs.empty() && fits(out,"preferences",prefs)) categories+=",preferences";
        }
        // Only the board can spend its separate allowance. Sharing task
        // details cannot evict a window or consume unused board capacity.
        if (!restricted() && board.is_object()) {
            auto& state=out["board"]=projectBoard(board);
            if (shared()) categories+=",board";
            else {
                categories="board";
                out["coverage"]="board";
            }
            if (!state.value("complete",false)) clipped=true;
        }
        if (clipped) out["coverage"]="partial";
        published=out;
        bytes=out.dump().size();
        peak=std::max(peak,bytes);
        return out;
    }
    // Evidence for semantic planning is sourced only from this active
    // task. No transcript, application payload or private tool arguments.
    Json receipts(Time now) {
        expire(now);
        Json result=Json::array();
        if(!current(now)||!shared()||sentRevision!=tasks.at(taskId).revision||sentSource!=sourceEpoch)
            return result;
        const auto& task=tasks.at(taskId);
        for(auto it=task.events.rbegin();it!=task.events.rend()&&result.size()<8;++it)
            result.push_back({{"status",it->status},{"applies",it->applies},{"commits",it->commits},
                              {"task_revision",task.revision}});
        return result;
    }
    // Local planner only. Every attempt counts, including a denied lookup.
    Json read(const Text& ref,const Text& field) {
        if (!shared() || reads>=2) return Json();
        ++reads;
        if (sentRevision!=tasks.at(taskId).revision || sentSource!=sourceEpoch) return Json();
        if (!oneOf(field,{"bounds","role","protected"}) || !published.contains("layout") ||
            !published["layout"].contains("views")) return Json();
        for (const auto& alias : aliases) if (alias.second==ref && related(alias.first)) {
            for (const auto& view : published["layout"]["views"])
                if (view.is_object() && view.value("ref",Text{})==ref && view.contains(field))
                    return view[field];
        }
        return Json();
    }
    Validity validate(const Json& layout) const {
        if (!covered() || sentRevision!=tasks.at(taskId).revision || sentSource!=sourceEpoch)
            return Validity::Stale;
        auto changed=[&](const char* key) {
            return versions.contains(key)!=layout.contains(key) ||
                   (versions.contains(key) && versions[key]!=layout[key]);
        };
        for (auto key : {"catalog_rev","interaction","selection_rev","target_rev"})
            if (changed(key)) return Validity::Stale;
        return changed("scene_rev") || changed("viewport_rev") ? Validity::Remeasure : Validity::Current;
    }

private:
    Destination destination;
};
} // namespace ai
