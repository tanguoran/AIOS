#pragma once
#include <string>
#include <vector>

namespace demo {
// Kept out of the conversation and serialized board. No database key,
// selection authority or private text in action names.
struct Library {
    struct Category { const char* kind; const char* name; };
    static constexpr Category categories[]={
        {"","全部"},{"event","日程"},{"reminder","提醒"},{"alarm","闹钟"},
        {"timer","计时器"},{"stopwatch","秒表"},{"memo","备忘录"},{"check","清单"},
        {"contact","联系人"},{"journal","手记"},{"document","文稿"},
        {"calculator","算式"},{"counter","计数器"},{"drawing","画板"}
    };
    struct Row {std::string title,types;bool open=false,view=false;};
    std::vector<Row> rows;
    std::string query,kind,status;
    int offset=0,index=-1,page=0;
    bool more=false;
    static constexpr int perPage=14;
    std::vector<std::string> lines;
    bool details()const{return index>=0&&index<int(rows.size());}
    int pages()const{return lines.empty()?1:(int(lines.size())+perPage-1)/perPage;}
};
} // namespace demo
