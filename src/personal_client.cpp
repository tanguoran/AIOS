#include "personal_client.hpp"
#include "personal_data.hpp"
#include "service_feedback.hpp"
#include "canvas_core.hpp"
#include "protocol_ui.hpp"
#include <algorithm>
#include <charconv>
#include <sstream>
#include <utility>

namespace aios {
namespace {
using Json=nlohmann::json;
using std::string;
string field(const Json& j,const char* key){
    auto i=j.find(key);
    return i!=j.end()&&i->is_string()?i->get<string>():string{};
}
bool keys(const Json& j,std::initializer_list<std::string_view> names){
    if(!j.is_object())return false;
    for(auto it=j.begin();it!=j.end();++it)
        if(std::find(names.begin(),names.end(),it.key())==names.end())return false;
    return true;
}
Json rejected(const string& error){
    return {{"status","rejected"},{"committed",false},{"error",error}};
}
int64_t rev(const Json& state){return state.value("rev",int64_t(0));}
// These are rendering instructions, never a copy of a record or a permission.
void bindingHint(Json& reply){
    if(reply.at("items").empty())return;
    reply["view_contract"]="To show a saved record, create with its object_ref and EMPTY bound elements. "
        "Use data-target for the exact field ID. Never copy record values into HTML. For example field e: "
        "<time data-target='e' data-bind='event.start' data-format='hm'></time>. No data on an existing record. "
        "For a card already open, inspect then patch its view. Independent graphics require unbound=true.";
}
} // namespace

PersonalClient::Json PersonalClient::service(const Json& packet){
    const auto reply=canvas::CoreClient{}.personal(packet.dump());
    auto data=Json::parse(reply,nullptr,false);
    if(!data.is_object()||!data.contains("ok")||!data.at("ok").is_boolean())
        return {{"ok",false},{"error","storage"}};
    return data;
}
namespace {
bool preferencesRpc(demo::UI& ui,const Json& packet){
    auto reply=Json::parse(canvas::CoreClient{}.settings(packet.dump()),nullptr,false);
    if(!reply.is_object()||!reply.value("ok",false)||!reply.contains("rev")||
       !reply.at("rev").is_number_integer()||!reply.contains("network_probe")||
       !reply.at("network_probe").is_boolean())return false;
    settings::Snapshot next;
    next.revision=rev(reply);
    next.probe=reply.at("network_probe");
    next.valid=true;
    for(int i=0;i<settings::Count;++i){
        const auto key=settings::catalog[i].key;
        if(!reply.contains(key)||!reply.at(key).is_boolean())return false;
        next.values[i]=reply.at(key);
    }
    ui.applyPreferences(next);
    return true;
}
}
bool PersonalClient::readPreferences(demo::UI& ui){
    if(preferencesRpc(ui,{{"op","get"}}))return true;
    ui.prefs.state.valid=false;
    return false;
}
bool PersonalClient::changePreference(demo::UI& ui,const string& key){
    const auto i=settings::identify(key);
    const auto& p=ui.prefs;
    if(!p.state.valid||i==settings::Count||!settings::catalog[i].editable||
       std::find(p.rows.begin(),p.rows.end(),i)==p.rows.end())return false;
    if(preferencesRpc(ui,{{"op","set"},{"key",key},{"value",!p.state.values[i]},
                          {"rev",p.state.revision}}))return true;
    // Unknown outcomes are re-read, never retried as a second toggle.
    readPreferences(ui);
    return false;
}
void PersonalClient::revoke(demo::UI& ui){
    objects.clear();objectTurn=0;lastChanged={};
    forgetDay();
    confirmDeletion(ui,false);
}
void PersonalClient::recordDates(uint64_t turn,const string& key,const Json& state,const Json& data){
    for(const auto& item:data)
        calendar.changed(turn,key,state,field(item,"kind"),field(item,"id"));
}
const PersonalClient::ObjectRef* PersonalClient::resolve(uint64_t turn,const string& alias)const{
    if(!available()||!turn||turn!=objectTurn)return nullptr;
    auto it=objects.find(alias);
    return it!=objects.end()?&it->second:nullptr;
}
PersonalClient::string PersonalClient::remember(uint64_t turn,const string& key,int64_t revision){
    if(objectTurn!=turn){objects.clear();objectTurn=turn;}
    for(auto& [alias,obj]:objects)if(obj.key==key&&obj.revision==revision)return alias;
    if(objects.size()>=256)return {};
    string token="o"+std::to_string(turn)+"_"+std::to_string(objects.size()+1);
    objects[token]={key,revision};
    return token;
}
PersonalClient::Json PersonalClient::query(uint64_t turn,const string& name,const Json& args,const string& secret){
    if(!turn||!available()||!args.is_object()||args.contains("op"))return rejected("unavailable");
    Json packet=args;
    if(name=="system_clock")packet["op"]="clock";
    else if(name=="system_calculate")packet["op"]="calculate";
    else if(name=="system_device")packet["op"]="device";
    else if(name=="system_agenda"&&!args.contains("limit"))packet["op"]="agenda";
    else return rejected("invalid_query");
    if(name=="system_agenda"&&field(args,"date")=="recent"){
        if(auto error=calendar.resolve(turn,packet,service);!error.empty()){
            auto refusal=rejected(error);
            refusal["next"]="Do not substitute today. Ask which date the user means if it is unclear.";
            return refusal;
        }
    }
    auto data=service(packet);
    if(!data.value("ok",false)){
        auto refusal=rejected(field(data,"error"));
        personal::explainTimeIssue(refusal);
        return refusal;
    }
    data.erase("ok");
    data["status"]="ok";
    if(name=="system_agenda"){
        const auto mode=data.value("mode","");
        const bool records=mode!="busy"&&mode!="month";
        if(records)for(auto& row:data.at("items")){
            auto ref=remember(turn,field(row,"key"),rev(row));
            if(ref.empty())return rejected("object_limit");
            row.erase("key");row.erase("rev");
            row["object_ref"]=ref;
        }
        if(data.value("more",false))data["next_offset"]=args.value("offset",0)+int(data.at("items").size());
        if(records&&views)bindingHint(data);
    }
    if(!secret.empty()&&data.dump().find(secret)!=string::npos)return rejected("unavailable");
    if(name=="system_agenda")calendar.queried(turn,args,data);
    return data;
}
bool PersonalClient::tick(demo::UI& ui){
    if(deleteTicket.empty()||ui.working||ui.typing)return false;
    if(deletePresented){
        if(ui.panel!=demo::Panel::ObjectDelete)confirmDeletion(ui,false);
        return false;
    }
    if(ui.panel!=demo::Panel::None||(views&&!views->objectPortReady()))return false;
    ui.focus.clear();
    ui.reading=false;
    ui.objectDeleteTitle=deleteTitle;
    ui.objectDeleteContents=deleteContents;
    ui.panel=demo::Panel::ObjectDelete;
    deletePresented=true;
    return true;
}
bool PersonalClient::pollInbox(demo::UI& ui,int64_t now){
    if(polled==now||!ui.cloud)return false;
    polled=now;
    const auto previous=ui.dueCount;
    const auto arrival=ui.arrival;
    auto result=service({{"op","notifications"}});
    if(result.value("ok",false)){
        ui.dueCount=result.value("count",0);
        if(result.value("signals",0)>0)flashUntil=now+8;
    }
    ui.arrival=ui.dueCount>0&&now<flashUntil;
    return arrival!=ui.arrival||previous!=ui.dueCount;
}
void PersonalClient::inbox(demo::UI& ui,const string& action){
    using demo::Panel;
    if(ui.panel==Panel::Inbox&&(action=="cancel"||action=="inbox")){
        ui.panel=Panel::None;
        ui.inbox.clear();tickets=Json::array();ui.inboxStatus.clear();
        ui.inboxDay.clear();ui.inboxWeekday.clear();ui.month={};
        return;
    }
    if(!available()||ui.typing||ui.working)return;
    int offset=ui.inboxOffset;
    string day=ui.inboxDay;
    int shift=0;
    ui.inboxStatus.clear();
    if(ui.panel==Panel::None&&action=="inbox"){
        ui.panel=Panel::Inbox;
        ui.reading=false;ui.arrival=false;flashUntil=0;
        day.clear();offset=0;
    }else if(ui.panel!=Panel::Inbox)return;
    else if(action=="month-open"||action=="month-today"||action=="month-prev"||action=="month-next"||
            action=="year-prev"||action=="year-next"){
        if(action!="month-open"&&!ui.month.visible())return;
        string anchor=ui.month.visible()?ui.month.first:day;
        if(anchor.empty()||action=="month-today")anchor="today";
        int delta=action=="year-next"?12:action=="year-prev"?-12:action=="month-next"?1:action=="month-prev"?-1:0;
        auto result=service({{"op","inbox"},{"month",true},{"day",anchor},{"shift",delta},{"offset",0}});
        if(!result.value("ok",false)){
            ui.inboxStatus=field(result,"error")=="invalid_date"?"支持 1971 至 2099 年":"暂时无法读取，请重试";
            return;
        }
        demo::InboxMonth calendarMonth;
        calendarMonth.first=field(result,"date");
        calendarMonth.today=field(result,"today");
        calendarMonth.weekday=result.at("weekday").get<int>();
        for(const auto& row:result.at("days")){
            const int n=row.at("day").get<int>();
            auto date=calendarMonth.first.substr(0,8)+(n<10?"0":"")+std::to_string(n);
            calendarMonth.days.push_back({date,row.value("events",0),row.value("pending",0),row.value("alarms",0)});
        }
        ui.month=std::move(calendarMonth);
        // No previous row or action ticket remains live in the month view.
        tickets=Json::array();ui.inbox.clear();ui.inboxMore=false;ui.inboxOffset=0;
        return;
    }
    else if(ui.month.visible()&&action.rfind("date/",0)==0){
        const auto& days=ui.month.days;
        const auto found=std::find_if(days.begin(),days.end(),[&](const auto& d){return action=="date/"+d.date;});
        if(found==days.end())return;
        day=found->date;offset=0;
    }
    else if(action=="day-today"){day="today";offset=0;}
    else if(action=="inbox-due"){day.clear();offset=0;}
    else if(ui.month.visible())return;
    else if(!day.empty()&&(action=="day-prev"||action=="day-next")){
        shift=action=="day-prev"?-1:1;offset=0;
    }else if(action=="inbox-next"){if(!ui.inboxMore)return;offset+=5;}
    else if(action=="inbox-prev"){if(offset<5)return;offset-=5;}
    else if(action!="inbox-refresh"){
        // Match only the exact row and revision shown to the user. An arrival
        // during pointer capture must never shift the target to another item.
        bool found=false;
        for(size_t i=0;i<tickets.size()&&i<ui.inbox.size();++i){
            const auto& item=tickets.at(i);
            const auto& row=ui.inbox[i];
            auto suffix=std::to_string(i);
            const bool complete=action=="finish/"+suffix&&row.canFinish;
            const bool reopen=action=="reopen/"+suffix&&row.canReopen;
            const bool snooze=day.empty()&&action=="later/"+suffix;
            const bool dismiss=day.empty()&&action=="ack/"+suffix;
            if(!complete&&!reopen&&!snooze&&!dismiss)continue;
            auto key=field(item,"key");
            const char* op=(complete||reopen)?"reminder.set":snooze?"notice.snooze":"notice.dismiss";
            auto reply=service({{"op","action"},{"key",key},{"rev",rev(item)},{"field",item.at("field")},
                                {"action",op},{"value",(complete||reopen)?Json(complete):item.at("fire_ms")}});
            if(reply.value("ok",false)){
                bool published=false;
                if(views)views->project(key,reply.at("state"),published);
                ui.inboxStatus=complete?"已完成":reopen?"已恢复为待办":snooze?"将在 9 分钟后提醒":"已从到期列表移除";
            }else ui.inboxStatus="记录有变化，请重新核对";
            found=true;
            break;
        }
        if(!found)return;
    }
    auto load=[&](){
        Json packet={{"op","inbox"},{"offset",offset}};
        if(!day.empty()){packet["day"]=day;packet["shift"]=shift;}
        return service(packet);
    };
    auto result=load();
    if(offset&&result.value("ok",false)&&result.at("items").empty()){offset-=5;result=load();}
    if(!result.value("ok",false)&&field(result,"error")=="invalid_date"){
        ui.inboxStatus="支持 1971 至 2099 年";
        return;
    }
    tickets=Json::array();ui.inbox.clear();ui.inboxMore=false;
    if(!result.value("ok",false)){ui.inboxStatus="暂时无法读取，请重试";return;}
    ui.month={};
    ui.inboxDay=field(result,"date");
    static constexpr const char* weekdays[]={"","周一","周二","周三","周四","周五","周六","周日"};
    ui.inboxWeekday=weekdays[std::clamp(result.value("weekday",0),0,7)];
    ui.inboxMore=result.value("more",false);
    ui.inboxOffset=offset;
    tickets=std::move(result.at("items"));
    for(const auto& item:tickets){
        auto kind=field(item,"kind"),at=field(item,"at"),name=field(item,"label");
        if(name.empty())name=field(item,"title");
        if(at.size()>=16)at=at.substr(0,10)+"   "+at.substr(11,5);
        string type=kind=="timer"?"计时器":kind=="event"?"日程":kind=="alarm"?"闹钟":"提醒";
        if(ui.inboxDay.empty()){
            ui.inbox.push_back({name,at,type,kind=="reminder"});
            continue;
        }
        // Calendar timestamps are already projected into the home zone.
        // All-day dates float with the reader and keep their civil date.
        auto timeOf=[&](const string& stamp){
            if(stamp.size()<16)return string{};
            if(stamp.compare(0,10,ui.inboxDay)<0)return string("00:00");
            if(stamp.compare(0,10,ui.inboxDay)>0)return string("24:00");
            return stamp.substr(11,5);
        };
        const bool allDay=item.value("all_day",false);
        at=allDay?"全天":timeOf(field(item,"start"));
        if(!allDay&&kind=="event")at+=" – "+timeOf(field(item,"end"));
        const bool done=item.value("done",false);
        const bool current=item.value("current",false);
        if(kind=="reminder"&&done)type="提醒    ·    已完成";
        if(kind=="reminder"&&!done&&!current)type="提醒    ·    先完成前一项";
        ui.inbox.push_back({name,at,type,kind=="reminder"&&current,done,
                            kind=="reminder"&&done&&!item.contains("repeat")});
    }
    polled=-1;
}
namespace {
// One read-only native inspector for all local fields, including objects
// that have no saved presentation. Never feed this projection to inference.
string describeRecord(const Json& state){
    string out;
    for(const auto& category:demo::Library::categories){
        const string kind=category.kind,group=personal::group(kind);
        if(kind.empty()||!state.contains(group))continue;
        auto append=[&](const string& id,const Json& v){
            string body;
            if(kind=="check")body=string(v.get<bool>()?"已完成  ":"未完成  ")+field(state.at("labels"),id.c_str());
            else if(kind=="memo")body=v.get<string>();
            else if(kind=="counter")body=v.dump();
            else if(kind=="document"||kind=="journal"){
                if(kind=="journal")body=field(v,"date")+"\n";
                body+=field(v,"body");
            }else if(kind=="drawing"){
                const auto& sheet=v.at("surface");
                body=std::to_string(sheet.value("cursor",0)-sheet.value("base",0))+" 笔绘制和擦除操作";
            }else if(kind=="calculator"){
                body=field(v,"expression");
                if(!field(v,"result").empty())body+="  =  "+field(v,"result");
                else if(!body.empty())body+="  ·  待检查";
            }else if(kind=="contact"){
                for(auto [prop,label]:{std::pair{"name","姓名"},{"organization","单位"},{"phone","电话"},
                                        {"email","邮箱"},{"address","地址"},{"birthday","生日"}}){
                    auto text=field(v,prop);
                    if(!text.empty())body+=string(label)+"    "+text+"\n";
                }
                if(!body.empty())body.pop_back();
            }else if(personal::scheduled(kind)){
                body=field(v,"label");
                if(!body.empty())body+="    ";
                if(kind=="reminder")body+=v.value("done",false)?"已完成":v.value("overdue",false)?"已到期":"待办";
                if(kind=="alarm")body+=v.value("enabled",false)?"开启":"关闭";
                auto t=field(v,kind=="event"?"start":"at");
                if(!t.empty()){
                    if(!body.empty())body+="\n";
                    if(kind=="event")t+="   至   "+field(v,"end");
                    std::replace(t.begin(),t.end(),'T',' ');
                    body+=t+"    "+field(v,"zone");
                    if(v.value("all_day",false)&&kind=="event")body+="  ·  全天，结束日不含";
                }
                const auto repeat=field(v,"repeat");
                for(auto [rule,label]:{std::pair{"daily","每天"},{"weekdays","每周一至五"},{"weekly","每周"},
                                        {"monthly","每月"},{"yearly","每年"}})
                    if(rule==repeat)body+=string("  ·  ")+label;
                if(v.contains("until"))body+="  至  "+field(v,"until");
            }else if(kind=="timer"){
                body="剩余 "+std::to_string(v.value("remaining",0))+" 秒  ·  ";
                body+=v.at("state")=="running"?"计时中":v.at("state")=="paused"?"已暂停":"已结束";
            }else if(kind=="stopwatch"){
                body=std::to_string(v.value("elapsed_ms",int64_t(0)))+" ms    ";
                body+=v.at("state")=="running"?"计时中":v.at("state")=="paused"?"已暂停":"未开始";
                const auto& durations=v.at("lap_durations_ms");
                for(size_t n=0;n<durations.size();++n)
                    body+="\n第 "+std::to_string(n+1)+" 圈    "+durations.at(n).dump()+
                          " ms    累计 "+v.at("laps_ms").at(n).dump()+" ms";
            }
            if(!out.empty())out+="\n\n";
            out+=string(category.name)+"    "+(body.empty()?"空白":body);
        };
        if(kind=="check"&&state.contains("check_order")){
            for(const auto& id:state.at("check_order")){
                const auto& key=id.get_ref<const string&>();
                append(key,state.at(group).at(key));
            }
        }else for(const auto& [id,v]:state.at(group).items())append(id,v);
    }
    return out.empty()?"这张卡片只有视图，没有绑定本机数据。":out;
}
} // namespace

void PersonalClient::library(demo::UI& ui,const string& action){
    using demo::Panel;
    auto& page=ui.library;
    auto close=[&](){ui.panel=Panel::None;page={};records=Json::array();};
    if(ui.panel==Panel::Library&&(action=="library"||(action=="cancel"&&!page.details()))){
        close();
        return;
    }
    if(ui.working||ui.typing||pending())return;
    page.status.clear();
    if(ui.panel==Panel::None&&action=="library"){
        ui.panel=Panel::Library;ui.reading=false;
        page={};
    }else if(ui.panel!=Panel::Library)return;
    else if(page.details()){
        if(action=="lib-next"&&page.page+1<page.pages())++page.page;
        if(action=="lib-prev"&&page.page>0)--page.page;
        if(action=="lib-delete"&&available()){
            const auto& row=records.at(page.index);
            if(requestDeletion({field(row,"key"),rev(row)})=="awaiting_confirmation"){
                close();
                tick(ui);
            }else page.status="记录有变化，请重新核对";
        }
        if(action!="cancel")return;
        page.index=-1;
        page.lines.clear();
    }else if(action=="lib-next"&&page.more)page.offset+=5;
    else if(action=="lib-prev"&&page.offset>=5)page.offset-=5;
    else if(action=="lib-search"||action=="lib-clear"){
        if(action=="lib-clear")page.query.clear();
        page.offset=0;
    }else if(action.rfind("lib-kind/",0)==0){
        auto kind=action.substr(9);
        if(!kind.empty()&&!personal::knownKind(kind))return;
        page.kind=kind;
        page.offset=0;
    }else if(action!="lib-refresh"){
        for(size_t i=0;i<records.size();++i){
            auto suffix=std::to_string(i);
            const auto& row=records.at(i);
            const auto key=field(row,"key");
            if(action=="lib-view/"+suffix){
                auto data=service({{"op","inspect"},{"key",key}});
                if(data.value("ok",false)&&rev(data.at("state"))==rev(row))
                    ui.showRecord(int(i),describeRecord(data.at("state")));
                else page.status="记录有变化，请刷新后再查看";
                return;
            }
            if(action=="lib-open/"+suffix&&views&&row.at("view")==true&&row.at("open")==false){
                if(!available()){page.status="正在保存输入，请稍后再试";return;}
                ui.panel=Panel::None;
                if(views->restore(ui,key)=="pending"){close();return;}
                ui.panel=Panel::Library;
                page.status="卡片未打开，请检查白板的可用空间";
                return;
            }
        }
        return;
    }
    auto load=[&]{return service({{"op","search"},{"query",page.query},{"kind",page.kind},{"offset",page.offset}});};
    auto reply=load();
    if(page.offset&&reply.value("ok",false)&&reply.at("items").empty()){page.offset-=5;reply=load();}
    records=Json::array();page.rows.clear();page.more=false;
    if(!reply.value("ok",false)){page.status="暂时无法读取本机资料";return;}
    records=std::move(reply.at("items"));
    page.more=reply.value("more",false);
    for(const auto& item:records){
        string types;
        if(item.contains("kinds"))for(const auto& c:demo::Library::categories){
            const auto n=item.at("kinds").value(c.kind,0);
            if(!n)continue;
            if(!types.empty())types+="   ·   ";
            types+=c.name;
            if(n>1)types+=" "+std::to_string(n);
        }
        page.rows.push_back({field(item,"title"),types.empty()?"卡片":types,
                             item.value("open",false),views&&item.value("view",false)});
    }
}
PersonalClient::string PersonalClient::requestDeletion(const ObjectRef& obj){
    if(!deleteTicket.empty())return "busy";
    auto data=service({{"op","summary"},{"key",obj.key}});
    if(!data.value("ok",false)||rev(data.at("state"))!=obj.revision)return "stale_object";
    auto reply=service({{"op","request_delete"},{"key",obj.key},{"rev",obj.revision}});
    if(!reply.value("ok",false))return field(reply,"error");
    deleteTicket=field(reply,"challenge");deleteKey=obj.key;deleteTitle=field(data,"title");
    deleteContents.clear();
    auto detail=[&](const char* type,const char* label){
        if(!data.at("state").contains(type))return;
        const auto n=data.at("state").at(type).size();
        if(!n)return;
        if(!deleteContents.empty())deleteContents+="  ·  ";
        deleteContents+=std::to_string(n)+label;
    };
    detail("memos"," 份备忘录");detail("checks"," 项清单");
    detail("timers"," 个计时器");detail("counters"," 个计数器");
    detail("events"," 项日程");detail("reminders"," 条提醒");detail("alarms"," 个闹钟");
    detail("contacts"," 位联系人");detail("journals"," 篇日记");detail("documents"," 份文稿");
    detail("stopwatches"," 个秒表");detail("calculators"," 个算式");detail("drawings"," 张画板");
    deletePresented=false;
    return "awaiting_confirmation";
}
void PersonalClient::confirmDeletion(demo::UI& ui,bool confirm){
    if(deleteTicket.empty()||(confirm&&(!deletePresented||ui.panel!=demo::Panel::ObjectDelete)))return;
    auto result=service({{"op",confirm?"confirm_delete":"cancel_delete"},{"key",deleteKey},{"challenge",deleteTicket}});
    if(confirm&&result.value("ok",false)){
        if(views)views->forgetView(deleteKey);
        if(lastChanged.key==deleteKey)lastChanged={};
        objects.clear();
        ui.model.notice="已从本机删除该对象及其视图";
    }else ui.model.notice=confirm?"未能确认删除，请重新检查对象":"已取消删除";
    if(ui.panel==demo::Panel::ObjectDelete)ui.panel=demo::Panel::None;
    ui.objectDeleteTitle.clear();
    ui.objectDeleteContents.clear();deleteContents.clear();
    deleteKey.clear();deleteTitle.clear();deleteTicket.clear();
    deletePresented=false;
}
// Only turn-local references cross MCP. The stable key, full view source,
// pending confirmation and memo contents stay on this machine.
PersonalClient::Json PersonalClient::listObjects(uint64_t turn,const Json& args,const string& secret){
    if(!available()||!turn)return rejected("unavailable");
    if(!keys(args,{"kind","offset","target","query"})||
       (args.contains("query")&&(!personal::labelText(args.at("query"))||field(args,"query").size()>96))||
       (args.contains("offset")&&!personal::integer(args.at("offset"),0,1000000)))return rejected("invalid_filter");
    const auto kind=field(args,"kind");
    if(args.contains("kind")&&!personal::knownKind(kind))
        return rejected("invalid_kind");
    if(objectTurn!=turn){objects.clear();objectTurn=turn;}
    Json items=Json::array();
    const int offset=args.value("offset",0);
    auto page=[&](int next,bool more){
        Json out={{"status","ok"},{"items",items},{"more",more}};
        if(views)bindingHint(out);
        if(more)out["next_offset"]=next;
        return out;
    };
    auto add=[&](const string& key,const string& title,Json state){
        auto token=remember(turn,key,rev(state));
        if(token.empty())return false;
        // Export an allowlist. New private fields cannot become visible to
        // inference just because the local service grows a projection.
        Json visible={{"checks",state.at("checks")},{"check_order",state.at("check_order")},
                      {"timers",state.at("timers")},{"counters",state.at("counters")}};
        for(const auto* group:{"memos","contacts","documents","calculators","drawings"}){
            if(!state.contains(group))continue;
            visible[group]=Json::array();
            for(const auto& item:state.at(group).items())visible[group].push_back(item.key());
        }
        for(const auto* group:{"events","alarms","reminders","journals","stopwatches"}){
            if(!state.contains(group))continue;
            for(const auto& [id,v]:state.at(group).items())
                for(const auto* k:{"start","end","zone","all_day","repeat","until","lead_minutes","fold","at",
                                   "first_at","completed_through","enabled","done","overdue","date",
                                   "running","state","elapsed_ms","lap_count","laps_ms","lap_durations_ms"})
                    if(v.contains(k))visible[group][id][k]=v.at(k);
        }
        Json row={{"object_ref",token},{"state",std::move(visible)},{"open",false}};
        if(lastChanged.key==key&&lastChanged.revision==rev(state))row["last_changed_by_agent"]=true;
        if(secret.empty()||title.find(secret)==string::npos)row["title"]=title;
        if(views)views->describeView(turn,key,row);
        if(!secret.empty()&&row.dump().find(secret)!=string::npos)return false;
        items.push_back(std::move(row));
        return true;
    };
    if(args.contains("target")){
        string key;
        if(!views||args.size()!=1||!views->lookupView(turn,field(args,"target"),key))return rejected("stale_target");
        if(!key.empty()){
            auto data=service({{"op","summary"},{"key",key}});
            if(!data.value("ok",false)||!add(key,field(data,"title"),std::move(data["state"])))return rejected("unavailable");
            items.back()["view"]=true;
        }
        return page(0,false);
    }
    auto data=service({{"op","list"},{"kind",kind},{"offset",offset},{"query",field(args,"query")}});
    if(!data.value("ok",false))return rejected(field(data,"error"));
    int n=0;
    for(auto& item:data.at("items")){
        if(n>=10||items.dump().size()>8000)return page(offset+n,true);
        auto key=field(item,"key");
        auto state=service({{"op","summary"},{"key",key}});
        if(!state.value("ok",false)||!add(key,field(item,"title"),std::move(state["state"])))
            return rejected("unavailable");
        items.back()["view"]=item.at("view");
        ++n;
    }
    return page(offset+n,data.value("more",false));
}

PersonalClient::Json PersonalClient::objectAction(demo::UI& ui,uint64_t turn,const Json& args){
    if(!available()||!turn||!args.is_object())return rejected("unavailable");
    const auto action=field(args,"action"),id=field(args,"field");
    Json packet;
    string key;
    if(action=="create"||action=="add"){
        if(!keys(args,{"action","object_ref","title","kind","field","value","data","background_only"})||
           (args.contains("background_only")&&
            (action!="create"||!views||!args.at("background_only").is_boolean())))
            return rejected("invalid_arguments");
        if(action=="create"){
            if(!args.contains("title")||args.contains("object_ref"))return rejected("invalid_arguments");
            packet={{"op","create"},{"title",args.at("title")}};
        }else{
            if(args.contains("title"))return rejected("invalid_arguments");
            auto target=resolve(turn,field(args,"object_ref"));
            if(!target)return rejected("stale_object");
            packet={{"op","add"},{"key",target->key},{"rev",target->revision}};
        }
        if(args.contains("data")){
            if(args.contains("kind")||args.contains("field")||args.contains("value"))return rejected("invalid_data");
            packet["data"]=args.at("data");
        }else{
            if(!args.contains("value"))return rejected("invalid_arguments");
            packet["data"]=Json::array({Json{{"kind",field(args,"kind")},{"id",id},{"value",args.at("value")}}});
        }
    }else{
        auto target=resolve(turn,field(args,"object_ref"));
        if(!target)return rejected("stale_object");
        key=target->key;
        if(action=="open"||action=="request_delete"){
            if(args.size()!=2)return rejected("invalid_arguments");
            if(action=="request_delete"){
                auto status=requestDeletion(*target);
                if(status!="awaiting_confirmation")return rejected(status);
                return {{"status",status},{"committed",false},{"deleted",false},
                        {"next","A separate system dialog requires the user's decision. No data deleted."}};
            }
            if(!views)return rejected("no_renderer");
            auto data=service({{"op","summary"},{"key",key}});
            if(!data.value("ok",false)||rev(data.at("state"))!=target->revision)return rejected("stale_object");
            auto status=views->restore(ui,key);
            if(status=="pending")return {{"status",status}};
            return rejected(status);
        }
        if(!personal::knownAction(action))return rejected("invalid_action");
        if(!personal::validField(id))return rejected("missing_field_id");
        // If the model supplies an explicit type, treat it as an assertion,
        // never a substitute for the persisted target's actual type.
        if(args.contains("kind")&&(!personal::knownKind(field(args,"kind"))||
           action.substr(0,action.find('.'))!=args.at("kind")))return rejected("kind_mismatch");
        if(!keys(args,{"action","object_ref","field","value","kind"}))
            return rejected("unexpected_edit_fields");
        packet={{"op","action"},{"key",key},{"rev",target->revision},{"field",id},{"action",action}};
        if(args.contains("value"))packet["value"]=args.at("value");
    }
    auto result=service(packet);
    if(!result.value("ok",false)){
        if(field(result,"error")=="storage")return {{"status","unconfirmed"},{"verified",false}};
        auto refusal=rejected(field(result,"error"));
        if(args.contains("data")&&result.contains("field_index"))refusal["field_index"]=result.at("field_index");
        return refusal;
    }
    bool published=false;
    lastChanged={field(result,"key"),rev(result.at("state"))};
    if(packet.contains("data"))recordDates(turn,lastChanged.key,result.at("state"),packet.at("data"));
    else calendar.changed(turn,lastChanged.key,result.at("state"),action.substr(0,action.find('.')),id);
    const bool sent=views&&views->project(field(result,"key"),result.at("state"),published);
    Json receipt={{"status","committed"},{"action",action},{"verified",true},{"committed",true},
                  {"view_open",published},{"projection_sent",sent}};
    if(action=="create"&&views&&!published&&!args.value("background_only",false)){
        auto ref=remember(turn,lastChanged.key,lastChanged.revision);
        if(!ref.empty())receipt["object_ref"]=std::move(ref);
    }
    return receipt;
}

// This authenticated serial channel is also useful with the model disabled.
// It is not a JSON tunnel. Never echo titles, memo bodies, labels or tickets.
PersonalClient::string PersonalClient::control(demo::UI& ui,const string& command){
    if(!available()||ui.working||ui.typing||ui.panel!=demo::Panel::None)return "busy";
    std::istringstream input(command);
    string op,key,id,extra;
    input>>op>>key>>id;
    if(input>>extra)return "invalid";
    if(op=="due"&&key.empty()){
        auto data=service({{"op","agenda"},{"mode","due"}});
        if(!data.value("ok",false))return "unavailable";
        unsigned quiet=0;
        for(const auto& item:data.at("items"))quiet+=item.value("quiet",false);
        return "page="+std::to_string(data.at("items").size())+" quiet="+std::to_string(quiet)+
               " more="+std::to_string(data.value("more",false));
    }
    if(op=="list"&&key.empty()){
        auto data=service({{"op","list"}});
        if(!data.value("ok",false))return "unavailable";
        string keys;
        for(const auto& item:data.at("items")){
            if(!keys.empty())keys+=' ';
            keys+=field(item,"key");
        }
        return keys.empty()?"empty":keys;
    }
    if(op=="create"){
        Json value="";
        string title;
        if(key=="timer"){
            int seconds=0;
            auto p=std::from_chars(id.data(),id.data()+id.size(),seconds);
            if(p.ec!=std::errc{}||p.ptr!=id.data()+id.size())return "invalid_seconds";
            value=seconds;title="Timer";
        }else if(!id.empty())return "invalid";
        else if(key=="memo")title="Memo";
        else if(key=="check")title="Checklist";
        else if(key=="counter"){title="Counter";value=0;}
        else return "invalid_kind";
        Json entry={{"kind",key},{"id","main"},{"value",value}};
        auto result=service({{"op","create"},{"title",title},{"data",Json::array({entry})}});
        if(!result.value("ok",false))return field(result,"error");
        return "created "+field(result,"key");
    }
    if(key.empty())return "invalid";
    auto current=service({{"op","summary"},{"key",key}});
    if(!current.value("ok",false))return field(current,"error");
    const auto& state=current.at("state");
    if(op=="delete"&&id.empty())return requestDeletion({key,rev(state)});
    if(op=="open"&&id.empty())return views?views->restore(ui,key):"no_renderer";
    if(op=="info"){
        string result="rev="+std::to_string(rev(state));
        for(const auto* name:{"memos","checks","timers","counters"})
            result+=" "+string(name)+"="+std::to_string(state.at(name).size());
        for(const auto* name:{"events","reminders","alarms","contacts","journals","documents","stopwatches","calculators","drawings"})
            if(state.contains(name))result+=" "+string(name)+"="+std::to_string(state.at(name).size());
        const auto& timers=state.at("timers");
        if(timers.contains(id.empty()?"main":id)){
            const auto& timer=timers.at(id.empty()?"main":id);
            result+=" state="+field(timer,"state")+" remaining="+timer.at("remaining").dump();
        }
        return result;
    }
    if(op!="timer.pause"&&op!="timer.start"&&op!="timer.reset"&&op!="counter.increment"&&
       op!="counter.decrement"&&op!="counter.reset")return "invalid";
    auto result=service({{"op","action"},{"action",op},{"key",key},{"rev",rev(state)},{"field",id.empty()?"main":id}});
    if(!result.value("ok",false))return field(result,"error");
    bool published=false;
    if(views)views->project(key,result.at("state"),published);
    return "committed rev="+std::to_string(rev(result.at("state")));
}
} // namespace aios
