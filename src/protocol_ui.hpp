#pragma once
#include "protocol_scenes.hpp"
#include "raster.hpp"
#include "result_verification.hpp"
#include "library.hpp"
#include "folder_view.hpp"
#include "ime.hpp"
#include "window_manager.hpp"
#include "answer_card.hpp"
#include "system_settings.hpp"
#include <chrono>
namespace canvas { class BoardMotion; namespace arrange {class Service;} }
namespace aios { class PersonalClient; }

#ifdef AIOS_ORBIT
namespace orbit { class Host; }
namespace canvas::wm {class LinuxHost;}
namespace demo::downloads {struct View;}
#endif
#ifdef AIOS_WEB_CARDS
namespace orbit { class CardsHost; }
#endif

namespace demo {
namespace opening {struct View;}
using canvas::Rect;
using canvas::RGB;
enum class Panel { None, Credential, Confirm, Settings, Help, Power, Reminder, Context, Layout, ObjectDelete, Inbox, Library, Downloads, File };
struct InboxRow {
    string title,when,kind;
    bool canFinish=false,done=false,canReopen=false;
};
struct InboxMonth {
    struct Day {string date;int events,pending,alarms;};
    string first,today;
    int weekday=1;
    std::vector<Day> days;
    bool visible()const{return !days.empty();}
};
struct Alarm {
    bool enabled=false, ready=false;
    int minute=420;
    unsigned rev=0;
};
struct Hit {
    Rect rect;
    string action;
    Id owner=0;
    Id target=0, revision=0; // local controls only
    int radius=0;
    Rect cardBounds{};
    int cardRadius=0;
    canvas::wm::Key window{};
    bool contains(int x,int y) const;
    bool overlaps(Rect other) const;
};
struct UI : canvas::Raster {
    explicit UI(int width,int height,bool gridFrames=true);
    cp::Box answerPreview() const;
#ifdef AIOS_WEB_CARDS
    orbit::CardsHost* cardsHost=nullptr;
#endif
    aios::PersonalClient* personal=nullptr;
    // Only display metadata crosses from the trusted session into rendering.
    struct Credential {
        enum Mode { Create, Unlock, Active, Forget, Broken, Unavailable };
        Mode mode=Create;
        bool available=false,busy=false;
        int field=0;
        int length[3]{};
        string error;
    } credential;
    struct Preferences {
        aios::settings::Snapshot state;
        std::vector<aios::settings::Item> rows;
        cp::Box box{},origin{};
        bool full=false,dragging=false;
        uint64_t generation=0;
        bool visible()const{return !rows.empty();}
        bool dark()const{return state.values[aios::settings::Dark];}
    } prefs;
    void openPreferences(std::vector<aios::settings::Item> rows={},bool full=true);
    void closePreferences();
    void dragPreferences(int dx,int dy);
    void applyPreferences(const aios::settings::Snapshot& value);
    string objectDeleteTitle,objectDeleteContents;
    Library library;
    folder::Board folders;
    opening::View* fileView=nullptr;
    void paintFile();
    void previewFolder(folder::Card&,cp::Box origin,int dx,int dy,bool resize);
    void showRecord(int index,const string& text);
    std::vector<InboxRow> inbox;
    InboxMonth month;
    int inboxOffset=0,dueCount=0;
    bool inboxMore=false,arrival=false;
    string inboxStatus,inboxDay,inboxWeekday;
#ifdef AIOS_ORBIT
    canvas::wm::LinuxHost* linuxHost=nullptr;
    orbit::Host* appHost=nullptr; // Live UI only. Trial renderers have no connection.
    downloads::View* downloadsView=nullptr;
    void paintDownloads();
    std::vector<cp::Box> externalAreas() const;
#endif
    Workbench model;
    canvas::wm::Windows windows;
    canvas::arrange::Service* organizer=nullptr;
    bool arrangementUndo=false,auxiliaryUndo=false,arrangementResize=true;
    canvas::wm::Dock dock;
    // Reading is keyboard focus. Visibility is independent so a persistent
    // card never takes input away from the editor or another application.
    bool cloud=false,connected=false,enabled=false,working=false,typing=false,reading=false;
    bool localReceipt=false,offlineCanvas=false;
    bool expandAnswer=false;
    string answer,modelName,answerNotice;
    string speechText,heard,mediaStatus;
    bool transcribing=false,listening=false,speaking=false;
    int micLevel=0;
    string attachmentName;
    bool preparingAttachment=false,cleaningUpload=false,cleanupWarning=false;
    AnswerCard transcript;
    void clearAnswer(){answer.clear();}
    void clearConversation(){
        transcript.clear();
        speechText.clear();heard.clear();mediaStatus.clear();attachmentName.clear();
        expandAnswer=reading=localReceipt=false;
        answer.clear();answerNotice.clear();
        if(focus.rfind("answer/",0)==0)focus.clear();
    }
    void answerStatus(const string& text){
        answer=text;answerNotice.clear();localReceipt=true;
        transcript.status(text);
    }
    void readAnswers(){
        transcript.show(model.runtime.discover().area);
        windows.raise(transcript.key());
        typing=false;reading=true;
        focus.clear();
    }
    void blurAnswers(bool close=false){
        reading=false;
        if(close||transcript.autoHide)transcript.hide();
        if(focus.rfind("answer/",0)==0)focus.clear();
    }
    cp::Box placeCard(cp::Box origin,int dx,int dy,bool resize,int minW,int minH)const;
    canvas::input::Editor prompt, searchBox;
    canvas::input::Method ime;
    int imeX=0,imeY=0;
    struct CaretStop {int x,y;size_t offset;};
    std::vector<CaretStop> stops;
    void placeCursor(canvas::input::Editor&,int x,int y,bool extend);
    string contextInfo, destinationInfo, layoutInfo;
    bool layoutPending=false;
    std::vector<cp::Shift> previewMoves;
    std::vector<cp::Box> previewAdds;
    Id lastControlOwner=0,selectedView=0;
    Alarm alarm, pending;
    std::vector<Hit> hits;
    Panel panel=Panel::None;
    string now, date;
    int secondsOfDay=0; // one local sample for all bindings in a frame
    bool liveSeconds=false;
    bool hostCursor=false;
    int mx=-50, my=-50;
    struct Drag {
        Id owner=0;
        cp::Box target{};
    } drag;
    struct Preview {
        Id target=0, revision=0;
        double value=0;
    } slider;
    string focus;
    double unit;
    int left,top;
    void draw(canvas::BoardMotion* motion=nullptr,
              std::chrono::steady_clock::time_point stamp=std::chrono::steady_clock::now());
    // Called only by the display owner after present() returns.
    void recordFrame(bool success);
    const ai::FrameEvidence& frame() const {return written;}
    void previewDrag(Id owner,int dxPixels,int dyPixels);
    void previewSlider(Id target,int pointerX);
    bool activate(Id target,int direction=0);
    Hit hit(int x,int y) const;
    Rect physical(cp::Box vu) const;
    int textWidthVU(const string& text,double sizeVU,bool bold=false) const;
    double adaptiveTextSize(const string& style,const string& text) const;
    int textLines(const string& text,double sizeVU,int widthVU,bool bold=false) const;
    // Validate the actual rendered candidate without publishing a frame or firing input.
    string proof(const cp::Runtime& candidate,const std::vector<Id>& changedRoots,bool requireEffect,
                 const std::vector<Id>& adapted,const string& spatialQuestion={},const ai::ResultGoal& goal={});
private:
    void paintAnswers();
    // Only the private trial renderer may advance a source independently.
    const char* trialSource=nullptr;
    int timeSample(const string& source) const;
    struct Proof;
    Proof* checks=nullptr;
    ai::FrameEvidence draftFrame,written;
    ai::VisibleView* observing=nullptr;
    struct Probe { Id root; size_t index; RGB color; bool point,red; };
    std::vector<Probe> probes;
    UI(const UI& source,Proof& proof);
    std::vector<RGB> background;
    Id eventSerial=0;
    void add(Rect rect,string action,Id owner=0,Id target=0,int radius=0);
    int px(double vu)const;
    void label(string s,int x,int y,double vu,RGB color,int align=0,bool bold=false);
    void runText(const string&,int x,int y,int size,RGB color,int align,bool bold,
                 int opacity=255,double radians=0);
    void icon(string type,int x,int y,RGB col);
    void sky(Rect r);
    void chart(Rect r,Id owner);
    void graphic(const cp::Node&,Rect,bool adaptive);
    void control(const cp::Node&,Rect,Id owner);
    double binding(const cp::Node&,const string& port,double fallback=0);
    void element(const cp::Node& node,Id owner,int dxVU=0,int dyVU=0);
    void guides(Rect target);
    void overlay();
    void controls();
    void toolbar();
    void paintPreferences();
    void paintCredential();
    void paintFolder(folder::Card&);
    void wallpaper();
    void cloudControls();
    void editBox(canvas::input::Editor&,Rect,double,int rows);
    void candidates();
    bool cardDark=false;
    void surface(Rect r,int radiusVU=3,bool theme=true);
};
string timeString(int minute);
} // namespace demo
