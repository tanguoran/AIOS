#pragma once
// Data contract shared by discovery, trial placement, edits and saved views.
// The host checks source size, revisions and exact edits. HTML is untrusted
// data until the offline renderer has parsed it and returned a checked plan.
#include "text.hpp"
#include "workspace.hpp"
#include "service_bindings.hpp"
#include <nlohmann/json.hpp>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace canvas::web {
using Json=nlohmann::json;
using std::string;
inline constexpr int capacity=10, bar=0, minWidth=16, minHeight=9, maxElements=64;
inline constexpr size_t maxDocument=12*1024;
inline constexpr const char* kinds[]={"heading","text","badge","divider","row","column","check",
    "input","clock","countdown","counter","meter","button"};
inline constexpr const char* actions[]={"progress.save","timer.toggle","timer.reset",
    "counter.increment","counter.decrement","counter.reset"};

inline bool keys(const Json& v,std::initializer_list<const char*> allowed){
    if(!v.is_object())return false;
    for(auto it=v.begin();it!=v.end();++it)
        if(std::find(allowed.begin(),allowed.end(),it.key())==allowed.end())return false;
    return true;
}
inline bool number(const Json& v,int min,int max){
    if(v.is_number_unsigned())return max>=0&&v.get<uint64_t>()<=uint64_t(max)&&
        (min<=0||v.get<uint64_t>()>=uint64_t(min));
    return v.is_number_integer()&&v.get<int64_t>()>=min&&v.get<int64_t>()<=max;
}
inline string field(const Json& obj,const char* key){
    auto it=obj.find(key);
    return it!=obj.end()&&it->is_string()?it->get<string>():string{};
}
inline bool identifier(const string& s){
    return !s.empty()&&s.size()<=32&&s.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")==string::npos;
}
inline bool line(const string& s,size_t limit){
    return !s.empty()&&s.size()<=limit&&s.find_first_not_of(' ')!=string::npos&&aios::valid_text(s);
}
inline bool sourceText(const Json& v,bool required=false){
    if(!v.is_string())return false;
    auto& s=v.get_ref<const string&>();
    if(s.size()>maxDocument||(required&&s.find_first_not_of(" \t\n\r")==string::npos))return false;
    std::string_view rest(s);
    while(!rest.empty()){
        auto end=rest.find_first_of("\r\n\t");
        if(!aios::valid_text(rest.substr(0,end)))return false;
        if(end==rest.npos)break;
        rest.remove_prefix(end+1);
    }
    return true;
}
inline bool style(const Json& v){
    if(!v.is_object())return false;
    for(auto it=v.begin();it!=v.end();++it){
        const auto& k=it.key();
        const auto& val=it.value();
        if(k=="color"||k=="background"||k=="accent"||k=="border"){
            if(!val.is_string())return false;
            const auto& s=val.get_ref<const string&>();
            if((s.size()!=7&&s.size()!=4)||s[0]!='#'||s.find_first_not_of("0123456789abcdefABCDEF",1)!=s.npos)
                return false;
        }else if(k=="fontSize"){
            if(!number(val,11,64))return false;
        }else if(k=="weight"){
            if(!number(val,300,900))return false;
        }else if(k=="gap"||k=="padding"||k=="radius"){
            if(!number(val,0,32))return false;
        }else if(k=="align"){
            if(val!="left"&&val!="center"&&val!="right")return false;
        }else return false;
    }
    return true;
}
inline bool viewport(const Json& v,cp::Box area){
    return keys(v,{"w","h"})&&v.size()==2&&number(v.at("w"),minWidth,area.w)&&
        number(v.at("h"),minHeight,area.h-bar);
}
inline bool point(const Json& v,cp::Box area){
    return v.is_array()&&v.size()==2&&number(v[0],0,area.w)&&number(v[1],area.y,area.y+area.h);
}
inline bool overlaps(cp::Box a,cp::Box b){
    return workspace::intersects(a,b);
}
inline bool clear(cp::Box box,cp::Box area,const std::vector<cp::Box>& occupied){
    if(box.x<area.x||box.y<area.y||box.x+box.w>area.x+area.w||box.y+box.h>area.y+area.h)return false;
    for(auto b:occupied)if(overlaps(box,b))return false;
    return true;
}
using workspace::place;
inline cp::Box largest(cp::Box area,const std::vector<cp::Box>& occupied){
    cp::Box best{};
    std::set<int> xs{0},ys{area.y};
    for(auto b:occupied){
        auto start=[](int n,int origin){
            return origin+((std::max(0,n-origin)+workspace::gridStep-1)/workspace::gridStep)*workspace::gridStep;
        };
        xs.insert(start(b.x+b.w,workspace::gridX));
        ys.insert(start(b.y+b.h,workspace::top));
    }
    for(int x:xs)for(int y:ys){
        std::set<int> ends{area.w};
        for(auto b:occupied)if(b.x>=x)ends.insert(b.x);
        for(int end:ends){
            const int w=workspace::down(end-x);
            if(w<minWidth)continue;
            int bottom=area.y+area.h;
            for(auto b:occupied)if(b.x<end&&b.x+b.w>x&&b.y+b.h>y)bottom=std::min(bottom,b.y);
            bottom=workspace::down(bottom);
            if(bottom-y<minHeight+bar)continue;
            if(w*(bottom-y-bar)>best.w*(best.h-bar))best={x,y,w,bottom-y};
        }
    }
    return best;
}

struct Document {
    Json spec;
    // Each reference has a kind and a stable ID. The optional last value
    // is retained only for importing pre-service saved definitions.
    Json fields=Json::array();
    std::set<string> checks;
    std::set<string> labelEditors;
    std::set<string> gestures;
    std::set<std::pair<string,string>> routes;
    ServiceBindings services;
    string saveButton;
    bool time=false,compiled=false;

    bool html()const{return spec.contains("html");}

    // A button bound to one field never enables the same action on another.
    bool canWrite(const string& action,const string& id,const string& key={})const{
        if(!compiled)return false;
        if(action=="check.set")return checks.count(id);
        if(action=="check.rename")return labelEditors.count(id);
        if(action=="memo.set")return std::any_of(fields.begin(),fields.end(),
            [&](const Json& f){return f[0]=="memo"&&f[1]==id;});
        if(action=="calculator.press"){
            const auto at=services.keypads.find(id);
            return at!=services.keypads.end()&&at->second.count(key);
        }
        if(drawingButton(action)&&!aios::personal::drawingEdit(action))return false;
        return routes.count({action,id});
    }

    // Even for a shared object, a view receives only the fields it binds.
    // Never serialize an entire Core record or an unapproved draft to WPE.
    Json project(const Json& state)const{
        Json result=Json::object();
        if(!compiled)return result;
        for(const auto& f:fields){
            const auto id=f[1].get<string>();
            auto copy=[&](const char* name){
                if(state.contains(name)&&state.at(name).contains(id))
                    result[name][id]=state.at(name).at(id);
            };
            if(f[0]=="memo")copy("memos");
            if(f[0]=="check"){
                copy("checks");
                copy("labels");
            }
            if(f[0]=="timer")copy("timers");
            if(f[0]=="counter")copy("counters");
            if(auto props=services.reads.find(id);props!=services.reads.end()){
                const auto group=aios::personal::group(f[0].get<string>());
                if(!state.contains(group)||!state.at(group).contains(id))continue;
                const auto& source=state.at(group).at(id);
                for(const auto& prop:props->second)
                    if(source.contains(prop))result[group][id][prop]=source.at(prop);
            }
        }
        return result;
    }

    // A fixed, typed summary from the trusted SDK. Never project input
    // values, arbitrary event names, edited DOM or script diagnostics.
    bool acceptBindings(const Json& msg,bool legacy=false){
        if(!html()||compiled||!keys(msg,{"event","version","actions","checks","time","fields","rename","routes",
                                       "reads","zones","device"})||
           msg.size()!=6u+msg.contains("rename")+msg.contains("routes")+msg.contains("reads")+
                       msg.contains("zones")+msg.contains("device")||
           !msg.at("fields").is_array()||msg.at("fields").size()>maxElements||
           !msg.at("time").is_boolean()||!msg.at("checks").is_array()||
           msg.at("checks").size()>maxElements||!msg.at("actions").is_array()||
           msg.at("actions").size()>maxElements)return false;
        ServiceBindings plan;
        if(msg.contains("zones")){
            const auto& zs=msg.at("zones");
            if(legacy||!msg.at("time").get<bool>()||!zs.is_array()||zs.empty()||zs.size()>32)return false;
            for(const auto& z:zs){
                if(!z.is_string())return false;
                auto name=z.get<string>();
                if(name.empty()||name.size()>64||!plan.zones.insert(name).second)return false;
            }
        }
        if(msg.contains("device")){
            if(legacy||msg.at("device")!=true||!msg.at("time").get<bool>())return false;
            plan.device=true;
        }
        std::set<string> ids,allowed,editors;
        for(const auto& v:msg.at("checks")){
            if(!v.is_string())return false;
            auto& id=v.get_ref<const string&>();
            if(!identifier(id)||!ids.insert(id).second)return false;
        }
        for(const auto& v:msg.at("actions")){
            if(!v.is_string())return false;
            auto& action=v.get_ref<const string&>();
            if(action!="input"&&action!="memo.set"&&action!="check.rename"&&!serviceRoute(action)&&
               std::find(std::begin(actions),std::end(actions),action)==std::end(actions))
                return false;
            if(!allowed.insert(action).second)return false;
        }
        if(allowed.count("progress.save")&&ids.empty())return false;
        if(msg.contains("rename")){
            const auto& labels=msg.at("rename");
            if(!labels.is_array()||labels.empty()||labels.size()>ids.size())return false;
            for(const auto& v:labels){
                if(!v.is_string())return false;
                const auto& id=v.get_ref<const string&>();
                if(!ids.count(id)||!editors.insert(id).second)return false;
            }
        }
        if(bool(allowed.count("check.rename"))!=!editors.empty())return false;
        if(!msg.at("time").get<bool>()&&(allowed.count("timer.toggle")||allowed.count("timer.reset")))return false;
        std::set<string> names,boxes;
        bool timer=false,memo=false;
        for(const auto& f:msg.at("fields")){
            if(!f.is_array()||f.size()!=(legacy?3u:2u)||!f[0].is_string()||!f[1].is_string())return false;
            const auto& name=f[1].get_ref<const string&>();
            if(!identifier(name)||!names.insert(name).second)return false;
            if(f[0]=="timer"){if(legacy&&!number(f[2],1,86400))return false;timer=true;}
            else if(f[0]=="counter"){if(legacy&&!number(f[2],-999999,999999))return false;}
            else if(f[0]=="check"){
                if(legacy&&(!f[2].is_string()||f[2].get_ref<const string&>().size()>512))return false;
                boxes.insert(name);
            }else if(f[0]=="memo"){if(legacy&&!f[2].is_null())return false;memo=true;}
            else if(legacy||!recordKind(f[0].get<string>()))return false;
            else if(f[0]=="stopwatch"&&!msg.at("time").get<bool>())return false;
        }
        auto matches=[&](const string& kind,const string& id){
            return std::any_of(msg.at("fields").begin(),msg.at("fields").end(),
                [&](const Json& f){return f[0]==kind&&f[1]==id;});
        };
        if(msg.contains("reads")){
            const auto& entries=msg.at("reads");
            if(!entries.is_array()||entries.empty()||entries.size()>maxElements)return false;
            for(const auto& pair:entries){
                if(!pair.is_array()||pair.size()!=2||!pair[0].is_string()||!pair[1].is_string())return false;
                auto name=pair[0].get<string>(),id=pair[1].get<string>();
                auto dot=name.find('.');
                if(!serviceProperty(name)||!matches(name.substr(0,dot),id))return false;
                plan.reads[id].insert(name.substr(dot+1));
            }
        }
        for(const auto& f:msg.at("fields"))
            if(recordKind(f[0].get<string>())&&!plan.reads.count(f[1].get<string>()))return false;
        if(boxes!=ids||(timer&&!msg.at("time").get<bool>())||bool(allowed.count("memo.set"))!=memo)return false;
        decltype(routes) targets;
        std::set<string> buttons;
        for(const auto& a:allowed)
            if(a.rfind("timer.",0)==0||a.rfind("counter.",0)==0||serviceRoute(a))buttons.insert(a);
        if(msg.contains("routes")){
            const auto& pairs=msg.at("routes");
            if(!pairs.is_array()||pairs.empty()||pairs.size()>maxElements)return false;
            for(const auto& pair:pairs){
                if(!pair.is_array()||pair.size()<2||!pair[0].is_string()||!pair[1].is_string())return false;
                const auto action=pair[0].get<string>(),id=pair[1].get<string>();
                if(action=="calculator.press"){
                    if(pair.size()!=3||!pair[2].is_string()||
                       !aios::personal::calculatorKey(pair[2].get_ref<const string&>())||
                       (!plan.reads[id].count("expression")&&!plan.reads[id].count("result")))return false;
                    plan.keypads[id].insert(pair[2].get<string>());
                }else if(pair.size()!=2)return false;
                auto kind=action.substr(0,action.find('.'));
                if(!allowed.count(action)||(kind!="timer"&&kind!="counter"&&!serviceRoute(action))||
                   !matches(kind,id))return false;
                if(auto editor=serviceEditor(action)){
                    const string prop=editor->property;
                    if(!plan.reads[id].count(prop.substr(prop.find('.')+1)))return false;
                }
                targets.emplace(action,id);buttons.erase(action);
            }
        }
        if(!buttons.empty())return false;
        for(const auto& [id,props]:plan.reads)
            if(props.count("surface")&&!targets.count({"drawing.stroke",id}))return false;
        routes=std::move(targets);
        services=std::move(plan);
        fields=msg.at("fields");
        if(!ids.empty())allowed.insert("check");
        checks=std::move(ids);gestures=std::move(allowed);labelEditors=std::move(editors);
        saveButton=gestures.count("progress.save")?"progress.save":"";
        time=msg.at("time").get<bool>();
        compiled=true;
        return true;
    }

    // Validate the whole dependency graph after applying all edits. Stable
    // identifiers also let the producer retain form state across revisions.
    string validate(bool importing=false){
        checks.clear();gestures.clear();labelEditors.clear();routes.clear();services={};
        saveButton.clear();fields=Json::array();time=compiled=false;
        if(!line(field(spec,"title"),96))return "invalid_title";
        if(spec.contains("resizable")&&!spec.at("resizable").is_boolean())return "invalid_resizable";
        if(html()){
            if(!keys(spec,{"title","html","css","resizable"}))return "invalid_mixed_format";
            if(!sourceText(spec.at("html"),true))return "invalid_html";
            if(spec.contains("css")&&!sourceText(spec.at("css")))return "invalid_css";
            return spec.dump().size()<=maxDocument?"":"document_limit";
        }
        if(!keys(spec,{"title","style","elements","resizable"}))return "invalid_create";
        if(spec.contains("style")&&!style(spec.at("style")))return "invalid_style";
        if(!spec.contains("elements")||!spec.at("elements").is_array()||spec.at("elements").empty()||
           spec.at("elements").size()>maxElements||spec.dump().size()>maxDocument)return "document_limit";
        std::map<string,string> types;
        std::map<string,int> depth;
        std::set<string> emptyGroups;
        for(const auto& node:spec.at("elements")){
            if(!keys(node,{"id","kind","parent","text","style","seconds","offset","value","bind","target"}))
                return "invalid_element_field";
            auto id=field(node,"id"),kind=field(node,"kind");
            if(!identifier(id)||types.count(id))return "invalid_element_id";
            if(std::find(std::begin(kinds),std::end(kinds),kind)==std::end(kinds))return "invalid_kind";
            if(node.contains("parent")){
                auto parent=field(node,"parent");
                auto it=types.find(parent);
                if(it==types.end()||(it->second!="row"&&it->second!="column")||depth[parent]>=4)
                    return "invalid_parent";
                depth[id]=depth[parent]+1;
                emptyGroups.erase(parent);
            }
            if(kind=="row"||kind=="column")emptyGroups.insert(id);
            if(node.contains("style")&&!style(node.at("style")))return "invalid_style";
            const bool label=kind=="heading"||kind=="text"||kind=="badge"||(importing&&kind=="check");
            if((label||node.contains("text"))&&!line(field(node,"text"),512))return "invalid_text";
            if(!label&&kind!="check"&&kind!="input"&&kind!="button"&&node.contains("text"))return "unexpected_text";
            if(kind=="check")checks.insert(id);
            if(kind=="check"||kind=="input")gestures.insert(kind);
            if(kind=="clock"||kind=="countdown")time=true;
            if((importing&&kind=="countdown"&&!node.contains("seconds"))||
               (node.contains("seconds")&&(kind!="countdown"||!number(node.at("seconds"),1,86400))))
                return "invalid_seconds";
            if(node.contains("offset")&&(kind!="clock"||!number(node.at("offset"),-720,840)))
                return "invalid_offset";
            if(kind=="meter"&&!node.contains("value"))return "missing_value";
            if(node.contains("value")&&!((kind=="meter"&&number(node.at("value"),0,100))||
                (kind=="counter"&&number(node.at("value"),-999999,999999))))return "invalid_value";
            if(kind!="button"&&(node.contains("bind")||node.contains("target")))return "invalid_binding";
            types.emplace(id,kind);
        }
        if(!emptyGroups.empty())return "empty_group";
        // Older documents duplicated business defaults in the view. Only a
        // local import may read them. Normal edits, inspect and WPE receive
        // references, even if an older client supplied redundant defaults.
        for(auto& node:spec.at("elements")){
            const auto id=field(node,"id"),kind=field(node,"kind");
            if(kind!="countdown"&&kind!="counter"&&kind!="check")continue;
            const char* attr=kind=="countdown"?"seconds":kind=="check"?"text":"value";
            Json ref=Json::array({kind=="countdown"?"timer":kind,id});
            if(importing)ref.push_back(node.contains(attr)?node.at(attr):Json(0));
            else node.erase(attr);
            fields.push_back(std::move(ref));
        }
        for(const auto& node:spec.at("elements"))if(node.at("kind")=="button"){
            auto bind=field(node,"bind"),target=field(node,"target");
            if(std::find(std::begin(actions),std::end(actions),bind)==std::end(actions))return "invalid_binding";
            gestures.insert(bind);
            if(bind=="progress.save"){
                // The trusted SDK owns the save label and the current object.
                if(!saveButton.empty()||checks.empty()||node.contains("target")||node.contains("text"))
                    return "invalid_save";
                saveButton=field(node,"id");
            }else if(!types.count(target)||types.at(target)!=(bind.rfind("timer.",0)==0?"countdown":"counter"))
                return "invalid_binding_target";
            else routes.emplace(bind,target);
        }
        compiled=true;
        return {};
    }
    bool validChecks(const Json& list)const{
        if(!compiled||!list.is_array()||list.size()>checks.size())return false;
        std::set<string> seen;
        for(const auto& id:list){
            if(!id.is_string())return false;
            const auto& name=id.get_ref<const string&>();
            if(!checks.count(name)||!seen.insert(name).second)return false;
        }
        return true;
    }
    bool resizable()const{return spec.value("resizable",false);}
    string create(const Json& op){
        if(!keys(op,{"op","viewportVU","at","title","resizable","style","elements","html","css"}))return "invalid_create";
        spec=op;
        for(auto key:{"op","viewportVU","at"})spec.erase(key);
        return validate();
    }
    string patchHtml(const Json& op){
        if(!keys(op,{"op","target","revision","title","html","css","edits","append_css"})||
           (op.contains("html")&&op.contains("edits"))||
           (op.contains("css")&&op.contains("append_css")))return "invalid_patch";
        Document next;
        next.spec=spec;
        for(auto key:{"title","html","css"})if(op.contains(key))next.spec[key]=op.at(key);
        if(op.contains("edits")){
            auto& edits=op.at("edits");
            if(!edits.is_array()||edits.empty()||edits.size()>32)return "invalid_edits";
            auto& html=next.spec.at("html").get_ref<string&>();
            for(auto& edit:edits){
                if(!keys(edit,{"find","replace"})||edit.size()!=2||
                   !sourceText(edit.at("find"),true)||!sourceText(edit.at("replace")))return "invalid_edits";
                auto& find=edit.at("find").get_ref<const string&>();
                auto at=html.find(find);
                if(at==string::npos||html.find(find,at+1)!=string::npos)return "invalid_match";
                html.replace(at,find.size(),edit.at("replace").get_ref<const string&>());
                if(html.size()>maxDocument)return "document_limit";
            }
        }
        if(op.contains("append_css")){
            if(!sourceText(op.at("append_css"),true))return "invalid_css";
            next.spec["css"]=spec.value("css",string{})+"\n"+op.at("append_css").get_ref<const string&>();
        }
        if(next.spec==spec)return "unchanged";
        auto error=next.validate();
        if(error.empty())*this=std::move(next);
        return error;
    }
    string patch(const Json& op){
        if(html())return patchHtml(op);
        if(!keys(op,{"op","target","revision","changes","append","remove","title","style"}))return "invalid_patch";
        Json next=spec;
        auto& nodes=next.at("elements");
        if(op.contains("title"))next["title"]=op.at("title");
        if(op.contains("style")){
            if(!style(op.at("style")))return "invalid_style";
            if(!next.contains("style"))next["style"]=Json::object();
            next["style"].update(op.at("style"));
        }
        std::set<string> used;
        auto find=[&](const string& id){
            return std::find_if(nodes.begin(),nodes.end(),[&](const Json& n){return n.at("id")==id;});
        };
        if(op.contains("changes")){
            if(!op.at("changes").is_array())return "invalid_changes";
            for(const auto& change:op.at("changes")){
                if(!keys(change,{"id","text","style","value","offset","seconds","bind","target"})||
                   change.size()<2)return "invalid_changes";
                auto id=field(change,"id");
                auto it=find(id);
                if(it==nodes.end()||!used.insert(id).second)return "unknown_element";
                if((it->at("kind")=="check"&&change.contains("text"))||
                   (it->at("kind")=="countdown"&&change.contains("seconds"))||
                   (it->at("kind")=="counter"&&change.contains("value")))return "object_field_change";
                if(change.contains("style")&&!style(change.at("style")))return "invalid_style";
                it->update(change,true);
            }
        }
        if(op.contains("remove")){
            if(!op.at("remove").is_array())return "invalid_remove";
            for(const auto& id:op.at("remove")){
                if(!id.is_string())return "invalid_remove";
                auto it=find(id.get_ref<const string&>());
                if(it==nodes.end()||!used.insert(id.get<string>()).second)return "unknown_element";
                nodes.erase(it);
            }
        }
        if(op.contains("append")){
            if(!op.at("append").is_array())return "invalid_append";
            for(const auto& node:op.at("append")){
                if(used.count(field(node,"id")))return "duplicate_element";
                nodes.push_back(node);
            }
        }
        if(next==spec)return "unchanged";
        Document candidate;
        candidate.spec=std::move(next);
        auto error=candidate.validate();
        if(error.empty())*this=std::move(candidate);
        return error;
    }
};
} // namespace canvas::web
