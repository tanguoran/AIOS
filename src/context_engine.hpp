#pragma once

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
    using Terms = std::set<Text>;
    static constexpr Time retention = 30 * 60 * 1000;
    static constexpr std::size_t maxTasks = 16;

    struct Event {
        Time time;
        Text status;
        unsigned applies, commits;
    };
    struct Task {
        Id id = 0, revision = 1;
        Text state = "active";
        Terms terms;
        std::map<Id, Id> roots; // Owned root -> instance generation.
        Preferences prefs;
        std::deque<Event> events;
        Text shownQuestion;
        Id shownRoot=0, shownRevision=0;
        Time shownAt=0;
        bool ended() const { return state == "cancelled" || state == "done"; }
    };
    struct Pair {
        Time time;
        Text question, answer;
        Id task; // Nonzero when a response depends on an expanded grant.
        Id policy;
    };
    enum class Grant { None, Once, Session };

    std::map<Id, Task> tasks;
    std::deque<Pair> pairs;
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
    // Match user-supplied words only. This weak hint can suggest adjacency,
    // never merge tasks, retain a session grant, edit a view or authorize a move.
    static Terms terms(const Text& question) {
        Terms result;
        Text word;
        auto flush = [&] {
            if (word.size() >= 3 && !oneOf(word, {"show","the","and","can","you","what","how",
                    "that","this","where","which","please","with","from","for","time","now",
                    "there","its","map","draw","clock","help","why","about","give","tell"}))
                result.insert(word);
            word.clear();
        };
        Text prior;
        for (std::size_t i=0; i<question.size();) {
            unsigned char c=question[i];
            if (c<128) {
                prior.clear();
                if (c>='A' && c<='Z') c+='a'-'A';
                if ((c>='a' && c<='z') || (c>='0' && c<='9')) word+=static_cast<char>(c);
                else flush();
                ++i;
            } else {
                flush();
                auto length=c<224 ? 2u : c<240 ? 3u : 4u;
                Text current=question.substr(i,length);
                if (c>=0xe4 && c<=0xe9) {
                    Text key=prior+current;
                    if (!prior.empty() && !oneOf(key,{"现在","时间","几点","哪里","位置","地图","在哪",
                            "这个","那个","地方","显示","告诉","帮我","看看","怎么","一下","什么"}))
                        result.insert(key);
                    prior=current;
                } else prior.clear();
                i+=length;
            }
        }
        flush();
        return result;
    }
    void infer(const Text& question, const Terms& keywords) {
        bool pointer=false;
        for (auto cue : {"那个","这个","这里","那里","这张","刚才","它","there","this ","that "," it "})
            if (question.find(cue)!=Text::npos) pointer=true;
        std::set<Id> candidates;
        for (const auto& item : tasks) {
            const auto& t=item.second;
            if (t.ended() || t.state=="paused" || t.roots.empty()) continue;
            if (std::any_of(keywords.begin(),keywords.end(),[&](const Text& k){return t.terms.count(k);}))
                for (const auto& root : t.roots) candidates.insert(root.first);
        }
        if (pointer && candidates.empty())
            for (const auto& item : tasks)
                if (!item.second.ended() && item.second.state!="paused")
                    for (const auto& root : item.second.roots) candidates.insert(root.first);
        if (candidates.size()==1) focus=*candidates.begin();
        else if (pointer) uncertain=true;
    }
    void expire(Time now) {
        for (auto& entry : tasks) {
            auto& events=entry.second.events;
            while (!events.empty() && now-events.front().time>=retention) events.pop_front();
            if (now-entry.second.shownAt>=retention) entry.second.shownQuestion.clear();
        }
        while (!pairs.empty() && now-pairs.front().time>=retention) pairs.pop_front();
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
        return covered() && now>=started && now-started<120000;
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
    static constexpr std::size_t maxQuestion=256, budget=1200;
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
        auto keys=terms(question);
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
                // Like keyword hints, a fresh name match creates a read-only
                // association. It does not resume another task or its grant.
                if (named.empty()) infer(question,keys);
                else if (named.size()==1) focus=named.begin()->first;
                else uncertain=true;
            }
        }
        if (!taskId) {
            if (tasks.size()>=maxTasks) {
                auto oldest=tasks.begin();
                if (oldest->first==sessionTask) sessionTask=0;
                tasks.erase(oldest);
            }
            taskId=++counter;
            auto& t=tasks[taskId];
            t.id=taskId;
            t.terms=std::move(keys);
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
                " event_peak="+std::to_string(eventPeak)+" selected="+std::to_string(selection);
        }
        if (turn && cmd!="pause" && cmd!="cancel") return "Busy. Cancel the active turn first.";
        if (cmd=="default") {
            resetGrant(false);
            return "Default context policy restored.";
        }
        if (oneOf(cmd,{"share once","share next","share session"})) {
            const auto scope=selection ? ownerOf(selection) : taskId;
            if (cmd=="share session" && scope && !tasks.at(scope).ended()) {
                if (sessionTask && scope!=sessionTask) ++policy;
                pending=Grant::None;
                sessionTask=scope;
                return selection ? "Context shared with this destination for the selected task." :
                    "Context shared with this destination for the current task.";
            }
            if (sessionTask) {
                sessionTask=0;
                ++policy;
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
                if (sessionTask==taskId) sessionTask=0;
                t.prefs.clear();
                t.terms.clear();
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
        if (t.events.size()==32) t.events.pop_front();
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
        if(t.events.size()==32)t.events.pop_front();
        t.events.push_back({now,outcome,1,root?1u:0u});
        eventPeak=std::max(eventPeak,t.events.size());
        return true;
    }
    std::size_t historySize() const {return pairs.size();}
    void remember(const Text& question,const Text& answer,Time now) {
        if (!current(now) || restricted() || submitted!=question || answer.empty() || answer.size()>2048) return;
        // A reply derived from a one-turn projection loses its forwarding
        // authority at turn end. Never downgrade it into ordinary history.
        if (shared() && sessionTask!=taskId) return;
        if (pairs.size()==3) pairs.pop_front();
        pairs.push_back({now,question,answer,shared()?taskId:0,policy});
    }
    Json history(Time now) {
        expire(now);
        Json out=Json::array();
        if (!current(now) || restricted()) return out;
        for (const auto& pair : pairs) {
            if (pair.task && (!shared() || pair.task!=taskId || pair.policy!=policy)) continue;
            out.push_back({{"role","user"},{"content",pair.question}});
            out.push_back({{"role","assistant"},{"content",pair.answer}});
        }
        return out;
    }

    // The caller keeps the original protocol records. Validate them as a
    // whole before *every* send. Never salvage an orphan call or rewrite an ID.
    bool allowMessages(const Json& list,Time now) {
        if (!current(now) || !list.is_array() || list.size()<2 ||
            !list[0].contains("role") || list[0]["role"]!="system") return false;
        auto approved=history(now);
        std::size_t i=1;
        if (!approved.empty() && list.size()>=2+approved.size() &&
            std::equal(approved.begin(),approved.end(),list.begin()+1)) i+=approved.size();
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
                if (restricted() && (name.rfind("canvas_",0)==0 || name=="orbit_layout")) return false;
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
        lastPurpose=oneOf(phase,{"first","initial","tool","tools","continue","review","recovery",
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
        // The live window list and optional task details have different
        // scopes. Keep the list available across all ordinary model rounds.
        const bool includeBoard=!restricted() && board.is_object();
        if (includeBoard) {
            auto& state=out["board"]=board;
            auto& windows=state["windows"];
            // Leave room for task and receipt metadata when expanded.
            const auto limit=budget-(shared()?200:0);
            while(!windows.empty() && out.dump().size()>limit) {
                windows.erase(windows.end()-1);
                state["complete"]=false;
            }
            clipped=!state.value("complete",false);
            out["coverage"]=clipped?"partial":"board";
            categories="board";
        }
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
            if (includeBoard) categories+=",board";
            if (clipped) out["coverage"]="partial";
        }
        published=out;
        bytes=out.dump().size();
        peak=std::max(peak,bytes);
        return out;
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
