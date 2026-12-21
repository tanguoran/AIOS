#pragma once

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace ai {
enum class BoardQuery { None, Inventory, Browser };

// Only whole, read-only questions about window placement. Never intercept
// navigation, page questions, compound instructions or a request to draw.
inline BoardQuery boardQuery(std::string text){
    using Word=std::string_view;
    for(char& c:text)if(c>='A'&&c<='Z')c+='a'-'A';
    text.erase(std::remove(text.begin(),text.end(),' '),text.end());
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
    if(strip({"白板上","画布上"})){
        strip({"的"});
        strip({"现在","目前","当前"});
        if(oneOf({"有什么","有什么窗口","有哪些窗口","有哪些容器","有什么容器","有哪些应用","你能看到什么"}))
            return BoardQuery::Inventory;
        if(strip({"有没有","还有没有","有","还有"})&&oneOf({"浏览器","浏览器吗","orbit","orbit吗"}))
            return BoardQuery::Browser;
    }
    if(oneOf({"whatisonthewhiteboard","what'sonthewhiteboard","what'sonthecanvas",
              "whatisonthecanvas","listwindows","whatwindowsareopen"}))return BoardQuery::Inventory;
    const bool prefix=strip({"你还能看到","你能看到","你看得到","你还能识别到","你能识别到","你能识别","你能看见",
                             "whereis","where's","canyoustillsee","canyousee","is"});
    strip({"白板上的","画布上的"});
    strip({"the","我刚才拖动的","我刚拖动的","刚才拖动的","刚移动的"});
    if(!strip({"orbit浏览器","orbitbrowser","浏览器","orbit","browser"}))return BoardQuery::None;
    strip({"窗口","window"});
    strip({"现在","目前","当前"});
    if((prefix&&oneOf({"","吗","么","onthecanvas","onthewhiteboard","stillonthecanvas",
                       "stillonthewhiteboard","visible","stillvisible","open"}))||
       oneOf({"在哪","在哪里","在哪儿","在哪个位置","在什么位置","的位置","还在吗","在吗",
              "还在白板上吗","在白板上吗","还在画布上吗","在画布上吗","还看得到吗","还在不在"}))
        return BoardQuery::Browser;
    return BoardQuery::None;
}
} // namespace ai
