#pragma once
// File names, tags, local selections and input fields belong to the trusted
// compositor. Never copy them to a Canvas node, action name or public title.
#include "input_text.hpp"
#include "protocol.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace demo::folder {
using std::string;
using std::vector;
using Clock=std::chrono::steady_clock;
using Time=Clock::time_point;
constexpr int capacity=8, minWidth=60, minHeight=48, pageSize=32;
constexpr int normalWidth=75, normalHeight=66;
constexpr const char* types[]={"全部","文件夹","文件","PDF","图片","文本","办公文档","音频","视频","压缩包"};
constexpr const char* times[]={"不限","24 小时","7 天","30 天"};
constexpr const char* sizes[]={"不限","小于 1 MB","1–10 MB","至少 10 MB"};
constexpr const char* orders[]={"名称","修改时间","大小","类型"};
constexpr const char* fields[]={"name","modified","size","type"};
struct Filter {
    string name,tag;
    int kind=0,period=0,size=0;
    bool favorite=false;
    int facets()const{return !!kind+!!period+!!size+favorite+!tag.empty();}
    bool active()const{return facets()||!name.empty();}
};
struct Location {
    string dir,selected,anchor;
    Filter filter;
    int sort=0;
    bool descending=false,deep=false;
};
struct Entry {
    string id,name,parent,path;
    vector<string> tags;
    int64_t bytes=0,modified=0,revision=0;
    bool folder=false,favorite=false;
    int64_t content=0;
};
struct Branch {string id,name;int depth=0;bool expanded=false,more=false;};
enum class Menu {None,Filter,Create,Sort,Details};
enum class Edit {None,Search,TagFilter,NewFolder,NewFile,Rename,Tag};
struct Card {
    cp::Id id=0,request=0,rendered=0;
    cp::Box box{},normal{};
    bool maximized=false,minimized=false,icons=false,sidebar=true,restored=false;
    // Visibility is per view. Don't checkpoint it or inherit it on restore.
    bool showHidden=false,home=false;
    string root;
    Location at;
    vector<Location> back,forward;
    vector<Entry> path,rows;
    vector<Branch> branches;
    vector<string> expanded;
    // Page tokens belong to this exact query and revision. Never checkpoint.
    string cursor,previous,next,readError,notice;
    bool pagingBack=false;
    int64_t offset=0;
    int scroll=0,treeScroll=0,tagPage=0;
    int64_t seq=0,since=0;
    cp::Id editEpoch=0;
    bool loading=false,queued=false,readOnly=false,saving=false,reveal=false;
    Time due{},clearNotice{},resample{};
    Menu menu=Menu::None;
    Edit edit=Edit::None;
    canvas::input::Editor field;
    string editTarget,liveName;
    int64_t editRevision=0;
    string lastClick;
    Time clicked{};
    // One set of VU metrics for drawing, scrolling, navigation and hit tests.
    bool tree()const{return sidebar&&box.w>=96;}
    int side()const{return tree()?std::min(31,box.w/4):0;}
    int width()const{return box.w-side();}
    int contentY()const{return at.filter.facets()?27:21;}
    int listY()const{return contentY()+(icons?0:4);}
    int columns()const{return icons?std::max(2,(width()-4)/16):1;}
    int pitch()const{return icons?13:6;}
    int lines()const{return std::max(1,(box.h-7-listY())/pitch());}
    int visible()const{return lines()*columns();}
    int treeLines()const{return std::max(1,(box.h-28)/5);}
    int endScroll()const{return std::max(0,(int(rows.size())+columns()-1)/columns()-lines())*columns();}
    int index(const string& ref)const{
        if(!ref.empty())for(int i=0;i<int(rows.size());++i)if(rows[i].id==ref)return i;
        return -1;
    }
    const Entry* selected()const{
        auto i=index(at.selected);
        return i<0?nullptr:&rows[i];
    }
    bool ready()const{return !loading&&readError.empty()&&!path.empty();}
    bool canWrite()const{return ready()&&!readOnly&&!saving;}
    bool form()const{return edit!=Edit::None&&edit!=Edit::Search;}
    void clamp(){
        scroll=std::clamp(scroll/columns()*columns(),0,endScroll());
        treeScroll=std::clamp(treeScroll,0,std::max(0,int(branches.size())-treeLines()));
    }
    string anchor()const{return scroll>=0&&scroll<int(rows.size())?rows[scroll].id:string{};}
};
struct Board {
    vector<Card> views;
    cp::Id editing=0; // at most one active system editor, independent of model focus
    bool dragging=false;
    Card* get(cp::Id id){
        for(auto& v:views)if(v.id==id)return &v;
        return nullptr;
    }
    Card* editor(){
        auto* v=get(editing);
        return v&&!v->minimized&&v->edit!=Edit::None?v:nullptr;
    }
};
} // namespace demo::folder
