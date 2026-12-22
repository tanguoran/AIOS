#pragma once

#include "protocol.hpp"
#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace ai {
enum class BoardQuery { None, Inventory, Browser, Named };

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

// Parse the raw imperative before matching a title. A caption supplied by a
// model must never hide a negation, an application name or a second command.
inline std::string boardRemoval(std::string text){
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
    strip({"please ","请","帮我"});
    if(strip({"remove ","close ","delete "})){
        strip({"the "});
        strip({" from the whiteboard"," from the canvas"," from the board"},true);
        strip({" widget"," window"," card"," tile"," container"},true);
    }else{
        const bool after=strip({"把","将"});
        if(!strip({"移除","移走","删除","关闭","去掉","删掉"},after))return {};
        if(after)strip({"从白板上","从画布上"},true);
        strip({"白板上的","画布上的","白板上","画布上"});
        strip({"小组件","组件","窗口","容器","卡片","控件"},true);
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
    return std::string(q);
}

// Only whole, read-only questions about window placement. Never intercept
// navigation, page questions, compound instructions or a request to draw.
inline BoardQuery boardQuery(std::string text){
    using Word=std::string_view;
    for(char& c:text)if(c>='A'&&c<='Z')c+='a'-'A';
    text.erase(std::remove_if(text.begin(),text.end(),[](char c){return c==' '||c=='"';}),text.end());
    Word q=text;
    for(Word end:{"?","？","。","."})
        if(q.size()>=end.size()&&q.substr(q.size()-end.size())==end)q.remove_suffix(end.size());
    auto strip=[&](std::initializer_list<Word> choices){
        for(auto word:choices)if(q.substr(0,word.size())==word){
            q.remove_prefix(word.size());
            return true;
        }
        return false;
    };
    auto oneOf=[&](std::initializer_list<Word> choices){
        return std::find(choices.begin(),choices.end(),q)!=choices.end();
    };
    strip({"请问","帮我看看","告诉我"});
    strip({"现在","目前","当前"});
    bool board=strip({"白板上","画布上","桌面上"});
    if(board){
        strip({"的"});
        strip({"现在","目前","当前"});
        if(oneOf({"有什么","有什么窗口","有哪些窗口","有哪些容器","有什么容器","有哪些应用","有哪些对象",
                  "有什么对象","有哪些组件","有哪些控件","有哪些小组件","你能看到什么","有什么东西"}))
            return BoardQuery::Inventory;
    }
    if(oneOf({"whatisonthewhiteboard","what'sonthewhiteboard","what'sonthecanvas",
              "whatisonthecanvas","listwindows","whatwindowsareopen","listwidgets",
              "whatwidgetsareonthewhiteboard","whatcanyouseeonthewhiteboard",
              "whatdoyouseeonthewhiteboard","whatsonmywhiteboard"}))return BoardQuery::Inventory;
    bool prefix=strip({"你还能看到","你能看到","你看得到","你还能识别到","你能识别到","你能识别","你能看见",
                       "你看到","能看到","能看见","你能找到","找一下","whereis","whereare","where's",
                       "canyoustillsee","canyousee","doyousee","doyoustillsee","canyoufind",
                       "canyouidentify","isthere","doyourecognize","canyourecognize","is","are"});
    if(board&&strip({"有没有","还有没有","还有","有"}))prefix=true;
    strip({"白板上的","画布上的","白板上","画布上"});
    auto subject=[&](){
        strip({"the","my","an","a","我刚才拖动的","我刚拖动的","刚才拖动的","刚移动的"});
        auto kind=strip({"\1"})?BoardQuery::Named:
                  strip({"orbit浏览器","orbitbrowser","浏览器","orbit","browser"})?BoardQuery::Browser:BoardQuery::None;
        if(kind!=BoardQuery::None)
            strip({"窗口","容器","小组件","组件","控件","卡片","对象","window","widget","card","container","object","tile"});
        return kind;
    };
    const auto kind=subject();
    if(kind==BoardQuery::None)return kind;
    if(kind==BoardQuery::Named)while(strip({"and","和","与","、",",","，"}))
        if(subject()!=BoardQuery::Named)return BoardQuery::None;
    strip({"现在","目前","当前"});
    if((prefix&&oneOf({"","吗","么","了吗","了么","onthecanvas","onthewhiteboard","stillonthecanvas",
                       "onmywhiteboard","onmycanvas","ontheboard","stillonthewhiteboard","visible","stillvisible","open"}))||
       oneOf({"在哪","在哪里","在哪儿","在哪个位置","在什么位置","的位置","还在吗","在吗",
              "还在白板上吗","在白板上吗","还在画布上吗","在画布上吗","还看得到吗","还在不在"}))
        return kind;
    return BoardQuery::None;
}
} // namespace ai
