#pragma once

#include "board_motion.hpp"
#include "card_frame.hpp"
#include "display.hpp"
#include "desktop_client.hpp"
#include "native_frame.hpp"
#include "personal_client.hpp"
#include "protocol_ui.hpp"
#include "surface.hpp"
#include "surface_group.hpp"
#include "web_card.hpp"
#include <array>
#include <cstdio>
#include <linux/input-event-codes.h>
#include <optional>
#include <deque>

namespace orbit {
// The same window manager owns the P0 fixtures and dynamic documents.
// Only the offline test image contains fixture names or forced startup.
class CardsHost : public aios::PersonalViews {
    using Rect = canvas::Rect;
    using UI = demo::UI;
    using Raw = canvas::Input;
    using Motion = canvas::BoardMotion;
    using Json=canvas::web::Json;
    using Document=canvas::web::Document;
    using string=std::string;
    static constexpr int bar=canvas::web::bar, count=canvas::web::capacity;
#ifdef AIOS_CARDS
    struct Fixture {
        const char* title;
        int width, narrowWidth, height;
        bool resizable;
    };
    static constexpr Fixture fixtures[] = {
        {"World time", 33,30,33,false}, {"Kitchen", 30,27,39,false},
        {"Study", 36,33,36,true},       {"Weather", 36,30,33,false},
        {"Stopwatch", 27,24,36,false},  {"Colors", 30,27,36,false},
        {"Calendar", 33,30,39,false},   {"Hydration", 30,27,33,false},
        {"Vocabulary", 30,27,36,false}, {"Signal", 39,33,30,true}
    };
    static_assert(count==int(std::size(fixtures)));
#endif
    struct Layout {
        Rect frame{}, body{}, close{}, fit{}, grip{}, grab{};
        bool ready = false;
    };
    struct View {
        Document document;
        string object;
        Json values=Json::object();
        unsigned revision=0,stamp=0;
        Json checked=Json::array();
        Rect save{};
        int scroll=0;
        bool overflow=false,measured=false;
    };
    struct Change {
        View view;
        cp::Box box{},normal{};
        bool full=false,created=false,remove=false;
        cp::Id dataTurn=0;
        Json data;
        std::optional<Document> legacy;
        bool resuming=false,attach=false;
        string action;
    };
    struct Snapshot {
        std::vector<uint32_t> pixels;
        int width=0,height=0;
    };
    struct Card : View {
        std::optional<Server> server;
        canvas::SurfaceGroup group;
        cp::Box box{}, normal{};
        cp::Id generation = 0;
        Layout staged{}, shown{};
        bool full=false,front=false,connected=false,manual=false,saved=false;
        bool darkChrome=false;
        std::optional<Change> next;
        // A rejected preview can still be the producer's newest buffer.
        // Keep the last committed pixels until its replacement is presented.
        std::optional<Snapshot> frozen;
        long long restoreUntil=0;
        string incoming;
        unsigned lastCommand=0;
        // Keep the old input destination alive until its already-dispatched
        // events have completed in the WebKit process. No new keys are
        // forwarded by the host after logical focus leaves the card.
        unsigned keysInFlight=0, clicksInFlight=0;
        long long inputDeadline=0;
        bool closing=false,blurring=false;
        bool draining() const {return keysInFlight||clicksInFlight;}
        void blur(){
            blurring=draining();
            if(!blurring)group.cancel();
        }
        void resetInput(){
            keysInFlight=clicksInFlight=0;
            closing=blurring=false;
        }
        unsigned grant=0,click=0;
        long long armedUntil=0,lastTick=-1;
        int upX=0,upY=0;
        bool keyboard=false;
        string title;
        bool resizable=false;
        bool published() const{return server&&revision;}
    };
    Card cards[count];
    std::array<int,count> order{};
#ifdef AIOS_CARDS
    std::vector<int> closed;
#endif
    bool placementChanged=false,ports=true,awaiting=false,projecting=false,installed=false;
    unsigned stamp=0;
    long long timeout=0,coldLimit=0;
    cp::Id interaction=0;
    std::vector<int> pending;
    Json receipt;
    string recent;
    // Keep queued rows until their frames commit. A subsequent shutdown
    // must retain producers still starting and any that failed this boot.
    std::deque<Json> resumeQueue;
    std::vector<Json> deferred;
    bool singleResume=false,publishingResume=false;
    canvas::DesktopSlot desktop{"web"};
    using DesktopKey=std::array<std::array<int64_t,10>,count>;
    DesktopKey savedDesktop{};
    void checkpoint();
    struct StoredView {
        string key;
        Json record;
        cp::Box normal{};
        bool full=false;
    };
    string restoreViews(UI&,std::vector<StoredView>,bool);
    void resumeFailed(size_t);
    static long long millis();
    void coldProgress();
    static bool safeKey(const string&);
    static Json service(const Json& packet){return aios::PersonalClient::service(packet);}
    static Json projection(const View&);
    long long sampleTick=-1;
    Json world,device;
    void sampleServices(const View&,Json&,long long);
    static Json geometry(cp::Box,cp::Box,bool);
    bool storeBatch(UI&);
    bool readState(Card&,unsigned serial=0,bool success=true);
    void act(UI&,int,const Json&);
    void drawingPage(UI&,Card&,const View&,const Json&);
    void trackInput(Card&,bool);
    bool finishInput(UI&,int);
    void rememberGeometry(int);
    void startServices(UI&);
    bool pumpServices(UI&);
    static void checkedFromCore(View&);
    std::vector<cp::Box> exclusions(const UI&) const;
    static bool send(Card&,const Json&);
    void revoke(int);
    void bind(int);
    void release(int);
    void abort(UI&,const char*);
    void commit();
    void written();
    bool pump(UI&,int);
    void observe(UI&,int,const Json&);
    bool post(UI&,Card&,View&,unsigned rollback=0);
    static void arm(Card&,int,int,bool);
    int resolve(cp::Id,const string&)const;
    string restore(UI&,const string&) override;
    void findRecent();
    static string ref(cp::Id,int,cp::Id);
    enum class Hold { None, Drag, Resize, Fit, Close, Body };
    Hold hold = Hold::None;
    // Granted only by pointer-down on a bound sheet. Other controls retain
    // normal cancellation when dragged across the outer frame.
    bool drawingHold=false;
    // A system prompt borrows keyboard focus without changing the object
    // being discussed. Selection outlives that focus, never the card.
    int active = -1, selectedCard = -1, sx = 0, sy = 0;
    cp::Box initial{};

    static Rect viewport(const UI& ui,cp::Box b) {
        return ui.physical({b.x,b.y+bar,b.w,b.h-bar});
    }
    static void configure(const UI& ui,Card& c) {
        const auto body=viewport(ui,c.box);
        if(!c.server->configure(body.w,body.h))
            std::fprintf(stderr,"CARDS_CONFIG_ERROR %d %d\n",body.w,body.h);
    }
    void open(UI& ui,int index) {
        auto& c=cards[index];
        c.server.emplace();
        const auto path="/run/cards/card"+std::to_string(index);
        if(!c.server->listen(path.c_str(),1004)) {
            std::perror("cards: listen");
            c.server.reset();
            return;
        }
        ++c.generation;
        configure(ui,c);
    }
    void close(UI& ui,int index) {
        if(cards[index].draining()){
            cards[index].closing=true;
            return;
        }
        const auto& key=cards[index].object;
        if(!key.empty()){
            if(!service({{"op","close"},{"key",key}}).value("ok",false)){
                ui.model.notice="无法保存窗口状态，卡片已保留";
                return;
            }
            recent=key;
        }
        release(index);
        placementChanged=true;
#ifdef AIOS_CARDS
        closed.push_back(index);
#endif
        std::fprintf(stderr,"CARDS_CLOSED %d\n",index);
    }
    void raise(int index) {
#ifndef AIOS_CARDS
        cards[index].front=true;
#endif
        const auto it=std::find(order.begin(),order.end(),index);
        std::rotate(it,it+1,order.end());
    }
    static bool blocked(const UI& ui) {
        return ui.panel!=demo::Panel::None || ui.typing || ui.reading;
    }
    static bool same(Rect a,Rect b) {
        return a.x==b.x && a.y==b.y && a.w==b.w && a.h==b.h;
    }
    int target(const UI& ui,int x,int y) const {
        const auto hit=ui.hit(x,y);
        if(hit.action=="web-card"&&hit.window.kind==canvas::wm::Kind::Web&&hit.window.id<count){
            const auto i=int(hit.window.id);
            const auto& c=cards[i];
            if(c.published()&&c.generation==hit.window.generation&&same(hit.rect,c.shown.frame))return i;
        }
        return -1;
    }
    void paint(UI& ui,int index) {
        auto& c=cards[index];
        auto& l=c.staged;
        l={};
        const auto frame=l.frame=ui.physical(c.box);
        const auto body=l.body=viewport(ui,c.box);
        auto u=[&](double v){return std::max(1,int(std::lround(ui.unit*v)));};
        const int height=u(3),radius=u(1.6);
        // One rounded input region. A second rectangular body hit would
        // consume all four transparent corners ahead of the lower surface.
        ui.hits.push_back({frame,"web-card",0,0,0,radius});
        const bool selected=index==selectedCard;
        const bool buttons=!blocked(ui) && (selected || ui.hits.back().contains(ui.mx,ui.my));
        if(buttons){
            l.close={frame.x+frame.w-height,frame.y,height,height};
            if(c.resizable){
                l.fit={l.close.x-height,frame.y,height,height};
                if(!c.full)l.grip={l.close.x,frame.y+frame.h-height,height,height};
            }
            if(!c.full){
                const int half=std::min(u(3.4),frame.w/2-(c.resizable?2:1)*height-u(.2));
                l.grab={frame.cx()-half,frame.y,2*half,u(1.8)};
            }
        }
        ui.shade({frame.x,frame.y+u(.55),frame.w,frame.h},u(2.2),28);
        canvas::RoundedFrame corners(ui,frame,radius);
        auto painter=canvas::native::FramePainter(ui);
        c.group.begin(body);
        const bool waiting=enabled()&&(!c.measured||c.server->frameLabel()!=std::to_string(c.stamp));
        if(c.frozen&&(c.next||waiting)){
            const auto& f=*c.frozen;
            if(!f.pixels.empty())canvas::surface::blit(ui,body,body,f.pixels.data(),f.width,f.height);
        }else if(waiting){
            // A same-sized buffer from the previous lease is a preview only.
            // Never publish its hit map or use it to arm the new binding.
            const auto f=c.server->snapshot();
            if(f.pixels&&f.width>0&&f.height>0&&size_t(f.height)<=f.count/size_t(f.width))
                canvas::surface::blit(ui,body,body,f.pixels,f.width,f.height);
        }
        else l.ready=c.group.draw(ui,*c.server,body);
        if(!l.ready&&!c.server->pixels()&&!c.frozen){
            // SurfaceGroup already draws a non-interactive resize preview.
            ui.box(body,0xf1f5fc);
            ui.text("Loading",body.cx(),body.cy(),std::max(1,height*2/3),0x526781,1);
        }
        if(buttons){
            const int inset=u(.16);
            ui.box({l.close.x-l.fit.w+inset,frame.y+inset,l.close.w+l.fit.w-2*inset,height-2*inset},
                   ui.darkChrome?0x1c293d:0xffffff,u(1.25),232);
            if(l.grab.w){
                const int h=u(.48);
                Rect line{l.grab.x+u(.6),l.grab.cy()-h/2,l.grab.w-2*u(.6),h};
                ui.box({line.x-1,line.y-1,line.w+2,line.h+2},ui.darkChrome?0x1c293d:0xffffff,h,150);
                ui.box(line,l.grab.contains(ui.mx,ui.my)?0x315eee:0x687c97,h/2,214);
            }
        }
        painter.controls(frame,l.fit,{},l.close,l.grip,c.full);
        corners.finish();
    }
    void preview(UI& ui,const Raw& ev) {
        auto& b=cards[active].box;
        const auto area=ui.model.runtime.discover().area;
        const int dx=int(std::lround((ev.x-sx)/ui.unit));
        const int dy=int(std::lround((ev.y-sy)/ui.unit));
        if(hold==Hold::Resize){
            b.w=canvas::workspace::snap(initial.w+dx,canvas::web::minWidth,area.w-b.x);
            b.h=canvas::workspace::snap(initial.h+dy,canvas::web::minHeight+bar,area.h-b.y);
        }else{
            b.x=canvas::workspace::snap(initial.x+dx,0,area.w-b.w);
            b.y=canvas::workspace::snap(initial.y+dy,canvas::workspace::top,area.h-b.h);
        }
    }
public:
    bool enabled()const{
#ifdef AIOS_CARDS
        return false;
#else
        return true;
#endif
    }
    bool takePlacementChange(){return std::exchange(placementChanged,false);}
    bool arrangementFrame(const UI& ui,canvas::wm::Key key,canvas::wm::Placement& p,
                          bool& flexible,cp::Id& revision)const{
        if(key.id>=count)return false;
        const auto& c=cards[key.id];
        if(!c.published()||c.next||c.generation!=key.generation||!c.shown.ready||
           !same(c.shown.frame,ui.physical(c.box)))return false;
        p={c.box,c.normal,c.full};
        flexible=c.resizable;
        revision=c.revision;
        return true;
    }
    void arrangeFrame(UI& ui,int i,canvas::wm::Placement p){
        auto& c=cards[i];
        c.box=p.box;c.normal=p.normal;c.full=p.full;
        configure(ui,c);
        rememberGeometry(i);
    }
    void raiseApp(){selectedCard=-1;for(auto& c:cards)c.front=false;}
    bool busy()const{
        if(awaiting||installed)return true;
        for(const auto& c:cards)if(c.restoreUntil||c.draining()||c.closing)return true;
        return false;
    }
    void describe(const UI&,Json&,cp::Id,bool,const string&)const;
    Json inspect(cp::Id,const Json&,const string&)const;
    Json apply(UI&,cp::Id,const Json&);
    bool objectPortReady()const override{return enabled()&&ports&&!restoring()&&!busy()&&!captured();}
    bool lookupView(cp::Id,const string&,string&)const override;
    void describeView(cp::Id,const string&,Json&)const override;
    bool project(const string&,const Json&,bool&) override;
    void forgetView(const string&) override;
    Json result(){return std::exchange(receipt,Json{});}
    void stop(UI& ui){if(awaiting)abort(ui,"cancelled");}
    string control(UI&,const string&);
    static constexpr int capacity() { return count; }
    void appendAreas(std::vector<cp::Box>& areas) const {
        for(int i:order)if(cards[i].published())areas.push_back(cards[i].box);
    }
    void start(UI& ui) {
        for(int i=0;i<count;++i)order[i]=i;
#ifdef AIOS_CARDS
        // Two fixture rows. The compact declarations fit the 160 VU base.
        const auto area=ui.model.runtime.discover().area;
        int x=0;
        for(int i=0;i<count;++i){
            if(i%5==0)x=canvas::workspace::gridX;
            const auto& f=fixtures[i];
            cards[i].title=f.title;
            cards[i].resizable=f.resizable;
            cards[i].revision=1;
            const int w=area.w>=176?f.width:f.narrowWidth;
            cards[i].box={x,i<5?9:54,w,f.height+bar};
            x+=w+canvas::workspace::gridStep;
            open(ui,i);
        }
#else
        startServices(ui);
#endif
    }
    int fd(int index) const {
        if(index<0||index>=count||!cards[index].server)return -1;
        return cards[index].server->fd();
    }
    bool captured() const {return hold!=Hold::None;}
    bool placing() const {return hold==Hold::Drag||hold==Hold::Resize;}
    bool hasReopen() const {return !recent.empty();}
    bool restoring() const {return ports&&(!resumeQueue.empty()||publishingResume);}
    void cancel() {
        if(active>=0){
            auto& c=cards[active];
            if(hold==Hold::Drag||hold==Hold::Resize)c.box=initial;
            c.blur();
        }
        active=-1;
        drawingHold=false;
        hold=Hold::None;
    }
    bool tick(UI& ui) {
        bool changed=enabled()&&pumpServices(ui);
        if(blocked(ui)&&active>=0){cancel();changed=true;}
        for(int i=0;i<count;++i)if(cards[i].server){
            auto& c=cards[i];
            // A failed post or commit may have dropped the socket after
            // the previous poll. Retire that producer's input and grants
            // before poll can accept an already queued replacement Hello.
            if(enabled()&&c.connected&&!c.server->connected()){
                changed|=pump(ui,i);
                continue;
            }
            changed|=c.server->poll();
            if(enabled())changed|=pump(ui,i);
            if(!c.server)continue;
            if(enabled()&&finishInput(ui,i))changed=true;
            if(!c.server)continue;
            if(!c.server->connected()&&c.shown.ready){
                if(active>=0 && &c==&cards[active])cancel();
                c.group.clear();
                c.shown.ready=false;
                changed=true;
            }
        }
        if(awaiting)changed|=settle(ui);
        return changed;
    }
    bool settle(UI&);
    void collect(std::vector<canvas::wm::Window>& layers,bool front)const{
        for(int i:order)if(cards[i].published()&&cards[i].front==front){
            const auto& c=cards[i];
            layers.push_back({{canvas::wm::Kind::Web,cp::Id(i),c.generation},c.box,
                c.title.empty()?"网页卡片 "+std::to_string(i+1):c.title,
                canvas::wm::App::None,false,false,!front,c.full});
        }
    }
    void drawWindow(UI& ui,int index){paint(ui,index);}
    bool activateWindow(canvas::wm::Key k){
        if(k.kind!=canvas::wm::Kind::Web||k.id>=count||captured())return false;
        auto& c=cards[k.id];
        if(!c.published()||c.closing||c.generation!=k.generation)return false;
        if(active!=int(k.id))cancel();
        selectedCard=active=int(k.id);
        raise(active);
        if(c.shown.ready&&!c.blurring)c.group.input({Input::Focus,0,0,1});
        return true;
    }
    void presented(bool success) {
        if(!success)cancel();
        for(int i:order)if(cards[i].published()){
            auto& c=cards[i];
            c.group.presented(success);
            const auto r=c.staged.body;
            if(success&&c.staged.ready&&!c.next){
                c.frozen.reset();
                c.restoreUntil=0;
            }
            if(success&&c.staged.ready&&(!c.shown.ready||!same(c.shown.body,r))){
                if(enabled()&&!c.next&&c.measured)bind(i);
                std::fprintf(stderr,"CARDS_LAYOUT %d %d %d %d %d\n",i,r.x,r.y,r.w,r.h);
            }
            c.shown=success?c.staged:Layout{};
        }
        if(success&&installed)written();
        if(success&&enabled())checkpoint();
    }
    std::string inputFocus() const {
        if(active<0)return {};
        auto& c=cards[active];
        if(c.next||c.restoreUntil||c.closing||c.blurring||!c.group.focused())return {};
        return "card/"+std::to_string(active)+"/"+std::to_string(c.generation);
    }
    bool transfer(const Input& e){
        if(inputFocus().empty()||!e.transfer())return false;
        auto& c=cards[active];
        if(!c.group.input(e))return false;
        if(e.type!=Input::Copy)trackInput(c,true);
        return true;
    }
    bool input(UI& ui,const Raw& ev,bool& redraw) {
        if(ev.type==Raw::Cancel){selectedCard=-1;cancel();return true;}
        if(blocked(ui))return false;
        if(ev.type==Raw::Key||ev.type==Raw::KeyUp||ev.type==Raw::KeyRepeat){
            if(ev.value==KEY_F1||ev.value==KEY_F2)return false;
            if(ev.value==KEY_F3){
#ifdef AIOS_CARDS
                if(ev.type==Raw::Key&&!captured()&&!closed.empty()){
                    const int i=closed.back();
                    closed.pop_back();
                    open(ui,i);
                    raise(i);
                }
#else
                if(ev.type==Raw::Key&&!captured()&&!ui.working&&!recent.empty()){
                    if(restore(ui,recent)!="pending")ui.model.notice="未能恢复卡片";
                }
#endif
                return true;
            }
            if(active<0)return false;
            if(ev.value==KEY_ESC&&(captured()||(ev.mods&2))){cancel();return true;}
            auto& group=cards[active].group;
            if(cards[active].next||cards[active].restoreUntil||cards[active].closing||cards[active].blurring)return true;
            if(!group.focused())return false;
            if(group.input({ev.type==Raw::KeyUp?Input::KeyUp:Input::KeyDown,0,0,ev.value,
                         ev.mods|(ev.type==Raw::KeyRepeat?8:0)})){
                // Space activates a focused checkbox or button on key release.
                if(ev.type!=Raw::KeyUp||ev.value==KEY_SPACE)trackInput(cards[active],true);
                if(ev.type==Raw::Key&&(ev.value==KEY_ENTER||ev.value==KEY_SPACE))arm(cards[active],0,0,true);
            }
            redraw=false;
            return true;
        }
        const int hit=target(ui,ev.x,ev.y);
        if(!captured()&&hit>=0&&(cards[hit].next||cards[hit].restoreUntil||cards[hit].closing))return true;
        if(!captured()&&hit<0){
            if(ev.type==Raw::Down){
                const auto target=ui.hit(ev.x,ev.y);
                if(target.action.empty()||target.owner)selectedCard=-1;
                cancel();
            }
            return false;
        }
        const int x=ev.x,y=ev.y;
        if(!captured()&&ev.type==Raw::Move&&ui.hostCursor){
            const auto& l=cards[hit].shown;
            if(l.body.contains(ui.mx,ui.my)&&l.body.contains(x,y)&&
               !l.grip.contains(ui.mx,ui.my)&&!l.grip.contains(x,y)&&
               !l.grab.contains(ui.mx,ui.my)&&!l.grab.contains(x,y)&&
               !l.fit.contains(ui.mx,ui.my)&&!l.fit.contains(x,y)&&
               !l.close.contains(ui.mx,ui.my)&&!l.close.contains(x,y)&&target(ui,ui.mx,ui.my)==hit)
                redraw=false;
        }
        ui.mx=x;ui.my=y;
        if(ev.type==Raw::Down&&!captured()){
            drawingHold=false;
            if(active!=hit)cancel();
            selectedCard=active=hit;
            raise(hit);
            ui.focus.clear();
            auto& c=cards[active];
            c.armedUntil=0;
            const auto& l=c.shown;
            sx=x;sy=y;initial=c.box;
            if(l.close.contains(x,y))hold=Hold::Close;
            else if(l.fit.contains(x,y))hold=Hold::Fit;
            else if(l.grip.contains(x,y))hold=Hold::Resize;
            else if(l.grab.contains(x,y))hold=Hold::Drag;
            else if(l.body.contains(x,y)){
                if(l.ready&&c.group.input({Input::Down,x,y,ev.value,ev.mods}))hold=Hold::Body;
            }else if(!c.full)hold=Hold::Drag;
            if(hold!=Hold::Body)c.blur();
            else c.blurring=false;
            return true;
        }
        if(!captured()){
            auto& c=cards[hit];
            if(c.shown.ready&&c.shown.body.contains(x,y)&&!c.shown.grip.contains(x,y)&&
               !c.shown.close.contains(x,y)&&!c.shown.fit.contains(x,y)&&!c.shown.grab.contains(x,y)){
                if(ev.type==Raw::Wheel){
                    if(active!=hit)cancel();
                    selectedCard=active=hit;
                    c.blurring=false;
                    ui.focus.clear();
                    c.group.input({Input::Wheel,x,y,ev.value,ev.mods});
                }
                if(ev.type==Raw::Move)c.group.input({Input::Move,x,y,ev.value,ev.mods});
            }
            return true;
        }
        auto& c=cards[active];
        if(hold==Hold::Body){
            const auto body=c.shown.body;
            const bool inside=hit==active&&body.contains(x,y);
            const bool ink=drawingHold&&body.w>0&&body.h>0;
            const int px=ink?std::clamp(x,body.x,body.x+body.w-1):x;
            const int py=ink?std::clamp(y,body.y,body.y+body.h-1):y;
            if((ev.type==Raw::Move||ev.type==Raw::Up)&&
               c.group.input({ev.type==Raw::Up?Input::Up:Input::Move,px,py,ev.value,ev.mods})&&
               ev.type==Raw::Up&&(inside||ink)){
                trackInput(c,false);
                if(inside&&!ink)arm(c,x-body.x,y-body.y,false);
            }
            if(ev.type==Raw::Up){
                drawingHold=false;
                hold=Hold::None;
                if(hit==active&&ui.hostCursor)redraw=false;
            }
        }else if(hold==Hold::Resize||hold==Hold::Drag){
            const auto before=c.box;
            preview(ui,ev);
            if(ui.hostCursor&&ev.type==Raw::Move&&before.x==c.box.x&&before.y==c.box.y&&
               before.w==c.box.w&&before.h==c.box.h)redraw=false;
            if(ev.type==Raw::Up){
                hold=Hold::None;configure(ui,c);rememberGeometry(active);
                placementChanged=c.manual=true;
            }
        }else if(ev.type==Raw::Up){
            const auto pressed=hold;
            hold=Hold::None;
            if(hit==active&&pressed==Hold::Close&&c.shown.close.contains(x,y))close(ui,active);
            else if(hit==active&&pressed==Hold::Fit&&c.shown.fit.contains(x,y)){
                if(c.full)c.box=c.normal;
                else{
                    c.normal=c.box;
                    c.box=canvas::workspace::usable(ui.model.runtime.discover().area);
                }
                c.full=!c.full;
                configure(ui,c);rememberGeometry(active);
                placementChanged=c.manual=true;
            }
        }
        return true;
    }
};
} // namespace orbit
