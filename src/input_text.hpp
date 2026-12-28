#pragma once
#include "text.hpp"
#include "input_keys.hpp"
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace canvas::input {
// Clipboard values never enter a scene, the Core object store, a tool, a
// screenshot label or a saved template. Only the compositor owns this value.
// A client can reply once to a particular keyboard copy, never poll for data.
constexpr size_t maxText = 4096;
inline bool cleanText(std::string_view s) {
    if (s.empty() || s.size()>maxText) return false;
    while (!s.empty()) {
        size_t p=s.find_first_of("\r\n\t");
        if (!aios::valid_text(s.substr(0,p))) return false;
        if (p==s.npos) break;
        s.remove_prefix(p+1);
    }
    return true;
}
inline std::string normalize(std::string_view s,bool multiline) {
    std::string result;
    for (size_t i=0;i<s.size();++i) {
        char c=s[i];
        if (c=='\r' || c=='\n') {
            if(c=='\r' && i+1<s.size() && s[i+1]=='\n') ++i;
            c=multiline?'\n':' ';
        } else if (c=='\t'&&!multiline) c=' ';
        result.push_back(c);
    }
    return result;
}
struct Clipboard {
    using Clock=std::chrono::steady_clock;
    int serial=0, pending=0;
    Clock::time_point expires{};
    bool queueReported=false;
    std::string text;
    // Ctrl+C/Ctrl+X from a client can complete after an immediate Ctrl+V.
    // Remember only that paste gesture and its original destination. Any
    // intervening input, focus change, new copy or timeout cancels it.
    std::string deferred;
    void cancelPaste(){deferred.clear();}
    bool deferPaste(const std::string& target) {
        if(!pending||target.empty()||Clock::now()>expires)return false;
        deferred=target;return true;
    }
    bool resumePaste(const std::string& target){
        if(deferred.empty())return false;
        if(target!=deferred||Clock::now()>expires){cancelPaste();return false;}
        if(pending)return false;
        cancelPaste();return !text.empty();
    }
    void decline(int id){if(id==pending){pending=0;cancelPaste();}}
    // The standalone Orbit shell relays the reply to L6. It never caches
    // clipboard contents in a second global buffer.
    std::function<void(int,const std::string&)> forward;
    int request() {
        cancelPaste();
        if(serial==INT32_MAX)serial=0;
        queueReported=false;
        expires=Clock::now()+std::chrono::seconds(2);
        return pending=++serial;
    }
    // An editor with committed text ahead of the selection may report its
    // bounded queue once. Never revive a stale or expired ticket.
    void queued(int id,std::chrono::milliseconds delay) {
        if(id<=0||id!=pending||queueReported||Clock::now()>expires||delay.count()<=0)return;
        queueReported=true;
        expires+=delay;
    }
    bool deliver(int id,const std::string& value) {
        if(id<=0||!cleanText(value))return false;
        if(forward){forward(id,value);return true;}
        if(id!=pending||Clock::now()>expires)return false;
        pending=0;
        text=normalize(value,true);
        return true;
    }
    void clear(){pending=0;text.clear();cancelPaste();}
};
inline Clipboard& clipboard(){static Clipboard board;return board;}

inline bool continuation(char c) { return (c&0xc0)==0x80; }
inline size_t previous(const std::string& text, size_t pos) {
    if (pos) --pos;
    while (pos && continuation(text[pos])) --pos;
    return pos;
}
inline size_t next(const std::string& text, size_t pos) {
    if (pos<text.size()) ++pos;
    while (pos<text.size() && continuation(text[pos])) ++pos;
    return pos;
}
// Byte offsets are shared with the rasterizer's glyph stops. Every editor
// keeps its own small undo stack. Only local changes participate in undo.
struct Editor {
    std::string draft;
    size_t caret=0,anchor=0;
    std::vector<int> stops;
    uint64_t revision=1,submitted=0;
    bool edited=false,overflow=false;
    size_t limit=2048;
    struct Snapshot {std::string value;size_t caret,anchor;};
    std::vector<Snapshot> undo,redo;
    void reset(const std::string& text={}) {
        draft=text;caret=anchor=text.size();
        stops.clear();undo.clear();redo.clear();edited=overflow=false;
    }
    void selectAll(){anchor=0;caret=draft.size();}
    void clamp() {
        auto fix=[&](size_t& i){
            i=std::min(i,draft.size());
            while(i && i<draft.size() && continuation(draft[i]))--i;
        };
        fix(caret);fix(anchor);
    }
    void remember(std::vector<Snapshot>& list) {
        if(list.size()==64)list.erase(list.begin());
        list.push_back({draft,caret,anchor});
    }
    void changed(){
        ++revision;edited=true;overflow=draft.size()>limit;stops.clear();
    }
    void history(bool forward) {
        auto& list=forward?redo:undo;
        if(list.empty())return;
        remember(forward?undo:redo);
        auto s=std::move(list.back());
        list.pop_back();draft=std::move(s.value);caret=s.caret;anchor=s.anchor;
        changed();
    }
    bool replace(const std::string& value,size_t start,size_t end) {
        if(draft.size()-(end-start)+value.size()>limit){overflow=true;return false;}
        if(start==end&&value.empty())return false;
        remember(undo);redo.clear();
        draft.replace(start,end-start,value);caret=anchor=start+value.size();
        changed();return true;
    }
    bool insert(std::string_view s,bool multiline=false){
        if(!cleanText(s))return false;
        clamp();
        return replace(normalize(s,multiline),std::min(caret,anchor),std::max(caret,anchor));
    }
    bool copy(int request,bool cut) {
        clamp();
        const auto a=std::min(caret,anchor),b=std::max(caret,anchor);
        if(a==b||!clipboard().deliver(request,draft.substr(a,b-a))){
            clipboard().decline(request);return false;
        }
        if(cut)replace({},a,b);
        return true;
    }
    size_t word(size_t pos,bool right) const {
        auto space=[&](size_t at){return draft[at]==' '||draft[at]=='\t'||draft[at]=='\n';};
        if(right) {
            while(pos<draft.size()&&!space(pos))pos=next(draft,pos);
            while(pos<draft.size()&&space(pos))pos=next(draft,pos);
        }else{
            while(pos&&space(pos-1))pos=previous(draft,pos);
            while(pos&&!space(pos-1))pos=previous(draft,pos);
        }
        return pos;
    }
    size_t lineStart(size_t pos) const {
        if(!pos)return 0;
        auto at=draft.rfind('\n',pos-1);return at==draft.npos?0:at+1;
    }
    size_t lineEnd(size_t pos) const {
        return std::min(draft.size(),draft.find('\n',pos));
    }
    // Linux evdev codes, Shift=1, Ctrl=2, Alt=4. Return false for a key
    // reserved by the owning shell (e.g. submit or focus navigation).
    bool key(int code,int mods,bool multiline=false) {
        clamp();
        bool shift=mods&1,ctrl=mods&2;
        size_t a=std::min(caret,anchor),b=std::max(caret,anchor);
        if(mods&4)return false;
        if(code>=71&&code<=83&&!keypad(code,shift,mods)){
            static constexpr int nav[]={102,103,104,74,105,76,106,78,107,108,109,110,111};
            code=nav[code-71];
        }
        if(ctrl&&code==30){selectAll();return true;}
        if(ctrl&&(code==44||code==21)){history(code==21||shift);return true;}
        if(code==105||code==106||code==102||code==107||
           (multiline&&(code==103||code==108))){
            if(code==102)caret=ctrl?0:lineStart(caret);
            if(code==107)caret=ctrl?draft.size():lineEnd(caret);
            if(code==105)caret=!shift&&a!=b?a:ctrl?word(caret,false):previous(draft,caret);
            if(code==106)caret=!shift&&a!=b?b:ctrl?word(caret,true):next(draft,caret);
            if(code==103||code==108){
                auto start=lineStart(caret),end=lineEnd(caret);
                size_t col=0;
                for(auto i=start;i<caret;i=next(draft,i))++col;
                auto dest=code==103?(start?lineStart(start-1):0):std::min(draft.size(),end+1);
                const auto bound=lineEnd(dest);
                while(col&&dest<bound){dest=next(draft,dest);--col;}
                caret=dest;
            }
            if(!shift)anchor=caret;
            return true;
        }
        if(code==14||code==111){
            if(a==b){
                if(code==14)a=ctrl?word(a,false):previous(draft,a);
                else b=ctrl?word(b,true):next(draft,b);
            }
            replace({},a,b);return true;
        }
        if(ctrl)return false;
        if((code==28||code==96)&&multiline&&shift){insert("\n",true);return true;}
        if(char c=printable(code,shift,mods)){replace(std::string(1,c),a,b);return true;}
        return false;
    }
};
} // namespace canvas::input
