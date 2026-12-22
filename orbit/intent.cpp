#include "intent.hpp"
#include "controls.hpp"
#include "site.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <set>

namespace orbit {
namespace {
using Json=nlohmann::json;
std::string lower(std::string s) {
    for(char& c:s)if(c>='A'&&c<='Z')c+='a'-'A';
    return s;
}
bool has(const std::string& s,std::initializer_list<const char*> terms){
    for(auto word:terms)if(s.find(word)!=s.npos)return true;
    return false;
}
// Only a complete short command can omit the target. A substring such as
// "change the layout of Notes" must never confer access to Orbit.
bool bareLayout(std::string_view command){
    while(!command.empty()&&command.front()==' ')command.remove_prefix(1);
    while(!command.empty()&&std::string_view(" .!?").find(command.back())!=command.npos)
        command.remove_suffix(1);
    for(std::string_view suffix:{"。","！","？"," please"," again"})
        if(command.size()>=suffix.size()&&command.substr(command.size()-suffix.size())==suffix)
            command.remove_suffix(suffix.size());
    for(std::string_view verb:{"change ","adjust ","modify ","switch ","rearrange ","redesign ","update "})
        if(command.substr(0,verb.size())==verb){
            auto target=command.substr(verb.size());
            return target=="layout"||target=="the layout";
        }
    for(auto phrase:{"try a different layout","调整布局","调整一下布局","调整下布局","修改布局",
                     "改变布局","改布局","改一下布局","改下布局","换个布局","换一个布局","换布局",
                     "换一下布局","重新布局","切换布局","布局换一下"})
        if(command==phrase)return true;
    return false;
}
bool readOnlyLayout(std::string prompt){
    // A request to preserve the current document is compatible with a
    // positive toolbar edit. Other negations never authorize that edit.
    for(std::string_view word:{"do not open","don't open","do not visit","don't visit","do not navigate",
             "don't navigate","do not reload","don't reload","不要打开","别打开","不要访问","别访问",
             "别重新加载","不要重新加载","别动网页","不要跳转","别跳转","不要导航","别导航",
             "不要加载","不要联网"})
        for(auto i=prompt.find(word);i!=prompt.npos;i=prompt.find(word))prompt.erase(i,word.size());
    return has(prompt,{"how ","can i ","could i ","should i ","what ","why ","where ","explain ","tell me ",
            "help on ","if i ","don't ","don’t ","do not ","not to ","never ","without changing",
            "keep the layout","no changes","怎么","怎样","如何","是否","为什么","在哪","哪里",
            "不要","别","不用","无需","不想","不能","不改","不调整","保持布局"});
}
bool token(unsigned char c){
    return c>32&&c<127&&std::string_view("\"'<>[](){}").find(c)==std::string_view::npos;
}
// Do not give a model the opportunity to reinterpret duplicate keys.
bool envelope(const std::string& s,Json& out) {
    if(s.empty()||s.size()>4096||s.find('\0')!=s.npos||
       std::count(s.begin(),s.end(),'{')>9||std::count(s.begin(),s.end(),'[')>1)return false;
    std::vector<std::set<std::string>> keys;
    bool duplicate=false;
    out=Json::parse(s,[&](int,Json::parse_event_t event,Json& value){
        if(event==Json::parse_event_t::object_start)keys.emplace_back();
        if(event==Json::parse_event_t::key&&!keys.empty()&&
           !keys.back().insert(value.get<std::string>()).second)duplicate=true;
        if(event==Json::parse_event_t::object_end&&!keys.empty())keys.pop_back();
        return true;
    },false);
    return !duplicate&&out.is_object()&&out.size()==2&&out.contains("ui")&&out.contains("open");
}
}

std::string WebIntent::prepare(std::string& user,bool publicWeb) {
    *this={};
    auto text=lower(user);
    const bool browser=has(text,{"orbit","browser","web page","webpage","browse","浏览","网页","网址","上网"});
    const bool site=has(text,{"官网","网站","主页","首页","homepage","website","official site","home page"});
    auto actions=text;
    for(size_t at;(at=actions.find("浏览器"))!=actions.npos;)actions.erase(at,sizeof("浏览器")-1);
    const bool verb=has(actions,{"打开","访问","前往","进到","进入","浏览","看一下","帮我看","我想看","带我去","我想读",
                                 "open ","visit ","browse ","go to ","take me to ","load ","show me "});
    const bool veto=has(text,{"不要打开","不用打开","别打开","不打开","不访问","别访问","不要访问",
                             "别跳转","不要跳转","只调整","只改","仅调整","只换","别导航","不要导航",
                             "不要加载","不加载","不联网","保持当前","不要联网","不要浏览","别动网页","别重新加载","不重新加载",
                             "don't open","do not open","without opening","no navigation","don't visit",
                             "do not visit","without navigating","do not navigate","layout only"});
    const bool candidate=has(text,{".",":","localhost","@"});
    const bool toolbar=has(text,{"toolbar","navigation bar","address bar","导航栏","工具栏","地址栏"});
    if(!browser&&!toolbar&&!has(text,{"layout","布局"})&&!(verb&&(site||candidate)))return {};
    // Split on whitespace, non-ASCII punctuation and surrounding quotes.
    // Preserve the case and exact bytes of paths. Never split a userinfo
    // or scheme into two independently acceptable pieces.
    size_t first=0,length=0;
    for(size_t i=0;i<text.size();){
        if(!token(text[i])){++i;continue;}
        auto start=i;
        while(i<text.size()&&token(text[i]))++i;
        auto end=i;
        while(end>start&&(text[end-1]==','||text[end-1]==';'||text[end-1]=='.'||text[end-1]=='!'))--end;
        auto word=text.substr(start,end-start);
        if(word.find('.')==word.npos&&word.find("://")==word.npos&&word!="localhost"&&
           word.substr(0,10)!="localhost:"&&word.find('@')==word.npos&&
           !has(word,{"javascript:","file:","data:","mailto:"}))continue;
        if(length)return "Orbit: please request one site at a time.";
        auto hostStart=word.substr(0,8)=="https://"?8u:0u;
        auto path=word.find_first_of("/?#",hostStart);
        if(path==word.npos)path=word.size();
        if(word.find("://",hostStart)!=word.npos||word.find(',')!=word.npos||
           (i<text.size()&&path<word.size()&&
            ((!std::isspace(static_cast<unsigned char>(text[i]))&&static_cast<unsigned char>(text[i])<128)||
             (static_cast<unsigned char>(text[i])>=128&&text.compare(i,3,"，")&&
              text.compare(i,3,"。")&&text.compare(i,3,"；")&&text.compare(i,3,"、")))))
            return "Orbit: use a complete ASCII URL separated by a space.";
        auto host=word.substr(hostStart,path-hostStart);
        if(host.empty())return "Orbit: use one public HTTPS domain.";
        auto suffix=user.substr(start+path,end-start-path);
        if(suffix.empty()||suffix.front()!='/')suffix.insert(0,"/");
        auto url="https://"+host+suffix;
        if(!publicAddress(url)||word.find('@')!=word.npos||word.find('\\')!=word.npos)
            return "Orbit: use one public HTTPS domain.";
        first=start;
        length=end-start;
        address=std::move(url);
    }
    // Redact even when the question goes to the ordinary board model.
    // A browser name alone does not request controls or navigation.
    if(length)user.replace(first,length,"targetA");
    const auto prompt=lower(user);
    std::string_view instruction=prompt;
    auto take=[&](std::initializer_list<std::string_view> words){
        while(!instruction.empty()&&instruction.front()==' ')instruction.remove_prefix(1);
        for(auto word:words)if(instruction.substr(0,word.size())==word){
            instruction.remove_prefix(word.size());
            return true;
        }
        return false;
    };
    take({"can you ","could you ","would you ","请","麻烦"});
    take({"please ","帮我","给我","为我","替我"});
    const bool bare=bareLayout(instruction);
    const bool other=has(prompt,{"whiteboard","canvas","page layout","website layout","window layout",
                         "page content","白板","画布","网页布局","网页的布局","页面布局","页面的布局",
                         "网页正文","网站布局","窗口布局","窗口的布局","网站的布局"})||
        (has(prompt,{"layout of ","layout for ","toolbar of ","toolbar for "})&&
         !has(prompt,{"of orbit","of the browser","for orbit","for the browser"}));
    const bool named=has(prompt,{"orbit","browser","浏览器"});
    const bool controls=has(prompt,{"toolbar","navigation bar","address bar","导航栏","工具栏","地址栏"})||
                         (named&&has(prompt,{"controls","button","layout","compact",
                          "布局","按钮","紧凑","竖排","横排"}));
    const bool change=has(prompt,{"move ","place ","put ","arrange ","set ","change ","make ","design ",
                         "adjust ","modify ","switch ","update ","add ","build ","create ","layout only",
                         "compact","on the left","on the right","at the top","at the bottom",
                         "调整","修改","改成","改一下","改下","只改","换个","换一下","改变","重新布局",
                         "设计","生成","添加","布置","放","移到","换到","挪到","排列","紧凑","竖排","横排"});
    const bool readOnly=readOnlyLayout(prompt);
    layoutTopic=!other&&(bare||(change&&(controls||has(prompt,{"layout only"})))||
                         (readOnly&&has(prompt,{"change the layout","change layout","调整布局","修改布局"})));
    const bool openBrowser=!veto&&browser&&take({"打开","启动","调出","我想用浏览器","我要上网","我想上网",
                             "open ","launch ","start ","bring up ","show me the browser","browse the web"});
    if(publicWeb&&verb&&!veto&&length)target=Literal;
    else if(publicWeb&&verb&&!veto&&site)target=Homepage;
    layout=layoutTopic&&!readOnly;
    if(target!=Literal)address.clear();
    relevant=layout||openBrowser||target!=None;
    return {};
}

std::string WebIntent::contract(char mode,bool bound) const {
    std::string result=
        "You plan Orbit, an interactive browser. Return one JSON object with exactly two "
        "top-level fields: ui and open. No prose or markdown. Never invent page contents, "
        "execute scripts, click a website, or read a page. "
        "If the request is not for Orbit return {\"ui\":null,\"open\":null}. ";
    if(target==Literal)
        result+="The user supplied a local site reference. To visit it, set open to the string "
                "\"targetA\". No other address is permitted. ";
    else if(target==Homepage)
        result+="To visit the explicitly requested public website by name, set open to its official "
                "ASCII homepage hostname only, no protocol, path or parameters. If uncertain use null. ";
    else result+="This turn has no navigation permission. open MUST be null. ";
    result+="When the user only changes layout, negates opening, gives an example or asks a question "
            "without requesting navigation, open must be null. ";
    if(bound&&!layout&&target!=None)return result+"The browser is already configured. ui MUST be null.";
    if(bound)result+="For navigation without a layout change, ui may be null to keep the current controls. ";
    return result+"For the ui field alone follow this contract (it is a nested object, not a string): "+schema(mode);
}

std::string WebIntent::validate(const std::string& bytes,bool bound,Plan& result) const {
    result={};
    Json obj;
    if(!envelope(bytes,obj))return "invalid_envelope";
    const auto& ui=obj.at("ui");
    const auto& open=obj.at("open");
    Plan next;
    if(!open.is_null()){
        if(!open.is_string())return "invalid_target";
        auto dest=open.get<std::string>();
        if(target==Literal&&dest=="targetA"&&publicAddress(address))next.url=address;
        else if(target==Homepage&&publicName(dest)&&dest.size()<=96&&
                std::count(dest.begin(),dest.end(),'.')<=3&&lower(dest).find("xn--")==dest.npos)
            next.url="https://"+lower(dest)+"/";
        else return "unapproved_target";
    }
    if(ui.is_null()){
        if(!bound||next.url.empty())return "no_plan";
    }else{
        if(!ui.is_object()||(bound&&!layout&&target!=None))return "unexpected_ui";
        next.ui=ui.dump();
    }
    result=std::move(next);
    return {};
}
}
