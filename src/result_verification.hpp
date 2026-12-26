#pragma once

#include "protocol_scenes.hpp"
#include <algorithm>
#include <cmath>

// Local evidence only. Do not put labels, samples, tool arguments or pixels
// in the session summary. A successful write is not proof of user attention.
namespace ai {

struct ViewIdentity {
    cp::Id root=0,generation=0,content=0;
    bool matches(const cp::Node& node) const {
        return generation&&content&&root==node.id&&generation==node.generation&&
               content==node.contentRevision;
    }
    static ViewIdentity from(const cp::Node& n){
        return {n.id,n.generation,n.contentRevision};
    }
};

struct VisibleView {
    ViewIdentity id;
    bool clear=false,body=false,control=false,marker=false,red=false;
    // Sources reached while painting this root, after visibility and clipping.
    std::vector<cp::Id> rendered;
    bool hms=false,pairedHands=false;
    std::map<std::pair<int,int>,unsigned> rotationAxes;
    void rotation(const cp::Mark& m,const std::string& source,double unit,int x,int y){
        const unsigned part=source=="timeA.hour"?1:source=="timeA.minute"?2:0;
        if(!part||!m.opacity||(m.type!="line"&&m.type!="rect"))return;
        // At zero source angle the hand points up. Match axes in screen
        // pixels so a design may split the hands across different nodes.
        const double dx=(m.type=="line"?(m.x+m.x2)*.5:m.x+m.w*.5)-m.px;
        const double dy=(m.type=="line"?(m.y+m.y2)*.5:m.y+m.h*.5)-m.py;
        const double a=std::remainder(m.rotation,360.)*.017453292519943295;
        if((std::sin(a)*dx+std::cos(a)*dy)*unit>=-1||
            std::abs(std::cos(a)*dx-std::sin(a)*dy)*unit>1)return;
        auto& axis=rotationAxes[{x,y}];
        axis|=part;
        pairedHands|=axis==3;
    }
    // A zero index is a text node. Otherwise it is a one-based mark index.
    std::vector<std::pair<cp::Id,size_t>> labels;
    unsigned shapes=0;

    // A local reference to the rendered caption. Never treat a node's
    // implementation name or an arbitrary paragraph as a window title.
    bool placed=false;
    cp::Id captionNode=0;
    size_t captionMark=0;
    unsigned captionRank=0;
    void caption(const cp::Node& n,size_t mark=0){
        if(n.internal||!n.prefab.empty()||!n.data.empty()||n.bindings.count("text"))return;
        const auto& text=mark?n.marks[mark-1].text:n.text;
        if(text.empty()||text.size()>64)return;
        const unsigned rank=n.publicTitle?3:
                            n.style=="label"||n.style=="strong"?2:1;
        if(rank==1&&(std::count(text.begin(),text.end(),' ')>3||n.style=="value"||n.style=="result"))return;
        if(rank>captionRank){
            captionNode=n.id;
            captionMark=mark;
            captionRank=rank;
        }else if(rank==1&&captionRank==1){
            // A lone short label can name a tile. Multiple body labels cannot.
            captionNode=0;
        }
    }
    std::string captionText(const cp::Snapshot& scene)const{
        if(!placed||!captionNode)return {};
        const auto* n=scene.get(captionNode);
        if(!n||captionMark>n->marks.size())return {};
        return captionMark?n->marks[captionMark-1].text:n->text;
    }
};

struct FrameEvidence {
    cp::Id serial=0,revision=0,viewport=0,interaction=0,hits=0;
    bool ready=false,sheet=false,typing=false,modal=false;
    std::map<cp::Id,VisibleView> views;
};

struct ResultGoal {
    bool required=false,graphic=false,control=false,marker=false,schematic=false;
    bool requiresNew=false,red=false;
    cp::Id reuse=0;
    demo::TimeDisplay time=demo::TimeDisplay::None;

    // One contract for private trial renders, actual frames and reuse. Frame
    // identity, overlying windows and input-map freshness are checked separately.
    const char* missing(const VisibleView& v) const {
        using demo::TimeDisplay;
        if(time!=TimeDisplay::None){
            const bool digital=time!=TimeDisplay::Analog&&v.hms;
            const bool hands=time!=TimeDisplay::Digital&&v.pairedHands&&(v.shapes||v.marker);
            if(!digital&&!hands)return time==TimeDisplay::Analog?"missing_hands":"missing_live_time";
        }
        if(graphic&&!v.shapes&&!v.marker)return "graphic";
        if(marker&&(!v.marker||(red&&!v.red)))return "marker";
        if(control&&!v.control)return "control";
        return nullptr;
    }
};

struct ResultVerification {
    ResultGoal goal;
    cp::Id turn=0,base=0,revision=0,frame=0,frameRevision=0;
    std::map<cp::Id,ViewIdentity> targets;
    ViewIdentity existing;
    unsigned attempts=0,commits=0,matched=0;
    bool movedOnly=false,refused=false;
    std::string outcome="text",reason="none",lastRefusal="none";
    long long since=0;

    void begin(cp::Id question,const cp::Snapshot& scene,ResultGoal required){
        *this=ResultVerification{};
        turn=question;
        base=scene.revision;
        goal=required;
        if(goal.reuse&&!goal.requiresNew){
            for(const auto& root:scene.root.children)
                if(root.id==goal.reuse)existing=ViewIdentity::from(root);
        }
    }

    bool action() const {return turn&&(goal.required||existing.root||attempts);}
    void attempt(const cp::Snapshot& scene,const std::string& status,const std::string& issue,
                 const std::vector<cp::Id>& changed,bool geometryOnly,long long now){
        ++attempts;
        if(status!="committed"){
            refused=true;
            lastRefusal=!issue.empty()&&issue.size()<=40&&
                issue.find_first_not_of("abcdefghijklmnopqrstuvwxyz_")==std::string::npos?
                issue:(status=="suppressed"?"suppressed":"rejected");
            return;
        }
        refused=false;
        ++commits;
        revision=scene.revision;
        since=now;
        movedOnly=geometryOnly&&targets.empty();
        for(const auto& root:scene.root.children){
            if(std::find(changed.begin(),changed.end(),root.id)==changed.end())continue;
            // A neighbour moved by the layout engine, or a repositioned clock,
            // must never stand in for a newly requested illustration.
            if(!geometryOnly&&(!goal.requiresNew||root.generation>base))
                targets[root.id]=ViewIdentity::from(root);
        }
    }

    void decide(const char* result,const std::string& code){
        outcome=result;
        reason=code;
    }
    // Called only from the event loop. No waits, tool execution or inference.
    void check(const cp::Snapshot& scene,const FrameEvidence& shown,cp::Id interaction,
               bool displayReady,long long now,long long deadline,const std::string& question={}){
        matched=0;
        frame=shown.serial;
        frameRevision=shown.revision;
        if(!action()){decide("text","none");return;}
        const bool reuse=targets.empty()&&existing.root&&!commits;
        if(!reuse&&targets.empty()){
            if(commits)decide("partial",movedOnly?"only_moved":"missing_target");
            else decide("not_submitted",attempts?lastRefusal:"no_apply");
            return;
        }
        if(!since)since=now;
        const bool current=displayReady&&shown.ready&&shown.serial&&
            shown.revision==scene.revision&&shown.revision>=revision&&
            shown.viewport==scene.viewport&&shown.interaction==interaction;
        auto assess=[&](const ViewIdentity& id)->const char*{
            auto root=std::find_if(scene.root.children.begin(),scene.root.children.end(),
                                   [&](const cp::Node& n){return id.root==n.id;});
            if(root==scene.root.children.end()||!id.matches(*root))return "replaced";
            if(!root->visible)return "hidden";
            if(!current)return "frame";
            auto it=shown.views.find(id.root);
            if(it==shown.views.end()||!it->second.id.matches(*root))return "absent";
            const auto& v=it->second;
            if(!v.clear)return "obscured";
            if(!v.body&&!v.shapes&&!v.marker&&!v.control)return "empty";
            if(goal.schematic)if(auto issue=schematicIssue(v,scene,question))return issue;
            if(auto issue=goal.missing(v))return issue;
            if(goal.control&&shown.hits!=shown.serial)return "control";
            ++matched;
            return nullptr;
        };
        const char* fail=reuse?assess(existing):nullptr;
        for(const auto& entry:targets){
            const auto* issue=assess(entry.second);
            if(issue&&!fail)fail=issue;
        }
        if(fail){
            if(matched)decide("partial",fail);
            else if(std::string(fail)=="replaced"||std::string(fail)=="hidden")
                decide("invalidated",fail);
            else if(!current&&now-since<2000&&now<deadline)decide("pending",fail);
            else if(!current||std::string(fail)=="obscured"||std::string(fail)=="absent")
                decide("unconfirmed",fail);
            else decide(commits?"partial":"not_submitted",fail);
        }else if(refused&&commits)decide("partial",lastRefusal);
        else decide(reuse?"reused":"shown","verified");
    }
    // A failure to lay out new written content can still yield a cloud
    // answer. A denied operation, stale state or pending approval cannot.
    std::string contentNotice() const {
        if(commits||existing.root)return {};
        if(!attempts)return "未收到画布操作";
        if(lastRefusal=="size_limit")return "卡片尺寸超限";
        if(lastRefusal=="area_limit"||lastRefusal=="continuous_space"||lastRefusal=="layout_unsatisfied")
            return "画布空间不足";
        if(lastRefusal=="node_limit")return "组件数量超限";
        if(lastRefusal=="invalid_request")return "卡片格式有误";
        if(lastRefusal=="missing_glyph")return "部分文字无法显示";
        if(lastRefusal=="text_clipped"||lastRefusal=="text_overlap"||lastRefusal=="text_overflow"||
           lastRefusal=="text_contrast"||lastRefusal=="label_obscured")return "文字排版未通过检查";
        return {};
    }
    std::string feedback() const {
        if(outcome=="pending")return commits?"画布更新已提交，正在确认显示。":"正在确认原有视图。";
        if(outcome=="unconfirmed")return commits?"更新已提交，暂时无法确认显示。":"暂时无法确认原有视图。";
        if(outcome=="invalidated")return "目标已变化，未重新打开。";
        if(outcome=="partial"){
            if(reason=="only_moved")return "仅调整了原有布局，未提交新的内容。";
            if(reason=="control")return "画布已更新，交互尚未确认。";
            return "部分更新已提交，未能确认全部要求。";
        }
        if(outcome=="not_submitted"){
            if(reason=="missing_live_time"||reason=="missing_hands")
                return "云端方案未通过走时检查，原画面已保留。";
            if(reason=="graphic"||reason=="marker"||reason=="control")
                return "云端方案缺少所需的可见图形或可操作控件，原画面已保留。";
            if(reason=="approval_required")return "画布尚未更新。按 G 查看布局调整建议。";
            if(reason=="missing_glyph")return "部分文字无法显示，本次未提交，原有画面已保留。";
            if(reason=="text_contrast")return "文字与背景对比不足，本次未提交。";
            if(reason=="schematic"||reason=="label"||reason=="marker_obscured"||reason=="graphic_cluster")
                return "方位示意不够清晰，本次未提交，原有画面已保留。";
            if(reason=="text_overlap"||reason=="label_obscured"||reason=="text_clipped")
                return "文字有遮挡或超出边界，本次未提交，原有画面已保留。";
            if(auto notice=contentNotice();!notice.empty())return notice+"，本次画布更新未提交。";
            return "本次画布更新未提交，原有画面已保留。";
        }
        if(outcome=="shown"||outcome=="reused"){
            if(goal.schematic)return outcome=="reused"?"原有示意图仍可见，地理位置未经核验。":
                "示意图已显示，地理位置未经核验。";
            if(outcome=="reused")return "原有视图仍可见。";
            return goal.control?"视图已显示，控件可操作。":"画布已更新并显示。";
        }
        return {};
    }
    static const char* schematicIssue(const VisibleView& v,const cp::Snapshot& scene,const std::string& question){
        if(v.shapes<3||v.labels.empty())return "schematic";
        if(!labelMatches(v,scene,question))return "label";
        return nullptr;
    }
private:
    // Only visible labels can corroborate the user's subject. A name or ID
    // supplied by a model is not evidence. This is not geographic validation.
    static bool labelMatches(const VisibleView& view,const cp::Snapshot& scene,std::string question){
        auto lower=[](std::string& s){for(char& c:s)if(c>='A'&&c<='Z')c+=32;};
        lower(question);
        for(auto [node,mark]:view.labels){
            const auto* n=scene.get(node);
            if(!n||mark>n->marks.size())continue;
            auto label=mark?n->marks[mark-1].text:n->text;
            lower(label);
            if(label.size()>=3&&question.find(label)!=std::string::npos)return true;
            for(size_t i=0;i<label.size();){
                const auto start=i;
                while(i<label.size()&&label[i]>='a'&&label[i]<='z')++i;
                if(i-start>=3&&question.find(label.substr(start,i-start))!=std::string::npos)return true;
                if(i>start)continue;
                const auto lead=static_cast<unsigned char>(label[i]);
                if(lead>=0xe0&&lead<0xf0&&i+6<=label.size()&&
                   static_cast<unsigned char>(label[i+3])>=0xe0&&
                   question.find(label.substr(i,6))!=std::string::npos)return true;
                ++i;
            }
        }
        return false;
    }
};
} // namespace ai
