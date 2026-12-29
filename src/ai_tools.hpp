#pragma once

#include "ai_limits.hpp"
#include "protocol_scenes.hpp"

#include <nlohmann/json.hpp>
#include <functional>
#include <set>
#include <string>

namespace ai {
using Json = nlohmann::json;

enum class Presentation { Automatic, PreferView, Clock, TextOnly, Compose };
// Trusted, per-turn inputs. A model can select a size hint, never grant access.
struct LayoutPolicy {
    bool direct=false, restrictEdits=false, shareGeometry=true, explicitGeometry=false;
    // Explicitly selected roots may be edited or positioned independently
    // of automatic reflow. The display owner resolves these on every frame.
    bool explicitViews=false;
    std::vector<cp::Id> selected;
    cp::Id anchor=0;
    std::string relation="independent";
    std::vector<cp::Id> movable, previewable, frozen, editable, removable;
    std::set<cp::Id> rendered;
    std::vector<cp::Box> exclusions;
    cp::Box floatingPanel{}; // avoid if possible, does not consume the workspace budget
};
struct LayoutRecord;
struct LayoutHistory {
    std::shared_ptr<LayoutRecord> preview, undo;
    std::vector<cp::Id> confirmedRoots, shiftedRoots;
    bool removed=false;
    cp::Id declinedTurn=0;
};
// Attached only by the native event loop. No display object crosses a worker boundary.
struct Assistance {
    bool precise=false, inspected=false;
    cp::Id focus=0, inputEpoch=0;
    unsigned corrections=0, created=0;
    std::function<std::string(cp::Node&,int pass,int maxOuterWidth)> measure;
    std::function<std::string(const cp::Runtime&,const std::vector<cp::Id>&,
                              const std::vector<cp::Id>&)> proof;
    std::function<bool()> active;
    LayoutPolicy layout;
    LayoutHistory* history=nullptr;
    std::vector<cp::Id> confirmedRoots, shiftedRoots;
    bool movedOnly=false, reflowed=false;
    bool remeasure=false, remeasured=false;
    cp::Id inspectedScene=0, inspectedViewport=0, inspectedAnchor=0, anchorContent=0;
};
Json layoutOptions(const demo::Workbench&,const Assistance&);
std::string layoutPreview(const LayoutHistory&);
void previewGeometry(const LayoutHistory&,std::vector<cp::Shift>&,std::vector<cp::Box>&);
std::string finishLayout(demo::Workbench&,LayoutHistory&,bool accept);
std::string undoLayout(demo::Workbench&,LayoutHistory&);
Json tools(Presentation mode=Presentation::Automatic,cp::Box area={0,0,160,100});
Json parseArguments(const std::string& bytes, size_t limit=maxToolArguments);
Json combineOperations(const Json& calls);
Presentation presentation(const demo::Workbench&, std::string question);
// Renderer and verification requirements for a validated model decision.
struct Intent {
    bool textOnly=false, review=false, precise=false, effect=false;
    demo::TimeDisplay time=demo::TimeDisplay::None;
};
std::string adaptivePrompt(const Intent&,cp::Box area={0,0,160,100});
std::string systemPrompt(Presentation mode=Presentation::Automatic,cp::Box area={0,0,160,100});

// Run only a complete tool call on the local event loop, after checking that
// the originating turn is still current and no trusted overlay owns input.
// Presentation is a local, turn-scoped preference, never a model argument.
Json execute(demo::Workbench& s, const std::string& name, const Json& args,
             const std::string& jst, Presentation mode=Presentation::Automatic,
             Assistance* assistance=nullptr);
} // namespace ai
