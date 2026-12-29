#pragma once
#include "cloud_media.hpp"
#include "desktop_format.hpp"
#include "window_manager.hpp"
#include "workspace.hpp"
#include <deque>
#include <map>
#include <utility>

namespace demo {
// Local, user-visible turns only. Never use this buffer for inference: even
// successful tool operations and local receipts are visible here. Only the
// rectangle and autoHide cross the desktop persistence boundary.
struct AnswerCard {
    using string=std::string;
    using Id=cp::Id;
    struct Turn {
        Id id;
        size_t start;
        string question,reply,notice;
        bool receipt;
        std::vector<ai::Evidence> sources{};
        size_t weight() const {
            auto bytes=sizeof(Turn)+question.size()+reply.size()+notice.size();
            for(auto& s:sources)bytes+=sizeof(s)+s.title.size()+s.url.size();
            return bytes;
        }
        size_t end() const {return start+weight();}
    };
    struct Layout {
        std::vector<string> question,reply,notice;
        int bubble=0,questionHeight=0,height=0;
    };
    // A scroll anchor names a turn, not an index in a growing list. Keep
    // wrapped lines only for the visible range. Earlier turns are measured
    // on demand, even during a live resize of a very long conversation.
    enum class Jump {None,Latest,First,End};
    static constexpr size_t budget=16*1024*1024;
    static constexpr int minWidth=aios::desktop::answerMinWidth,minHeight=aios::desktop::answerMinHeight;
    std::deque<Turn> turns;
    std::map<Id,Layout> cache;
    Id generation=0,serial=0,top=0,copyId=0;
    cp::Box box{},origin{};
    bool open=false,autoHide=true,placing=false,pending=false,unsaved=false,cleared=false;
    bool earlier=false,later=false;
    int offset=0,width=0,viewport=0,row=0;
    double seek=-1,viewStart=0,viewEnd=1;
    int trackY=0,thumbY=0,thumbHeight=0;
    Jump jump=Jump::Latest;
    canvas::wm::Key key() const {return {canvas::wm::Kind::Answer,0,generation};}
    void fit(cp::Box area){
        const auto usable=canvas::workspace::usable(area);
        if(!box.w)box={(area.w-78)/2,area.h-73,78,60};
        box.w=std::clamp(box.w,std::min(minWidth,usable.w),usable.w);
        box.h=std::clamp(box.h,std::min(minHeight,usable.h),usable.h);
        box.x=std::clamp(box.x,0,area.w-box.w);
        box=canvas::workspace::frame(box,usable);
    }
    void show(cp::Box area){
        fit(area);
        if(!open){open=true;++generation;}
    }
    void hide(){
        if(placing)box=origin;
        open=placing=false;
        cache.clear();
    }
    void clear(){
        hide();
        turns.clear();
        cleared=true;
        pending=earlier=later=false;
        top=copyId=0;
        offset=0;
        seek=-1;
        jump=Jump::Latest;
    }
    void go(Jump where){
        jump=where;
        seek=-1;
        offset=0;
    }
    void scroll(int delta){
        jump=Jump::None;
        seek=-1;
        offset+=delta;
    }
    void trim(){
        while(turns.size()>1&&turns.back().end()-turns.front().start>budget){
            cache.erase(turns.front().id);
            turns.pop_front();
        }
        if(!turns.empty()&&top<turns.front().id){top=turns.front().id;offset=0;}
    }
    void begin(string question){
        const auto start=turns.empty()?0:turns.back().end();
        turns.push_back({++serial,start,std::move(question),{}, {},false});
        pending=true;
        go(Jump::Latest);
        trim();
    }
    void finish(const string& reply,const string& notice,bool receipt,std::vector<ai::Evidence> sources={}){
        // A late packet after forget/off/revocation cannot resurrect a turn.
        if(!pending)return;
        pending=false;
        auto& turn=turns.back();
        turn.reply=reply;
        turn.notice=notice;
        turn.receipt=receipt;
        if(!receipt)turn.sources=std::move(sources);
        cache.erase(turn.id);
        if(!open||!later)go(Jump::Latest);
        trim();
    }
    void status(const string& text){
        begin({});
        finish(text,{},true);
    }
    // Calculate the visible range without walking or wrapping the entire
    // conversation. Byte weights interpolate the scrollbar across cold turns.
    template<class Measure>
    std::pair<size_t,size_t> layout(int available,int height,int line,Measure measure){
        if(turns.empty())return {};
        const int oldRow=row;
        if(available!=width||row!=line){
            cache.clear();
            if(width&&oldRow)offset=int(std::lround(double(offset)*width/available*line/oldRow));
            width=available;
        }
        row=line;
        viewport=height;
        const auto n=turns.size();
        auto get=[&](size_t i)->Layout&{
            auto [it,created]=cache.try_emplace(turns[i].id);
            if(created)measure(turns[i],it->second);
            return it->second;
        };
        size_t i=top>=turns.front().id&&top<=turns.back().id?size_t(top-turns.front().id):0;
        const auto first=turns.front().start,total=turns.back().end()-first;
        if(seek>=0){
            const auto pos=first+std::min(total-1,size_t(std::clamp(seek,0.,1.)*total));
            i=std::lower_bound(turns.begin(),turns.end(),pos,
                [](const Turn& turn,size_t p){return turn.end()<=p;})-turns.begin();
            offset=int(double(pos-turns[i].start)/turns[i].weight()*get(i).height);
            seek=-1;
        }else if(jump==Jump::Latest){
            i=n-1;
            // Show the start of a long answer, even after a multi-page prompt.
            offset=std::max(0,get(i).questionHeight-2*row);
        }else if(jump==Jump::First){i=0;offset=0;}
        else if(jump==Jump::End){i=n-1;offset=get(i).height;}
        jump=Jump::None;
        while(i+1<n&&offset>=get(i).height){
            offset-=get(i).height;
            ++i;
        }
        while(i&&offset<0)offset+=get(--i).height;
        offset=std::max(0,offset);
        int covered=-offset;
        size_t end=i;
        while(end<n&&covered<height)covered+=get(end++).height;
        if(covered<height){
            offset-=height-covered;
            while(i&&offset<0)offset+=get(--i).height;
            offset=std::max(0,offset);
            covered=height;
        }
        top=turns[i].id;
        const auto last=turns[end-1].id;
        // Ctrl+C picks the last visible reply, even when a later question
        // has just entered the bottom of the viewport without its answer.
        copyId=last;
        if(end>i+1&&get(end-1).height-(covered-height)<=get(end-1).questionHeight+2*row)
            copyId=turns[end-2].id;
        earlier=i||offset;
        later=end<n||covered>height;
        auto position=[&](size_t index,int y){
            return ((turns[index].start-first)+double(y)*turns[index].weight()/get(index).height)/total;
        };
        viewStart=position(i,offset);
        viewEnd=position(end-1,get(end-1).height-(covered-height));
        cache.erase(cache.begin(),cache.lower_bound(top));
        cache.erase(cache.upper_bound(last),cache.end());
        return {i,end};
    }
    const string& selected(const string& fallback) const {
        if(open&&!turns.empty()&&copyId>=turns.front().id&&copyId<=turns.back().id)
            return turns[copyId-turns.front().id].reply;
        return fallback;
    }
};
} // namespace demo
