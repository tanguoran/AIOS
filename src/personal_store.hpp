#pragma once
#include "activity.hpp"
#include <cstdint>
#include <string>
#include <string_view>
#include <sys/types.h>
#include <vector>

struct sqlite3;

namespace aios {
class Store;
// L4 owns the only database handle. The serialized Core event loop calls
// this service only for the authenticated display runtime, never a WebView.
class PersonalStore {
    sqlite3* db_=nullptr;
    Store* legacy_;
    std::string directory_;
    personal::Activity activity_;
    int64_t started_=-1,lastPoll_=-1;
    std::vector<std::string> batch_;
    uid_t owner_=0;
    bool staging_=false;
    struct DesktopWrite {
        uid_t owner=0;
        size_t total=0;
        std::string scope,bytes;
    } desktopWrite_;
    std::string challenge_,deleteKey_;
    uid_t deleteOwner_=0;
    int64_t deleteRevision_=0,expires_=0;
public:
    explicit PersonalStore(const std::string& directory,Store* legacy=nullptr);
    ~PersonalStore();
    PersonalStore(const PersonalStore&)=delete;
    PersonalStore& operator=(const PersonalStore&)=delete;
    void shutdown();
    // Also called by the event loop when no clients or views are connected.
    bool tick(int64_t nowMs=-1,bool force=false);
    // Only unit tests inject a time. IPC never accepts a caller-supplied clock.
    std::string desktop(uid_t owner,std::string_view request);
    std::string preferences(uid_t owner,std::string_view request);
    std::string call(uid_t owner,std::string_view request,int64_t nowMs=-1);
};
} // namespace aios
