#pragma once

#include "text.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace ai {
// Tiny, disposable inverted index. The caller supplies only permitted
// observations. A query cannot access a URL, a file or a tool.
class AgentKnowledge {
    using Text=std::string;
    using Json=nlohmann::json;
    using Terms=std::set<Text>;
    std::vector<Json> docs;
    std::map<Text,std::vector<size_t>> index;

    static Terms terms(const Text& value){
        Terms keys;
        Text word,previous;
        auto flush=[&]{if(!word.empty())keys.insert(word);word.clear();};
        for(size_t i=0;i<value.size();){
            unsigned char c=value[i];
            if(c<128){
                if(c>='A'&&c<='Z')c+='a'-'A';
                if((c>='a'&&c<='z')||(c>='0'&&c<='9'))word+=static_cast<char>(c);
                else flush();
                previous.clear();
                ++i;
            }else{
                flush();
                const size_t length=c<224?2:c<240?3:4;
                auto next=value.substr(i,length);
                if(!previous.empty())keys.insert(previous+next);
                keys.insert(next);
                previous=next;
                i+=length;
            }
        }
        flush();
        return keys;
    }
public:
    static constexpr size_t maxBytes=8192,maxResults=10;
    void add(const Text& source,std::uint64_t revision,const Text& text){
        if(text.empty())return;
        for(const auto& key:terms(source+" "+text))index[key].push_back(docs.size());
        docs.push_back({{"source",source},{"revision",revision},{"text",text}});
    }
    void capabilities(bool canvas,bool dismiss,bool layout,const Text& navigation){
        add("board.inventory",1,"Whiteboard windows 白板窗口. Only a complete ready frame identifies all views. "
            "Mention numbers refer to user-supplied visible labels. Selected means a real user pointer selection.");
        if(canvas){
            add("canvas.clock",1,"Live clock time 时钟 时间. Inspect, then bind digital text to timeA.hms or "
                "analog hands to timeA.hour, timeA.minute and timeA.second. Static sample digits do not tick.");
            add("canvas.edit",1,"Edit 修改 颜色 文字. canvas_inspect exposes visible editable node aliases and parents. "
                "Use canvas_apply to patch editable content in place using the current revisions. "
                "Preserve placement unless the user requests an explicit change. Use goal=default for ordinary content changes.");
            add("canvas.create",1,"Draw 创建 图形 控件. Use native text, marks and controls in a new view. "
                "Select graphic for drawings, control for interactive components, schematic for labeled maps. "
                "Check rendered evidence before claiming success.");
        }
        if(dismiss)add("canvas.dismiss",1,"Dismiss close remove 删除 关闭. Choose exactly the requested whole "
            "windows by ref, across tasks and languages. Group cards. Close an app separately via its window "
            "action. Stored data stays intact. "
            "Use an edit for a child of a window.");
        if(layout)add("canvas.layout",1,"Window layout 布局 样式 颜色 控件. Use canvas_layout to compose "
            "the internal scene of the window marked layout_provider. Use its viewport_vu, displayed scene "
            "and offered nodes or prefabs. A layout commit cannot execute application actions or read contents.");
        if(!navigation.empty())add("orbit.open",1,"Orbit browser navigation 打开 网站. Mode "+navigation+
            ". Only use the target of an explicit user request. Window titles are never destinations.");
    }
    // Rank by distinct query terms, weighting rare terms more heavily.
    // Ties use insertion order. Never truncate a document mid-record.
    Json search(const std::vector<Text>& queries)const{
        std::map<size_t,size_t> scores;
        for(const auto& query:queries)for(const auto& term:terms(query)){
            auto it=index.find(term);
            if(it==index.end())continue;
            for(auto id:it->second)scores[id]+=1024/it->second.size();
        }
        std::vector<std::pair<size_t,size_t>> ranked(scores.begin(),scores.end());
        std::stable_sort(ranked.begin(),ranked.end(),[](auto a,auto b){return a.second>b.second;});
        Json result={{"results",Json::array()}};
        auto& rows=result["results"];
        for(auto [id,score]:ranked){
            rows.push_back(docs[id]);
            if(result.dump().size()>maxBytes)rows.erase(rows.end()-1);
            if(rows.size()==maxResults)break;
        }
        return result;
    }
};
} // namespace ai
