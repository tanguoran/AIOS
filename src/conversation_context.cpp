// The local conversation owns lifetime and permissions. The worker sees only
// the immutable messages assembled at launch, never this state or the UI tree.
#include "conversation.hpp"
#include "board_query.hpp"
#include "workspace.hpp"
#ifdef AIOS_ORBIT
#include "bridge.hpp"
#include "host.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <string_view>
#include <utility>

namespace ai {
namespace {
using std::string;
using cp::Id;

bool includes(const std::vector<Id>& ids,Id id) {
    return std::find(ids.begin(),ids.end(),id)!=ids.end();
}
Id rootNumber(const string& arg) {
    Id id=0;
    auto end=arg.data()+arg.size();
    auto r=std::from_chars(arg.data(),end,id);
    return r.ptr==end&&r.ec==std::errc{}?id:0;
}
struct Summary {
    bool graphic=false, control=false, clock=false;
    void scan(const cp::Node& n) {
        if(n.internal||!n.visible||!n.prefab.empty())return;
        graphic|=!n.marks.empty();
        control|=n.type=="button"||n.type=="switch"||n.type=="slider";
        for(const auto& child:n.children)scan(child);
    }
    const char* role()const{
        return clock?"clock":graphic&&control?"interactive_graphic":graphic?"graphic":control?"controls":"content";
    }
};

struct BoardItem {
    const cp::Node& root;
    Summary summary;
    string caption;
    bool clear, heading=false, singleText=false;
    bool publicTitle(const string& key)const{
        return heading&&!caption.empty()&&caption.find_first_of(".@/\\:\r\n\t")==string::npos&&
               (key.empty()||caption.find(key)==string::npos);
    }
};

// Queries, local actions and every provider round must agree on which
// scene, viewport and pointer interaction actually reached the display.
bool currentFrame(const demo::UI& ui){
    const auto& s=ui.model;
    const auto& frame=ui.frame();
    return s.frameReady&&frame.ready&&!ui.drag.owner&&
           s.presentedRevision==s.view.revision&&s.presentedInteraction==s.interactionSerial&&
           frame.revision==s.view.revision&&frame.viewport==s.view.viewport&&
           frame.interaction==s.interactionSerial;
}

std::vector<BoardItem> boardItems(const demo::UI& ui){
    const auto& s=ui.model;
    const auto& frame=ui.frame();
    std::vector<BoardItem> items;
    if(!currentFrame(ui))return items;
    for(const auto& root:s.view.root.children){
        if(!root.visible||root.internal)continue;
        BoardItem item{root,{}, {},true};
        if(includes(s.aiRoots,root.id)){
            auto found=frame.views.find(root.id);
            if(found==frame.views.end()||!found->second.placed||!found->second.id.matches(root))continue;
            item.caption=found->second.captionText(s.view);
            const auto& source=found->second;
            const auto* label=s.view.get(source.captionNode);
            item.heading=label&&label->publicTitle&&!source.captionMark;
            item.clear=found->second.clear;
            item.summary.scan(root);
            // A single line displayed on its own can identify its view
            // locally. Never promote a body line to a public title.
            item.singleText=!item.heading&&!source.hms&&!source.pairedHands&&
                !item.summary.control&&!item.summary.graphic&&source.labels.size()==1&&
                source.labels.front().second==0;
            if(item.singleText){
                const auto* text=s.view.get(source.labels.front().first);
                if(text&&text->type=="text"&&!text->internal&&text->prefab.empty()&&
                   text->data.empty()&&!text->bindings.count("text")&&text->text.size()<=64)
                    item.caption=text->text;
                else item.singleText=false;
            }
            item.summary.clock=source.hms||source.pairedHands;
            // A timestamp in an otherwise named window is not its identity.
            if(item.summary.clock&&item.caption.empty()){
                item.summary.clock=source.labels.empty()&&!item.summary.control;
            }else if(item.summary.clock){
                BoardMentions title(item.caption);
                title.add(root.id,"Clock");
                title.add(root.id,"时钟");
                title.add(root.id,"钟表");
                title.resolve();
                item.summary.clock=!title.order.empty();
            }
        }else{
            if(!std::any_of(ui.hits.begin(),ui.hits.end(),[&](const demo::Hit& h){
                return h.owner==root.id&&h.action=="drag";
            }))continue;
            item.summary.clock=root.name=="clock";
        }
        items.push_back(std::move(item));
    }
    return items;
}

void mention(BoardMentions& names,const BoardItem& item){
    names.add(item.root.id,item.caption);
    if(item.summary.clock){
        names.add(item.root.id,"Clock");
        names.add(item.root.id,"时钟");
    }
}
} // namespace

string Conversation::destination()const {
    return cfg.endpoint+" / "+cfg.model;
}

void Conversation::dropPreview(){
    if(!layouts.preview)return;
    finishLayout(ui.model,layouts,false);
    const auto now=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
    context.resolvePreview(previewTask,now,"declined");
    previewQuestion.clear();
    previewTask=0;
    ui.answer.clear();
}

void Conversation::point(Id owner){
    if(!owner&&!selection)return;
    if(owner&&(!includes(ui.model.aiRoots,owner)||!ui.model.view.get(owner)))return;
    selection=owner;
    ++attentionEpoch;
    dropPreview();
    if(!ui.working)context.select(owner);
}

#ifdef AIOS_ORBIT
void Conversation::surfaceChanged(){
    // A change to the external exclusion invalidates pending layouts and any
    // previous native selection, even though the Canvas scene did not change.
    ++ui.model.interactionSerial;
    ++attentionEpoch;
    selection=0;
    if(!ui.working)context.select(0);
    dropPreview();
}

Json Conversation::browserWindow()const{
    if(!ui.appHost)return nullptr;
    const auto window=ui.appHost->window();
    Json out={{"state",window.state},{"protected",true}};
    const auto b=window.bounds;
    if(b.w)out["bounds"]={b.x,b.y,b.w,b.h};
    return out;
}
#endif

bool Conversation::boardReady()const{
#ifdef AIOS_ORBIT
    if(ui.appHost&&ui.appHost->placing())return false;
#endif
    return ui.panel==demo::Panel::None&&!ui.model.runtime.captured()&&currentFrame(ui);
}

bool Conversation::beginQuestion(long long now,string* presentationCues){
    const auto& s=ui.model;
    context.sync(s.aiRoots);
    dismissal={};
    bool group=false;
    namedWindows.clear();
    namedNodes.clear();
    BoardMentions names(current);
    if(!compat&&!request.jsonMode){
        if(!boardReady())return false;
        // Freeze the scope before projecting the bounded window list. Only
        // the model can consume this grant, and only for the complete set.
        const auto removal=boardRemoval(current);
        group=removal.quantity!=BoardRemoval::One;
        const auto items=boardItems(ui);
        for(const auto& item:items)if(includes(s.aiRoots,item.root.id)){
            const auto& visible=ui.frame().views.at(item.root.id);
            names.add(item.root.id,item.caption);
            // Bind a user's own words to rendered public nodes without
            // copying an arbitrary text field into the provider payload.
            for(const auto& label:visible.labels){
                if(label.second)continue;
                const auto* text=s.view.get(label.first);
                if(text&&!text->internal&&text->prefab.empty()&&text->type=="text"&&
                   text->data.empty()&&!text->bindings.count("text"))names.add(text->id,text->text);
            }
            if(removal.selected){
                // Only a deliberate pointer selection can resolve "this".
                // A task inferred from conversation history has no authority.
                if(!selection||item.root.id!=selection)continue;
            }else if(!removal.matches(item.heading||item.singleText?item.caption:string{},item.summary.role()))continue;
            ++dismissal.matched;
            if(item.root.pinned){++dismissal.pinned;continue;}
            dismissal.offer(turn,item.root);
        }
        // Do not let a title such as "Diagram" manufacture a drawing
        // requirement when the user only asked about the existing window.
        auto masked=names.resolve();
        if(presentationCues&&!names.order.empty())*presentationCues=std::move(masked);
        namedNodes=std::move(names.order);
        for(const auto& item:items)if(includes(s.aiRoots,item.root.id)){
            const auto id=item.root.id;
            const auto& visible=ui.frame().views.at(id);
            if(namedNodes.count(id)){
                namedWindows[id]=namedNodes.at(id);
                if(item.heading)namedNodes[visible.captionNode]=namedWindows[id];
            }
            for(const auto& label:visible.labels)
                if(!label.second&&namedNodes.count(label.first))
                    namedWindows.emplace(id,namedNodes.at(label.first));
        }
        // A description in the user's language need not occur in any
        // title. The model can identify a window by meaning, but may not
        // broaden an exact, plural, quoted, subcontent or pointer request.
        dismissal.alreadyClosed=!dismissal.matched&&!removal.name.empty()&&!group&&
            dismissedRevision==s.view.revision&&dismissedSubject==removal.name;
        if(!dismissal.matched&&!dismissal.alreadyClosed&&removal.canDescribe()&&namedNodes.empty()){
            for(const auto& item:items){
                const auto& root=item.root;
                if(!includes(s.aiRoots,root.id)||root.pinned||!root.prefab.empty()||
                   root.children.empty()||!item.publicTitle(cfg.key))continue;
                // Do not break a tie between identical titles by order.
                if(std::any_of(items.begin(),items.end(),[&](const auto& other){
                    return other.root.id!=root.id&&other.heading&&other.caption==item.caption;
                }))continue;
                dismissal.offer(turn,root);
            }
            dismissal.chooseOne=!dismissal.targets.empty();
        }
        dismissal.requested=group||removal.selected||dismissal.matched>0||dismissal.chooseOne||dismissal.alreadyClosed;
        dismissal.ambiguous=dismissal.matched&&!removal.accepts(dismissal.matched);
        if(removal.selected&&!dismissal.matched)dismissal.ambiguous=true;
        if(dismissal.ambiguous||dismissal.targets.size()>s.runtime.discover().maxOps||
           dismissal.references().dump().size()>ContextEngine::budget/2) dismissal.targets.clear();
    }
    return context.begin(current,turn,now,0,namedWindows,group||dismissal.chooseOne||dismissal.alreadyClosed);
}

Json Conversation::boardState()const{
    const bool ready=boardReady();
    Json state={{"frame_ready",ready},{"complete",ready},{"windows",Json::array()}};
    if(!ready)return state;
    auto& windows=state["windows"];
    const auto& s=ui.model;
    const auto& frame=ui.frame();
    state["revision"]=frame.revision;
    if(!dismissal.removed.empty()){
        state["dismissal"]=dismissalVerified()?"verified":"unconfirmed";
        state["dismissed_count"]=dismissal.removed.size();
        if(dismissal.pinned)state["skipped_pinned"]=dismissal.pinned;
    }else if(dismissal.requested){
        if(dismissal.alreadyClosed){
            state["dismiss_scope"]={{"already_closed",true}};
        }else if(dismissal.chooseOne){
            if(!dismissal.targets.empty())state["dismiss_scope"]={{"mode","choose_one"}};
        }else{
            state["dismiss_scope"]={{"matched",dismissal.matched},{"pinned",dismissal.pinned},
                                    {"ambiguous",dismissal.ambiguous}};
            if(!dismissal.targets.empty())state["dismiss_targets"]=dismissal.references();
        }
    }
#ifdef AIOS_ORBIT
    if(ui.appHost){
        if(orbit::bridgeDiscover()){
            const auto window=ui.appHost->window();
            const auto b=window.bounds;
            if(window.state=="visible"){
                Json browser={{"role","browser"},{"title","Orbit"},{"bounds",{b.x,b.y,b.w,b.h}},
                              {"protected",true}};
                if(orbit::layoutMode()&&(orbitLayout||orbit::bridgeReady())){
                    browser["toolbar"]=orbit::layoutName();
                    browser["controls_displayed"]=orbit::layoutPresented();
                }
                windows.push_back(std::move(browser));
            }else if(window.state=="pending")state["complete"]=false;
            else state["orbit"]=window.state;
        }else state["complete"]=false;
    }
#endif
    for(const auto& item:boardItems(ui)){
        const auto& root=item.root;
        const auto b=root.bounds;
        Json view={{"role",item.summary.role()},{"bounds",{b.x,b.y,b.w,b.h}}};
        // A local label match can refer back to the user's words. Only a
        // static heading can be exported verbatim, never a short body line.
        if(item.publicTitle(cfg.key))view["title"]=item.caption;
        auto match=namedWindows.find(root.id);
        if(match!=namedWindows.end())view["mention"]=match->second;
        const bool focused=root.id==selection&&root.id==context.anchor();
        if(focused)view["selected"]=true;
        if(s.runtime.manual(root.id)){
            view["manual"]=true;
            view["position_locked"]=true;
        }
        if(root.pinned){
            view["pinned"]=true;
            view["protected"]=true;
        }
        if(includes(s.aiRoots,root.id))view["editable"]=includes(assistance.layout.editable,root.id);
        if(!item.clear)view["obscured"]=true;
        auto grant=std::find_if(dismissal.targets.begin(),dismissal.targets.end(),
            [&](const auto& entry){return entry.second.matches(root);});
        if(grant!=dismissal.targets.end()&&!root.pinned){
            view["dismissible"]=true;
            view["dismiss_ref"]=grant->first;
            windows.insert(windows.begin(),view);
        }else if(dismissal.targets.empty()&&(focused||match!=namedWindows.end())){
            windows.insert(windows.begin(),view);
        }else windows.push_back(std::move(view));
    }
    return state;
}

bool Conversation::dismissalVerified()const{
    if(dismissal.removed.empty()||!boardReady())return false;
    for(auto id:dismissal.removed){
        if(ui.model.view.get(id)||ui.frame().views.count(id)||
           std::any_of(ui.hits.begin(),ui.hits.end(),[&](const demo::Hit& h){return h.owner==id;}))
            return false;
    }
    return true;
}

Json Conversation::dismissViews(const Json& calls){
    auto& s=ui.model;
    auto arguments=Json::array();
    for(const auto& call:calls)
        arguments.push_back(parseArguments(call.at("function").at("arguments").get_ref<const string&>()));
    const auto grants=dismissal.resolve(arguments);
    dismissal.targets.clear();
    const Json rejected={{"status","rejected"},{"error","invalid_or_stale_target"}};
    if(grants.empty()||!context.canvasAllowed()||context.validate(snapshot(false))!=ContextEngine::Validity::Current||
       !assistance.active()||!boardReady()||s.view.revision!=startRevision||
       s.interactionSerial!=assistance.inputEpoch)return rejected;
    std::vector<Id> ids;
    const auto& views=ui.frame().views;
    for(const auto& grant:grants){
        const auto* root=s.view.get(grant.root);
        const auto shown=views.find(grant.root);
        if(!root||!grant.matches(*root)||root->pinned||shown==views.end()||
           !shown->second.placed||!shown->second.id.matches(*root)||
           (dismissal.chooseOne&&!shown->second.clear))return rejected;
        ids.push_back(grant.root);
    }
    if(!s.removeViews(ids))return rejected;
    dismissedSubject=boardRemoval(current).name;
    dismissedRevision=s.view.revision;
    dismissal.removed=std::move(ids);
    layouts={};
    ++attentionEpoch;
    for(auto id:dismissal.removed){
        if(selection==id)selection=0;
        context.dismissed(id);
        if(assistance.focus==id)assistance.focus=0;
        if(ui.lastControlOwner==id)ui.lastControlOwner=0;
        for(const auto& h:ui.hits)if(h.owner==id&&h.action==ui.focus)ui.focus.clear();
    }
    context.sync(s.aiRoots);
    return {{"status","committed"},{"count",dismissal.removed.size()},
            {"next","Check board.dismissal in the latest frame before reporting success."}};
}
string Conversation::contextCommand(const string& cmd,long long now){
    if(cmd=="status"||cmd=="explain"){
        auto message=context.command(cmd,now)+" destination="+destination();
        if(message.size()>demo::Questions::maxAnswer)return "Context details too long. Check ai status.";
        return message;
    }
    bool withdraw=cmd=="share off"||cmd=="revoke"||cmd=="pause"||cmd=="cancel";
    if(withdraw){
        stop();
        dismissedSubject.clear();
        dismissedRevision=0;
        share=granted=false;
        selection=0;
        ++attentionEpoch;
        ui.reading=false;
        ui.answer.clear();
        lastDiagnostic.clear();
        previewTask=approvedRoot=0;
        previewQuestion.clear();
        approved={};
    }else if(ui.working||ui.model.runtime.captured()||ui.drag.owner)return "Context busy.";
    if(!withdraw&&!ui.enabled)return "Enable the configured backend first.";
    dropPreview();
    if(cmd.rfind("select ",0)==0){
        const auto id=rootNumber(cmd.substr(7));
        if(!id&&cmd!="select 0")return "Invalid root.";
        if(id&&(!includes(ui.model.aiRoots,id)||!ui.model.view.get(id)))return "Unknown root.";
        selection=id;
        ++attentionEpoch;
        context.sync(ui.model.aiRoots);
        context.select(id);
        return id?"Selected view "+std::to_string(id):"Selection cleared.";
    }
    return context.command(cmd,now);
}

string Conversation::layoutCommand(const string& cmd,long long now){
    auto& s=ui.model;
    if(cmd=="preview")return layouts.preview?preview():"No pending layout.";
    if(cmd=="reject"){
        dropPreview();
        return "Layout declined. Current views kept.";
    }
    if(cmd=="list"){
        string out="Local root IDs:";
        for(const auto& n:s.view.root.children)if(includes(s.aiRoots,n.id)){
            const auto& b=n.bounds;
            out+=" "+std::to_string(n.id)+"@"+std::to_string(b.x)+","+std::to_string(b.y)+
                (n.pinned?"(pinned)":s.runtime.manual(n.id)?"(manual)":"");
        }
        return out;
    }
    if(cmd.rfind("pin ",0)==0||cmd.rfind("unpin ",0)==0){
        bool pin=cmd[0]=='p';
        auto id=rootNumber(cmd.substr(pin?4:6));
        if(!includes(s.aiRoots,id)||!s.runtime.pin(id,pin))return "No eligible view.";
        s.view=s.runtime.inspect();
        dropPreview();
        return pin?"View pinned.":"View unpinned.";
    }
    if(cmd!="accept"&&cmd!="undo")return "Use preview, accept, reject, undo, list, pin ID or unpin ID.";
    if(ui.typing||ui.reading||!s.frameReady||s.presentedRevision!=s.view.revision||
       s.presentedInteraction!=s.interactionSerial||(!ui.focus.empty()&&ui.focus.rfind("local/",0)==0))
        return "Finish the current interaction first.";
    if(cmd=="undo")dropPreview();
    auto issue=cmd=="accept"?finishLayout(s,layouts,true):undoLayout(s,layouts);
    if(!issue.empty()){
        if(cmd=="accept"){
            context.resolvePreview(previewTask,now,"invalidated");
            previewQuestion.clear();
            previewTask=0;
        }
        return "Layout unavailable: "+issue;
    }
    context.sync(s.aiRoots);
    if(cmd=="accept"&&!layouts.confirmedRoots.empty()){
        approvedRoot=layouts.confirmedRoots.front();
        approved.begin(s.turn,s.view,verification.goal);
        approved.base=s.view.revision-1;
        approved.attempt(s.view,"committed","",layouts.confirmedRoots,false,now);
    }
    ui.answer.clear();
    return "Layout committed. Awaiting frame.";
}

bool Conversation::settleApproval(long long now){
    const auto& s=ui.model;
    approved.check(s.view,ui.frame(),s.interactionSerial,
        s.frameReady&&!ui.drag.owner&&ui.panel==demo::Panel::None,now,approved.since+2000,previewQuestion);
    if(approved.outcome=="pending")return false;
    context.resolvePreview(previewTask,now,approved.outcome,approvedRoot,approved.revision);
    lastDiagnostic+=" layout_result="+approved.outcome+" layout_rev="+std::to_string(approved.revision);
    ui.answer=approved.feedback();
    ui.localReceipt=true;
    ui.page=0;
    approvedRoot=previewTask=0;
    approved={};
    previewQuestion.clear();
    return true;
}

void Conversation::planLayout(){
    const auto& s=ui.model;
    auto& policy=assistance.layout;
    policy=LayoutPolicy{};
    policy.restrictEdits=true;
    policy.shareGeometry=context.canvasAllowed();
    policy.direct=planning.primary;
    policy.relation=planning.relation;
    policy.anchor=planning.anchor;
    for(const auto& root:s.view.root.children){
        const auto id=root.id;
        bool focused=false;
        if(!ui.focus.empty())for(const auto& h:ui.hits)
            if(h.owner==id&&h.action==ui.focus)focused=true;
        const auto& displayed=ui.frame().views;
        const auto found=displayed.find(id);
        if(!policy.shareGeometry||!includes(s.aiRoots,id)||root.pinned||!root.prefab.empty()||focused||
           !root.visible||root.internal||ui.drag.owner==id||found==displayed.end()||
           !found->second.placed||!found->second.id.matches(root)){
            policy.frozen.push_back(id);
            continue;
        }
        // Content editing follows the displayed AI-native view across
        // tasks. Layout and automatic reflow have separate authority.
        policy.editable.push_back(id);
        const auto& nodes=found->second.rendered;
        policy.rendered.insert(nodes.begin(),nodes.end());
        if(s.runtime.manual(id))continue;
        if(!planning.primary||!includes(s.adaptedRoots,id)||!assistance.shiftedRoots.empty())continue;
        if(context.owns(id)&&id!=ui.lastControlOwner)policy.movable.push_back(id);
        policy.previewable.push_back(id);
    }
    // The answer bubble appears during inference and survives the commit.
    // Its hit region must not cover the very output we are verifying.
    policy.exclusions.push_back(ui.answerPreview());
    if(ui.reading)policy.exclusions.push_back({42,34,76,52});
#ifdef AIOS_ORBIT
    for(const auto& external:ui.externalAreas())
        if(external.w>0&&external.h>0)policy.exclusions.push_back(external);
#endif
}

Json Conversation::snapshot(bool full){
    const auto& s=ui.model;
    Json data={{"scene_rev",s.view.revision},{"viewport_rev",s.view.viewport},
        {"catalog_rev",s.catalogRev},{"interaction",s.interactionSerial},{"selection_rev",attentionEpoch}};
    if(!full)return data;
    data["display_revision"]=s.presentedRevision;
    data["scope"]="related";
    data["frame_ready"]=boardReady();
    if(!data["frame_ready"].get<bool>())return data;
    namespace ws=canvas::workspace;
    data["area_vu"]={0,ws::top,ws::width,ws::height};
    data["grid_vu"]={ws::gridX,ws::top,ws::gridStep};
#ifdef AIOS_ORBIT
    // The local window exists independently of the model's right to discover
    // it. Autonomous C/W clients and private browser contents stay local.
    if(ui.appHost&&context.shared()&&context.canvasAllowed()&&orbit::bridgeDiscover())
        data["browser"]=browserWindow();
#endif
    data["views"]=Json::array();
    const auto& local=assistance.layout;
    auto items=boardItems(ui);
    BoardMentions names(current);
    for(const auto& item:items)if(context.related(item.root.id))mention(names,item);
    names.resolve();
    for(const auto& item:items){
        const auto& n=item.root;
        if(!context.related(n.id))continue;
        auto ref=context.alias(n.id);
        if(ref.empty())continue;
        auto b=n.bounds;
        Json view={{"ref",ref},{"role",item.summary.role()},
            {"bounds",{b.x,b.y,b.w,b.h}},{"protected",!includes(local.movable,n.id)},
            {"editable",includes(local.editable,n.id)}};
        if(s.runtime.manual(n.id))view["manual"]=true;
        if(n.pinned)view["pinned"]=true;
        // Only an ordinal relative to this user's question crosses the
        // boundary. No caption, private text, persistent ID or edit token.
        auto match=names.order.find(n.id);
        if(match!=names.order.end())view["mention"]=match->second;
        if(!item.clear)view["obscured"]=true;
        auto& views=data["views"];
        if(n.id==selection&&n.id==context.anchor())view["selected"]=true;
        if(view.contains("selected")||view.contains("mention")){
            views.insert(views.begin(),view);
        }else views.push_back(std::move(view));
    }
    data["positions"]=layoutOptions(s,assistance);
    data["relation"]=local.relation;
    return data;
}

bool Conversation::prepareRequest(long long now){
    auto& s=ui.model;
    context.sync(s.aiRoots);
    if(!context.covered()||!context.allowMessages(request.messages,now))return false;
    if(compat)return true;
    bool visual=mode==Presentation::Compose&&!request.jsonMode&&!dismissal.requested;
#ifdef AIOS_ORBIT
    if(orbitLayout)visual=false;
#endif
    if(visual||dismissal.requested)planLayout();
    if(dismissal.chooseOne&&!dismissal.targets.empty()){
        // A composer can cover a candidate at submission. Filter only
        // after launch has waited for the new frame, never widen a grant.
        const auto& views=ui.frame().views;
        for(auto it=dismissal.targets.begin();it!=dismissal.targets.end();){
            auto frame=views.find(it->second.root);
            if(frame==views.end()||!frame->second.clear)it=dismissal.targets.erase(it);
            else ++it;
        }
        if(dismissal.targets.empty())request.tools=Json::array();
        else if(!request.tools.empty())request.tools=Json::array({dismissal.tool()});
    }
    if(context.shared()&&!request.jsonMode)context.observeNetwork(rounds+1,now,ui.connected);
    const char* phase=!rounds?"initial":recovery.hasFinalReceipt(request)?"final":
        recovery.resumed?"recovery":reviewed&&!calls?"review":"tool";
    Json board;
    if(!context.restricted()){
        if(!request.jsonMode)board=boardState();
#ifdef AIOS_ORBIT
        // The browser planner needs current geometry, never names from a
        // different window that could be mistaken for a navigation target.
        if(orbitPlan||orbitLayout){
            if(orbitPlan)board=boardState();
            for(auto& window:board["windows"])
                if(window.at("role")!="browser")window.erase("title");
        }
#endif
    }
    auto projection=context.prepare(snapshot(visual&&context.shared()),phase,now,visual,board);
    // Never offer a choice over a cropped or unverified list. In particular
    // an enum in the tool schema must not outlive its displayed candidates.
    if(dismissal.chooseOne&&!dismissal.targets.empty()&&
       (!projection.contains("board")||!dismissal.allPresented(projection.at("board")))){
        dismissal.targets.clear();
        request.tools=Json::array();
        if(projection.contains("board")){
            auto& visible=projection["board"];
            visible.erase("dismiss_scope");
            for(auto& row:visible["windows"]){
                row.erase("dismissible");
                row.erase("dismiss_ref");
            }
        }
    }
    // One trusted, typed block per POST. Preserve any recovery instruction that
    // was appended after the previous block, without re-adding the user prompt.
    auto& system=request.messages.at(0).at("content").get_ref<string&>();
    constexpr std::string_view tag="\n[AIOS context] ";
    const auto at=system.find(tag);
    if(at!=string::npos){
        auto end=system.find('\n',at+tag.size());
        system.erase(at,end==string::npos?string::npos:end-at);
    }
    system+=string(tag)+projection.dump();
    return context.covered();
}

void Conversation::retireContext(long long now){
    if(!compat&&ui.enabled&&!cancel&&context.covered()&&!request.jsonMode){
        auto outcome=presentationOutcome();
        cp::Id root=outcome=="reused"?planning.reuse:
                    (outcome=="shown"||outcome=="presented")?assistance.focus:0;
        if(dismissal.requested&&recovery.applies){
            root=0;
            outcome=!recovery.commits?"rejected":dismissalVerified()?"shown":"unconfirmed";
        }
#ifdef AIOS_ORBIT
        // A toolbar receipt can never make a selected native view the
        // result of this task or confer ownership of it.
        if(orbitLayout&&recovery.applies)
            outcome=!recovery.commits?"rejected":orbit::layoutPresented()?"shown":"unconfirmed";
#endif
        if(layouts.preview){
            outcome="waiting";
            previewTask=context.task();
            previewQuestion=current;
        }
        else if(!result.error.empty()&&outcome=="text")outcome="failed";
        context.record(outcome,recovery.applies,recovery.commits,now,root,ui.model.view.revision,
                       assistance.created>1?assistance.confirmedRoots:std::vector<Id>{});
        if(root)previousInput=ui.model.interactionSerial;
    }else if(cancel)dropPreview();
    context.finish(now);
    dismissal={};
    namedWindows.clear();
    namedNodes.clear();
    aliases=ViewAliases{};
    if(startAttention==attentionEpoch)selection=0;
    else if(selection&&ui.model.view.get(selection))context.select(selection);
}
} // namespace ai
