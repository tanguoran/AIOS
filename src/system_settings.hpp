#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace aios::settings {
// Shared between the persisted service, trusted controls and MCP. The order
// of the storage columns is independent of the order the model chooses.
enum Item { Dark, Grid, Reduce, Wireless, Network, Search, ReadAloud, Count };
struct Option {
    const char* key;
    const char* label;
    bool editable;
};
inline constexpr Option catalog[]={
    {"dark_mode","深色模式",true},
    {"show_grid","显示网格点",true},
    {"reduce_motion","减弱动态效果",true},
    {"wifi","Wi-Fi",false},
    {"network","网络连接",false},
    {"web_search","允许联网搜索",true},
    {"read_aloud","自动朗读回答",true},
};
static_assert(sizeof(catalog)/sizeof(Option)==Count);
inline Item identify(std::string_view key){
    for(int i=0;i<Count;++i)if(key==catalog[i].key)return Item(i);
    return Count;
}
struct Snapshot {
    int64_t revision=0;
    bool valid=false,probe=false;
    std::array<bool,Count> values{false,true,false,false,false,true,true};
};
} // namespace aios::settings
