#pragma once
#include "canvas_core.hpp"
#include "desktop_format.hpp"
#include <utility>

namespace canvas {
// Separate slots let native cards load without WebKit. Never checkpoint an
// empty board over a failed read or an unknown future desktop version.
class DesktopSlot {
    using Json=nlohmann::json;
    using string=std::string;
    string scope,last;
    bool writable=false;
public:
    explicit DesktopSlot(const char* name):scope(name){}
    Json open(){
        writable=false;
        last.clear();
        CoreClient core;
        while(last.size()<aios::desktop::limit){
            auto part=core.desktop("read "+scope+" "+std::to_string(last.size()));
            if(part=="empty"&&last.empty()){
                writable=true;
                return Json::array();
            }
            if(part.rfind("done ",0)==0){
                last.append(part,5);
                auto doc=aios::desktop::decode(last,scope=="web");
                if(doc.is_null())break;
                writable=true;
                return std::move(doc["items"]);
            }
            if(part.rfind("more ",0)!=0||part.size()!=aios::desktop::chunk+5)break;
            last.append(part,5);
        }
        std::fprintf(stderr,"DESKTOP %s unavailable\n",scope.c_str());
        return Json::array();
    }
    bool available()const{return writable;}
    bool save(Json items){
        if(!writable||(!items.size()&&last.empty()))return true;
        Json doc={{"v",1},{"items",std::move(items)}};
        auto bytes=doc.dump(-1,' ',true);
        if(bytes==last)return true;
        if(bytes.size()>aios::desktop::limit)return false;
        CoreClient core;
        for(size_t p=0;p<bytes.size();p+=aios::desktop::chunk){
            auto reply=core.desktop("write "+scope+" "+std::to_string(p)+" "+
                                    std::to_string(bytes.size())+" "+bytes.substr(p,aios::desktop::chunk));
            if(reply!=(p+aios::desktop::chunk<bytes.size()?"more":"saved"))return false;
        }
        last=std::move(bytes);
        return true;
    }
};
} // namespace canvas
