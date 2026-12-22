#pragma once

#include "protocol.hpp"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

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
} // namespace ai
