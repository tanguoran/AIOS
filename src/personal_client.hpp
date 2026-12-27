#pragma once
#include "agenda_reference.hpp"
#include <nlohmann/json.hpp>
#include <cstdint>
#include <map>
#include <string>

namespace demo { struct UI; }
namespace aios {
// Optional presentation adapter. A system object can have no open view
// or even no installed renderer. The application never owns the database.
struct PersonalViews {
    using Json=nlohmann::json;
    virtual bool objectPortReady()const=0;
    virtual bool lookupView(uint64_t turn,const std::string& target,std::string& key)const=0;
    virtual void describeView(uint64_t turn,const std::string& key,Json& row)const=0;
    virtual std::string restore(demo::UI&,const std::string& key,bool resuming=false)=0;
    virtual bool project(const std::string& key,const Json& state,bool& published)=0;
    virtual void forgetView(const std::string& key)=0;
protected:
    ~PersonalViews()=default;
};

// One per authenticated desktop session. Only short-lived aliases cross
// the model boundary. Owners, keys and confirmation tickets remain local.
class PersonalClient {
    using Json=nlohmann::json;
    using string=std::string;
public:
    struct ObjectRef {
        string key;
        int64_t revision=0;
    };
    static Json service(const Json&);
    // Only the trusted session calls changePreference on a completed gesture.
    static bool readPreferences(demo::UI&);
    static bool changePreference(demo::UI&,const string& key);
    void attach(PersonalViews& target){views=&target;}
    bool available()const{return deleteTicket.empty()&&(!views||views->objectPortReady());}
    bool hasViews()const{return views!=nullptr;}
    bool hasRecentDay(uint64_t turn)const{return available()&&calendar.available(turn);}
    void forgetDay(){calendar={};}
    void recordDates(uint64_t turn,const string& key,const Json& state,const Json& data);
    bool offeredRecords(uint64_t turn)const{return turn&&turn==objectTurn&&!objects.empty();}
    bool pending()const{return !deleteTicket.empty();}
    bool presented()const{return deletePresented;}
    void revoke(demo::UI&);
    const ObjectRef* resolve(uint64_t turn,const string& alias)const;
    Json listObjects(uint64_t turn,const Json& args,const string& secret);
    Json query(uint64_t turn,const string& name,const Json& args,const string& secret);
    Json objectAction(demo::UI&,uint64_t turn,const Json& args);
    bool tick(demo::UI&);
    bool pollInbox(demo::UI&,int64_t now);
    void inbox(demo::UI&,const string& action);
    void library(demo::UI&,const string& action);
    void confirmDeletion(demo::UI&,bool);
    string control(demo::UI&,const string& command);
private:
    PersonalViews* views=nullptr;
    std::map<string,ObjectRef> objects;
    ObjectRef lastChanged;
    personal::AgendaReference calendar;
    uint64_t objectTurn=0;
    string remember(uint64_t turn,const string& key,int64_t revision);
    string deleteKey,deleteTitle,deleteTicket,deleteContents;
    bool deletePresented=false;
    Json tickets=Json::array();
    Json records=Json::array();
    int64_t polled=-1,flashUntil=0;
    string requestDeletion(const ObjectRef&);
};
} // namespace aios
