#pragma once
#include "file_store.hpp"

namespace aios::files {
// The terminal's existing home is the live namespace. Only the file worker
// knows its mapping to catalog references. No pathname crosses Core IPC.
bool prepare_home(bool readonly);
int home_channel(bool readonly);
string native_stamp(int fd);
string native_read(int fd,const string& stamp,Number total,Number offset,Number length,string& bytes);

class Home {
    FileStore& store;
    sqlite3* db;
    int channel;
    uint64_t ticket=0;
    bool dirty=true;
    std::set<string> unreadable;
    // Before any visible rename, record enough to reverse it if the
    // catalog transaction fails. Scratch objects live outside the home.
    Json journal;
    string call(Json q,Json& reply,int* fd=nullptr);
    string path(const string& id) const;
    string identity(const string& id,string* stamp=nullptr,string* ext=nullptr) const;
    string bind(const string& id,const Json& info,const string& external={});
    string record(const Json& step);
    string move(const string& source,const string& target,const string& expected,
                const string& parent,const string& stamp,Json& after);
    string publish(const Node& n,const string& target,Json& after);
    string migrate();
    string reconcile(const Json& snapshot);
    string recover();
public:
    Home(FileStore& s,int fd);
    ~Home();
    string attach();
    string sync();
    bool blocked(const string& id) const {return unreadable.count(id)!=0;}
    string occupied(const string& folder,const string& name,bool& used);
    string check_purge(const string& id);
    string read(const Node& n,const string& version,FileStore::Stream& stream);
    string snapshot(const Node& n,bool preview,bool text,string& blob,Number& length);
    string before(const Json& action,Node& old,string& location);
    string after(const Json& action,const Node& old,const string& location,const Json& result);
    void begin(const string& operation);
    string finish(bool committed);
};
} // namespace aios::files
