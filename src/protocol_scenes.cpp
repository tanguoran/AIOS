#include "protocol_scenes.hpp"
#include "text.hpp"
#include <algorithm>
#include <cstdio>
#include <set>
#include <string_view>

namespace demo {
using namespace cp;
using std::to_string;
const std::array<string,3> stageNames{"采集","处理","等待显示"};
const std::array<string,3> stageKeys{"capture","process","display_wait"};

namespace {
Catalog catalog(Box area,bool gridFrames) {
    Catalog c;
    c.area=area;
    c.composition=true;
    c.gridFrames=gridFrames;
    c.styles={"paper","sky","label","caption","clock","headline","heading","badge","rule",
              "left","center","strong","note","value","result","subtle","sunken","primary",
              "delta","icon","stage","chip","small","title","toggle","glass","bar"};
    c.actions={"alarm","settings","select","slider","detail","preset","pin","dismiss","resetWait"};
    c.actions.push_back("closeExplorer");
    for(int i=0;i<4;++i)c.actions.push_back("browse"+to_string(i));
    c.data={"time.jst","alarm.workday","camera.runs","camera.delta","camera.detail",
            "camera.selected","whatif.wait","whatif.total","whatif.saved"};
    return c;
}
Node make(string name,string type,Box box,string style="",string text="",string data="",string action="") {
    Node n;
    n.name=name; n.type=type; n.box=box; n.style=style;
    n.text=text; n.data=data; n.action=action;
    return n;
}
Op create(Node n) {
    Op op; op.kind="create"; op.node=std::move(n);
    return op;
}
Op target(string kind,Id id) {
    Op op; op.kind=kind; op.target=id;
    return op;
}

// These are ordinary component descriptions. No clock-specific node is registered.
Node clockCard(Box area) {
    auto card=make("clock","column",{area.w-44,15,36,20},"sky");
    card.pad=2; card.gap=1;
    auto row=make("actions","row",{0,0,-1,5});
    row.gap=2;
    row.children={
        make("alarm","switch",{0,0,20,-1},"toggle","工作日闹钟","alarm.workday","alarm"),
        make("settings","button",{0,0,10,-1},"glass","设置","","settings")
    };
    card.children={
        make("city","text",{0,0,-1,3},"caption","东京    JST"),
        make("time","text",{0,0,-1,6},"clock","","time.jst"),
        row
    };
    return card;
}

Node comparison() {
    auto panel=make("analysis","window",{8,15,102,68},"paper");
    auto detail=make("detail","group",{4,52,94,12},"sunken");
    detail.children={
        make("selected","text",{2,1,73,5},"strong","","camera.selected"),
        make("explanation","text",{2,6,88,4},"note","","camera.detail"),
        make("more","button",{75,1,17,5},"chip","展开明细","","detail")
    };
    panel.children={
        make("title","text",{4,2,23,6},"title","相机预览延迟"),
        make("source","text",{28,3,11,4},"badge","示例数据"),
        make("pin","button",{89,2,5,6},"icon","固定","","pin"),
        make("dismiss","button",{95,2,5,6},"icon","收起","","dismiss"),
        make("rule","rule",{4,9,94,1},"rule"),
        make("summary","text",{4,11,94,6},"headline","","camera.delta"),
        make("chart","bars",{4,19,94,31},"bar","三阶段耗时对比","camera.runs","select"),
        detail
    };
    return panel;
}
Node simulation() {
    auto n=make("simulation","window",{116,39,36,44},"paper");
    n.children={
        make("simTitle","text",{3,2,19,5},"heading","假设推演"),
        make("resetWait","button",{25,2,8,5},"small","复位","","resetWait"),
        make("label","text",{3,9,18,4},"label","等待显示"),
        make("wait","text",{21,9,12,4},"value","","whatif.wait"),
        make("slider","slider",{3,13,30,5},"primary","等待显示","whatif.wait","slider"),
        make("low","text",{3,18,10,3},"subtle","0 ms"),
        make("high","text",{27,18,7,3},"subtle","16 ms"),
        make("divider","rule",{3,23,30,1},"rule"),
        make("expected","text",{3,25,29,4},"label","预计总延迟"),
        make("total","text",{3,29,17,7},"result","","whatif.total"),
        make("saved","text",{20,30,13,5},"delta","","whatif.saved"),
        make("scope","text",{3,37,30,4},"note","仅模拟，不改变设备设置")
    };
    return n;
}
} // namespace

Workbench::Workbench(Box area,bool gridFrames):runtime(catalog(area,gridFrames)),view(runtime.inspect()) {}
static const Local* findLocal(const Node& n,const string& key){
    auto it=n.state.find(key);
    if(it!=n.state.end())return &it->second;
    for(auto& c:n.children)if(auto* entry=findLocal(c,key))return entry;
    return nullptr;
}
double Workbench::localValue(const string& key) const {
    auto* entry=findLocal(view.root,key);
    return entry?entry->value:0;
}
bool Workbench::localEvent(Id id,double value){
    if(!runtime.localEvent(id,value))return false;
    ++interactionSerial;
    view=runtime.inspect();
    return true;
}
Sample Workbench::forecast() const {
    auto sample=recent;
    sample.label="假设";
    sample.ms[2]=simulatedWait;
    return sample;
}
string Workbench::summary() const {
    return "新版慢了 "+to_string(recent.total()-old.total())+" ms，其中 "+
        to_string(recent.ms[2]-old.ms[2])+" ms 来自等待显示";
}
string Workbench::explanation() const {
    if(selected.stage=="capture")return "两版采集耗时相同，样例中没有额外等待。";
    if(selected.stage=="process")return "处理多用 1 ms，无法仅凭总时长定位具体算法。";
    return "这是耗时差异最大的阶段。拖动右侧滑块，查看缩短等待的效果。";
}

bool Workbench::submit(std::vector<Op> ops,bool assist) {
    Request req;
    req.base=view.revision; req.viewport=view.viewport; req.request=next++;
    req.turn=turn; req.assist=assist; req.ops=std::move(ops);
    req.purpose=assist?"explain":"workspace";
    req.fallback="当前无法添加视图";
    const auto r=runtime.apply(req);
    std::fprintf(stderr,"CP apply req=%llu rev=%llu status=%s err=%s op=%d\n",
        (unsigned long long)req.request,(unsigned long long)r.revision,
        r.status.c_str(),r.error.c_str(),r.failedOp);
    view=runtime.inspect();
    if(r.status=="suppressed")notice=req.fallback;
    else if(r.status=="rejected")notice="操作未完成  "+r.error;
    return r.status=="committed"||r.status=="unchanged";
}
bool Workbench::showClock() {
    if(view.find("clock"))return true;
    return submit({create(clockCard(runtime.discover().area))});
}
bool Workbench::showExplorer(const string& title,const std::vector<std::pair<string,string>>& items) {
    auto valid=[](const string& t,size_t bytes){
        return t.size()<=bytes&&t.find_first_not_of(' ')!=string::npos&&aios::valid_text(t);
    };
    if(quiet||dismissed||runtime.suppressed()||runtime.captured()||
       items.size()<2||items.size()>4||!valid(title,60))return false;
    const auto* old=view.find("explorer");
    if(old&&(old->id!=explorerId||old->pinned))return false;
    Box area=old?old->bounds:Box{8,15,96,39};
    for(const auto& n:view.root.children){
        auto b=n.bounds;
        if(&n!=old&&n.visible&&area.x<b.x+b.w&&b.x<area.x+area.w&&
           area.y<b.y+b.h&&b.y<area.y+area.h)return false;
    }
    auto card=make("explorer","window",area,"paper");
    card.children={
        make("explorerTitle","text",{4,2,81,6},"heading",title),
        make("explorerClose","button",{88,2,6,6},"icon","关闭","","closeExplorer")
    };
    int count=int(items.size());
    for(int i=0;i<count;++i){
        const auto& [label,detail]=items[i];
        if(!valid(label,18)||!valid(detail,180))return false;
        for(int j=0;j<i;++j)if(items[j].first==label)return false;
        int x=89*i/count,w=89*(i+1)/count-x-1;
        auto key=to_string(i);
        card.children.push_back(make("explorerTab"+key,"button",{4+x,10,w,6},"chip",label,"","browse"+key));
        auto body=make("explorerBody"+key,"text",{4,18,88,18},"sunken",detail);
        body.visible=i==0;
        card.children.push_back(std::move(body));
    }
    // Replace only our own children in one transaction, retaining the dragged root.
    std::vector<Op> ops;
    if(old){
        bool same=old->children.size()==card.children.size();
        for(size_t i=0;same&&i<card.children.size();++i)
            same=old->children[i].text==card.children[i].text;
        if(same)return true;
        for(const auto& child:old->children)ops.push_back(target("remove",child.id));
        for(auto& child:card.children){
            ops.push_back(create(std::move(child)));
            ops.back().target=old->id;
        }
    }else ops.push_back(create(std::move(card)));
    if(!submit(std::move(ops),true))return false;
    explorerId=view.find("explorer")->id;
    explorerIndex=0;
    return true;
}
void Workbench::restored(){
    view=runtime.inspect();
    if(auto* card=view.find("explorer")){
        explorerId=card->id;
        for(int i=0;i<4;++i){
            auto* body=view.find("explorerBody"+to_string(i));
            if(body&&body->visible)explorerIndex=i;
        }
    }
}
bool Workbench::selectExplorer(int index) {
    auto card=view.find("explorer");
    if(!card||card->id!=explorerId||card->pinned||runtime.captured()||index<0||index>=4)return false;
    if(index==explorerIndex)return true;
    std::vector<Op> ops;
    for(const auto& child:card->children){
        if(child.name!="explorerBody"+to_string(index)&&child.name!="explorerBody"+to_string(explorerIndex))continue;
        auto change=target("patch",child.id);
        change.fields={"visible"};change.node.visible=!child.visible;
        ops.push_back(change);
    }
    if(ops.size()!=2||!submit(std::move(ops)))return false;
    explorerIndex=index;
    return true;
}
bool Workbench::compare(bool explicitRequest) {
    if(!explicitRequest&&(quiet||dismissed)) {notice=summary();return false;}
    if(view.find("analysis"))return true;
    if(!explicitRequest) {
        // Do not cover a clock the user has moved into the suggested area.
        for(const auto& node:view.root.children){
            auto r=node.bounds;
            if(r.y<83 && r.y+r.h>15 && (r.x<110 || r.y+r.h>39)){
                notice=summary();return false;
            }
        }
    }
    auto ok=submit({create(comparison()),create(simulation())},!explicitRequest);
    if(ok){
        dismissed=false; runtime.suppress(quiet);
        selected={view.find("chart")->id,recent.revision,stageKeys[2]};
    }
    return ok;
}
bool Workbench::select(int stage) {
    auto c=view.find("chart");
    if(!c||stage<0||stage>2)return false;
    selected={c->id,recent.revision,stageKeys[stage]};
    std::fprintf(stderr,"CP selected=%s version=%u\n",selected.stage.c_str(),selected.version);
    return true;
}
bool Workbench::expand(bool open) {
    auto c=view.get(selected.chart);
    if(!c||c->name!="chart"||selected.version!=recent.revision)return false;
    if(open==bool(view.find("evidence")))return true;
    auto change=target("patch",view.find("more")->id);
    change.fields={"text"}; change.node.text=open?"收起明细":"展开明细";
    auto resize=target("patch",c->id);
    resize.fields={"h"};resize.node.box.h=open?24:31;
    auto d=target("patch",view.find("detail")->id);
    d.fields={"y","h"};d.node.box.y=open?45:52;d.node.box.h=open?19:12;
    std::vector<Op> ops{change,resize,d};
    if(open) {
        auto extra=create(make("evidence","text",{2,11,90,6},"note",
            "示例为单帧串行计时，缺少更细的跟踪记录，暂时无法判断根因。"));
        extra.target=d.target;ops.push_back(extra);
    }else if(auto e=view.find("evidence")) {
        // Release the extra row before shrinking its parent.
        ops.insert(ops.begin(),target("remove",e->id));
    }
    return submit(std::move(ops));
}
bool Workbench::setWait(int ms) {
    if(!view.find("slider"))return false;
    simulatedWait=std::clamp(ms,0,recent.ms[2]);
    std::fprintf(stderr,"CP preview wait=%d total=%d source=%d\n",simulatedWait,forecast().total(),recent.total());
    return true;
}
bool Workbench::move(Id id,int x,int y) {
    auto op=target("move",id); op.node.box.x=x; op.node.box.y=y;
    if(!submit({op}))return false;
    runtime.markManual(id);
    ++interactionSerial;
    return true;
}
bool Workbench::pin(Id id) {
    auto n=view.get(id);
    if(!n||n->name!="analysis"||!runtime.pin(id,!n->pinned))return false;
    if(auto other=view.find("simulation");other&&!runtime.pin(other->id,!n->pinned)) {
        runtime.pin(id,n->pinned);view=runtime.inspect();return false;
    }
    view=runtime.inspect();return true;
}
void Workbench::cancel() {runtime.turn(++turn);}
bool Workbench::close(const string& name) {
    const auto* n=view.find(name);
    if(!n)return false;
    if(n->pinned){notice="请先取消固定";return false;}
    if(name=="clock"){
        cancel();
        return submit({target("remove",n->id)});
    }
    if(name=="explorer"){
        if(n->id!=explorerId||!submit({target("remove",n->id)}))return false;
        cancel();
        explorerId=0;explorerIndex=0;
        return true;
    }
    auto other=view.find("simulation");
    std::vector<Op> ops{target("remove",n->id)};
    if(other)ops.push_back(target("remove",other->id));
    cancel();
    if(!submit(std::move(ops)))return false;
    dismissed=true;runtime.suppress(true);selected={};return true;
}
bool Workbench::removeView(Id id) {
    return removeViews({id});
}
bool Workbench::removeViews(const std::vector<Id>& ids,bool explicitSelection) {
    // Check the whole selection against one displayed scene. Never split
    // a dismissal into batches or substitute a workspace clear.
    const auto& catalog=runtime.discover();
    if(ids.empty()||ids.size()>catalog.maxOps||!frameReady||presentedRevision!=view.revision||
       presentedInteraction!=interactionSerial||runtime.captured()||runtime.currentTurn()!=turn||
       runtime.revision()!=view.revision||catalog.viewport!=view.viewport)return false;
    const auto& roots=view.root.children;
    std::set<Id> targets;
    std::vector<Op> ops;
    ops.reserve(ids.size());
    for(Id id:ids){
        if(!id||!targets.insert(id).second)return false;
        auto root=std::find_if(roots.begin(),roots.end(),[id](const Node& n){return n.id==id;});
        if(root==roots.end()||!root->visible||root->internal)return false;
        if(!explicitSelection&&(root->pinned||std::find(aiRoots.begin(),aiRoots.end(),id)==aiRoots.end()))
            return false;
        auto visible=root->bindings.find("visible");
        if(visible!=root->bindings.end()&&!localValue(visible->second))return false;
        ops.push_back(target("remove",id));
    }
    // A pin controls automatic reflow. One exact, user-selected removal
    // transaction may close it without first changing the live pin state.
    if(explicitSelection){
        if(quiet||dismissed||runtime.suppressed())return false;
        Request req;
        req.base=view.revision;req.viewport=view.viewport;req.request=next++;
        req.turn=turn;req.assist=true;req.ops=std::move(ops);req.purpose="dismiss";
        auto receipt=runtime.applySelected(req,ids);
        if(receipt.status!="committed"||receipt.replay)return false;
        view=runtime.inspect();
    }else if(!submit(std::move(ops)))return false;
    for(Id id:targets)if(view.get(id))return false;
    if(targets.count(explorerId)){explorerId=0;explorerIndex=0;}
    if(selected.chart&&!view.get(selected.chart))selected={};
    for(auto cache:{&aiRoots,&adaptedRoots})
        cache->erase(std::remove_if(cache->begin(),cache->end(),
            [&](Id id){return targets.count(id);}),cache->end());
    ++interactionSerial;
    return true;
}
bool Workbench::clear() {
    cancel();
    auto chart=view.find("analysis");
    bool keep=chart&&chart->pinned;
    if(!submit({target("clear",0)}))return false;
    aiRoots.erase(std::remove_if(aiRoots.begin(),aiRoots.end(),
        [&](Id id){return !view.get(id);}),aiRoots.end());
    adaptedRoots.erase(std::remove_if(adaptedRoots.begin(),adaptedRoots.end(),
        [&](Id id){return !view.get(id);}),adaptedRoots.end());
    if(!keep){selected={};dismissed=true;runtime.suppress(true);}
    return true;
}
bool Workbench::toggleQuiet() {
    quiet=!quiet;
    runtime.suppress(quiet||dismissed);
    if(quiet&&view.find("analysis")&&!view.find("analysis")->pinned)close("analysis");
    notice=quiet?"仅文字":"已允许辅助图解";
    return true;
}
bool Workbench::reset() {
    if(auto p=view.find("analysis");p&&p->pinned){notice="请先取消固定";return false;}
    cancel();
    if(!submit({target("clear",0)}))return false;
    simulatedWait=6;quiet=false;dismissed=false;runtime.suppress(false);
    return showClock() && compare(true);
}

static TimeDisplay timeRequest(string question,bool compatibility) {
    // Accept a whole display request, never a substring of "timer", quoted
    // content, a negation, or a question about a different time zone.
    for(char& c:question)if(c>='A'&&c<='Z')c+=32;
    std::string_view text(question);
    auto take=[&](std::string_view word){
        if(text.substr(0,word.size())!=word)return false;
        text.remove_prefix(word.size());
        while(!text.empty()&&text.front()==' ')text.remove_prefix(1);
        return true;
    };
    while(!text.empty()&&text.front()==' ')text.remove_prefix(1);
    while(!text.empty()&&std::string_view(" .?!").find(text.back())!=text.npos)text.remove_suffix(1);
    for(std::string_view mark:{"。","！","？"})
        if(text.size()>=mark.size()&&text.substr(text.size()-mark.size())==mark)text.remove_suffix(mark.size());
    if(!compatibility){
        // Strip only complete display modifiers. Keep zone names, negations,
        // literal readings and the rest of a compound task intact.
        for(std::string_view suffix:{" please"," on the canvas"," on the whiteboard"}){
            if(text.size()<suffix.size()||text.substr(text.size()-suffix.size())!=suffix)continue;
            text.remove_suffix(suffix.size());
            while(!text.empty()&&(text.back()==' '||text.back()==','))text.remove_suffix(1);
        }
    }
    take("请");take("帮我");
    if(!compatibility)take("在白板上");
    if(take("显示")||take("展示")||take("画出")||take("打开")||(!compatibility&&take("画"))){
        take("一下");
        if(!take("一个")&&!compatibility&&!take("个")){
            for(auto count:{"两","二","三","四","五","六","七","八","2","3","4","5","6","7","8"})
                if(take(string(count)+"个"))break;
        }
        take("东京");
        if(text=="时间"||text=="时钟"||text=="当前时间")return TimeDisplay::Live;
        if(!compatibility){
            if(text=="指针时钟"||text=="指针钟"||text=="指针式时钟")return TimeDisplay::Analog;
            if(text=="数字钟"||text=="数字时钟")return TimeDisplay::Digital;
        }
        return TimeDisplay::None;
    }
    take("please ");
    if(!take("show ")&&!take("display ")&&!take("open ")&&!take("bring up ")&&
       (compatibility||!take("draw ")))return TimeDisplay::None;
    take("me ");
    if(!take("the ")&&!take("a ")&&!compatibility)take("an ");
    if(!compatibility){
        for(auto count:{"two ","three ","four ","five ","six ","seven ","eight ","2 ","3 ","4 ","5 ","6 ","7 ","8 "})
            if(take(count))break;
        take("live ");
        if(text.size()>=6&&text.substr(text.size()-6)=="clocks")text.remove_suffix(1);
    }
    if(!take("current "))take("tokyo ");
    if(text=="time"||text=="clock"||text=="time on the canvas"||text=="clock on the canvas")
        return TimeDisplay::Live;
    if(!compatibility){
        if(text=="analog clock"||text=="analogue clock")return TimeDisplay::Analog;
        if(text=="digital clock")return TimeDisplay::Digital;
    }
    return TimeDisplay::None;
}
TimeDisplay requestedTimeDisplay(string question){
    return timeRequest(std::move(question),false);
}
bool requestsClock(string question){
    return timeRequest(std::move(question),true)==TimeDisplay::Live;
}
} // namespace demo
