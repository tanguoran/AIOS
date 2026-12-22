#pragma once

#include "protocol.hpp"
#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace ai {
// Resolve only complete, user-supplied names against the last displayed
// captions. Matching never selects an owner or issues an editable alias.
class BoardMentions {
    struct Match { size_t at, length; cp::Id id; };
    std::string question;
    std::vector<Match> matches;
    static std::string lower(std::string text){
        for(char& c:text)if(c>='A'&&c<='Z')c+='a'-'A';
        return text;
    }
    static bool word(char c){
        return (c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_';
    }
public:
    explicit BoardMentions(const std::string& text):question(lower(text)){}
    void add(cp::Id id,const std::string& caption){
        if(caption.empty()||caption.find_first_not_of(' ')==std::string::npos)return;
        auto name=lower(caption);
        for(size_t at=question.find(name);at!=question.npos;at=question.find(name,at+1)){
            size_t end=at+name.size();
            if(at&&word(name.front())&&word(question[at-1]))continue;
            if(end<question.size()&&word(name.back())&&word(question[end]))continue;
            matches.push_back({at,name.size(),id});
        }
    }
    // Longest title at each position wins. Equal names retain every instance.
    // The marker cannot appear in user input (valid_text rejects controls).
    std::string resolve(){
        std::sort(matches.begin(),matches.end(),[](const Match& a,const Match& b){
            return a.at==b.at?a.length>b.length:a.at<b.at;
        });
        std::string masked;
        size_t pos=0,ordinal=0,preceding=question.npos;
        for(auto m:matches){
            if(m.at>=pos){
                masked+=question.substr(pos,m.at-pos);
                masked+='\1';
                preceding=m.at;
                pos=m.at+m.length;
                ++ordinal;
            }
            if(m.at==preceding&&m.at+m.length==pos)order.emplace(m.id,ordinal);
        }
        return masked+question.substr(pos);
    }
    std::map<cp::Id,size_t> order;
};

// A user can name a whole class of views, or several instances of one
// public title. The model consumes that set once and cannot supply IDs.
struct BoardRemoval {
    enum Quantity { One, All, Both };
    std::string name;
    Quantity quantity=One;
    bool selected=false, literal=false;
    // A single, unquoted window description can require interpretation.
    // Keep explicit names, groups, subcontent and pointing deterministic.
    bool canDescribe()const{
        if(name.empty()||selected||literal||quantity!=One)return false;
        for(auto part:{"里的","中的","里面","之中","步骤","开关","按钮","选项","文字","标题","地址栏",
                       "除了","除外","不要","保留","取消","而非","别删","别关","网页","如果","全部","所有"})
            if(name.find(part)!=name.npos)return false;
        std::string_view rest=name;
        while(!rest.empty()){
            auto end=rest.find(' ');
            const auto word=rest.substr(0,end);
            for(auto part:{"of","except","excluding","but","without","unless","keep","don't","never",
                           "if","when","after","before","everything","anything","nothing","them","these","those",
                           "inside","within","button","switch","checkbox","step","row","line","text",
                           "title","label","field","tab","page","toolbar","address","account","history"})
                if(word==part)return false;
            if(end==rest.npos)break;
            rest.remove_prefix(end+1);
        }
        return true;
    }
    bool matches(const std::string& caption,const std::string& role)const{
        if(name.empty())return false;
        if(role=="clock"&&(name=="clock"||name=="时钟"||name=="钟表"))return true;
        if(caption.empty())return false;
        BoardMentions target(name);
        target.add(1,caption);
        if(quantity!=One)target.add(1,caption+"s");
        return target.resolve()=="\1";
    }
    bool accepts(size_t count)const{
        return count&&(quantity==All||count==(quantity==Both?2u:1u));
    }
};

// Parse the raw imperative before matching a title. A caption supplied by a
// model must never hide a negation, an application name or a second command.
inline BoardRemoval boardRemoval(std::string text){
    using Word=std::string_view;
    for(char& c:text)if(c>='A'&&c<='Z')c+='a'-'A';
    Word q=text;
    auto trim=[&]{
        while(!q.empty()&&q.front()==' ')q.remove_prefix(1);
        while(!q.empty()&&q.back()==' ')q.remove_suffix(1);
    };
    auto strip=[&](std::initializer_list<Word> choices,bool tail=false){
        for(Word w:choices){
            if(q.size()<w.size()||q.substr(tail?q.size()-w.size():0,w.size())!=w)continue;
            if(tail)q.remove_suffix(w.size());
            else q.remove_prefix(w.size());
            trim();
            return true;
        }
        return false;
    };
    trim();
    strip({".","。","!","！"},true);
    strip({"please ","请"});
    strip({"帮我"});
    auto quantity=BoardRemoval::One;
    if(strip({"remove ","close ","delete ","dismiss ","clear ","get rid of "})){
        strip({", please"," please"},true);
        strip({" from the whiteboard"," from the canvas"," from the board"," on the whiteboard",
               " on the canvas"," on the board"," from whiteboard"," from canvas"},true);
        if(strip({"all ","every "}))quantity=BoardRemoval::All;
        else if(strip({"both ","the two ","these two "}))quantity=BoardRemoval::Both;
        if(quantity==BoardRemoval::One){
            if(q=="it"||q=="this"||q=="that"||q=="this one"||q=="that one"||
               q=="the selected window"||q=="the selected card")
                return {{},quantity,true};
            strip({"this ","that ","the "});
        }else strip({"of the ","the "});
        if(strip({" widgets"," windows"," cards"," tiles"," containers"},true)){
            if(quantity==BoardRemoval::One)quantity=BoardRemoval::All;
        }else strip({" widget"," window"," card"," tile"," container"},true);
        // Plurals of known classes are meaningful even without "all".
        // Preserve arbitrary titles verbatim instead of stemming names.
        if(q=="clocks"){
            q.remove_suffix(1);
            if(quantity==BoardRemoval::One)quantity=BoardRemoval::All;
        }
    }else{
        const bool after=strip({"把","将"});
        if(!strip({"移除","移走","删除","关闭","去掉","删掉","清除","关掉"},after))return {};
        if(after){
            if(strip({"全部","都"},true))quantity=BoardRemoval::All;
            strip({"从白板上","从画布上"},true);
        }
        strip({"白板上的","画布上的","白板上","画布上"});
        if(strip({"所有的","全部的","所有","全部","每个"}))quantity=BoardRemoval::All;
        else if(strip({"这两个","这俩","两个","这两只"}))quantity=BoardRemoval::Both;
        if(quantity==BoardRemoval::One){
            if(q=="它"||q=="这个"||q=="那个"||q=="选中的窗口"||q=="选中的卡片")
                return {{},quantity,true};
            strip({"这个","那个","这张","那张"});
        }
        strip({"小组件","组件","窗口","容器","卡片","控件"},true);
    }
    bool literal=false;
    for(const auto& pair:{std::pair<Word,Word>{"\"","\""},{"'","'"},{"“","”"},{"「","」"}}){
        const auto [left,right]=pair;
        if(q.size()>left.size()+right.size()&&q.substr(0,left.size())==left&&q.substr(q.size()-right.size())==right){
            q.remove_prefix(left.size());q.remove_suffix(right.size());trim();literal=true;
            break;
        }
    }
    if(q.empty()||q.size()>64||q.find_first_of(".,!?/:;|&+")!=q.npos)return {};
    for(Word word:{"，","。","？","、","！","；","全部","所有","每个","和","以及","或者","浏览器","白板","画布","文件","不要"})
        if(q.find(word)!=q.npos)return {};
    for(Word word:{"它","这个","那个","窗口","按钮","卡片","组件","小组件","容器","控件","对象"})
        if(q==word)return {};
    for(auto rest=q;!rest.empty();){
        const auto pos=rest.find(' ');
        const auto part=rest.substr(0,pos);
        for(Word word:{"all","every","both","and","or","then","any","a","an","one","from","on","in","not","it","this","that",
                       "orbit","browser","file","files","disk","canvas","whiteboard","widget","window","widgets","windows"})
            if(part==word)return {};
        if(pos==rest.npos)break;
        rest.remove_prefix(pos+1);
    }
    return {std::string(q),quantity,false,literal};
}

} // namespace ai
