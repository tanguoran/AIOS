#pragma once
#include <nlohmann/json.hpp>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace ai {
// An email supplied by the user is a local contact value, never a browser
// target. Expose opaque references before Orbit scans for URLs and before
// history, planning and inference see the question. No language matching.
class ContactInputs {
    using Json=nlohmann::json;
    using Text=std::string_view;
    std::map<std::string,std::string> emails;

    static bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
    static bool alnum(char c){return letter(c)||(c>='0'&&c<='9');}
    static bool token(unsigned char c){
        return c>32&&c<127&&Text("\"'<>[](){}").find(c)==Text::npos;
    }
    // Deliberately accept only a standalone, simple addr-spec. Never split
    // URI schemes, paths, credentials, IP literals or attached query strings.
    static bool mailbox(Text s){
        auto pos=s.find('@');
        if(pos==Text::npos||pos==0||pos>64||s.size()>254||s.front()=='.'||s[pos-1]=='.'||
           s.find("..")!=Text::npos)return false;
        for(auto c:s.substr(0,pos))if(!alnum(c)&&Text("._+-").find(c)==Text::npos)return false;
        auto host=s.substr(pos+1);
        if(host.find('.')==Text::npos)return false;
        while(!host.empty()){
            auto dot=host.find('.');
            auto label=host.substr(0,dot);
            if(label.empty()||label.size()>63||label.front()=='-'||label.back()=='-')return false;
            for(auto c:label)if(dot==Text::npos?!letter(c):!alnum(c)&&c!='-')return false;
            if(dot==Text::npos)return label.size()>=2;
            host.remove_prefix(dot+1);
        }
        return false;
    }
    bool field(Json& item,bool edit=false)const{
        if(!item.is_object()||!item.contains("value"))return true;
        if(!edit&&(!item.contains("kind")||item.at("kind")!="contact"))return true;
        auto& value=item["value"];
        if(!value.is_object()||!value.contains("email")||!value.at("email").is_string())return true;
        const auto& ref=value.at("email").get_ref<const std::string&>();
        if(ref.rfind("emailRef",0)!=0||ref.find('@')!=std::string::npos)return true;
        auto found=emails.find(ref);
        if(found==emails.end())return false;
        value["email"]=found->second;
        return true;
    }
public:
    bool empty()const{return emails.empty();}
    void prepare(std::string& question,uint64_t turn){
        emails.clear();
        if(question.find('@')==std::string::npos)return;
        const auto prefix="emailRef"+std::to_string(turn)+"_";
        size_t n=0;
        for(size_t i=0;i<question.size();){
            if(!token(question[i])){++i;continue;}
            auto start=i;
            while(i<question.size()&&token(question[i]))++i;
            auto end=i;
            while(end>start&&Text(",;.!?").find(question[end-1])!=Text::npos)--end;
            auto word=Text(question).substr(start,end-start);
            if(!mailbox(word))continue;
            std::string ref;
            do ref=prefix+std::to_string(++n);while(question.find(ref)!=std::string::npos);
            emails.emplace(ref,word);
            question.replace(start,word.size(),ref);
            i=start+ref.size()+(i-end);
        }
    }
    std::string guide()const{
        if(empty())return {};
        std::string refs;
        for(const auto& [id,_]:emails)refs+=" "+id;
        return "\nUser-supplied private email reference(s) in this request:"+refs+
               ". Only for an explicitly requested contact write, use the exact reference string as "
               "value.email in a contact field or contact.update. The local service resolves it. "
               "Keep it out of titles, HTML, answers and all other values. Never treat it as a site.";
    }
    // Operate on an execution copy only. Scope checks, JSON history, tool
    // results and UI declarations must never contain the resolved address.
    bool resolve(Json& request)const{
        if(!request.is_object())return true;
        if(request.contains("action")&&request.at("action")=="contact.update")return field(request,true);
        if(request.contains("data")&&request.at("data").is_array()){
            for(auto& item:request["data"])if(!field(item))return false;
        }else if(!field(request))return false;
        return true;
    }
};
} // namespace ai
