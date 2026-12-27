#include "cards-host.hpp"
#include "ai_tools.hpp"
#include "canvas_core.hpp"

namespace orbit {
namespace {
using namespace canvas::web;
int64_t rev(const Json& state){return state.value("rev",int64_t(0));}
// A rejected key leaves the preceding expression intact. Do not misreport
// an arithmetic or editing error as a failed write to the user's disk.
const char* calculatorNotice(const string& issue){
    if(issue=="division_by_zero")return "除数不能为零";
    if(issue=="math_domain")return "超出计算范围";
    if(issue=="duplicate_decimal")return "已有小数点";
    if(issue=="invalid_parenthesis")return "括号不匹配";
    if(issue=="missing_operand"||issue=="invalid_expression")return "算式未完成";
    if(issue=="expression_depth"||issue=="number_range")return "超出算式限制";
    return nullptr;
}
} // namespace

CardsHost::Json CardsHost::projection(const View& view){
    return view.document.project(view.values);
}
CardsHost::Json CardsHost::geometry(cp::Box box,cp::Box normal,bool full){
    if(full)box=normal;
    return Json::array({box.x,box.y,box.w,box.h,full});
}
void CardsHost::checkedFromCore(View& view){
    view.checked=Json::array();
    if(!view.values.contains("checks"))return;
    const auto& checks=view.values.at("checks");
    for(const auto& id:view.document.checks)if(checks.value(id,false))view.checked.push_back(id);
}

// View creation can be paired with an explicit record declaration. The
// WebView reports references only. Its markup cannot create or update fields.
bool CardsHost::storeBatch(UI& ui){
    std::vector<size_t> indices;
    bool staging=false;
    auto fail=[&](const string& error,size_t index){
        if(staging)service({{"op","discard"}});
        const auto& v=cards[pending[index]].next->view;
        Json expected=Json::array();
        if(error=="invalid_data"||error=="invalid_bindings"){
            for(const auto& f:v.document.fields)expected.push_back({f[0],f[1]});
        }else if(error=="invalid_binding_field"||error=="invalid_binding_type"){
            for(const auto* kind:aios::personal::kinds){
                const auto collection=aios::personal::group(kind);
                if(v.values.contains(collection))for(auto& item:v.values.at(collection).items())
                    expected.push_back({kind,item.key()});
            }
        }
        abort(ui,error.c_str());
        receipt["op_index"]=index;
        if(error=="invalid_data"||error=="invalid_bindings"){
            receipt["binding_ids"]=std::move(expected);
            receipt["hint"]="For a NEW record provide data outside HTML with one {kind,id,value} per [kind,id] binding. "
                "Use a value matching the service type. Never include data for an existing object.";
        }
        if(error=="invalid_binding_field"||error=="invalid_binding_type"){
            receipt["stored_ids"]=std::move(expected);
            receipt["hint"]="Rebind to the existing [kind,id] pairs. A UI edit may omit fields but cannot create, replace or rename data.";
        }
        if(error=="invalid_label")receipt["hint"]="Use a single-line checklist label of at most 512 UTF-8 bytes.";
        if(error=="object_limit")receipt["hint"]="This object exceeds the local state budget. Split new content into separate cards.";
        return false;
    };
    for(size_t index=0;index<pending.size();++index){
        auto& c=cards[pending[index]];
        auto& d=*c.next;
        auto& v=d.view;
        // Zone names are resolved only by Core. Reject an invalid binding
        // before saving any view or creating its accompanying records.
        if(!d.remove&&!v.document.services.zones.empty()){
            auto sample=service({{"op","clock"},{"zones",v.document.services.zones}});
            if(!sample.value("ok",false))return fail(field(sample,"error"),index);
        }
        if(d.resuming)continue; // Boot projects existing data only.
        Json packet;
        if(d.remove){
            if(c.object.empty())continue;
            packet={{"op","hide"},{"key",c.object},{"rev",rev(c.values)}};
        }else{
            if(v.object.empty()&&v.document.fields.empty()){
                if(!d.data.is_null())return fail("invalid_bindings",index);
                continue;
            }
            if(d.attach&&v.document.fields.empty())return fail("invalid_binding_target",index);
            packet={{"op","stage"},{"rev",rev(v.values)},{"title",field(v.document.spec,"title")},
                    {"source",v.document.spec},{"geometry",geometry(d.box,d.normal,d.full)},
                    {"bindings",Json::array()}};
            if(!v.object.empty())packet["key"]=v.object;
            for(const auto& f:v.document.fields)packet["bindings"].push_back({f[0],f[1]});
            if(d.legacy){
                // Only locally saved, pre-service snapshots may import old defaults.
                packet["legacy"]=true;
                packet["source"]=d.legacy->spec;
                const auto& defaults=d.legacy->html()?v.document.fields:d.legacy->fields;
                d.data=Json::array();
                for(const auto& f:defaults){
                    Json entry={{"kind",f[0]},{"id",f[1]},{"value",f[0]=="memo"?Json(""):f[2]}};
                    if(f[0]=="check")entry["checked"]=std::find(v.checked.begin(),v.checked.end(),f[1])!=v.checked.end();
                    d.data.push_back(std::move(entry));
                }
                if(d.legacy->html())for(auto& f:v.document.fields)f.erase(2);
            }
            if(!d.data.is_null())packet["data"]=d.data;
            if(v.object.empty()&&d.data.is_null())return fail("invalid_data",index);
        }
        if(!staging){
            if(!service({{"op","begin"}}).value("ok",false))return fail("storage",index);
            staging=true;
        }
        auto staged=service(packet);
        if(!staged.value("ok",false))return fail(field(staged,"error"),index);
        indices.push_back(index);
    }
    if(indices.empty())return true;
    const auto result=service({{"op","finish"}});
    staging=false;
    if(!result.value("ok",false)){
        size_t n=result.value("index",size_t{0});
        fail(field(result,"error"),indices[n<indices.size()?n:0]);
        if(result.contains("field_index"))receipt["field_index"]=result.at("field_index");
        return false;
    }
    if(!result.contains("keys")||!result.at("keys").is_array()||result.at("keys").size()!=indices.size())
        return fail("storage",indices.front());
    for(size_t position=0;position<indices.size();++position){
        auto& d=*cards[pending[indices[position]]].next;
        if(d.remove)continue;
        auto& v=d.view;
        v.object=result.at("keys")[position].get<string>();
        if(!ports)continue;
        auto state=service({{"op","read"},{"key",v.object}});
        if(!state.value("ok",false)){
            if(d.dataTurn&&ui.personal)ui.personal->recordDates(d.dataTurn,v.object,Json::object(),d.data);
            // The write already returned success. Never offer to replay it.
            d.view.values=Json::object();
            continue;
        }
        v.values=std::move(state["state"]);
        if(d.dataTurn&&ui.personal)ui.personal->recordDates(d.dataTurn,v.object,v.values,d.data);
        checkedFromCore(v);
    }
    return true;
}
void CardsHost::rememberGeometry(int i){
    auto& c=cards[i];
    if(!c.object.empty()&&!c.next&&!service({{"op","geometry"},{"key",c.object},
            {"geometry",geometry(c.box,c.normal,c.full)}}).value("ok",false))
        std::fprintf(stderr,"WIDGET_GEOMETRY failed\n");
}

bool CardsHost::readState(Card& c,unsigned serial,bool success){
    if(!ports||c.object.empty())return false;
    auto result=service({{"op","read"},{"key",c.object}});
    if(!result.value("ok",false))return false;
    c.values=std::move(result["state"]);
    checkedFromCore(c);
    return c.connected&&!c.next&&send(c,{{"type","state"},{"version",c.stamp},{"state",projection(c)},
                                        {"ok",success},{"serial",serial}});
}

void CardsHost::trackInput(Card& c,bool key){
    if(!ports||!c.connected||!c.shown.ready||!c.measured||c.object.empty()||
       !c.document.compiled||c.document.fields.empty())return;
    ++(key?c.keysInFlight:c.clicksInFlight);
    c.inputDeadline=millis()+2500;
}
bool CardsHost::finishInput(UI& ui,int i){
    auto& c=cards[i];
    if(c.draining()){
        if(millis()<c.inputDeadline)return false;
        // An unresponsive renderer must never freeze the compositor or
        // turn a missing reply into a successful save and close.
        const bool closing=c.closing;
        if(c.blurring)c.group.cancel();
        c.resetInput();
        if(closing)ui.model.notice="输入尚未核实，卡片已保留";
        return true;
    }
    if(c.blurring){c.blurring=false;c.group.cancel();}
    if(!c.closing)return false;
    c.closing=false;
    close(ui,i);
    return true;
}

void CardsHost::act(UI& ui,int i,const Json& msg){
    auto& c=cards[i];
    if(!ports||c.next||!c.shown.ready||!c.measured||!c.document.compiled||!c.connected||
       !safeKey(c.object)||!keys(msg,{"event","version","action","id","serial","value"})||
       !msg.contains("serial")||!number(msg.at("serial"),1,INT32_MAX))return;
    const auto serial=msg.at("serial").get<unsigned>();
    if(serial<=c.lastCommand)return;
    c.lastCommand=serial;
    const auto action=field(msg,"action"),id=field(msg,"id");
    const bool input=c.draining()&&millis()<c.inputDeadline;
    if(!input||!c.document.canWrite(action,id,action=="calculator.press"?field(msg,"value"):"")||!c.group.focused()||
       (!c.blurring&&(active!=i||blocked(ui)))){
        readState(c,serial,false);
        return;
    }
    Json op={{"op","action"},{"key",c.object},{"rev",rev(c.values)},{"field",id},{"action",action}};
    if(msg.contains("value"))op["value"]=msg.at("value");
    // An editor owns one property. A WebView must never submit a patch
    // object or name arbitrary contact properties, even on a real click.
    if(const auto* p=serviceEditor(action);p&&action==p->property){
        if(!msg.contains("value")||!msg.at("value").is_string()){readState(c,serial,false);return;}
        auto dot=action.find('.');
        op["action"]=action.substr(0,dot)+".update";
        op["value"]={{action.substr(dot+1),msg.at("value")}};
    }
    auto response=service(op);
    if(!response.value("ok",false)){
        if(action=="calculator.press"){
            if(const char* notice=calculatorNotice(field(response,"error"))){
                ui.model.notice=notice;
                readState(c,serial,false);
                return;
            }
        }
        std::fprintf(stderr,"WIDGET_ACTION failed\n");
        c.saved=false;
        c.closing=false;
        ui.model.notice="本次修改未保存，请检查对象后重试";
        readState(c,serial,false);
        return;
    }
    c.values=std::move(response["state"]);
    checkedFromCore(c);
    c.saved=true;
    if(!send(c,{{"type","state"},{"version",c.stamp},{"state",projection(c)},{"ok",true},{"serial",serial}}))
        c.server->disconnect();
    placementChanged=true;
}

void CardsHost::startServices(UI&){
    auto initial=service({{"op","resume"}});
    if(!initial.value("ok",false)){
        std::fprintf(stderr,"WIDGET_STORE unavailable\n");
        return;
    }
    for(const auto& item:initial.at("items")){
        if(resumeQueue.size()>=count)break;
        resumeQueue.push_front(field(item,"key"));
    }
    findRecent();
}
void CardsHost::findRecent(){
    // A newer headless record, or a write to another hidden object,
    // must not change which view the F3 shortcut brings back.
    recent=field(service({{"op","recent"}}),"key");
}
bool CardsHost::pumpServices(UI& ui){
    if(!objectPortReady()||ui.working||ui.typing||resumeQueue.empty()||
       ui.panel!=demo::Panel::None||(ui.personal&&ui.personal->pending()))return false;
    auto id=resumeQueue.front();
    resumeQueue.pop_front();
    if(restore(ui,id,true)!="pending")std::fprintf(stderr,"WIDGET_STORE resume_failed\n");
    return true;
}
bool CardsHost::lookupView(cp::Id turn,const string& target,string& key)const{
    int i=resolve(turn,target);
    if(i<0)return false;
    key=cards[i].object;
    return true;
}
void CardsHost::describeView(cp::Id turn,const string& key,Json& row)const{
    for(int i:order)if(cards[i].published()&&cards[i].object==key){
        row["open"]=true;row["target"]=ref(turn,i,cards[i].generation);
        Json declared=Json::array();
        for(const auto& f:cards[i].document.fields)if(f[0]=="check")declared.push_back(f[1]);
        if(declared!=row.at("state").at("check_order"))row["view_check_order"]=std::move(declared);
    }
}
bool CardsHost::project(const string& key,const Json& state,bool& published){
    if(key.empty())return false;
    for(auto& c:cards)if(c.published()&&c.object==key){
        published=true;c.saved=true;c.values=state;
        checkedFromCore(c);
        const bool delivered=c.connected&&send(c,{{"type","state"},{"version",c.stamp},{"state",projection(c)},{"ok",true}});
        if(!delivered)c.server->disconnect();
        return delivered;
    }
    return false;
}
void CardsHost::forgetView(const string& key){
    for(int i=0;i<count;++i)if(cards[i].object==key)release(i);
    if(recent==key)findRecent();
    placementChanged=true;
}
} // namespace orbit
