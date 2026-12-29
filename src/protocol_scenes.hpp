#pragma once
#include "protocol.hpp"
#include <array>
#include <utility>
#include <memory>

namespace cp { class Prefabs; }

namespace demo {
using cp::string;
using cp::Id;
struct Sample {
    string label;
    unsigned revision;
    std::array<int,3> ms;
    int total() const { return ms[0]+ms[1]+ms[2]; }
};
struct Selection {
    Id chart=0;
    unsigned version=0;
    string stage;
};
// Required data output, independent of the view's shape or layout.
enum class TimeDisplay { None, Live, Digital, Analog };
TimeDisplay requestedTimeDisplay(string question);
bool requestsClock(string question);
struct Workbench {
    cp::Runtime runtime;
    cp::Snapshot view;
    const Sample old{"旧版",4,{10,8,4}}, recent{"新版",7,{10,9,16}};
    int simulatedWait=6;
    Selection selected;
    std::vector<Id> aiRoots;
    std::vector<Id> adaptedRoots;
    std::shared_ptr<cp::Prefabs> prefabs;
    Id catalogRev=1;
    Id presentedRevision=0, presentedInteraction=0, interactionSerial=0;
    bool frameReady=false;
    double localValue(const string& key) const;
    bool localEvent(Id id,double value=0);
    int explorerIndex=0;
    bool quiet=false;
    bool dismissed=false;
    Id turn=1, next=1;
    string notice;
    explicit Workbench(cp::Box area={0,0,160,100},bool gridFrames=false);
    Sample forecast() const;
    string summary() const;
    string explanation() const;
    bool showClock();
    bool showExplorer(const string& title,const std::vector<std::pair<string,string>>& items);
    bool selectExplorer(int index);
    void restored();
    bool compare(bool explicitRequest);
    bool select(int stage);
    bool expand(bool open);
    bool close(const string& name);
    bool removeView(Id id);
    bool removeViews(const std::vector<Id>& ids,bool explicitSelection=false);
    bool clear();
    bool reset();
    bool move(Id id,int x,int y);
    bool pin(Id id);
    bool toggleQuiet();
    bool setWait(int ms);
    void cancel();
private:
    Id explorerId=0;
    bool submit(std::vector<cp::Op> ops,bool assist=false);
};
extern const std::array<string,3> stageNames;
extern const std::array<string,3> stageKeys;
} // namespace demo
