#pragma once

#include "canvas_questions.hpp"
#include "protocol_ui.hpp"
#include "inference.hpp"
#include "ai_tools.hpp"
#include "turn_recovery.hpp"
#include "context_engine.hpp"
#include "presentation_plan.hpp"
#include "agent_turn.hpp"
#include "native_provider.hpp"
#include "capability_registry.hpp"
#include "desktop_tools.hpp"
#include "contact_inputs.hpp"

#include <mutex>
#include <pthread.h>

namespace ai {

struct Boot {
    bool portable=false,network=false,compat=false,staged=false,canvas02=false,hostCursor=false,deepseek=false;
    std::string key;
    void load();
};

// Only the event loop touches UI state, executes tools or owns a terminal peer.
// One worker handles one HTTPS transaction. All communication is bounded.
class Conversation {
public:
    Conversation(demo::UI&,Boot&,IInferenceBackend&);
    ~Conversation();
    Conversation(const Conversation&)=delete;
    Conversation& operator=(const Conversation&)=delete;
    // Event loop only. The trusted injector retains and wipes its own input.
    bool loadDefaultKey(std::string_view key);
    bool acceptsLocalKey()const;
    bool readyForDeepSeek() const;
    static bool isQuestion(const std::string& line);
    // Use when the UI rejects a question before handing it to command().
    void discardPermission(){share=false;context.discard();}
    void point(cp::Id owner);
    void userClosed(cp::Id owner);
    cp::Id selectedView()const{return selection;}
    void surfaceChanged();
    bool previewAvailable() const {return bool(layouts.preview);}
    std::string preview() const {return layoutPreview(layouts);}
    void showPreview(){
        ui.layoutInfo=preview();
        previewGeometry(layouts,ui.previewMoves,ui.previewAdds);
    }
    std::string destination() const;
    std::string command(const std::string&,demo::Questions* terminal=nullptr);
    bool tick();
    void stop();

private:
    demo::UI& ui;
    Config cfg;
    IInferenceBackend& backend;
    const bool compat;
    const bool networkEnabled;
    const bool staged;
    bool direct=false,listing=false,plannedWrite=false;
    unsigned mcpCalls=0;
    CapabilityRegistry registry;
    Json latestProjection;
    Json frameOffer;
    // Tool execution is suspended, never repeated, while waiting for the
    // compositor to publish the resulting frame.
    struct WindowOperation {
        bool waiting=false,launcher=false;
        std::string action;
        cp::Box bounds{};
        std::uint64_t serial=0;
        Json receipt;
    } windowOp;
    struct ScopedOperation {
        bool waiting=false;
        unsigned styleSerial=0;
        long long styleUntil=0;
        desktop::Operation desktop;
        ContactInputs inputs;
        Json scope,receipt,webData,isolatedWrite;
        std::string tool,issues,attachRef;
        bool attaching()const{return !attachRef.empty();}
    } toolOp;
    struct SettingsOperation {
        uint64_t frame=0,generation=0;
        bool closing=false;
        Json receipt;
    } settingsOp;
    Json settingsTool(const std::string&,const Json&);
    bool settleSettings();
    const char* toolReceipt(Json);
#ifdef AIOS_WEB_CARDS
    const char* dispatchWeb(const Json&);
    bool settleWeb();
#endif
#ifdef AIOS_ORBIT
    std::string frameRef()const;
    Json requestWindow(const Json&);
    bool settleWindow();
#endif
    Intent canvasIntent;
    std::string navigationPrompt;
    bool discoverTools(const Json&);
    const char* boardBlocker();
    bool liveBoard(){return !boardBlocker();}
    Json runSystemTool(const std::string&,const Json&);
    Json runCanvasTool(const std::string&,Json);
    Json beginNavigation(const Json&);
    Json executeCanvas(const std::string&,Json);
    Request request;
    Result result;
    ContextEngine context;
    LayoutHistory layouts;
    ViewAliases aliases;
    PresentationPlan planning;
    cp::Id selection=0, attentionEpoch=0, startAttention=0, previousInput=0;
    std::string contextCommand(const std::string&,long long);
    std::string layoutCommand(const std::string&,long long);
    Json boardState();
    std::map<cp::Id,size_t> namedWindows,namedNodes;
    BoardDismissal dismissal;
    AgentTurn agent;
    void appendHistory();
    void startDecision();
    const char* acceptDecision();
    void buildKnowledge(const Json&,long long);
    void systemTools();
    bool dismissalVerified() const;
    Json dismissViews(const Json& arguments);
    bool boardReady(bool acceptingQuestion=false) const;
    bool beginQuestion(long long);
#ifdef AIOS_ORBIT
    Json browserWindow() const;
#endif
    cp::Id previewTask=0, approvedRoot=0;
    std::string previewQuestion;
    ResultVerification approved;
    bool settleApproval(long long);
    void planLayout();
    Json snapshot(bool full);
    bool prepareRequest(long long);
    void retireContext(long long);
    void dropPreview();
    std::string current,delta,provisional;
    std::string upload,saveName,saveData;
    size_t uploadSize=0;
    long long expires=0;
    cp::Id saveRevision=0;
    std::string canvasCommand(const std::string&);
    std::mutex lock;
    pthread_t worker{};
    bool workerRunning=false;
    long long awaitFrameUntil=0;
    std::atomic_bool done{false},cancel{false};
    bool probing=false,share=false,granted=false,wipeAfterJoin=false;
    // Identity only. Reacquire the attached provider before using it.
    canvas::native::Provider* layoutOffer=nullptr;
    canvas::native::Provider* canvasLayout() const;
    void projectLayout(Json&) const;
    bool layoutPresented() const;
    Json applyCanvasLayout(const std::string&);
#ifdef AIOS_ORBIT
    bool orbitPlan=false;
#endif
    Presentation mode=Presentation::Automatic;
    bool reviewPending=false,reviewed=false;
    Assistance assistance;
    cp::Id startRevision=0;
    unsigned rounds=0,calls=0,repetitions=0;
    TurnRecovery recovery;
    ResultVerification verification;
    std::string waitingForFrame;
    bool holdResponse=false,waitingNotice=false;
    std::string presentationOutcome()const{return verification.outcome;}
    void checkPresentation(long long now);
    bool presentationProgress(long long now);
    bool finishPresentation(const std::string& status);
    std::string lastDiagnostic;
    bool recover();
    bool localReceipt(const std::string& issue);
    std::string lastBatch;
    cp::Id turn=0;
    int peer=-1;
    long long deadline=0,update=0;
    void forget();
    bool sendPacket(const std::string&);
    void publish(std::string text);
    bool active();
    const char* interrupted() const;
    bool launch();
    void work();
    void finish(const std::string&);
    const char* dispatchCalls();
    bool review();
    bool recoverContent();
    bool canRevise();
};
} // namespace ai
