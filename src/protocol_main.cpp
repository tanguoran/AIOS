// Local input is separate from model-visible operations and trusted confirmations.
#include "protocol_ui.hpp"
#include "board_controls.hpp"
#include "board_motion.hpp"
#include "canvas_core.hpp"
#include "desktop_canvas.hpp"
#include "folder_cards.hpp"
#include "arrange_service.hpp"
#include "file_open.hpp"
#include "dock_input.hpp"
#include "personal_client.hpp"
#include "canvas_questions.hpp"
#include "display.hpp"
#include "native_event.hpp"
#include "conversation.hpp"
#include "key_port.hpp"
#include "voice.hpp"
#include "local_key.hpp"
#include <sys/resource.h>
#include <sys/stat.h>
#ifdef AIOS_ORBIT
#include "host.hpp"
#include "downloads.hpp"
#include "linux_host.hpp"
#endif
#ifdef AIOS_WEB_CARDS
#include "cards-host.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <grp.h>
#include <linux/input-event-codes.h>
#include <unistd.h>

namespace demo {
using canvas::Input;
class Session {
#ifdef AIOS_ORBIT
    orbit::Host app;
    canvas::wm::LinuxHost linuxApps;
#endif
#ifdef AIOS_WEB_CARDS
    orbit::CardsHost cards;
#endif
    UI& ui;
    Workbench& s;
    canvas::CoreClient core;
    canvas::desktop::Native desktop;
    canvas::DesktopSlot answerPrefs{"answer"};
    int barOffset=0;
    double barFraction=0;
    void startAnswers();
    void saveAnswers();
    void copyAnswer(const string&);
    void answerAction(const string&);
    bool answerPointer(const Input&,bool&);
    folder::Controller folders{ui};
    canvas::arrange::Service organizer{ui,folders};
    void arrangeDesktop(const string&);
    opening::Manager file{ui};
    folder::Entry selectedAttachment;
    string pendingQuestion;
    bool attachmentTick();
    void detach();
#ifdef AIOS_ORBIT
    downloads::Manager downloads{ui,folders};
#endif
    canvas::wm::DockInput shelf;
    void dockAction(const string&,canvas::wm::App app=canvas::wm::App::None);
    bool systemInput(const Input&,bool&);
    using TextEvent=canvas::native::Input;
    canvas::input::Dictionary dictionary;
    canvas::input::Keyboard keys;
    string composing,press,selecting,repeatOwner;
    int repeatKey=-1;
    std::vector<canvas::wm::Key> switchOrder;
    size_t switchIndex=0;
    bool hasCapture()const;
    string inputFocus()const;
    canvas::input::Editor* localEditor();
    void edited();
    void transfer(const TextEvent&);
    bool textInput(Input&,bool&);
    void cycleWindow(bool backwards);
    aios::PersonalClient personal;
    ai::Conversation& chat;
    ai::LocalKey& localKey;
    string keyPress;
    bool keyDiscarded=false;
    void openKey();
    void endKey(const char* notice);
    bool keyTick();
    void keyInput(const Input&);
    Hit held{};
    using Clock=std::chrono::steady_clock;
    voice::Device audio;
    Clock::time_point listenAt{},meterAt{};
    bool swallowRelease=false;
    bool voiceTick();
    bool voiceInput(const Input&);
    void stopVoice();
    Clock::time_point retryAt{},refreshPreferences{},keyDeadline{};
    uint64_t heldPreferences=0;
    int64_t heldPrefsRev=0;
    std::vector<Hit> spareHits;
    std::vector<RGB> sparePixels;
    canvas::BoardMotion motion;
    bool announced=false;
    int sx=0,sy=0;
    time_t lastMinute=-1, reminded=-1, noticeUntil=0;
    void updateClock();
    void dispatch(const string&);
    void keyboard(int);
    void submit(const string&,ai::MediaInput input={});
    void preview();
    void confirm();
    void release();
    void cancelGesture();
    void paint(canvas::Display&);
public:
    Session(UI& u,ai::Conversation& chat,ai::LocalKey& key):ui(u),s(ui.model),chat(chat),localKey(key){}
    void run(canvas::Display&,Questions&,ai::KeyPort&);
};
#include "answer_input.hpp"
#include "voice_input.hpp"

void Session::dockAction(const string& id,canvas::wm::App selected){
    using namespace canvas::wm;
    Dock::Button b;
    Action operation=Action::Activate;
    if(selected!=App::None){
        // A keyboard shortcut and an installer button both activate the top
        // window if one exists. Never launch a duplicate background process.
        b.app=selected;
        for(auto& w:ui.windows.written)if(w.app==b.app&&!w.popup)b.target=w.key;
        ui.dock.fold();
    }else if(id=="keyboard/switch"){
        if(switchIndex>=switchOrder.size())return;
        b.target=switchOrder[switchIndex];
        auto w=ui.windows.get(b.target);
        if(!w)return;
        b.app=w->app;
    }else if(!shelf.resolve(ui,id,b,operation))return;
    const auto k=b.target;
    if(ui.transcript.open&&k.kind!=Kind::Answer)ui.blurAnswers();
    auto* win=ui.windows.get(k);
    auto* external=ui.windows.external;
    ui.focus.clear();
    if(external&&k.kind!=Kind::Linux)external->blur();
#ifdef AIOS_ORBIT
    if(k.kind!=Kind::Orbit)app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
    if(k.kind!=Kind::Web)cards.cancel();
#endif
    folders.blur();
    if(b.id=="library"||b.id=="inbox"||b.id=="preferences"||b.id=="folders"){
        dispatch(b.id);
        return;
    }
    bool accepted=false;
    if(!k&&external&&b.app!=App::None)accepted=external->launch(b.app);
    if(win){
        if(k.kind==Kind::Linux&&external)accepted=external->manage(ui,k,operation);
#ifdef AIOS_ORBIT
        if(k.kind==Kind::Orbit){
            const string action=operation==Action::Close?"close":operation==Action::Minimize?"minimize":
                operation==Action::Maximize?"maximize":"restore";
            if(operation==Action::Activate&&!win->minimized&&(!win->compact||id=="keyboard/switch")){
                app.activate();
                accepted=true;
            }else accepted=app.manageWindow(ui,action)=="committed";
        }
#endif
#ifdef AIOS_WEB_CARDS
        if(k.kind==Kind::Web)accepted=cards.activateWindow(k);
#endif
        if(k.kind==Kind::Board){
            auto n=s.view.get(k.id);
            if(n&&n->generation==k.generation&&n->visible){chat.point(k.id);accepted=true;}
        }
        if(k.kind==Kind::Folder)accepted=folders.activate(k);
        if(k.kind==Kind::Launcher)accepted=ui.dock.showing();
        if(k.kind==Kind::Answer&&ui.transcript.open&&ui.transcript.key()==k){
            if(operation==Action::Close)ui.blurAnswers(true);
            else ui.readAnswers();
            accepted=true;
        }
        if(k.kind==Kind::Settings)accepted=ui.prefs.visible()&&k.generation==ui.prefs.generation;
        if(accepted&&operation!=Action::Minimize&&operation!=Action::Close&&k.kind!=Kind::Linux)ui.windows.raise(k);
    }
    if(k.kind!=Kind::Board)chat.point(0);
    if(!accepted)s.notice="操作未完成，请检查窗口状态";
    std::fprintf(stderr,"DOCK action=%d app=%s kind=%d accepted=%d\n",int(operation),code(b.app),int(k.kind),accepted);
}

bool Session::systemInput(const Input& e,bool& redraw){
    using namespace canvas::wm;
    (void)redraw;
    if(file.input(e,redraw)){
        const auto slot=file.takeLaunch();
        if(slot < ::apps::capacity){
            dockAction("installer/open",canvas::wm::apps[GUI_USER+1+slot]);
            if(!s.notice.empty())noticeUntil=std::time(nullptr)+3;
        }
        return true;
    }
    bool heldElsewhere=!held.action.empty();
#ifdef AIOS_ORBIT
    if(e.type==Input::Cancel){shelf.cancel();ui.dock.fold();linuxApps.blur();return false;}
    heldElsewhere|=app.captured();
#endif
#ifdef AIOS_WEB_CARDS
    heldElsewhere|=cards.captured();
#endif
#ifdef AIOS_ORBIT
    const bool inDownloads=ui.panel==Panel::Downloads;
    if(!heldElsewhere&&!shelf.captured()&&!folders.captured()&&!linuxApps.captured()&&downloads.input(e)){
        if(!inDownloads&&ui.panel==Panel::Downloads){
            app.cancel();linuxApps.blur();folders.blur();
#ifdef AIOS_WEB_CARDS
            cards.cancel();
#endif
        }
        return true;
    }
#endif
    string command;
    if(!heldElsewhere&&!folders.captured()&&
#ifdef AIOS_ORBIT
       !linuxApps.captured()&&
#endif
       shelf.input(ui,e,command)){
        if(e.type==Input::Down||e.type==Input::RightDown||(e.type==Input::Key&&e.value==KEY_F7))folders.blur();
        if(!command.empty())dockAction(command);
        if(!s.notice.empty())noticeUntil=std::time(nullptr)+3;
        return true;
    }
    if(ui.cloud&&answerPointer(e,redraw))return true;
    if(!heldElsewhere&&ui.cloud
#ifdef AIOS_ORBIT
       &&!linuxApps.captured()
#endif
       ){
        if(folders.pointer(e,redraw)){
            if(e.type==Input::Down||e.type==Input::RightDown){
                if(ui.windows.external)ui.windows.external->blur();
#ifdef AIOS_ORBIT
                app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
                cards.cancel();
#endif
                chat.point(0);
            }
            return true;
        }
        if(folders.key(e,redraw))return true;
    }
#ifdef AIOS_ORBIT
    // The same reserved keys have the same owner over every client.
    const bool shellKey=(e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat)&&
        (e.value==KEY_F1||e.value==KEY_F2||e.value==KEY_F4||e.value==KEY_F5||e.value==KEY_F6);
    if(!heldElsewhere&&!shellKey&&linuxApps.input(ui,e,redraw)){
        if(e.type==Input::Down||e.type==Input::RightDown||e.type==Input::Wheel){
            app.cancel();
#ifdef AIOS_WEB_CARDS
            cards.cancel();
#endif
            ui.focus.clear();
            chat.point(0);
        }
        return true;
    }
#endif
    if(!heldElsewhere&&ui.panel==Panel::None&&(e.type==Input::Down||e.type==Input::Wheel)){
        const auto hit=ui.hit(e.x,e.y);
        if(auto w=ui.windows.get(hit.window))ui.windows.raise(w->popup?w->parent:w->key);
        if(hit.window.kind!=Kind::Linux&&ui.windows.external)ui.windows.external->blur();
    }
    return e.type==Input::RightDown||e.type==Input::RightUp;
}
static void logAlarm(const Alarm& a) {
    std::fprintf(stderr,"CP alarm=%d minute=%d rev=%u core=%d\n",a.enabled,a.minute,a.rev,a.ready);
}
void Session::updateClock() {
    auto now=std::time(nullptr);
    if(noticeUntil&&now>=noticeUntil){s.notice.clear();noticeUntil=0;}
    time_t jst=now+9*3600;
    auto local=*std::gmtime(&jst);
    ui.secondsOfDay=local.tm_hour*3600+local.tm_min*60+local.tm_sec;
    if(now/60!=lastMinute){
        lastMinute=now/60;
        const int m=60*local.tm_hour+local.tm_min;
        ui.now=timeString(m);
        const char* weekdays[]={"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
        ui.date=std::to_string(local.tm_mon+1)+"月"+std::to_string(local.tm_mday)+"日    "+weekdays[local.tm_wday];
        if(!ui.alarm.ready&&ui.panel==Panel::None){
            auto& a=ui.alarm;a.ready=core.loadAlarm(a.enabled,a.minute,a.rev);
        }
    }
    if(ui.alarm.enabled&&ui.alarm.ready&&ui.panel==Panel::None&&
       held.action.empty()&&local.tm_wday>=1&&local.tm_wday<=5&&
       local.tm_hour*60+local.tm_min==ui.alarm.minute&&reminded!=lastMinute){
        reminded=lastMinute;
        ui.panel=Panel::Reminder;
        std::fprintf(stderr,"CP reminder weekday=%d minute=%d\n",local.tm_wday,ui.alarm.minute);
    }
}
void Session::confirm() {
    if(ui.panel==Panel::Settings){ui.panel=Panel::Confirm;return;}
    if(ui.panel==Panel::Power){
        if(!core.poweroff())s.notice="关机请求失败";
    }else if(ui.panel==Panel::Confirm){
        auto p=ui.pending;
        auto& a=ui.alarm;
        unsigned newRev=0;
        const bool accepted=core.saveAlarm(p.enabled,p.minute,p.rev,newRev);
        a.ready=core.loadAlarm(a.enabled,a.minute,a.rev);
        if(a.ready&&accepted&&a.rev==newRev&&a.enabled==p.enabled&&a.minute==p.minute)
            s.notice=a.enabled?"已开启工作日闹钟    "+timeString(a.minute):"已关闭工作日闹钟";
        else s.notice=a.ready?"状态已重新读取，请核对闹钟":"无法确认，稍后重新读取";
        logAlarm(a);
    }
    ui.panel=Panel::None;
}
#include "attachment_input.hpp"
void Session::submit(const string& text,ai::MediaInput input) {
    if(!ui.enabled){
        chat.discardPermission();
        s.notice=ui.credential.available?"请到设置 F6 解锁 DeepSeek API Key":"模型未连接，请先连接模型";
        return;
    }
    stopVoice();
    if(!ui.attachmentName.empty()){
        if(!ui.typing||text.empty()||!chat.mediaAvailable()||ui.working||ui.preparingAttachment||
           selectedAttachment.name!=ui.attachmentName||!file.prepare(selectedAttachment)){
            s.notice="附件尚未就绪，未发送";return;
        }
        pendingQuestion=text;
        ui.preparingAttachment=true;
        return;
    }
    ui.typing=false;
    ui.prompt.reset();
    auto reply=chat.command("?"+text,nullptr,std::move(input));
    if(!reply.empty()){
        ui.answerStatus(reply);
    }
    ui.reading=false;
}
void Session::arrangeDesktop(const string& action){
    using namespace canvas::arrange;
    if(!ui.organizer||ui.typing||ui.working||ui.layoutPending||
       (ui.panel!=Panel::None&&ui.panel!=Panel::Layout))return;
    const bool chooser=ui.panel==Panel::Layout;
    if(action=="organize/resize"){
        if(chooser)ui.arrangementResize=!ui.arrangementResize;
        return;
    }
    Options options;
    options.resize=!chooser||ui.arrangementResize;
    const bool undo=action=="organize/undo";
    if(action=="organize/columns")options.style=Style::Columns;
    else if(action=="organize/rows")options.style=Style::Rows;
    else if(action=="organize/focus"){
        options.style=Style::Focus;
        const auto scene=organizer.read();
        const int i=scene.index(ui.windows.focused());
        if(i>=0&&!scene.items[i].tile.locked)options.lead=i;
    }else if(!undo&&action!="organize/balanced")return;
    ui.panel=Panel::None;
    ui.dock.fold();
    auto result=organizer.run(options,undo);
    if(result.error){
        const string code=result.error;
        if(code=="no_space")s.notice="空间不足";
        else if(code=="locked_overlap")s.notice="固定项冲突";
        else if(code=="nothing_to_arrange")s.notice="暂无可排项";
        else if(code=="nothing_to_undo")s.notice="暂无可撤销";
        else if(code=="scene_changed")s.notice="布局已变化";
        else if(code=="finish_dialog")s.notice="请关闭弹窗";
        else s.notice="请稍后重试";
    }else if(!result.changed())s.notice="已整理";
    else{
        chat.surfaceChanged();
        s.notice=undo?"已撤销排列":"已整理 "+std::to_string(result.count)+" 项";
    }
    noticeUntil=std::time(nullptr)+3;
}
void Session::dispatch(const string& a) {
    if(a.empty())return;
    ui.focus.clear();
    if(a.rfind("organize/",0)==0){arrangeDesktop(a);return;}
    if(a=="folders"&&ui.cloud&&(ui.panel==Panel::Library||ui.panel==Panel::None)){
        if(ui.panel==Panel::Library)personal.library(ui,"library");
        ui.reading=false;ui.typing=false;
        if(ui.windows.external)ui.windows.external->blur();
#ifdef AIOS_ORBIT
        app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
        cards.cancel();
#endif
        chat.point(0);
        folders.blur();folders.root();
        return;
    }
    if(ui.panel!=Panel::None){
        if(ui.panel==Panel::Inbox){personal.inbox(ui,a);return;}
        if(ui.panel==Panel::Library){personal.library(ui,a);return;}
        // An unqualified Enter, a model tool or a shell command cannot
        // confirm a deletion. Only activate the system's own delete target.
        if(ui.panel==Panel::ObjectDelete){
            if(a=="cancel"||a=="delete-object")personal.confirmDeletion(ui,a=="delete-object");
            return;
        }
        if(ui.panel==Panel::Context||ui.panel==Panel::Layout){
            // Never accept disclosure or an arrangement with a generic Enter.
            if(a=="cancel"){ui.panel=Panel::None;return;}
            if(ui.panel==Panel::Context&&a=="open-chat"){
                ui.panel=Panel::None;
                ui.readAnswers();
                return;
            }
            if(ui.panel==Panel::Context&&a=="forget-chat"){
                ui.panel=Panel::None;
                s.notice=chat.command("@forget")=="History cleared."?"已清空对话":"正在清空对话";
                return;
            }
            if(a.rfind("consent/",0)!=0&&a.rfind("arrange/",0)!=0)return;
            const bool allow=ui.panel==Panel::Context;
            if(allow!=(a.rfind("consent/",0)==0))return;
            ui.panel=Panel::None;
            auto result=chat.command(string(allow?"@context ":"@layout ")+a.substr(8));
            if(result=="Layout committed. Awaiting frame.")s.notice="布局已提交";
            else s.notice=result.size()>53?result.substr(0,50)+"...":result;
            return;
        }
        if(a=="cancel")ui.panel=Panel::None;
        else if(a=="confirm")confirm();
        else if(ui.panel==Panel::Settings){
            int step=a=="hour+"?60:a=="hour-"?-60:a=="min+"?1:a=="min-"?-1:0;
            ui.pending.minute=(ui.pending.minute+1440+step)%1440;
        }
        return;
    }
    s.notice.clear();
    if(a=="connect-key"||a=="context"||a=="power")stopVoice();
    if(a=="connect-key"&&ui.credential.available){openKey();return;}
    if(ui.cloud&&a=="preferences"&&!ui.working&&!ui.typing){
        ui.reading=false;
#ifdef AIOS_ORBIT
        app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
        cards.cancel();
#endif
        if(ui.prefs.visible()&&ui.prefs.full)ui.closePreferences();
        else{
            personal.readPreferences(ui);
            ui.openPreferences();
            ui.focus="prefs-set-dark_mode";
        }
        chat.surfaceChanged();
        return;
    }
    if(ui.cloud&&ui.prefs.visible()&&a.rfind("prefs-",0)==0){
        if(a=="prefs-close"){
            ui.closePreferences();
            chat.surfaceChanged();
        }else if(a=="prefs-key"&&ui.prefs.full){
            openKey();
        }else if(a.rfind("prefs-set-",0)==0){
            if(!personal.changePreference(ui,a.substr(10)))s.notice="设置未确认，请核对当前状态";
            ui.focus=a;
        }
        return;
    }
    if(a=="inbox"&&ui.cloud){personal.inbox(ui,a);return;}
    if(a=="library"&&ui.cloud){personal.library(ui,a);return;}
    if(a=="context"&&ui.cloud&&!ui.working){
        ui.typing=ui.reading=false;
        ui.destinationInfo=chat.destination();
        ui.contextInfo=chat.command("@context explain");
        ui.panel=Panel::Context;
        return;
    }
    if(a=="layout"&&ui.cloud&&!ui.working){
        ui.typing=ui.reading=false;
        chat.showPreview();
        ui.arrangementResize=true;
        if(ui.organizer)ui.arrangementUndo=organizer.canUndo(organizer.read());
        ui.panel=Panel::Layout;
        return;
    }
    if(a.rfind("answer/",0)==0){answerAction(a);return;}
    if(a=="stop"){chat.stop();return;}
    if(a=="silence"){stopVoice();return;}
    if(a=="detach"){detach();return;}
    if(a=="pick-file"){
        if(!chat.mediaAvailable()){s.notice="请先连接 DeepSeek";return;}
        dispatch("folders");s.notice="选中文件后点「问 AI」，输入问题再发送";return;
    }
    if(a=="close-chat"){detach();ui.typing=ui.reading=false;ui.prompt.reset();return;}
    if(a=="read"){
        // Opening the card changes the hit map. Defer new windows until
        // verification settles. An already persistent card can stay live.
        if(ui.working)ui.expandAnswer=!ui.expandAnswer;
        else ui.readAnswers();
        ui.typing=false;
        return;
    }
    if(a=="prompt"&&!ui.working){ui.typing=true;ui.blurAnswers();return;}
    if(a=="resume-visuals"){
        s.dismissed=s.quiet=false;
        s.runtime.suppress(false);
        return;
    }
    if(a=="send"&&ui.typing&&(!ui.prompt.draft.empty()||ui.ime.active())){
        if(ui.ime.active()){
            auto value=ui.ime.commit(dictionary);
            if(!value.empty())transfer({TextEvent::Text,0,0,0,0,value});
            return;
        }
        submit(canvas::input::normalize(ui.prompt.draft,false));return;
    }
    if(a=="clear"||a=="quiet"){stopVoice();chat.stop();}
    if(a=="power")ui.panel=Panel::Power;
    if(a=="help")ui.panel=Panel::Help;
    if(a=="quiet")s.toggleQuiet();
    if(a=="clear"){s.clear();ui.clearAnswer();ui.reading=false;}
    if(a=="closeExplorer")s.close("explorer");
    for(int i=0;i<4;++i)if(a=="browse"+std::to_string(i))s.selectExplorer(i);
    if(a=="clock"){
        if(s.view.find("clock"))s.close("clock");else s.showClock();
    }
    if(a=="alarm"||a=="settings"){
        if(!s.view.find("clock"))return;
        if(!ui.alarm.ready){s.notice="闹钟服务暂不可用";return;}
        ui.pending=ui.alarm;
        ui.pending.enabled=a=="settings"||!ui.alarm.enabled;
        ui.panel=a=="settings"?Panel::Settings:Panel::Confirm;
    }
    if(ui.cloud)return;
    if(a=="restore"){chat.stop();s.reset();}
    if(a=="analysis"||a=="dismiss"){
        if(s.view.find("analysis"))s.close("analysis");else if(a=="analysis")s.compare(true);
    }
    if(a=="pin")if(auto p=s.view.find("analysis")){
        bool pin=p->pinned;
        if(s.pin(p->id))s.notice=pin?"已取消固定":"分析与推演已固定";
    }
    if(a=="detail"){
        bool expand=!s.view.find("evidence");
        if(s.expand(expand))std::fprintf(stderr,"CP detail=%d\n",expand);
    }
    for(int i=0;i<3;i++)if(a=="stage"+std::to_string(i))s.select(i);
    if(a=="resetWait")s.setWait(6);
}
#include "protocol_input.hpp"
#include "key_dialog.hpp"

void Session::keyboard(int key) {
    if(key==KEY_ESC&&(held.action=="prefs-move"||held.window.kind==canvas::wm::Kind::Answer)){cancelGesture();return;}
    if(key==KEY_ESC&&(held.action=="drag"||held.target||ui.slider.target||BoardControls::owns(held))){
        cancelGesture();
        return;
    }
    if(!held.action.empty())return;
    if(key==KEY_F6&&ui.cloud&&!ui.typing&&!ui.working&&ui.panel==Panel::None){
        dispatch("preferences");return;
    }
    if(key==KEY_F4&&ui.cloud&&!ui.typing&&!ui.working&&
       (ui.panel==Panel::None||ui.panel==Panel::Inbox)){dispatch("inbox");return;}
    if(key==KEY_F5&&ui.cloud&&!ui.typing&&!ui.working&&
       (ui.panel==Panel::None||ui.panel==Panel::Library)){dispatch("library");return;}
    if(ui.panel==Panel::Inbox){
        if(ui.month.visible()){
            if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_HOME||key==KEY_PAGEUP||key==KEY_PAGEDOWN){
                dispatch(key==KEY_HOME?"month-today":key==KEY_PAGEUP?"year-prev":key==KEY_PAGEDOWN?"year-next":
                         key==KEY_LEFT?"month-prev":"month-next");
                return;
            }
        }
        if(!ui.month.visible()&&(key==KEY_PAGEUP||key==KEY_PAGEDOWN)){
            dispatch(key==KEY_PAGEUP?"inbox-prev":"inbox-next");return;
        }
        if(!ui.inboxDay.empty()&&(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_HOME)){
            dispatch(key==KEY_HOME?"day-today":key==KEY_LEFT?"day-prev":"day-next");return;
        }
    }
    if(ui.panel==Panel::Library){
        if(key==KEY_PAGEDOWN||key==KEY_PAGEUP||((key==KEY_LEFT||key==KEY_RIGHT)&&
           (ui.library.details()||ui.library.query.empty()||!ui.focus.empty()))){
            dispatch(key==KEY_LEFT||key==KEY_PAGEUP?"lib-prev":"lib-next");return;
        }
    }
    if(ui.cloud&&ui.panel==Panel::None){
        if(key==KEY_ESC&&ui.working){chat.stop();return;}
        if(ui.typing){
            if(key==KEY_ESC)dispatch("close-chat");
            else if(key==KEY_ENTER||key==KEY_KPENTER)dispatch("send");
            return;
        }
        if(key==KEY_ESC&&!ui.reading&&ui.prefs.visible()){dispatch("prefs-close");return;}
        if(key==KEY_SLASH){ui.slider={};dispatch("prompt");return;}
        if(key==KEY_G){dispatch("layout");return;}
        if(key==KEY_K){dispatch("context");return;}
        if(ui.reading&&key!=KEY_TAB&&key!=KEY_ENTER&&key!=KEY_SPACE){
            auto& c=ui.transcript;
            if(key==KEY_ESC)dispatch("answer/close");
            if(key==KEY_UP||key==KEY_DOWN)c.scroll((key==KEY_UP?-1:1)*c.row);
            if(key==KEY_LEFT||key==KEY_PAGEUP)c.scroll(c.row-c.viewport);
            if(key==KEY_RIGHT||key==KEY_PAGEDOWN)c.scroll(c.viewport-c.row);
            if(key==KEY_HOME)c.go(AnswerCard::Jump::First);
            if(key==KEY_END)c.go(AnswerCard::Jump::End);
            return;
        }
    }
    if(key==KEY_TAB){
        ui.slider={};
        std::vector<string> choices;
        for(auto& h:ui.hits)if((!ui.reading||ui.panel!=Panel::None||h.window.kind==canvas::wm::Kind::Answer)&&
                h.action!="answer/move"&&h.action!="answer/resize"&&h.action!="answer/bar"&&h.action!="answer/scroll"&&
                !h.action.empty()&&h.action.rfind("ime/",0)!=0&&h.action!="lib-edit"&&h.action.rfind("dock/",0)!=0&&h.action.rfind("linux/",0)!=0&&h.action!="drag"&&h.action!="prefs-move"&&!BoardControls::owns(h)&&
#ifdef AIOS_ORBIT
                h.action!="surface"&&
#endif
#ifdef AIOS_WEB_CARDS
                h.action!="web-card"&&
#endif
                std::find(choices.begin(),choices.end(),h.action)==choices.end())choices.push_back(h.action);
        auto i=std::find(choices.begin(),choices.end(),ui.focus);
        if(!choices.empty()){
            if(keys.mods()&1)ui.focus=i==choices.end()||i==choices.begin()?choices.back():*--i;
            else ui.focus=i==choices.end()||++i==choices.end()?choices.front():*i;
        }
        return;
    }
    if(ui.panel==Panel::None&&ui.focus.rfind("local/",0)==0){
        if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_ENTER||key==KEY_SPACE){
            for(const auto& h:ui.hits)if(h.target&&h.action==ui.focus){
                ui.lastControlOwner=h.owner;
                chat.point(h.owner);
                ui.activate(h.target,key==KEY_LEFT?-1:key==KEY_RIGHT?1:0);
                break;
            }
            return;
        }
    }
    if(key==KEY_ENTER||key==KEY_SPACE){
        if(!ui.focus.empty()){auto action=ui.focus;dispatch(action);}
        else if(ui.panel!=Panel::None&&key==KEY_ENTER)dispatch("confirm");
        return;
    }
    if(ui.panel!=Panel::None){
        if(key==KEY_ESC)dispatch("cancel");
        if(ui.panel==Panel::Settings){
            if(key==KEY_LEFT)dispatch("min-");
            if(key==KEY_RIGHT)dispatch("min+");
        }
        return;
    }
    switch(key){
    case KEY_ESC:s.cancel();s.notice="本轮已停止";return;
    case KEY_A:dispatch("alarm");return;
    case KEY_S:dispatch("settings");return;
    case KEY_T:dispatch("clock");return;
    case KEY_V:dispatch("quiet");return;
    case KEY_H:dispatch("help");return;
    case KEY_C:dispatch("clear");return;
    default:break;
    }
    if(ui.cloud)return;
    switch(key){
    case KEY_D:dispatch("detail");break;
    case KEY_P:dispatch("pin");break;
    case KEY_R:dispatch("restore");break;
    case KEY_1:case KEY_2:case KEY_3:s.select(key-KEY_1);break;
    case KEY_LEFT:case KEY_RIGHT:s.setWait(s.simulatedWait+(key==KEY_LEFT?-1:1));break;
    default:break;
    }
}
void Session::preview() {
    double x=(ui.mx-held.rect.x)/ui.unit-1.2;
    double width=held.rect.w/ui.unit-2.4;
    if(width>0)s.setWait(int(std::round(x*s.recent.ms[2]/width)));
}
void Session::release() {
    listenAt={};
    s.runtime.busy(0);
    if(held.action.rfind("prefs-",0)==0){
        if(heldPreferences==ui.prefs.generation&&ui.panel==Panel::None){
            if(ui.prefs.dragging){
                ui.prefs.dragging=false;
                ++ui.prefs.generation;
                chat.surfaceChanged();
            }else if(held.action!="prefs-move"&&held.contains(ui.mx,ui.my)&&
                     heldPrefsRev==ui.prefs.state.revision&&ui.hit(ui.mx,ui.my).action==held.action)
                dispatch(held.action);
        }else if(ui.prefs.dragging)cancelGesture();
        held={};
        return;
    }
    if(BoardControls::owns(held)){
        const auto id=BoardControls::release(ui,held);
        held={};ui.drag={};ui.slider={};
        if(id)chat.userClosed(id);
        return;
    }
    if(ui.cloud&&held.owner)ui.lastControlOwner=held.target?held.owner:0;
    if(ui.cloud&&held.owner&&!ui.drag.owner&&held.contains(ui.mx,ui.my))chat.point(held.owner);
    if(const auto owner=ui.drag.owner){
        const auto target=ui.drag.target;
        if(auto n=s.view.get(owner);n&&!n->pinned&&
           (n->bounds.x!=target.x||n->bounds.y!=target.y)){
            string name=ui.cloud?"view-"+std::to_string(owner):n->name;
            // The drop can be outside the old hit box. Keep the captured ID
            // across move(), which replaces the view, and select only on success.
            if(s.move(owner,target.x,target.y)){
                if(ui.cloud)chat.point(owner);
                std::fprintf(stderr,"CP move %s %d,%d\n",name.c_str(),target.x,target.y);
            }
        }else if(ui.cloud&&held.contains(ui.mx,ui.my))chat.point(owner);
    }else if(!held.action.empty()&&held.action!="drag"&&held.action!="slider"&&held.contains(ui.mx,ui.my)){
        auto current=ui.hit(ui.mx,ui.my);
        if(current.owner==held.owner&&current.action==held.action){
            if(!held.target)dispatch(held.action);
            else if(current.target==held.target&&current.revision==held.revision&&s.view.revision==held.revision){
                ui.previewSlider(held.target,ui.mx);
                ui.activate(held.target);
            }
        }
    }
    held={};ui.drag={};ui.slider={};
}
void Session::cancelGesture() {
    listenAt={};
    ui.ime.reset();keys.reset();press.clear();selecting.clear();switchOrder.clear();
    repeatKey=-1;repeatOwner.clear();
    canvas::input::clipboard().cancelPaste();
    if(ui.transcript.placing){
        ui.transcript.box=ui.transcript.origin;
        ui.transcript.placing=false;
    }
    if(ui.prefs.dragging){
        ui.prefs.box=ui.prefs.origin;
        ui.prefs.dragging=false;
    }
    shelf.cancel();ui.dock.dragging=false;folders.cancel();
#ifdef AIOS_ORBIT
    downloads.cancelPress();
    linuxApps.blur();
#endif
    s.runtime.busy(0);
    held={};
    ui.drag={};
    ui.slider={};
}
void Session::paint(canvas::Display& display) {
    // Draw the next frame and hit map together. A short write can leave an
    // indeterminate screen, so even the previous map is inert until recovery.
    const bool report=!s.frameReady||s.presentedRevision!=s.view.revision||
                      s.presentedInteraction!=s.interactionSerial;
    s.frameReady=false;
    spareHits.swap(ui.hits);
    sparePixels.swap(ui.pixels);
    ui.layoutPending=chat.previewAvailable();
    ui.auxiliaryUndo=chat.auxiliaryUndoAvailable();
    ui.selectedView=chat.selectedView();
    // During a captured move/resize the frame and its hit map are live,
    // but no exit animation can start from an intermediate placement.
    // Refresh the motion cache on release, just as for native card drags.
    if(std::exchange(ui.transcript.cleared,false))motion.reset();
    bool placing=ui.folders.dragging||ui.dock.dragging||ui.transcript.placing;
#ifdef AIOS_ORBIT
    placing|=app.placing()||linuxApps.placing();
#ifdef AIOS_WEB_CARDS
    placing|=cards.placing();
#endif
#endif
    ui.draw(placing&&!motion.pending()?nullptr:&motion);
    if(!display.present(ui.pixels.data())){
        motion.reset();
        ui.windows.publish(false);
#ifdef AIOS_ORBIT
        app.presented(false);
#endif
#ifdef AIOS_WEB_CARDS
        cards.presented(false);
#endif
        spareHits.swap(ui.hits);
        sparePixels.swap(ui.pixels);
        cancelGesture();
        ui.recordFrame(false);
        ui.focus.clear();
        retryAt=Clock::now()+std::chrono::milliseconds(250);
        return;
    }
    if(motion.pending()){
        // A partial reveal is a presentation frame only. Publish the hit
        // map, app buffer acknowledgement and AI evidence together at rest.
        ui.recordFrame(false);
        return;
    }
    s.presentedRevision=s.view.revision;
    s.presentedInteraction=s.interactionSerial;
    s.frameReady=true;
    ui.recordFrame(true);
#ifdef AIOS_ORBIT
    const auto previous=ui.windows.focused();
#endif
    ui.windows.publish(true);
#ifdef AIOS_ORBIT
    if(linuxApps.syncFocus(ui,previous)){
        ui.focus.clear();
        app.cancel();
#ifdef AIOS_WEB_CARDS
        cards.cancel();
#endif
    }
#endif
    desktop.presented(s);
    folders.presented();
#ifdef AIOS_ORBIT
    app.presented(true);
#endif
#ifdef AIOS_WEB_CARDS
    cards.presented(true);
#endif
    if(report)std::fprintf(stderr,"CP frame written rev=%llu interaction=%llu\n",
        static_cast<unsigned long long>(s.presentedRevision),
        static_cast<unsigned long long>(s.presentedInteraction));
    if(!announced){
        const auto& a=ui.alarm;
        std::fprintf(stderr,"Protocol ready %dx%d uid=%u alarm=%d minute=%d rev=%u core=%d\n",
            ui.W,ui.H,unsigned(geteuid()),a.enabled,a.minute,a.rev,a.ready);
        announced=true;
    }
}
void Session::run(canvas::Display& display,Questions& questions,ai::KeyPort& port) {
    if(ui.cloud&&!display.bufferInput())
        std::fputs("canvas: buffered input unavailable, using synchronous input\n",stderr);
    ui.prompt.limit=Questions::maxQuestion;
    ui.searchBox.limit=96;
    if(ui.cloud&&!dictionary.load())std::fputs("INPUT dictionary unavailable\n",stderr);
    ui.personal=&personal;
    if(ui.cloud)personal.readPreferences(ui);
    const bool unlockAtBoot=ui.credential.available&&!ui.enabled&&localKey.state()==ai::LocalKey::State::Saved;
    shelf.start(ui);
    if(ui.cloud)startAnswers();
#ifndef AIOS_CARDS
    if(ui.cloud){
        ui.organizer=&organizer;
        desktop.open(s);folders.start();
    }
#endif
#ifdef AIOS_ORBIT
    downloads.start();
    app.start(ui);
    linuxApps.start(ui);
    file.start(linuxApps);
#endif
#ifdef AIOS_WEB_CARDS
    ui.cardsHost=&cards;
    if(cards.enabled())personal.attach(cards);
    cards.start(ui);
#endif
    updateClock();
    const auto& cat=s.runtime.discover();
    std::fprintf(stderr,"CP discover version=%s types=%zu ops=%zu\n",ui.cloud?"0.2":cat.version.c_str(),cat.types.size(),cat.ops.size());
    if(!ui.cloud&&(!s.showClock()||!s.compare(false))){std::fputs("Protocol init failed\n",stderr);return;}
    chat.tick();
    if(unlockAtBoot)openKey();
    paint(display);
    bool positioned=false;
    for(;;){
        Input e;
        int wait=folders.timeout(motion.wait(Clock::now()));
        if(audio.listening()||listenAt!=Clock::time_point{})wait=std::min(wait,20);
        if(audio.speaking())wait=std::min(wait,80);
        if(file.reading()||ui.credential.busy)wait=std::min(wait,40);
#ifdef AIOS_ORBIT
        if(downloads.busy())wait=std::min(wait,40);
#endif
#ifdef AIOS_WEB_CARDS
        int wake[3+orbit::CardsHost::capacity()+GUI_COUNT]={app.fd()};
        wake[std::size(wake)-2]=file.fd();
        wake[std::size(wake)-1]=downloads.fd();
        for(int i=0;i<GUI_COUNT;++i)wake[1+cards.capacity()+i]=linuxApps.fd(i);
        for(int i=0;i<cards.capacity();++i)wake[1+i]=cards.fd(i);
        bool input=display.next(e,wait,wake,int(std::size(wake)));
#elif defined(AIOS_ORBIT)
        int wake[3+GUI_COUNT]={app.fd()};
        wake[std::size(wake)-2]=file.fd();
        wake[std::size(wake)-1]=downloads.fd();
        for(int i=0;i<GUI_COUNT;++i)wake[1+i]=linuxApps.fd(i);
        bool input=display.next(e,wait,wake,int(std::size(wake)));
#else
        bool input=display.next(e,wait);
#endif
        // Keep the first threshold crossing and every discrete edge. Drag
        // geometry is computed from the press anchor and the latest position.
        // Leave captured content gestures (e.g. drawing) to the application.
        if(input&&e.type==Input::Move&&
           (held.action!="drag"||ui.drag.owner)&&
           (held.action!="prefs-move"||ui.prefs.dragging)&&(!folders.captured()||ui.folders.dragging)
#ifdef AIOS_ORBIT
           &&(!app.captured()||app.placing())&&(!linuxApps.captured()||linuxApps.placing())
#ifdef AIOS_WEB_CARDS
           &&(!cards.captured()||cards.placing())
#endif
#endif
          )display.coalesceMoves(e);
        if(input&&motion.pending()){
            if(e.type==Input::Move){
                ui.mx=e.x;ui.my=e.y;positioned=true;
                input=false;
#ifdef AIOS_ORBIT
            }else if(e.type==Input::KeyUp&&(e.value==KEY_F1||e.value==KEY_F2)){
                input=false;
#endif
            }else{
                const bool blocked=(e.type==Input::Down||e.type==Input::RightDown||e.type==Input::Wheel)&&motion.occludes(e.x,e.y);
                motion.finish();
                paint(display);
                if(blocked)input=false;
            }
        }
        bool redraw=input;
        auto before=ui.panel;
        bool toast=!s.notice.empty();
        auto minute=lastMinute;
        const int second=ui.secondsOfDay;
        updateClock();
        bool asked=questions.pollOne([this,&questions,&display](const string& question)->string {
            if(motion.pending()&&!question.empty()&&question[0]=='?'){
                motion.finish();
                paint(display);
            }
            bool privacy=question=="@off"||question=="@forget"||question=="@share off"||question=="@cancel"||
                         question=="@context revoke"||question=="@context share off"||
                         question=="@context pause"||question=="@context cancel";
            if(ui.panel==Panel::Credential&&question=="@off")keyDiscarded=true;
            if(privacy){stopVoice();detach();}
            if(audio.listening()&&chat.isQuestion(question))return "Busy. Listening.";
            if(privacy&&(ui.panel==Panel::Context||ui.panel==Panel::Layout))ui.panel=Panel::None;
            if(!privacy&&(ui.panel!=Panel::None||ui.typing||!held.action.empty()||folders.captured()||folders.editor())){
                if(chat.isQuestion(question))chat.discardPermission();
                return "Busy. Finish the current interaction first.";
            }
            if(question.rfind("@objects ",0)==0)return "Objects "+personal.control(ui,question.substr(9));
            if(question=="@files status"){
                auto volume=nlohmann::json::parse(core.files(R"({"op":"volume.status"})"),nullptr,false);
                if(!volume.is_object())return "Files unavailable";
                // A serial health check cannot query names, paths, IDs or content.
                if(volume.value("status","")=="ok")
                    return "Files state="+volume.value("state","unknown")+" schema="+
                        std::to_string(volume.value("schema",0))+" free_bytes="+
                        std::to_string(volume.value("free_bytes",int64_t(-1)));
                return "Files state=offline reason="+volume.value("error","unavailable");
            }
            auto answer=chat.command(question,&questions);
            if(ui.cloud&&ui.enabled&&!answer.empty()&&question[0]=='?'&&!ui.working){
                ui.answerStatus(answer);
            }
            if(!s.notice.empty())noticeUntil=std::time(nullptr)+3;
            return answer;
        });
        if(input&&e.type==Input::Move)positioned=true;
        // Serial work or a reminder may have changed the layout after polling
        // this event. Never deliver it to a different or unwritten frame.
        if(input&&(!s.frameReady||before!=ui.panel||s.presentedRevision!=s.view.revision||
                   s.presentedInteraction!=s.interactionSerial)){
            cancelGesture();
#ifdef AIOS_ORBIT
            app.cancel();
#endif
#ifdef AIOS_WEB_CARDS
            cards.cancel();
#endif
            if(e.type==Input::Key&&e.value==KEY_ESC)chat.stop();
        }else if(input&&ui.panel==Panel::Credential){
            keyInput(e);
        }else if(input&&ui.preparingAttachment){
            if(e.type==Input::Cancel||e.type==Input::Down||(e.type==Input::Key&&e.value==KEY_ESC)){
                detach();
                swallowRelease=e.type==Input::Down;
                s.notice="附件已取消，未发送";noticeUntil=std::time(nullptr)+3;
            }
        }else if(input&&voiceInput(e)){
            // A long press and its release must never fall through to an app.
        }else if(input&&e.type==Input::Key&&e.value==KEY_ESC&&ui.working&&chat.mediaInFlight()&&
                 ui.panel==Panel::None&&!ui.typing&&!ui.ime.active()&&!hasCapture()&&!folders.editor()&&
                 !ui.dock.showing()){
            // After submit the originating folder remains focused. Its
            // selection must not absorb cancellation of a pending upload.
            chat.stop();
        }else if(input&&ui.organizer&&e.value==KEY_F8&&
                 (e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat)){
            // Consume the complete shortcut before forwarding input to clients.
            if(e.type==Input::Key&&ui.panel==Panel::None&&!ui.working&&!ui.typing&&
               !ui.ime.active()&&!hasCapture()){
                // The modifier keys were already processed by textInput.
                // This F8 edge is intercepted before e.mods is populated.
                const int modifiers=keys.mods();
                if(modifiers==2)dispatch("layout");
                else if(modifiers==0||modifiers==1)dispatch(modifiers?"organize/undo":"organize/balanced");
            }
        }else if(input&&textInput(e,redraw)){
            // Coalesce only adjacent prompt edits. Never cross an edge
            // which can change the owner, confirm an action or submit text.
            Input next;
            for(int i=0;i<64&&ui.typing&&ui.panel==Panel::None&&
                (e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat)&&
                display.peek(next)&&(next.type==Input::Key||next.type==Input::KeyUp)&&
                (next.value==KEY_BACKSPACE||canvas::input::printable(next.value,false));++i){
                bool paint=true;
                display.next(next,0);
                textInput(next,paint);
                redraw|=paint;
            }
            if(!s.notice.empty())noticeUntil=std::time(nullptr)+3;
        }else if(input&&systemInput(e,redraw)){
            // The whole gesture belongs to the shell, including its release.
#ifdef AIOS_ORBIT
        }else if(input&&ui.cloud&&held.action.empty()&&(e.value==KEY_F4||e.value==KEY_F5||e.value==KEY_F6)&&
                 (e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat)){
            if(e.type==Input::Key)keyboard(e.value);
        }else if(input&&e.type==Input::Cancel){
            cancelGesture();
            app.cancel();
#ifdef AIOS_WEB_CARDS
            cards.cancel();
#endif
            positioned=false;
#ifdef AIOS_WEB_CARDS
        }else if(input&&held.action.empty()&&cards.captured()){
            cards.input(ui,e,redraw);
        }else if(input&&held.action.empty()&&cards.hasReopen()&&e.value==KEY_F3&&
                 (e.type==Input::Key||e.type==Input::KeyUp||e.type==Input::KeyRepeat)&&
                 cards.input(ui,e,redraw)){
            // Orbit owns focus just after boot. The available system reopen
            // shortcut takes precedence over that initial page focus.
#endif
        }else if(input&&held.action.empty()&&app.input(ui,e,redraw)){
#ifdef AIOS_WEB_CARDS
            if(e.type==Input::Down||e.type==Input::Wheel||
               (e.type==Input::Key&&(e.value==KEY_F1||e.value==KEY_F2))){
                if(e.type==Input::Key&&e.value==KEY_F1)ui.windows.raise({canvas::wm::Kind::Orbit,0,app.compact()?2u:1u});
                cards.cancel();
                cards.raiseApp();
            }
#endif
            // An event has only one recipient. Never replay a browser key
            // through the single-key Canvas shortcuts.
            // Orbit consumes these events before Canvas hit testing. A
            // later "remove it" must not target the previous native card.
            if(ui.cloud&&(e.type==Input::Down||e.type==Input::Wheel))chat.point(0);
#ifdef AIOS_WEB_CARDS
        }else if(input&&held.action.empty()&&cards.input(ui,e,redraw)){
            if(e.type==Input::Down||e.type==Input::Wheel){
                app.cancel();
                if(ui.cloud)chat.point(0);
            }
#endif
#endif
        }else if(input&&(e.type==Input::KeyUp||e.type==Input::KeyRepeat)){
            redraw=e.type==Input::KeyRepeat&&(e.value==KEY_LEFT||e.value==KEY_RIGHT||
                (ui.reading&&(e.value==KEY_UP||e.value==KEY_DOWN||e.value==KEY_PAGEUP||e.value==KEY_PAGEDOWN)));
            if(redraw)keyboard(e.value);
        }else if(input){
            if(e.type==Input::Key){
                if(!(keys.mods()&6))keyboard(e.value);
            }else if(e.type==Input::Cancel){
                cancelGesture();
                positioned=false;
            }else{
                // The native pointer already moved. Repaint on hover changes,
                // including clipped, overlapping and rounded hit regions.
                if(ui.hostCursor&&e.type==Input::Move&&held.action.empty())
                    redraw=std::any_of(ui.hits.begin(),ui.hits.end(),[&](const Hit& h){
                        return h.contains(ui.mx,ui.my)!=h.contains(e.x,e.y);
                    });
                ui.mx=e.x;ui.my=e.y;
                if(e.type==Input::Down) {
                    ui.focus.clear();ui.slider={};
                    held=ui.hit(e.x,e.y);sx=e.x;sy=e.y;
                    if(held.action=="prompt"&&ui.cloud&&!ui.working)
                        listenAt=Clock::now()+std::chrono::milliseconds(480);
                    if(held.action.rfind("prefs-",0)==0){
                        heldPreferences=ui.prefs.generation;
                        heldPrefsRev=ui.prefs.state.revision;
                        ui.prefs.origin=ui.prefs.box;
                    }
                    if(positioned&&ui.cloud&&ui.panel==Panel::None&&held.action.empty())chat.point(0);
                    // A focus click may precede the first tablet position.
                    // Do not drag a window from the synthetic initial centre.
                    if(!positioned&&(held.action=="drag"||BoardControls::owns(held)))held={};
                    s.runtime.busy(held.owner);
                    if(held.target)ui.previewSlider(held.target,ui.mx);
                    if(held.action=="slider")preview();
                }else if(e.type==Input::Move){
                    if(held.target)ui.previewSlider(held.target,ui.mx);
                    if(held.action=="slider")preview();
                    const auto previousPrefs=ui.prefs.box;
                    const auto previousDrag=ui.drag;
                    if(held.action=="prefs-move"&&heldPreferences==ui.prefs.generation&&
                       (ui.prefs.dragging||std::max(std::abs(ui.mx-sx),std::abs(ui.my-sy))>=std::max(4.,ui.unit)))
                        ui.dragPreferences(ui.mx-sx,ui.my-sy);
                    // Ignore sub-VU click jitter before snapping a free window.
                    if(held.action=="drag"&&(ui.drag.owner||
                       std::max(std::abs(ui.mx-sx),std::abs(ui.my-sy))>=std::max(4.,ui.unit)))
                        ui.previewDrag(held.owner,ui.mx-sx,ui.my-sy);
                    // Cursor movement below the drag threshold must not queue a
                    // full desktop redraw for every tablet sample either.
                    if(ui.hostCursor&&held.action=="prefs-move"&&
                       previousPrefs.x==ui.prefs.box.x&&previousPrefs.y==ui.prefs.box.y)
                        redraw=false;
                    if(ui.hostCursor&&held.action=="drag"&&
                       previousDrag.owner==ui.drag.owner&&previousDrag.target.x==ui.drag.target.x&&
                       previousDrag.target.y==ui.drag.target.y)redraw=false;
                }else if(e.type==Input::Up)release();
            }
            if(!s.notice.empty())noticeUntil=std::time(nullptr)+3;
        }
        bool changed=shelf.tick(ui);
        changed|=file.tick(folders.takeOpen());
        changed|=attachmentTick();
        changed|=folders.tick();
        if(folders.takePlacement()){chat.surfaceChanged();changed=true;}
#ifdef AIOS_ORBIT
        const auto priorNotice=s.notice;
        const auto priorPanel=ui.panel;
        changed|=downloads.tick((ui.panel==Panel::Downloads||ui.windows.focused().kind==canvas::wm::Kind::Orbit)&&
                                !hasCapture()&&!ui.typing&&!ui.reading&&!ui.working&&
                                !folders.editor()&&!ui.ime.active()&&!ui.dock.showing()&&!ui.dock.keys);
        if(s.notice!=priorNotice)noticeUntil=std::time(nullptr)+4;
        if(priorPanel!=ui.panel&&ui.panel==Panel::Downloads){
            linuxApps.blur();app.cancel();folders.blur();
#ifdef AIOS_WEB_CARDS
            cards.cancel();
#endif
        }
        changed|=app.tick(ui);
        changed|=linuxApps.tick(ui);
        if(linuxApps.takePlacementChange())chat.surfaceChanged();
#ifdef AIOS_WEB_CARDS
        changed|=cards.tick(ui);
        if(cards.takePlacementChange()){
            chat.surfaceChanged();
            changed=true;
        }
#endif
        if(app.takePlacementChange()){
            chat.surfaceChanged();
            changed=true;
        }
#endif
        changed|=chat.tick();
        changed|=voiceTick();
        if(std::exchange(ui.cleanupWarning,false)){
            s.notice="云端附件清理未确认，请检查账户文件";
            noticeUntil=std::time(nullptr)+8;
            changed=true;
        }
        if(ui.prefs.visible()&&Clock::now()>=refreshPreferences&&
           (!ui.prefs.state.valid||std::find(ui.prefs.rows.begin(),ui.prefs.rows.end(),aios::settings::Network)!=ui.prefs.rows.end())){
            refreshPreferences=Clock::now()+std::chrono::seconds(3);
            auto previous=ui.prefs.state;
            personal.readPreferences(ui);
            auto& state=ui.prefs.state;
            changed|=state.values!=previous.values||state.valid!=previous.valid||state.probe!=previous.probe;
        }
        changed|=personal.tick(ui);
        changed|=personal.pollInbox(ui,std::time(nullptr));
        changed|=keyTick();
        if(ui.panel!=Panel::Credential&&port.tick(chat)){
            changed=true;
            ui.prompt.reset();ui.typing=false;
            s.notice="云端已开启   ·   DeepSeek";
            noticeUntil=std::time(nullptr)+3;
        }
        auto& board=canvas::input::clipboard();
        if(!board.deferred.empty()&&board.resumePaste(!s.frameReady||hasCapture()?string{}:inputFocus())){
            transfer({TextEvent::Paste,0,0,0,0,board.text});
            changed=true;
        }
        if(ui.ime.active()&&composing!=inputFocus()){
            ui.ime.reset();
            changed=true;
        }
        const bool tick=ui.liveSeconds&&second!=ui.secondsOfDay;
        if(!s.frameReady){
            if(Clock::now()<retryAt)continue;
            if(motion.pending()&&motion.wait(Clock::now())>0&&!asked&&before==ui.panel)continue;
        }else if(!redraw&&!asked&&!changed&&!tick&&minute==lastMinute&&before==ui.panel&&toast==!s.notice.empty())continue;
        paint(display);
    }
}
} // namespace demo

int main(){
    ai::Boot boot;
    boot.load();
    ai::KeyPort port;
    if(boot.network&&!boot.portable)port.open(boot.deepseek);
    ai::LocalKey key;
    rlimit coreLimit{};
    if(setrlimit(RLIMIT_CORE,&coreLimit))return 1;
    if(boot.network)key.openVolume();
    canvas::Display display;
    demo::Questions questions;
    if(!questions.open())std::fputs("Questions unavailable\n",stderr);
    if(!display.open())return 1;
    // The web runtime has a separate device namespace with playback only.
    // Use the existing trusted UI identity, never make capture world-readable.
    if(boot.network)for(auto node:{"/dev/snd/controlC0","/dev/snd/pcmC0D0c","/dev/snd/pcmC0D0p","/dev/snd/timer"}){
        struct stat st{};
        if(!lstat(node,&st)&&S_ISCHR(st.st_mode)&&(chmod(node,0600)||chown(node,1000,1000)))
            std::fputs("VOICE device unavailable\n",stderr);
    }
    if(setgroups(0,nullptr)||setgid(1000)||setuid(1000))return 1;
    demo::UI ui(display.width(),display.height(),boot.network||boot.canvas02);
    ui.hostCursor=boot.hostCursor;
    ui.credential.available=boot.network;
    if(!ui.openType("/usr/share/aios/type.bin"))return 1;
    ai::CloudAPIBackend api;
    ai::Conversation chat(ui,boot,api);
    demo::Session(ui,chat,key).run(display,questions,port);
    return 1;
}
