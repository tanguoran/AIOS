#pragma once
#include "folder_view.hpp"
#include <condition_variable>
#include <mutex>
#include <pthread.h>

namespace demo::folder {
// No UI pointers cross the queue. Only a committed display owner can start
// a write. A queued read for the same card can be replaced while typing.
enum class Work {List,Probe,NewFolder,NewFile,Rename,Favorite,Tag};
struct Job {
    Work work=Work::List;
    cp::Id card=0,ticket=0;
    Location at;
    string root,cursor,target,value;
    string pageFirst,pageLast;
    bool pagingBack=false;
    vector<string> expanded;
    vector<Entry> expectedPath; // optional identity/name snapshot for an explicit destination
    int64_t revision=0,since=0;
    bool tree=false,toggle=false,showHidden=false;
    bool downloads=false; // start a directory picker at the user's Downloads, if present
    int limit=pageSize;
    bool mutation()const{return work!=Work::List&&work!=Work::Probe;}
};
struct Result {
    Job job;
    string root,dir,error,previous,next,changed;
    int64_t seq=0,offset=0;
    vector<Entry> path,rows;
    vector<Branch> branches;
    bool readOnly=false,missingDownloads=false,home=false;
    int64_t freeBytes=0;
};
class Jobs {
    pthread_t thread{};
    bool started=false,stop=false,running=false;
    std::mutex lock;
    std::condition_variable wake;
    vector<Job> pending;
    vector<Result> replies;
    void run();
public:
    ~Jobs();
    bool submit(Job job);
    void forget(cp::Id id);
    vector<Result> take();
    bool busy();
};
} // namespace demo::folder
