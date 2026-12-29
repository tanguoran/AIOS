#include "personal_store.hpp"
#include "desktop_format.hpp"
#include "folder_format.hpp"
#include <charconv>
#include "personal_data.hpp"
#include "system_settings.hpp"
#ifdef __linux__
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/stat.h>
#endif
#include "local_services.hpp"
#include "service_schema.hpp"
#include "service_records.hpp"
#include "store.hpp"
#include "text.hpp"
#include <nlohmann/json.hpp>
#include <sqlite3.h>
#include <algorithm>
#include <chrono>
#include <set>
#include <utility>

namespace aios {
namespace {
using std::string;
using Json=nlohmann::json;
using Millis=int64_t;
using personal::validField;
using personal::integer;
using personal::memoText;
constexpr size_t maxRequest=48*1024;
constexpr const char startSchema[]=R"SQL(
PRAGMA foreign_keys=ON;
PRAGMA synchronous=FULL;
PRAGMA trusted_schema=OFF;
BEGIN IMMEDIATE;
)SQL";
// v1 stored fields in declaration order, but never persisted that order
// explicitly. Capture it once, before any view can be edited or rebuilt.
constexpr const char migrateV1[]=R"SQL(
ALTER TABLE properties ADD COLUMN ordinal INTEGER NOT NULL DEFAULT 1 CHECK(ordinal>0);
UPDATE properties SET ordinal=rowid;
)SQL";
constexpr const char schema[]=R"SQL(
CREATE TABLE IF NOT EXISTS download_preferences(
 owner INTEGER PRIMARY KEY, revision INTEGER NOT NULL CHECK(revision>0),
 ask INTEGER NOT NULL CHECK(ask IN (0,1))
) STRICT;
CREATE TABLE IF NOT EXISTS folder_views(owner INTEGER PRIMARY KEY,content TEXT NOT NULL) STRICT;
CREATE TABLE IF NOT EXISTS folder_queries(
 owner INTEGER NOT NULL, slot INTEGER NOT NULL CHECK(slot BETWEEN 0 AND 7),
 needle TEXT NOT NULL, tag TEXT NOT NULL, PRIMARY KEY(owner,slot)
) STRICT;
CREATE TABLE IF NOT EXISTS answer_preferences(owner INTEGER PRIMARY KEY,content TEXT NOT NULL) STRICT;
CREATE TABLE IF NOT EXISTS dock_preferences(owner INTEGER PRIMARY KEY,content TEXT NOT NULL) STRICT;
CREATE TABLE IF NOT EXISTS desktop(
 owner INTEGER NOT NULL, scope TEXT NOT NULL CHECK(scope IN ('native','web')),
 content TEXT NOT NULL,
 PRIMARY KEY(owner,scope)
) STRICT;
CREATE TABLE IF NOT EXISTS objects(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, title TEXT NOT NULL,
 revision INTEGER NOT NULL CHECK(revision>0), touched INTEGER NOT NULL,
 PRIMARY KEY(owner,oid)
) STRICT;
CREATE TABLE IF NOT EXISTS properties(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, field TEXT NOT NULL,
 kind TEXT NOT NULL CHECK(kind IN ('memo','timer','check','counter')),
 body TEXT NOT NULL DEFAULT '', label TEXT NOT NULL DEFAULT '',
 checked INTEGER NOT NULL DEFAULT 0 CHECK(checked IN (0,1)),
 duration INTEGER NOT NULL DEFAULT 0 CHECK(duration BETWEEN 0 AND 86400),
 deadline_ms INTEGER, remaining_ms INTEGER NOT NULL DEFAULT 0,
 initial INTEGER NOT NULL DEFAULT 0, amount INTEGER NOT NULL DEFAULT 0,
 ordinal INTEGER NOT NULL DEFAULT 1 CHECK(ordinal>0),
 PRIMARY KEY(owner,oid,field),
 FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE,
 CHECK(kind='memo' OR body=''),
 CHECK(kind='check' OR (checked=0 AND label='')),
 CHECK((kind='timer' AND duration>0 AND remaining_ms BETWEEN 0 AND duration*1000)
    OR (kind!='timer' AND duration=0 AND remaining_ms=0 AND deadline_ms IS NULL)),
 CHECK(kind='counter' OR (initial=0 AND amount=0))
) STRICT;
CREATE UNIQUE INDEX IF NOT EXISTS property_position ON properties(owner,oid,ordinal);
CREATE TABLE IF NOT EXISTS views(
 owner INTEGER NOT NULL, oid TEXT NOT NULL, source TEXT NOT NULL,
 geometry TEXT NOT NULL, shown INTEGER NOT NULL CHECK(shown IN (0,1)),
 touched INTEGER NOT NULL,
 PRIMARY KEY(owner,oid),
 FOREIGN KEY(owner,oid) REFERENCES objects(owner,oid) ON DELETE CASCADE
) STRICT;
)SQL";

using personal::sql::Statement;
using personal::sql::Transaction;
using personal::sql::run;
Json parse(std::string_view line){
    if(line.empty()||line.size()>maxRequest||!valid_text(line))return nullptr;
    // Bound nesting before handing data to the JSON parser in the Core.
    unsigned depth=0;
    bool quoted=false,escape=false;
    for(char c:line){
        if(escape){escape=false;continue;}
        if(quoted&&c=='\\'){escape=true;continue;}
        if(c=='"'){quoted=!quoted;continue;}
        if(quoted)continue;
        if((c=='{'||c=='[')&&++depth>24)return nullptr;
        if(c=='}'||c==']'){if(!depth)return nullptr;--depth;}
    }
    if(depth||quoted)return nullptr;
    return Json::parse(line,nullptr,false);
}
string field(const Json& data,const char* name){
    auto it=data.find(name);
    return it!=data.end()&&it->is_string()?it->get<string>():string{};
}
bool keyOk(const string& key){
    return key.size()==24&&key.find_first_not_of("0123456789abcdef")==key.npos;
}
Millis revision(sqlite3* db,uid_t uid,const string& key){
    Statement q(db,"SELECT revision FROM objects WHERE owner=?1 AND oid=?2");
    const auto rc=q.object(uid,key).step();
    return rc==SQLITE_ROW?q.num(0):rc==SQLITE_DONE?0:-1;
}
bool expected(const Json& op,Millis rev){
    return op.contains("rev")&&integer(op.at("rev"),0,INT64_MAX)&&op.at("rev")==rev;
}
bool bump(sqlite3* db,uid_t uid,const string& key,Millis now){
    Statement update(db,"UPDATE objects SET revision=revision+1,touched=?3 WHERE owner=?1 AND oid=?2");
    return update.object(uid,key).put(3,now).done()&&sqlite3_changes(db)==1;
}
// A running timer is a deadline, not a stream of updates. Reads never
// write to disk. Pausing freezes the exact remainder, even across reboot.
Millis left(Statement& q,int deadline,int remainder,Millis now){
    // A wall clock correction backwards must not grow a timer past its
    // configured duration or make a subsequent pause violate the schema.
    return std::clamp<Millis>(q.isNull(deadline)?q.num(remainder):q.num(deadline)-now,
                              0,q.num(deadline-1)*1000);
}
Json snapshot(sqlite3* db,uid_t uid,const string& key,Millis now,bool publicOnly=false,bool inspect=false){
    const auto rev=revision(db,uid,key);
    if(rev<=0)return nullptr;
    Json out={{"rev",rev},{"checks",Json::object()},{"timers",Json::object()},
              {"memos",Json::object()},{"counters",Json::object()}};
    if(publicOnly||inspect)out["check_order"]=Json::array();
    if(!publicOnly)out["labels"]=Json::object();
    Statement q(db,"SELECT field,kind,body,checked,duration,deadline_ms,remaining_ms,amount,label "
                   "FROM properties WHERE owner=?1 AND oid=?2 ORDER BY ordinal");
    q.object(uid,key);
    int rc;
    while((rc=q.step())==SQLITE_ROW){
        const auto id=q.text(0),kind=q.text(1);
        if(kind=="timer"){
            const auto ms=left(q,5,6,now);
            out["timers"][id]={{"seconds",q.num(4)},{"remaining",(ms+999)/1000},
                {"state",!ms?"elapsed":q.isNull(5)?"paused":"running"}};
        }else if(kind=="memo"){
            if(publicOnly)out["memos"][id]=true;
            else out["memos"][id]=q.text(2);
        }else if(kind=="check"){
            out["checks"][id]=bool(q.num(3));
            if(publicOnly||inspect)out["check_order"].push_back(id);
            if(!publicOnly)out["labels"][id]=q.text(8);
        }
        else if(kind=="counter")out["counters"][id]=q.num(7);
    }
    if(rc!=SQLITE_DONE||!personal::sql::projectRecords(db,uid,key,now,publicOnly,out))return nullptr;
    return out;
}
// Reserve space for a full 12 KiB view, checkbox IDs and transport fields.
// Reject an oversized projection inside the transaction, before a successful
// change could make the object impossible to reopen. Count JSON escaping too.
bool fitsProjection(const Json& state){
    return state.is_object()&&state.dump().size()<=44*1024;
}
bool validGeometry(const Json& g){
    if(!g.is_array()||g.size()!=5||!g[4].is_boolean())return false;
    for(int i=0;i<4;++i)if(!integer(g[i],i<2?0:1,4096))return false;
    return true;
}
// Generate identity in the same transaction that inserts the record. Only
// a verified migration may carry a previously allocated key into a new row.
string allocate(sqlite3* db){
    Statement generated(db,"SELECT lower(hex(randomblob(12)))");
    return generated.step()==SQLITE_ROW?generated.text(0):string{};
}
string addFields(sqlite3* db,uid_t uid,const string& key,const Json& data,Millis now,int* badField=nullptr,
                 const string& defaultLabel={}){
    personal::Definition fields;
    if(auto issue=personal::decode(data,fields,badField);!issue.empty())return issue;
    // When the entire new object is one appointment, its name is a useful
    // initial label. Respect an explicit empty label. Never derive an
    // existing field's value from a later change to its view or title.
    if(fields.size()==1&&!defaultLabel.empty()&&!data.front().at("value").contains("label"))
        if(auto* schedule=std::get_if<personal::Schedule>(&fields.front().value))schedule->label=defaultLabel;
    for(const auto& f:fields){
        if(badField)*badField=int(&f-fields.data());
        Statement old(db,"SELECT 1 FROM field_index WHERE owner=?1 AND oid=?2 AND field=?3");
        int exists=old.object(uid,key).put(3,f.id).step();
        if(exists==SQLITE_ROW)return "duplicate_field";
        if(exists!=SQLITE_DONE)return "storage";
        const string kind=f.kind();
        if(kind!="memo"&&kind!="check"&&kind!="timer"&&kind!="counter"){
            auto issue=personal::sql::insertRecord(db,uid,key,f,now);
            if(!issue.empty())return issue;
            continue;
        }
        string body,label;
        Millis duration=0,value=0,checked=0;
        if(auto p=std::get_if<personal::Memo>(&f.value))body=p->body;
        if(auto p=std::get_if<personal::Timer>(&f.value))duration=p->seconds;
        if(auto p=std::get_if<personal::Counter>(&f.value))value=p->initial;
        if(auto p=std::get_if<personal::Check>(&f.value)){label=p->label;checked=p->checked;}
        Statement insert(db,"INSERT INTO properties(owner,oid,field,kind,body,label,checked,duration,"
            "deadline_ms,initial,amount,ordinal) VALUES(?1,?2,?3,?4,?5,?6,?7,?8,CASE WHEN ?8>0 THEN ?9 END,?10,?10,"
            "(SELECT coalesce(max(ordinal),0)+1 FROM properties WHERE owner=?1 AND oid=?2))");
        const int rc=insert.object(uid,key).put(3,f.id).put(4,string(f.kind())).put(5,body).put(6,label).put(7,checked)
                .put(8,duration).put(9,now+duration*1000).put(10,value).step();
        if(rc==SQLITE_CONSTRAINT_PRIMARYKEY)return "duplicate_field";
        if(rc!=SQLITE_DONE)return "storage";
        if(duration&&!personal::sql::setPending(db,uid,key,f.id,kind,now+duration*1000,now))return "storage";
    }
    if(badField)*badField=-1;
    Statement stats(db,"SELECT count(*),sum(kind='memo') FROM field_index WHERE owner=?1 AND oid=?2");
    if(stats.object(uid,key).step()!=SQLITE_ROW)return "storage";
    if(stats.num(0)>Millis(personal::maxFields)||stats.num(1)>Millis(personal::maxMemos))return "invalid_field_limit";
    return fitsProjection(snapshot(db,uid,key,now))?string{}:"object_limit";
}
string createRecord(sqlite3* db,uid_t uid,const string& key,const Json& op,Millis now,int* badField=nullptr){
    const auto title=field(op,"title");
    if(title.empty()||title.size()>96||!valid_text(title))return "invalid_title";
    if(!op.contains("data"))return "invalid_data";
    Statement create(db,"INSERT INTO objects(owner,oid,title,revision,touched) VALUES(?1,?2,?3,1,?4)");
    if(!create.object(uid,key).put(3,title).put(4,now).done())return "storage";
    return addFields(db,uid,key,op.at("data"),now,badField,title);
}
// Views may select a subset of existing fields or change their presentation.
// The binding payload is just [kind,id]. It cannot assign business values.
string installView(sqlite3* db,uid_t uid,const Json& op,const string& key,Millis now,Store* legacy,int* badField){
    const auto rev=revision(db,uid,key);
    if(rev<0)return "storage";
    if(!expected(op,rev))return "stale_object";
    if(field(op,"op")=="hide"){
        if(op.size()!=3||!rev)return "invalid_view";
        Statement hide(db,"UPDATE views SET shown=0,touched=?3 WHERE owner=?1 AND oid=?2");
        return hide.object(uid,key).put(3,now).done()&&sqlite3_changes(db)==1?"":"not_found";
    }
    if(!op.contains("bindings")||!op.at("bindings").is_array()||
       op.at("bindings").size()>personal::maxFields)return "invalid_bindings";
    if(!op.contains("source")||!op.at("source").is_object()||
       !op.contains("geometry")||!validGeometry(op.at("geometry")))return "invalid_view";
    if(op.contains("fields")||op.contains("initial"))return "invalid_data";
    if(!rev){
        if(op.contains("key")){
            // The legacy path is local to this guest and one way. Neither
            // an arbitrary renderer nor a model can supply a storage key.
            uint64_t version=0;
            string saved;
            if(!legacy||!op.contains("legacy")||op.at("legacy")!=true||
               !legacy->get(uid,key,saved,version).empty())return "stale_object";
            auto old=parse(saved);
            if(!old.contains("document")||old.at("document")!=op.at("source")||
               !old.contains("checked")||!old.at("checked").is_array())return "invalid_legacy";
            if(!op.contains("data")||!op.at("data").is_array())return "invalid_data";
            for(const auto& d:op.at("data"))if(field(d,"kind")=="check"){
                const auto& checked=old.at("checked");
                const auto found=std::find(checked.begin(),checked.end(),field(d,"id"));
                if(!d.contains("checked")||d.at("checked")!=(found!=checked.end()))return "invalid_legacy";
            }
        }else if(op.contains("legacy"))return "invalid_legacy";
        auto error=createRecord(db,uid,key,op,now,badField);
        if(!error.empty())return error;
    }else if(op.contains("data")||op.contains("legacy"))return "invalid_data";
    std::set<string> seen;
    for(const auto& binding:op.at("bindings")){
        if(!binding.is_array()||binding.size()!=2||!binding[0].is_string()||!binding[1].is_string())
            return "invalid_bindings";
        const auto id=binding[1].get<string>();
        if(!validField(id)||!seen.insert(id).second)return "invalid_bindings";
        Statement old(db,"SELECT kind FROM field_index WHERE owner=?1 AND oid=?2 AND field=?3");
        auto rc=old.object(uid,key).put(3,id).step();
        if(rc==SQLITE_DONE)return "invalid_binding_field";
        if(rc!=SQLITE_ROW)return "storage";
        if(old.text(0)!=binding[0])return "invalid_binding_type";
    }
    if(!rev&&seen.size()!=op.at("data").size())return "invalid_bindings";
    const auto source=op.at("source").dump();
    if(source.size()>12*1024)return "document_limit";
    Statement view(db,"INSERT INTO views(owner,oid,source,geometry,shown,touched) VALUES(?1,?2,?3,?4,1,?5) "
        "ON CONFLICT(owner,oid) DO UPDATE SET source=excluded.source,geometry=excluded.geometry,shown=1,touched=excluded.touched");
    return view.object(uid,key).put(3,source).put(4,op.at("geometry").dump()).put(5,now).done()?"":"storage";
}
string act(sqlite3* db,uid_t uid,const Json& op,Millis now){
    const auto key=field(op,"key"),id=field(op,"field"),action=field(op,"action");
    if(!keyOk(key)||!validField(id))return "invalid_target";
    if(!expected(op,revision(db,uid,key)))return "stale_object";
    if(!personal::only(op,{"op","key","field","action","rev","value"}))return "invalid_arguments";
    if(action=="notice.dismiss"||action=="notice.snooze"){
        if(!op.contains("value"))return "invalid_notice";
        auto issue=personal::sql::noticeAction(db,uid,key,id,action,op.at("value"),now);
        if(!issue.empty())return issue;
        return bump(db,uid,key,now)?"":"storage";
    }
    Statement item(db,"SELECT kind,body,duration,deadline_ms,remaining_ms,initial,amount "
                      "FROM properties WHERE owner=?1 AND oid=?2 AND field=?3");
    if(item.object(uid,key).put(3,id).step()!=SQLITE_ROW){
        Statement other(db,"SELECT kind FROM field_index WHERE owner=?1 AND oid=?2 AND field=?3");
        if(other.object(uid,key).put(3,id).step()!=SQLITE_ROW)return "not_found";
        auto issue=personal::sql::editRecord(db,uid,key,id,other.text(0),action,op,now);
        if(!issue.empty())return issue;
        return bump(db,uid,key,now)?"":"storage";
    }
    const auto kind=item.text(0);
    const auto value=op.find("value");
    const bool supplied=value!=op.end();
    if(kind=="memo"&&(action=="memo.set"||action=="memo.append")){
        if(!supplied||!memoText(*value))return "invalid_memo";
        auto body=action=="memo.append"?item.text(1):string{};
        body+=value->get_ref<const string&>();
        if(body.size()>personal::memoBytes)return "invalid_memo";
        Statement write(db,"UPDATE properties SET body=?4 WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!write.object(uid,key).put(3,id).put(4,body).done())return "storage";
    }else if(kind=="check"&&action=="check.set"){
        if(!supplied||!value->is_boolean())return "invalid_value";
        Statement write(db,"UPDATE properties SET checked=?4 WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!write.object(uid,key).put(3,id).put(4,value->get<bool>()).done())return "storage";
    }else if(kind=="check"&&action=="check.rename"){
        if(!supplied||!personal::labelText(*value))return "invalid_label";
        const auto& label=value->get_ref<const string&>();
        Statement write(db,"UPDATE properties SET label=?4 WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!write.object(uid,key).put(3,id).put(4,label).done())return "storage";
    }else if(kind=="timer"){
        auto duration=item.num(2),ms=left(item,3,4,now);
        bool running=!item.isNull(3)&&ms;
        if(action=="timer.set"){
            if(!supplied||!integer(*value,1,personal::maxSeconds))return "invalid_seconds";
            duration=value->get<Millis>();ms=duration*1000;running=true;
        }else if(supplied)return "invalid_value";
        else if(action=="timer.reset"){ms=duration*1000;running=false;}
        else if(action=="timer.pause")running=false;
        else if(action=="timer.start"||action=="timer.toggle"){
            running=action=="timer.start"||!running;
            if(!ms)ms=duration*1000;
        }else return "invalid_action";
        Statement write(db,"UPDATE properties SET duration=?4,deadline_ms=CASE WHEN ?5 THEN ?6 END,"
            "remaining_ms=?7 WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!write.object(uid,key).put(3,id).put(4,duration).put(5,running).put(6,now+ms).put(7,ms).done())
            return "storage";
        if(!personal::sql::clearDue(db,uid,key,id)||
           !personal::sql::setPending(db,uid,key,id,kind,running?now+ms:-1,now))return "storage";
    }else if(kind=="counter"&&!supplied){
        auto amount=item.num(6);
        if(action=="counter.increment")++amount;
        else if(action=="counter.decrement")--amount;
        else if(action=="counter.reset")amount=item.num(5);
        else return "invalid_action";
        Statement write(db,"UPDATE properties SET amount=?4 WHERE owner=?1 AND oid=?2 AND field=?3");
        if(!write.object(uid,key).put(3,id).put(4,std::clamp<Millis>(amount,-personal::countLimit,personal::countLimit)).done())
            return "storage";
    }else return "invalid_action";
    return bump(db,uid,key,now)?"":"storage";
}
string failure(const string& code){return Json{{"ok",false},{"error",code}}.dump();}
constexpr const char* success=R"({"ok":true})";
} // namespace

PersonalStore::PersonalStore(const string& directory,Store* legacy):legacy_(legacy),directory_(directory){
    if(directory.empty())return;
    // Parent directory has already passed Store's ownership & mode checks.
    const auto file=directory+"/personal.sqlite3";
    if(sqlite3_open_v2(file.c_str(),&db_,SQLITE_OPEN_READWRITE|SQLITE_OPEN_CREATE|SQLITE_OPEN_NOFOLLOW,nullptr)==SQLITE_OK){
        sqlite3_extended_result_codes(db_,1);
        sqlite3_db_config(db_,SQLITE_DBCONFIG_DEFENSIVE,1,nullptr);
        sqlite3_busy_timeout(db_,100);
        int version=-1;
        {Statement q(db_,"PRAGMA user_version");if(q.step()==SQLITE_ROW)version=int(q.num(0));}
        if(version>=0&&version<=5&&run(db_,startSchema)&&
           (version!=1||run(db_,migrateV1))&&run(db_,schema)&&
           (version>=5||run(db_,"DROP VIEW IF EXISTS field_index;"))&&run(db_,personal::sql::services)&&
           (version>=3||run(db_,personal::sql::importTimers))&&
           (version>=4||run(db_,personal::sql::removeTitleInset))&&run(db_,"PRAGMA user_version=5;COMMIT;"))return;
    }
    sqlite3_close(db_);db_=nullptr;
}
PersonalStore::~PersonalStore(){shutdown();}

void PersonalStore::shutdown(){
    desktopWrite_={};
    staging_=false;
    batch_.clear();
    challenge_.clear();
    sqlite3_close(std::exchange(db_,nullptr));
}

bool PersonalStore::tick(Millis now,bool force){
    activity_.sample();
    if(!db_)return false;
    if(now<0)now=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if(started_<0)started_=now;
    if(!force&&lastPoll_>=0&&now>=lastPoll_&&now-lastPoll_<500)return true;
    if(!personal::sql::collectDue(db_,now,started_))return false;
    lastPoll_=now;
    return true;
}
namespace {
// Observe the guest's interfaces. Never enumerate host networks, perform
// connectivity checks or expose names, addresses, SSIDs or credentials.
void probeNetwork(settings::Snapshot& out){
#ifdef __linux__
    ifaddrs* list=nullptr;
    if(getifaddrs(&list)!=0)return;
    out.probe=true;
    for(auto* i=list;i;i=i->ifa_next){
        if(!i->ifa_name||(i->ifa_flags&IFF_LOOPBACK))continue;
        const auto base=string("/sys/class/net/")+i->ifa_name;
        struct stat st{};
        if(stat((base+"/wireless").c_str(),&st)==0||stat((base+"/phy80211").c_str(),&st)==0)
            out.values[settings::Wireless]=true;
        if(!i->ifa_addr||!(i->ifa_flags&IFF_UP)||!(i->ifa_flags&IFF_RUNNING))continue;
        if(i->ifa_addr->sa_family==AF_INET)
            out.values[settings::Network]=true;
        else if(i->ifa_addr->sa_family==AF_INET6){
            const auto* addr=reinterpret_cast<sockaddr_in6*>(i->ifa_addr);
            if(!IN6_IS_ADDR_LINKLOCAL(&addr->sin6_addr))out.values[settings::Network]=true;
        }
    }
    freeifaddrs(list);
#else
    (void)out;
#endif
}
}
// A folder checkpoint is a single small message. Keep approved search terms
// in a separate, local-only table. Its slot references are valid only inside
// this generation, so replace both sets atomically, also on last-view close.
static string folderDesktop(sqlite3* db,uid_t uid,bool write,std::string_view request){
    using namespace personal::sql;
    if(!write){
        Statement get(db,"SELECT content FROM folder_views WHERE owner=?");
        auto rc=get.put(1,uid).step();
        if(rc==SQLITE_DONE)return "empty";
        if(rc!=SQLITE_ROW)return "unavailable";
        auto data=get.text(0);
        if(data.size()>desktop::folderLimit)return "invalid";
        auto doc=desktop::decode(data,false);
        if(doc.is_null()||doc.at("items").size()>8)return "invalid";
        int i=0;
        for(auto& row:doc["items"]){
            if(!row.is_object()||!row.contains("query")||!row.at("query").is_number_integer()||
               row.at("query")!=i)return "invalid";
            Statement text(db,"SELECT needle,tag FROM folder_queries WHERE owner=? AND slot=?");
            if(text.put(1,uid).put(2,i++).step()!=SQLITE_ROW)return "invalid";
            row["query"]=Json::array({text.text(0),text.text(1)});
        }
        if(!desktop::foldersValid(doc))return "invalid";
        auto bytes=doc.dump(-1,' ',true);
        return bytes.size()>desktop::folderLimit?"invalid":"done "+bytes;
    }
    auto doc=desktop::decode(request,false);
    if(!desktop::foldersValid(doc))return "invalid";
    Transaction tx(db);
    Statement clear(db,"DELETE FROM folder_queries WHERE owner=?");
    if(!tx.active||!clear.put(1,uid).done())return "unavailable";
    int i=0;
    for(auto& row:doc["items"]){
        const auto& query=row.at("query");
        Statement put(db,"INSERT INTO folder_queries(owner,slot,needle,tag) VALUES(?,?,?,?)");
        if(!put.put(1,uid).put(2,i).put(3,query[0].get<string>()).put(4,query[1].get<string>()).done())
            return "unavailable";
        row["query"]=i++;
    }
    Statement save(db,"INSERT INTO folder_views(owner,content) VALUES(?,?) "
                      "ON CONFLICT(owner) DO UPDATE SET content=excluded.content");
    return save.put(1,uid).put(2,doc.dump()).done()&&tx.finish()?"saved":"unavailable";
}

// One compositor owns the desktop slots. Stage only in memory, never expose a
// partial generation or leave a SQL transaction open across IPC requests.
string PersonalStore::desktop(uid_t uid,std::string_view request){
    if(!db_||request.size()>maxRequest)return "unavailable";
    auto word=[&](){
        auto n=request.find(' ');
        auto token=request.substr(0,n);
        request.remove_prefix(n==request.npos?request.size():n+1);
        return token;
    };
    auto number=[&](size_t& out){
        auto token=word();
        if(token.empty()||token.size()>8)return false;
        auto end=token.data()+token.size();
        auto r=std::from_chars(token.data(),end,out);
        return r.ec==std::errc{}&&r.ptr==end&&out<=desktop::limit;
    };
    auto op=word();
    string scope(word());
    size_t offset=0,total=0;
    if(!number(offset))return "invalid";
    if(scope=="folders"){
        if(offset)return "invalid";
        if(op=="read"&&request.empty())return folderDesktop(db_,uid,false,{});
        if(op!="write"||!number(total)||total!=request.size()||total>desktop::folderLimit)return "invalid";
        return folderDesktop(db_,uid,true,request);
    }
    if(scope=="dock"||scope=="answer"){
        if(offset)return "invalid";
        const bool answer=scope=="answer";
        const auto valid=answer?desktop::answerValid:desktop::dockValid;
        if(op=="read"&&request.empty()){
            Statement q(db_,answer?"SELECT content FROM answer_preferences WHERE owner=?1":
                                   "SELECT content FROM dock_preferences WHERE owner=?1");
            auto state=q.put(1,uid).step();
            if(state==SQLITE_DONE)return "empty";
            if(state!=SQLITE_ROW)return "unavailable";
            auto bytes=q.text(0);
            if(bytes.size()>512||!valid(desktop::decode(bytes,false)))return "invalid";
            return "done "+bytes;
        }
        if(op!="write"||!number(total)||total>512||total!=request.size())return "invalid";
        const auto doc=desktop::decode(request,false);
        if(!valid(doc))return "invalid";
        // Persist only validated fields, never unexamined input bytes.
        // In particular a duplicate JSON key cannot hide an earlier value.
        Statement q(db_,answer?
                        "INSERT INTO answer_preferences(owner,content) VALUES(?1,?2) "
                        "ON CONFLICT(owner) DO UPDATE SET content=excluded.content":
                        "INSERT INTO dock_preferences(owner,content) VALUES(?1,?2) "
                        "ON CONFLICT(owner) DO UPDATE SET content=excluded.content");
        return q.put(1,uid).put(2,doc.dump()).done()?"saved":"unavailable";
    }
    if(scope!="web"&&scope!="native")return "invalid";
    if(op=="read"){
        if(!request.empty())return "invalid";
        Statement q(db_,"SELECT length(CAST(content AS BLOB)),substr(CAST(content AS BLOB),?3,?4) "
                        "FROM desktop WHERE owner=?1 AND scope=?2");
        auto status=q.object(uid,scope).put(3,offset+1).put(4,desktop::chunk).step();
        if(status==SQLITE_DONE&&!offset)return "empty";
        if(status!=SQLITE_ROW||q.num(0)<=0||q.num(0)>int64_t(desktop::limit)||
           offset>=size_t(q.num(0)))return "unavailable";
        string page=q.text(1);
        if(page.find_first_of("\r\n")!=string::npos)return "unavailable";
        return (offset+page.size()<size_t(q.num(0))?"more ":"done ")+page;
    }
    if(op!="write"||!number(total)||offset>=total||
       request.size()!=std::min(desktop::chunk,total-offset))return "invalid";
    auto& upload=desktopWrite_;
    if(!offset)upload={uid,total,scope,{}};
    if(upload.owner!=uid||upload.scope!=scope||upload.total!=total||
       upload.bytes.size()!=offset)return "stale";
    upload.bytes.append(request);
    if(upload.bytes.size()<total)return "more";
    auto bytes=std::move(upload.bytes);
    upload={};
    if(desktop::decode(bytes,scope=="web").is_null())return "invalid";
    Statement put(db_,"INSERT INTO desktop(owner,scope,content) VALUES(?1,?2,?3) "
                      "ON CONFLICT(owner,scope) DO UPDATE SET content=excluded.content");
    return put.object(uid,scope).put(3,bytes).done()?"saved":"unavailable";
}

string PersonalStore::preferences(uid_t uid,std::string_view request){
    const auto args=parse(request);
    const auto op=field(args,"op");
    // App-local setting. No history, destination, site or file name is persisted.
    if(op=="downloads_get"||op=="downloads_set"){
        if(!db_)return failure("storage");
        const bool write=op=="downloads_set";
        if(!args.is_object()||args.size()!=(write?3u:1u)||
           (write&&(!args.contains("ask")||!args.at("ask").is_boolean()||
                    !args.contains("rev")||!integer(args.at("rev"),0,INT64_MAX-1))))
            return failure("invalid_arguments");
        int64_t revision=0;
        bool ask=false;
        {
            Statement read(db_,"SELECT revision,ask FROM download_preferences WHERE owner=?");
            int rc=read.put(1,uid).step();
            if(rc==SQLITE_ROW){revision=read.num(0);ask=read.num(1);}
            else if(rc!=SQLITE_DONE)return failure("storage");
        }
        if(write){
            if(!expected(args,revision))return failure("stale");
            ask=args.at("ask").get<bool>();
            Statement put(db_,revision?
                "UPDATE download_preferences SET revision=?2+1,ask=?3 WHERE owner=?1 AND revision=?2":
                "INSERT OR IGNORE INTO download_preferences(owner,revision,ask) VALUES(?1,?2+1,?3)");
            if(!put.put(1,uid).put(2,revision).put(3,ask).done())return failure("storage");
            if(sqlite3_changes(db_)!=1)return failure("stale");
            ++revision;
        }
        return Json{{"ok",true},{"rev",revision},{"ask",ask}}.dump();
    }
    if(op!="get"&&op!="set")return failure("invalid_operation");
    const auto id=settings::identify(field(args,"key"));
    const bool write=op=="set";
    if(write){
        if(args.size()!=4||id==settings::Count||!settings::catalog[id].editable||
           !args.contains("value")||!args.at("value").is_boolean()||
           !args.contains("rev")||!integer(args.at("rev"),0,INT64_MAX-1))return failure("invalid_arguments");
    }else if(args.size()!=1)return failure("invalid_arguments");
    if(!db_)return failure("storage");
    settings::Snapshot out;
    auto& v=out.values;
    {
        Statement get(db_,"SELECT revision,dark,grid,reduced,coalesce(web_search,1),coalesce(read_aloud,1) "
                          "FROM preferences LEFT JOIN assistant_preferences USING(owner) WHERE owner=?1");
        const int rc=get.put(1,uid).step();
        if(rc==SQLITE_ROW){
            out.revision=get.num(0);
            v[settings::Dark]=get.num(1);
            v[settings::Grid]=get.num(2);
            v[settings::Reduce]=get.num(3);
            v[settings::Search]=get.num(4);
            v[settings::ReadAloud]=get.num(5);
        }else if(rc!=SQLITE_DONE)return failure("storage");
    }
    if(write){
        if(!expected(args,out.revision))return failure("stale");
        const bool value=args.at("value").get<bool>();
        if(value!=v[id]){
            v[id]=value;
            Transaction tx(db_);
            if(!tx.active)return failure("storage");
            Statement put(db_,out.revision?
                "UPDATE preferences SET revision=?2+1,dark=?3,grid=?4,reduced=?5 WHERE owner=?1 AND revision=?2":
                "INSERT OR IGNORE INTO preferences(owner,revision,dark,grid,reduced) VALUES(?1,?2+1,?3,?4,?5)");
            if(!put.put(1,uid).put(2,out.revision).put(3,v[settings::Dark]).put(4,v[settings::Grid])
               .put(5,v[settings::Reduce]).done())return failure("storage");
            if(sqlite3_changes(db_)!=1)return failure("stale");
            Statement ai(db_,"INSERT INTO assistant_preferences(owner,web_search,read_aloud) VALUES(?1,?2,?3) "
                             "ON CONFLICT(owner) DO UPDATE SET web_search=excluded.web_search,read_aloud=excluded.read_aloud");
            if(!ai.put(1,uid).put(2,v[settings::Search]).put(3,v[settings::ReadAloud]).done()||!tx.finish())
                return failure("storage");
            ++out.revision;
        }
    }
    probeNetwork(out);
    Json answer={{"ok",true},{"rev",out.revision},{"network_probe",out.probe}};
    for(int i=0;i<settings::Count;++i)answer[settings::catalog[i].key]=v[i];
    return answer.dump();
}
string PersonalStore::call(uid_t uid,std::string_view request,Millis now){
    const auto args=parse(request);
    if(!args.is_object())return failure("invalid");
    if(now<0)now=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const auto op=field(args,"op");
    if(op=="clock")return personal::clockQuery(args,now).dump();
    if(op=="calculate")return personal::math::calculate(args).dump();
    if(op=="device"){
        if(args.size()!=1)return failure("invalid_arguments");
        activity_.sample();
        auto info=personal::deviceSample(directory_);
        if(activity_.window&&info.value("ok",false)){
            info["cpu_percent"]=activity_.percent;
            info["sample_ms"]=activity_.window;
        }
        return info.dump();
    }
    if(!db_)return failure("storage");
    if(op=="agenda"||op=="notifications"||op=="inbox"){
        if(!tick(now,true))return failure("storage");
        if(op=="notifications")return args.size()==1?personal::sql::notifications(db_,uid,now,started_).dump():
            failure("invalid_arguments");
        if(op=="inbox"){
            if(!args.contains("offset")||!integer(args.at("offset"),0,1000000))
                return failure("invalid_offset");
            // Inbox views are private to the local desktop. Use the same
            // occurrence expansion as system_agenda, including all-day rules.
            const auto& home=*civil::zone(civil::home);
            const auto offset=args.at("offset").get<int>();
            Json list;
            if(args.contains("day")){
                const bool month=args.contains("month")&&args.at("month")==true;
                if(args.size()!=(month?5:4)||!args.at("day").is_string()||!args.contains("shift")||
                   !integer(args.at("shift"),-12,12))return failure("invalid_query");
                auto date=personal::sql::dayFloor(civil::local(home,now/1000));
                const auto& day=args.at("day").get_ref<const string&>();
                if(day!="today"&&!civil::parse(day,true,date))return failure("invalid_date");
                const int shift=args.at("shift").get<int>();
                if(month){
                    if(offset||(std::abs(shift)>1&&std::abs(shift)!=12))return failure("invalid_query");
                    auto p=civil::parts(date);
                    int m=p.year*12+p.month-1+shift;
                    if(m<1971*12||m>=2100*12)return failure("invalid_date");
                    date=civil::date(m/12,m%12+1,1);
                    return personal::sql::agenda(db_,uid,{{"op","agenda"},{"date",civil::iso(date,true)},
                        {"mode","month"}},now,started_).dump();
                }
                if(std::abs(shift)>1)return failure("invalid_query");
                date+=shift*civil::day;
                if(date<civil::date(1971,1,1)||date>=civil::date(2100,1,1))return failure("invalid_date");
                list=personal::sql::agenda(db_,uid,{{"op","agenda"},{"date",civil::iso(date,true)},
                    {"offset",offset},{"limit",5}},now,started_);
            }else{
                if(args.size()!=2)return failure("invalid_query");
                list=personal::sql::dueList(db_,uid,now,started_,home,offset,5);
            }
            if(list.value("ok",false))for(auto& item:list.at("items")){
                Statement label(db_,"SELECT label FROM schedules WHERE owner=?1 AND oid=?2 AND field=?3");
                if(label.object(uid,field(item,"key")).put(3,field(item,"field")).step()==SQLITE_ROW)
                    item["label"]=label.text(0);
            }
            return list.dump();
        }
        return personal::sql::agenda(db_,uid,args,now,started_).dump();
    }
    if(started_<0)started_=now;
    auto key=field(args,"key");
    if(op=="begin"){
        batch_.clear();owner_=uid;staging_=true;
        return success;
    }
    if(op=="discard"){
        if(!staging_||owner_!=uid)return failure("invalid_batch");
        staging_=false;batch_.clear();
        return success;
    }
    if(op=="stage"||op=="hide"){
        if(!staging_||owner_!=uid||batch_.size()>=10||
           ((args.contains("key")||op=="hide")&&!keyOk(key)))return failure("invalid_batch");
        batch_.emplace_back(request);
        return success;
    }
    if(op=="finish"){
        if(!staging_||owner_!=uid||batch_.empty())return failure("invalid_batch");
        staging_=false;
        auto records=std::exchange(batch_,{});
        Transaction tx(db_);
        if(!tx.active)return failure("storage");
        std::set<string> seen;
        Json keys=Json::array();
        for(size_t i=0;i<records.size();++i){
            auto record=parse(records[i]);
            key=record.contains("key")?field(record,"key"):allocate(db_);
            if(!keyOk(key))return failure("storage");
            if(!seen.insert(key).second)return failure("duplicate_target");
            int badField=-1;
            auto issue=installView(db_,uid,record,key,now,legacy_,&badField);
            if(!issue.empty()){
                Json refusal={{"ok",false},{"error",issue},{"index",i}};
                if(badField>=0)refusal["field_index"]=badField;
                return refusal.dump();
            }
            keys.push_back(key);
        }
        if(!tx.finish())return failure("storage");
        return Json{{"ok",true},{"keys",std::move(keys)}}.dump();
    }
    if(op=="recent"){
        Statement last(db_,"SELECT oid FROM views WHERE owner=?1 AND shown=0 ORDER BY touched DESC,oid LIMIT 1");
        const int rc=last.put(1,uid).step();
        if(rc==SQLITE_DONE)return success;
        if(rc!=SQLITE_ROW)return failure("storage");
        return Json{{"ok",true},{"key",last.text(0)}}.dump();
    }
    if(op=="list"||op=="resume"||op=="search"){
        Json items=Json::array();
        const bool local=op=="search";
        const auto kind=field(args,"kind"),term=field(args,"query");
        if(!personal::only(args,{"op","kind","offset","query"})||
           !personal::strings(args,{"kind","query"})||term.size()>96||
           (op=="resume"&&args.contains("query")))return failure("invalid_filter");
        if(!kind.empty()&&!personal::knownKind(kind))return failure("invalid_kind");
        Millis offset=0;
        if(args.contains("offset")){
            if(!integer(args.at("offset"),0,1000000))return failure("invalid_offset");
            offset=args.at("offset").get<Millis>();
        }
        // The model can filter titles only. Searching private fields is a
        // separate local desktop operation. Treat %, _ and quotes literally.
        const int page=local?5:32;
        Statement q(db_,"SELECT o.oid,o.title,o.revision,v.shown FROM objects o LEFT JOIN views v "
            "ON o.owner=v.owner AND o.oid=v.oid WHERE o.owner=?1 AND (?2=0 OR v.shown=1) "
            "AND (?3='' OR EXISTS(SELECT 1 FROM field_index p WHERE p.owner=o.owner AND p.oid=o.oid AND p.kind=?3)) "
            "AND (?5='' OR instr(lower(o.title),lower(?5)) OR (?6 AND ("
            " EXISTS(SELECT 1 FROM properties p WHERE p.owner=o.owner AND p.oid=o.oid AND"
            " (instr(lower(p.body),lower(?5)) OR instr(lower(p.label),lower(?5)))) OR"
            " EXISTS(SELECT 1 FROM entries e WHERE e.owner=o.owner AND e.oid=o.oid AND"
            " (instr(lower(e.body),lower(?5)) OR instr(e.entry_day,?5))) OR"
            " EXISTS(SELECT 1 FROM schedules s WHERE s.owner=o.owner AND s.oid=o.oid AND"
            " (instr(lower(s.label),lower(?5)) OR instr(s.start_text,?5))) OR"
            " EXISTS(SELECT 1 FROM contacts c WHERE c.owner=o.owner AND c.oid=o.oid AND"
            " (instr(lower(c.name),lower(?5)) OR instr(lower(c.phone),lower(?5)) OR"
            " instr(lower(c.organization),lower(?5)) OR instr(lower(c.address),lower(?5)) OR"
            " instr(lower(c.email),lower(?5)) OR instr(c.birthday,?5)))"
            "))) ORDER BY max(o.touched,coalesce(v.touched,0)) DESC,o.oid LIMIT ?7 OFFSET ?4");
        q.put(1,uid).put(2,op=="resume").put(3,kind).put(4,offset).put(5,term).put(6,local).put(7,page+1);
        int rc;
        while((rc=q.step())==SQLITE_ROW&&int(items.size())<page){
            items.push_back({{"key",q.text(0)},{"title",q.text(1)},{"rev",q.num(2)},
                             {"view",!q.isNull(3)},{"open",bool(q.num(3))}});
            if(local){
                Statement kinds(db_,"SELECT kind,count(*) FROM field_index WHERE owner=?1 AND oid=?2 GROUP BY kind");
                kinds.object(uid,q.text(0));
                int step;
                while((step=kinds.step())==SQLITE_ROW)items.back()["kinds"][kinds.text(0)]=kinds.num(1);
                if(step!=SQLITE_DONE)return failure("storage");
            }
        }
        if(rc!=SQLITE_ROW&&rc!=SQLITE_DONE)return failure("storage");
        return Json{{"ok",true},{"items",items},{"more",rc==SQLITE_ROW}}.dump();
    }
    if(op!="create"&&!keyOk(key))return failure("invalid_object");
    if(op=="create"||op=="add"||op=="action"){
        Transaction tx(db_);
        if(!tx.active)return failure("storage");
        string issue;
        int badField=-1;
        if(op=="create"){
            if(args.size()!=3||!args.contains("title")||!args.contains("data"))return failure("invalid_data");
            key=allocate(db_);
            if(!keyOk(key))return failure("storage");
            issue=createRecord(db_,uid,key,args,now,&badField);
        }else if(op=="add"){
            if(args.size()!=4||!args.contains("data"))return failure("invalid_data");
            const auto rev=revision(db_,uid,key);
            if(rev<=0||!expected(args,rev))return failure("stale_object");
            issue=addFields(db_,uid,key,args.at("data"),now,&badField);
            if(issue.empty()&&!bump(db_,uid,key,now))return failure("storage");
        }else issue=act(db_,uid,args,now);
        if(!issue.empty()&&badField>=0)
            return Json{{"ok",false},{"error",issue},{"field_index",badField}}.dump();
        if(!issue.empty())return failure(issue);
        auto state=snapshot(db_,uid,key,now);
        if(!state.is_object())return failure("storage");
        if(!fitsProjection(state))return failure("object_limit");
        if(!tx.finish())return failure("storage");
        return Json{{"ok",true},{"key",key},{"state",std::move(state)}}.dump();
    }
    const auto rev=revision(db_,uid,key);
    if(rev<=0)return failure(rev?"storage":"not_found");
    if(op=="drawing.page"){
        if(!personal::only(args,{"op","key","field","rev","from"})||!validField(field(args,"field"))||
           !args.contains("from")||!integer(args.at("from"),0,INT32_MAX))return failure("invalid_arguments");
        if(!expected(args,rev))return failure("stale_object");
        return personal::sql::drawingPage(db_,uid,key,field(args,"field"),args.at("from").get<int>()).dump();
    }
    if(op=="geometry"||op=="close"){
        if(op=="close"){
            Statement close(db_,"UPDATE views SET shown=0,touched=?3 WHERE owner=?1 AND oid=?2");
            if(!close.object(uid,key).put(3,now).done()||sqlite3_changes(db_)!=1)return failure("storage");
        }else{
            if(!args.contains("geometry")||!validGeometry(args.at("geometry")))return failure("invalid_view");
            Statement update(db_,"UPDATE views SET geometry=?3 WHERE owner=?1 AND oid=?2");
            if(!update.object(uid,key).put(3,args.at("geometry").dump()).done()||sqlite3_changes(db_)!=1)
                return failure("storage");
        }
        return success;
    }
    if(op=="request_delete"){
        if(!expected(args,rev))return failure("stale_object");
        Statement nonce(db_,"SELECT lower(hex(randomblob(16)))");
        if(nonce.step()!=SQLITE_ROW)return failure("storage");
        challenge_=nonce.text(0);deleteKey_=key;deleteOwner_=uid;
        deleteRevision_=rev;expires_=now+60000;
        return Json{{"ok",true},{"challenge",challenge_}}.dump();
    }
    if(op=="cancel_delete"||op=="confirm_delete"){
        if(challenge_.empty()||uid!=deleteOwner_||key!=deleteKey_||field(args,"challenge")!=challenge_)
            return failure("denied");
        challenge_.clear();
        if(op=="cancel_delete")return success;
        if(now>=expires_||rev!=deleteRevision_)return failure("stale_object");
        // Until a confirmed deletion legacy P1 snapshots are left intact.
        // Retire that copy first, or a later reopen could re-import it.
        if(legacy_&&!legacy_->retireWidget(uid,key))return failure("storage");
        Statement del(db_,"DELETE FROM objects WHERE owner=?1 AND oid=?2 AND revision=?3");
        if(!del.object(uid,key).put(3,rev).done()||sqlite3_changes(db_)!=1)return failure("storage");
        return success;
    }
    if(op!="read"&&op!="summary"&&op!="load"&&op!="inspect")return failure("invalid");
    auto state=snapshot(db_,uid,key,now,op=="summary",op=="inspect");
    if(!state.is_object())return failure("storage");
    Json out={{"ok",true},{"state",state}};
    if(op=="summary"){
        Statement q(db_,"SELECT title FROM objects WHERE owner=?1 AND oid=?2");
        if(q.object(uid,key).step()!=SQLITE_ROW)return failure("storage");
        out["title"]=q.text(0);
    }
    if(op=="load"){
        Statement q(db_,"SELECT source,geometry FROM views WHERE owner=?1 AND oid=?2");
        if(q.object(uid,key).step()!=SQLITE_ROW)return failure("no_view");
        auto doc=parse(q.text(0)),geometry=parse(q.text(1));
        if(!doc.is_object()||!validGeometry(geometry))return failure("corrupt");
        out["source"]=std::move(doc);out["geometry"]=std::move(geometry);
    }
    auto reply=out.dump();
    return reply.size()<64*1024-16?reply:failure("limit");
}
} // namespace aios
