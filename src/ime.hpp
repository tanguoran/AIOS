#pragma once
#include "input_text.hpp"

#include <cstdio>
#ifndef _WIN32
#include <sys/mman.h>
#endif
#include <map>
#include <string_view>

namespace canvas::input {
enum class Language { English, Chinese, Japanese };

// The read-only index has sorted little-endian offsets into length-prefixed
// records. Querying an input prefix never walks the entire vocabulary.
class Dictionary {
    // Map the read-only guest file on demand. There is one copy in the
    // initramfs, with no second heap copy for every graphical session.
    const unsigned char* bytes=nullptr;
    size_t length=0, count=0;
#ifdef _WIN32
    std::vector<unsigned char> buffer; // Portable host assertions only.
#endif
    void clear(){
#ifndef _WIN32
        if(bytes)munmap(const_cast<unsigned char*>(bytes),length);
#endif
        bytes=nullptr;length=count=0;
    }
    static uint32_t u32(const unsigned char* p){
        return p[0] | (unsigned(p[1])<<8) | (unsigned(p[2])<<16) | (unsigned(p[3])<<24);
    }
    struct Record {std::string_view key,word;int cost=0;};
    Record record(size_t i)const {
        const auto start=12+count*4;
        size_t pos=start+u32(bytes+12+4*i);
        if(pos+4>length)return {};
        auto p=bytes+pos;
        if(pos+4+p[2]+p[3]>length)return {};
        const char* text=reinterpret_cast<const char*>(p+4);
        return {{text,p[2]},{text+p[2],p[3]},p[0]+p[1]*256};
    }
public:
    Dictionary()=default;
    Dictionary(const Dictionary&)=delete;
    Dictionary& operator=(const Dictionary&)=delete;
    ~Dictionary(){clear();}
    bool load(const char* path="/usr/share/aios/ime.bin"){
        clear();
        auto f=std::fopen(path,"rb");
        if(!f)return false;
        long size=std::fseek(f,0,SEEK_END)==0?std::ftell(f):-1;
        if(size>=12&&size<64*1024*1024){
            length=size_t(size);
#ifdef _WIN32
            buffer.resize(length);
            std::rewind(f);
            if(std::fread(buffer.data(),1,length,f)==length)bytes=buffer.data();
#else
            auto p=mmap(nullptr,length,PROT_READ,MAP_PRIVATE,fileno(f),0);
            if(p!=MAP_FAILED)bytes=static_cast<const unsigned char*>(p);
#endif
        }
        std::fclose(f);
        if(bytes&&std::string_view(reinterpret_cast<const char*>(bytes),8)=="AIOSIME1"){
            const auto n=u32(bytes+8);
            if(n&&n<=(length-12)/4){count=n;return true;}
        }
        clear();return false;
    }
    struct Match {std::string text;int cost;};
    void lookup(const std::string& reading,std::vector<Match>& result,unsigned limit)const {
        size_t a=0,b=count;
        while(a<b){
            size_t m=a+(b-a)/2;
            if(record(m).key<reading)a=m+1;else b=m;
        }
        for(size_t i=a;i<count&&result.size()<limit;++i){
            const auto r=record(i);
            if(r.key!=reading)break;
            if(!r.word.empty()&&aios::valid_text(r.word))result.push_back({std::string(r.word),r.cost});
        }
    }
};

inline std::string katakana(std::string_view kana){
    std::string out;
    for(size_t i=0;i<kana.size();){
        if(i+3<=kana.size()&&(unsigned char)kana[i]==0xe3){
            int c=((kana[i+1]&63)<<6)|(kana[i+2]&63);
            if(c>=0x41&&c<=0x96){
                c+=0x60;
                out+=char(0xe3);out+=char(0x80|(c>>6));out+=char(0x80|(c&63));
                i+=3;continue;
            }
        }
        out+=kana[i++];
    }
    return out;
}

inline std::string kana(const std::string& raw,bool final=false) {
    static const std::map<std::string,std::string> table=[]{
        std::map<std::string,std::string> m;
        auto row=[&](std::string stem,std::string letters){
            int i=0;
            for(char c:std::string("aiueo")){
                m[stem+c]=letters.substr(i,3);i+=3;
            }
        };
        row("","あいうえお");row("k","かきくけこ");row("g","がぎぐげご");
        row("s","さしすせそ");row("z","ざじずぜぞ");row("t","たちつてと");
        row("d","だぢづでど");row("n","なにぬねの");row("h","はひふへほ");
        row("b","ばびぶべぼ");row("p","ぱぴぷぺぽ");row("m","まみむめも");
        row("r","らりるれろ");row("x","ぁぃぅぇぉ");row("l","ぁぃぅぇぉ");
        row("y","やいゆえよ");row("w","わゐうゑを");
        auto join=[&](std::string prefix,std::string base,std::string suffix="ゃぃゅぇょ"){
            int i=0;
            for(char c:std::string("aiueo")){
                m[prefix+c]=base+suffix.substr(i,3);i+=3;
            }
        };
        for(char c:std::string("kgsztdnhbpmr")){
            join(std::string(1,c)+"y",m[std::string(1,c)+"i"]);
        }
        join("sh","し");join("ch","ち");join("cy","ち");join("j","じ");join("jy","じ");
        join("f","ふ","ぁぃぅぇぉ");join("v","ゔ","ぁぃぅぇぉ");join("ts","つ","ぁぃぅぇぉ");
        join("th","て");join("dh","で");join("wh","う","ぁぃぅぇぉ");
        join("tw","と","ぁぃぅぇぉ");join("dw","ど","ぁぃぅぇぉ");
        join("xy","");join("ly","");join("fy","ふ");join("vy","ゔ");
        m["shi"]="し";m["chi"]="ち";m["tsu"]="つ";m["fu"]="ふ";m["ji"]="じ";
        m["xtsu"]=m["ltsu"]=m["ltu"]=m["xtu"]="っ";m["vu"]="ゔ";
        m["wi"]="うぃ";m["we"]="うぇ";m["ye"]="いぇ";m["-"]="ー";
        return m;
    }();
    std::string result;
    for(size_t at=0;at<raw.size();){
        const char c=raw[at],d=at+1<raw.size()?raw[at+1]:0;
        if(c=='n'){
            if(d=='\''||(d=='n'&&(at+2==raw.size()||
                std::string_view("aiueoy").find(raw[at+2])==std::string_view::npos))){
                result+="ん";at+=2;continue;
            }
            if((!d&&final)||(d&&std::string_view("aiueoy").find(d)==std::string_view::npos)){
                result+="ん";++at;continue;
            }
        }
        if(((c==d&&c>='a'&&c<='z'&&std::string_view("aiueon").find(c)==std::string_view::npos)
            ||(c=='t'&&d=='c'&&at+2<raw.size()&&raw[at+2]=='h'))){
            result+="っ";++at;continue;
        }
        size_t n=std::min<size_t>(4,raw.size()-at);
        for(;n;--n){
            auto it=table.find(raw.substr(at,n));
            if(it!=table.end()){result+=it->second;at+=n;break;}
        }
        if(!n){if(c!='\'')result+=c;++at;}
    }
    return result;
}

struct Candidate {std::string text;size_t consume=0;};
struct Method {
    Language language=Language::English;
    std::string raw, preedit;
    std::vector<Candidate> choices;
    size_t selected=0;
    bool converting=false;
    static constexpr size_t pageSize=5;
    static constexpr size_t maxReading=64;
    bool active()const{return !raw.empty();}
    bool zh()const{return language==Language::Chinese;}
    std::string label() const {return zh()?"中":language==Language::Japanese?"あ":"EN";}
    void reset(){raw.clear();preedit.clear();choices.clear();selected=0;converting=false;}
    void cycle(){
        reset();language=language==Language::English?Language::Chinese:
                         zh()?Language::Japanese:Language::English;
    }
    size_t page()const{return selected/pageSize*pageSize;}
    void step(int amount){
        if(choices.empty())return;
        int end=int(choices.size());
        int dest=int(selected)+amount;
        if(amount==int(pageSize)||amount==-int(pageSize))
            dest=int(page())+amount;
        if(dest<0)dest=amount==-1?end-1:((end-1)/int(pageSize))*int(pageSize);
        selected=dest>=end?0:size_t(dest);
        converting=true;
    }
    void add(std::string text,size_t consume) {
        if(text.empty()||choices.size()>=128)return;
        for(auto& c:choices)if(c.text==text)return;
        choices.push_back({std::move(text),consume});
    }
    void refresh(const Dictionary& dictionary);
    std::string choose(size_t index,const Dictionary& dict) {
        if(index>=choices.size())return {};
        Candidate match=choices[index];
        raw.erase(0,match.consume);
        while(!raw.empty()&&raw.front()=='\'')raw.erase(0,1);
        refresh(dict);return match.text;
    }
    std::string commit(const Dictionary& dict,bool literal=false){
        if(!literal&&!choices.empty()&&(zh()||converting))return choose(selected,dict);
        std::string result=zh()?raw:kana(raw,true);
        reset();return result;
    }
    // Pure physical key -> composition step. No operation is executed here.
    // A consumed key owns its release. The caller binds 'out' to one focus.
    bool key(int code,int mods,const Dictionary& dict,std::string& out);
};

inline void Method::refresh(const Dictionary& dictionary){
    choices.clear();selected=0;converting=false;
    preedit=zh()?raw:kana(raw);
    if(raw.empty())return;
    const auto reading=zh()?raw:kana(raw,true);
    // Bounded shortest paths over reading boundaries, retaining alternatives
    // so a phrase can be corrected without retyping every syllable.
    using Match=Dictionary::Match;
    std::vector<std::vector<Match>> paths(reading.size()+1);
    std::vector<std::pair<size_t,std::vector<Match>>> prefixes;
    paths.back().push_back({{},0});
    const std::string prefix=zh()?"z":"j";
    for(size_t i=reading.size();i;){
        i=previous(reading,i);
        if(zh()&&reading[i]=='\''){paths[i]=paths[i+1];continue;}
        auto& options=paths[i];
        std::vector<Match> found;
        for(size_t j=i;j<reading.size();){
            j=next(reading,j);
            if(j-i>(zh()?32u:54u))break;
            if(paths[j].empty()&&i)continue;
            found.clear();
            dictionary.lookup(prefix+reading.substr(i,j-i),found,i?3:128);
            if(found.empty())continue;
            if(!i&&(zh()||j==reading.size()))prefixes.emplace_back(j,found);
            for(size_t k=0;k<std::min<size_t>(found.size(),4);++k){
                const auto& word=found[k];
                for(const auto& rest:paths[j])
                    options.push_back({word.text+rest.text,word.cost+rest.cost+(zh()?0:2600)});
            }
        }
        if(!zh()){
            auto end=next(reading,i);
            for(const auto& rest:paths[end])
                options.push_back({reading.substr(i,end-i)+rest.text,6500+rest.cost});
        }
        std::stable_sort(options.begin(),options.end(),[](const Match& a,const Match& b){return a.cost<b.cost;});
        if(options.size()>6)options.resize(6);
    }
    for(auto& m:paths.front())add(m.text,raw.size());
    if(zh()&&reading.size()>1&&reading.find('\'')==std::string::npos){
        std::vector<Match> initials;
        dictionary.lookup("a"+reading,initials,16);
        for(auto& m:initials)add(m.text,raw.size());
    }
    if(!zh()){
        add(reading,raw.size());
        add(katakana(reading),raw.size());
    }
    // Offer complete words first. Selecting a shorter Chinese prefix
    // consumes only that part and leaves the suffix available for conversion.
    for(auto it=prefixes.rbegin();it!=prefixes.rend();++it)
        for(auto& m:it->second)add(m.text,zh()?it->first:raw.size());
    if(choices.empty())add(raw,raw.size());
}

inline bool Method::key(int code,int mods,const Dictionary& dict,std::string& out) {
    out.clear();
    if(language==Language::English)return false;
    if(mods&(2|4)){
        if(code!=29&&code!=97&&code!=56&&code!=100)reset();
        return false;
    }
    if(code==42||code==54||code==29||code==97||code==56||code==100)return false;
    const char c=printable(code,mods&1,mods);
    if(active()){
        if(code==1){
            if(!zh()&&converting){converting=false;selected=0;}
            else reset();
            return true;
        }
        if(code==14){
            if(!zh()&&converting){converting=false;selected=0;}
            else{raw.pop_back();refresh(dict);}
            return true;
        }
        if(code==28||code==96){
            out=commit(dict,zh()&&(mods&1));return true;
        }
        if(code==57){
            if(zh())out=commit(dict);
            else if(!converting)converting=true;
            else step(mods&1?-1:1);
            return true;
        }
        if(code==105||code==103||code==106||code==108||code==15){
            step(code==105||code==103||(code==15&&(mods&1))?-1:1);return true;
        }
        if(code==104||code==109||c=='='||(c=='-'&&zh())||c=='['||c==']'){
            step(code==104||c=='-'||c=='['?-int(pageSize):int(pageSize));return true;
        }
        if(c>='1'&&c<='5'){out=choose(page()+size_t(c-'1'),dict);return true;}
        if(!zh()&&(code==64||code==65||code==68)){
            out=code==68?raw:code==65?katakana(kana(raw,true)):kana(raw,true);
            reset();return true;
        }
    }
    if((c>='a'&&c<='z')||(active()&&c=='\'')||(!zh()&&c=='-')){
        if(converting&&!zh())out=commit(dict);
        if(raw.size()<maxReading){raw+=c;refresh(dict);}
        return true;
    }
    const char* punctuation=nullptr;
    switch(c){
    case ',':punctuation=zh()?"，":"、";break;
    case '.':punctuation="。";break;
    case '!':punctuation="！";break;
    case '?':punctuation="？";break;
    case ':':punctuation="：";break;
    case ';':punctuation="；";break;
    case '(':punctuation="（";break;
    case ')':punctuation="）";break;
    case '[':punctuation=zh()?"【":"「";break;
    case ']':punctuation=zh()?"】":"」";break;
    case '<':if(zh())punctuation="《";break;
    case '>':if(zh())punctuation="》";break;
    default:break;
    }
    if(punctuation||(c&&active())){
        if(active())out=commit(dict);
        if(punctuation)out+=punctuation;else out+=c;
        return true;
    }
    if(active())reset();
    return false;
}

} // namespace canvas::input
