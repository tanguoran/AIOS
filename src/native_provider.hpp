#pragma once
#include "protocol.hpp"
#include <map>
#include <nlohmann/json.hpp>

namespace canvas::native {
// Lifetimes are controlled by the compositor. Registration confers no
// permission: discover, freeze and authorize again at the time of use.
struct Provider {
    virtual ~Provider()=default;
    virtual std::string name() const=0;
    virtual std::string role() const=0;
    virtual bool discover() const=0;
    virtual bool available() const=0;
    virtual bool prefabOnly() const=0;
    // Discovery must not consume a grant, create a session or perform I/O on a page.
    virtual nlohmann::json mcpTools() const{return nlohmann::json::array();}
    virtual std::string mcpLayoutGuide() const{return {};}
    virtual nlohmann::json mcpCall(const std::string&,const nlohmann::json&){
        return {{"status","rejected"},{"error","unknown_tool"}};
    }
    virtual std::string parameters() const=0;
    virtual std::string contract()=0;
    virtual std::string apply(const std::string&,nlohmann::json& diagnostic)=0;
    virtual bool presented() const=0;
    virtual std::map<std::string,bool> visibility() const=0;
    virtual std::string arrangement() const=0;
    virtual std::string order() const=0;
    virtual std::string scene() const=0;
    virtual cp::Box viewport() const=0;
    virtual bool retryable(const std::string&) const=0;
};
inline Provider*& activeProvider(){
    static Provider* target=nullptr;
    return target;
}
inline Provider* provider(){return activeProvider();}
class Attachment {
    Provider* owner=nullptr;
public:
    Attachment()=default;
    Attachment(const Attachment&)=delete;
    Attachment& operator=(const Attachment&)=delete;
    bool attach(Provider& next){
        if(activeProvider()||owner)return false;
        activeProvider()=owner=&next;
        return true;
    }
    ~Attachment(){if(activeProvider()==owner)activeProvider()=nullptr;}
};
} // namespace canvas::native
