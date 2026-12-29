#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace cp {
using Id = uint64_t;
using std::string;
struct Box {
    int x=0, y=0, w=0, h=0;
    bool contains(int px,int py) const {return px>=x&&py>=y&&px<x+w&&py<y+h;}
};
Box project(Box vu, double pixelsPerVU); // shared-edge rounding
// Continuous graphic coordinates are relative to the VU layout rectangle.
struct Mark {
    string type,key,text,fill,stroke,align;
    double x=0,y=0,x2=0,y2=0,w=0,h=0,r=0,radius=0,width=.25,size=2,
           opacity=1,px=0,py=0,rotation=0;
};
struct Local {
    bool boolean=false;
    double initial=0, value=0;
};
// Coordinates relative to parent content. Fill=-1, Auto=0; only flow containers apply gap.
struct Node {
    string name; // local per-scene alias; stable handle id is allocated by runtime
    string type; // group, window, row, column, text, button, switch, slider, bars, rule
    Box box; // window is free layout; its title and controls are ordinary children
    string text, style, data, action;
    int pad=0, gap=0;
    bool visible=true;
    std::vector<Node> children;
    Id id=0; // zero on create
    Box bounds; // computed absolute VU
    bool pinned=false;
    string prefab; // resolved definition on the public instance boundary
    bool internal=false;
    std::vector<Mark> marks;
    std::map<string,Local> state;
    std::map<string,string> bindings;
    string eventTarget,eventMap;
    double minimum=0,maximum=100,step=1;
    // Local provenance. Live controls use the separate interaction epoch.
    Id generation=0, contentRevision=0;
    // Assigned once at creation. Typography cannot turn a body field
    // into a public window title in a later provider request.
    bool publicTitle=false;
    bool headingStyle() const {return style=="heading"||style=="headline"||style=="title";}
    bool isHeading() const {
        return publicTitle&&headingStyle()&&data.empty()&&!bindings.count("text");
    }
};
struct Shift {
    Id root=0;
    Box before, after;
};
struct Op {
    string kind; // create, patch, move, bind, unbind, remove, clear
    Id target=0; // create: parent, 0 means root
    Node node; // create: subtree; patch: selected fields; move: box.x/y; bind: data/action
    std::vector<string> fields; // patch subset: text/style/visible/x/y/w/h
    Id parent=0; // move: new parent, default root; moved node raised to end
};
struct Request {
    Id request=0, base=0, viewport=1, turn=1;
    string version="0.1", purpose, fallback;
    bool assist=false;
    std::vector<Op> ops;
    Id deadline=0; // monotonic ms, 0 means no deadline
};
struct Receipt {
    string status, error;
    Id revision=0;
    std::map<string,Id> created;
    int failedOp=-1;
    bool replay=false;
};
struct Catalog {
    string version="0.1";
    Box area{0,0,160,100};
    Id viewport=1;
    std::vector<string> types, ops, styles, data, actions;
    unsigned maxOps=64, maxDepth=16, maxNodes=512, maxBytes=65536;
    bool composition=false;
    bool gridFrames=false; // Living Canvas root windows only
};
struct Snapshot {
    Id revision=0, viewport=1;
    Node root; // root.id=0, ordered back to front
    const Node* find(const string& name) const;
    const Node* get(Id id) const;
};
// One runtime per local session/task/scene. Local policy methods are not model tools.
class Runtime {
public:
    explicit Runtime(Catalog allow);
    const Catalog& discover() const {return catalog_;}
    Snapshot inspect() const {return scene_;}
    Id revision() const {return scene_.revision;}
    Receipt apply(const Request& request, Id nowMs=0);
    // Local cold start only. Rebuild handles and validate independent roots
    // against the current catalog. Zero entries were not installed.
    std::vector<Id> restore(std::vector<Node> roots);
    // Trusted planner only. Neither shifts nor one-shot content grants
    // for manually placed roots are fields in the model's request.
    Receipt applyLayout(const Request& request,const std::vector<Shift>& shifts,
                        const std::vector<Id>& manualEdits={});
    // Local grant for an exact set of displayed whiteboard roots. Not a
    // request field. User-directed changes preserve pin and placement flags.
    Receipt applySelected(const Request&,const std::vector<Id>& selected);
    // Local, geometry-only operation for explicit desktop arrangement. The
    // caller supplies the positions of complete direct roots, never children.
    bool arrangeFrames(const std::vector<Shift>&);
    bool markManual(Id root);
    bool manual(Id root) const {return manual_.count(root)!=0;}
    void turn(Id current); // invalidate earlier turns
    void suppress(bool blocked) {suppressed_=blocked;} // deny assist batches
    void busy(Id captured) {busy_=captured;} // 0 releases
    bool captured() const {return busy_!=0;}
    bool suppressed() const {return suppressed_;}
    Id currentTurn() const {return turn_;}
    bool pin(Id topLevel, bool on); // local only
    bool resize(Box area);
    bool localEvent(Id target,double value); // trusted input only, no scene revision
private:
    Receipt commit(const Request&,const std::vector<Shift>&,Id,const std::vector<Id>*,
                   const std::vector<Id>* selected=nullptr);
    Catalog catalog_;
    Snapshot scene_;
    Id turn_=1, busy_=0, next_=1, high_=0;
    bool suppressed_=false;
    std::map<Id,std::pair<string,Receipt>> cache_;
    std::set<Id> manual_;
};
} // namespace cp
