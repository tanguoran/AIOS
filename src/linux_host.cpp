#include "linux_host.hpp"
#include "native_frame.hpp"
#include "app_icon.hpp"
#include "protocol_ui.hpp"
#include "workspace.hpp"

#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/input-event-codes.h>
#include <set>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace canvas::wm {
using demo::UI;
namespace {
using Clock=std::chrono::steady_clock;
using Pixels=std::shared_ptr<const RGB>;
constexpr auto catalog=apps+1;
constexpr uint32_t flagMask=GUI_X11|GUI_POPUP|GUI_FIXED|GUI_MAXIMIZED|GUI_HAS_PARENT|GUI_MODAL;
// Reserve just the height of the movable tab above the client.
constexpr int header=3,buttonWidth=5;
int px(const UI& ui,double vu){return int(std::lround(vu*ui.unit));}
Key identity(int slot,uint32_t id){
    return id?Key{Kind::Linux,(cp::Id(slot)<<32)|id,1}:Key{};
}
gui_packet packet(uint32_t type,uint32_t id=0){
    gui_packet p{};
    p.magic=GUI_MAGIC;p.type=type;p.id=id;
    return p;
}
struct Frame {
    Pixels data;
    uint32_t serial=0;
    int width=0,height=0;
    Rect body{};
    RGB sample(int x,int y)const{
        if(!body.contains(x,y)||!data)return 0;
        return data.get()[(y-body.y)*height/body.h*width+(x-body.x)*width/body.w];
    }
};
struct Managed {
    int slot=0;
    Window window{};
    cp::Box normal{};
    uint32_t flags=0;
    bool pending=false,positioned=false,resized=false,announced=false,painted=false;
    bool closeRequested=false;
    Frame frame,shown;
    int offsetX=0,offsetY=0,density=1;
    uint32_t id()const{return uint32_t(window.key.id);}
};
struct Endpoint {
    int fd=-1;
    Status status=Status::Absent;
    bool broken=false,running=false,closedLast=false;
    int exitCode=0;
    // Map order is monotonic. First buffers can arrive in a different order.
    uint32_t newest=0;
    std::set<uint32_t> mapped;
    Clock::time_point deadline{};
};
struct Gesture {
    Key key{};
    string action;
    int x=0,y=0,button=0,edges=0;
    cp::Box origin{};
    bool sent=false;
};
Rect body(const UI& ui,const Window& w){
    auto b=ui.physical(w.box);
    if(w.popup)return b;
    const int top=px(ui,header),pad=std::max(1,px(ui,.25));
    return {b.x+pad,b.y+top,b.w-pad*2,b.h-top-pad};
}
// Never map a mutable or oversized buffer. A packet with unexpected ancillary
// data tears down this application channel only.
Pixels importFrame(const gui_packet& p,int fd){
    if(fd<0||!p.serial||!p.id||p.width<=0||p.height<=0||p.width>GUI_MAX_SIDE||
       p.height>GUI_MAX_SIDE||p.width*p.height>GUI_MAX_PIXELS||p.flags&~flagMask||
       p.x < -65536||p.x>65536||p.y < -65536||p.y>65536)return {};
    struct stat st{};
    const auto n=size_t(p.width)*p.height*sizeof(RGB);
    constexpr int required=F_SEAL_WRITE|F_SEAL_SHRINK|F_SEAL_GROW|F_SEAL_SEAL;
    int seals=fcntl(fd,F_GET_SEALS);
    if(seals<0||(seals&required)!=required||fstat(fd,&st)||!S_ISREG(st.st_mode)||st.st_size!=off_t(n))return {};
    void* area=mmap(nullptr,n,PROT_READ,MAP_PRIVATE,fd,0);
    if(area==MAP_FAILED)return {};
    return Pixels(static_cast<const RGB*>(area),[n](const RGB* p){munmap(const_cast<RGB*>(p),n);});
}
void blit(UI& ui,const Frame& f,Rect clip,int radius){
    const Rect r=f.body;
    const auto a=surface::intersect(surface::intersect(r,ui.clip),clip);
    if(!a.w||!a.h)return;
    // Reuse the same nearest-neighbour mapping on every row. The presenter
    // keeps exactly the coordinates used by Frame::sample for hit testing.
    std::vector<int> columns;
    if(r.w!=f.width){
        columns.resize(a.w);
        for(int x=0;x<a.w;++x)columns[x]=(a.x+x-r.x)*f.width/r.w;
    }
    const int rr=std::max(0,radius-1);
    for(int y=a.y;y<a.y+a.h;++y){
        auto row=f.data.get()+size_t((y-r.y)*f.height/r.h)*f.width;
        auto dest=ui.pixels.data()+size_t(y)*ui.W;
        const int d=std::max({0,y-(clip.y+clip.h-rr-1),clip.y+rr-y});
        int margin=d?rr-int(std::sqrt(rr*rr-d*d)):0;
        for(int x=std::max(a.x,clip.x+margin);x<std::min(a.x+a.w,clip.x+clip.w-margin);++x){
            auto rgb=row[columns.empty()?x-r.x:columns[x-a.x]];
            int alpha=rgb>>24;
            if(alpha==255)dest[x]=rgb&0xffffff;
            else if(alpha){
                auto dst=dest[x];
                auto channel=[&](int n){
                    return std::min(255u,((rgb>>n)&255)+((dst>>n)&255)*(255-alpha)/255)<<n;
                };
                dest[x]=channel(16)|channel(8)|channel(0);
            }
        }
    }
}
}

struct LinuxHost::Impl {
    std::array<Endpoint,GUI_COUNT> peers{};
    vector<Managed> items;
    Key focused{},over{},suspended{},copyOwner{};
    int pendingCopy=0;
    int width=0,height=0,scale=100;
    bool placement=false;
    Appearance applied,requested;
    unsigned styleRequest=0,styleResponse=0;
    bool styleSaved=false;
    Gesture held{};
    ~Impl(){for(auto& peer:peers)if(peer.fd>=0)close(peer.fd);}
    Managed* find(Key key){
        for(auto& m:items)if(m.window.key==key)return &m;
        return nullptr;
    }
    Managed* modal(Managed* m){
        // A modal pair can only be established on the same isolated channel.
        // Bound the walk even if an application changes a parent unexpectedly.
        for(int i=0;m&&i<GUI_MAX_WINDOWS;++i){
            auto next=std::find_if(items.rbegin(),items.rend(),[&](auto& v){
                return v.window.modal&&v.window.parent==m->window.key&&!v.window.minimized;
            });
            if(next==items.rend())break;
            m=&*next;
        }
        return m;
    }
    bool has(int slot)const{
        for(auto& m:items)if(m.slot==slot&&!m.window.popup)return true;
        return false;
    }
    bool send(int slot,const gui_packet& p,const std::string& text={}){
        auto& peer=peers[slot];
        if(peer.fd<0||peer.broken)return false;
        ssize_t n;
        iovec buffers[]={{const_cast<gui_packet*>(&p),sizeof p},
                         {const_cast<char*>(text.data()),text.size()}};
        msghdr msg{};
        msg.msg_iov=buffers;msg.msg_iovlen=text.empty()?1:2;
        do { n=::sendmsg(peer.fd,&msg,MSG_NOSIGNAL|MSG_DONTWAIT); }while(n<0&&errno==EINTR);
        if(n==ssize_t(sizeof p+text.size()))return true;
        if(p.type!=GUI_MOTION||errno!=EAGAIN)peer.broken=true;
        return false;
    }
    void drop(Key k){
        placement=true;
        if(copyOwner==k){
            if(pendingCopy)canvas::input::clipboard().decline(pendingCopy);
            pendingCopy=0;
            copyOwner={};
        }
        if(focused==k)focused={};
        if(suspended==k)suspended={};
        if(over==k)over={};
        if(held.key==k)held={};
        items.erase(std::remove_if(items.begin(),items.end(),
            [&](auto& m){return m.window.key==k;}),items.end());
    }
    void leave(){
        if(auto m=find(over))send(m->slot,packet(GUI_LEAVE));
        over={};
    }
    void cancel(){
        if(auto m=find(held.key);m&&held.sent){
            auto p=packet(GUI_BUTTON,m->id());
            p.code=held.button;
            p.x=p.y=-1;
            send(m->slot,p);
        }
        held={};
    }
    void focus(Key key){
        if(key==focused)return;
        if(auto last=find(focused))send(last->slot,packet(GUI_BLUR));
        focused={};
        if(auto m=find(key);m&&!m->window.minimized&&!m->window.popup&&send(m->slot,packet(GUI_FOCUS,m->id())))
            focused=key;
    }
    void place(UI& ui,Managed& m,bool first){
        auto& w=m.window;
        const auto a=workspace::usable(ui.model.runtime.discover().area);
        const int unitPad=std::max(1,px(ui,.25));
        const double fitScale=w.popup?1.:std::max(1.,ui.unit/(8.*m.density));
        const int width=int(std::ceil((m.frame.width*fitScale+(w.popup?0:2*unitPad))/ui.unit));
        const int height=int(std::ceil((m.frame.height*fitScale+(w.popup?0:unitPad))/ui.unit))+(w.popup?0:header);
        if(w.popup){
            if(auto parent=find(w.parent)){
                const Rect r=body(ui,parent->window);
                const auto& frame=parent->frame;
                const int x=int(std::lround((r.x-ui.left+double(m.offsetX)*parent->density*r.w/frame.width)/ui.unit));
                const int y=int(std::lround((r.y-ui.top+double(m.offsetY)*parent->density*r.h/frame.height)/ui.unit));
                w.box.w=std::clamp(int(std::ceil(double(width)*r.w/frame.width)),1,a.w);
                w.box.h=std::clamp(int(std::ceil(double(height)*r.h/frame.height)),1,a.h);
                w.box.x=std::clamp(x,0,a.w-w.box.w);
                w.box.y=std::clamp(y,a.y,a.y+a.h-w.box.h);
            }
            return;
        }
        if(w.maximized||held.key==w.key||m.resized)return;
        auto& b=w.box;
        const double fit=std::min({std::max(1.,30./width),double(a.w)/width,double(a.h-header)/(height-header)});
        b.w=std::clamp(int(std::lround(fit*width)),30,a.w);
        b.h=std::clamp(int(std::lround(fit*(height-header)))+header,10,a.h);
        if(first||!m.positioned){
            b.x=(a.w-b.w)/2;
            b.y=a.y+(a.h-b.h)/2;
            if(auto parent=find(w.parent)){
                auto base=parent->window.box;
                b.x=base.x+(base.w-b.w)/2;b.y=base.y+(base.h-b.h)/2;
            }else if(first){
                for(auto& other:items)if(other.window.key!=w.key&&!other.window.popup&&!other.window.minimized){
                    b.x+=m.slot==GUI_WX?15:-15;
                    break;
                }
            }
        }
        b=workspace::frame(b,a);
    }
    void reposition(UI& ui){
        for(auto& m:items)if(m.window.popup)place(ui,m,false);
    }
    bool configure(UI& ui,Managed& m){
        auto r=body(ui,m.window);
        auto p=packet(GUI_CONFIGURE,m.id());
        p.x=r.x;p.y=r.y;p.width=std::min(r.w,GUI_MAX_SIDE);p.height=std::min(r.h,GUI_MAX_SIDE);
        if(p.width*p.height>GUI_MAX_PIXELS)p.height=GUI_MAX_PIXELS/p.width;
        if(m.window.maximized)p.flags=GUI_MAXIMIZED;
        return send(m.slot,p);
    }
    bool action(UI& ui,Managed& m,Action action){
        auto& w=m.window;
        if(w.popup)return false;
        if(auto child=modal(&m);child!=&m){
            ui.windows.raise(child->window.key);
            focus(child->window.key);
            return action==Action::Activate;
        }
        placement|=w.minimized||action==Action::Minimize||action==Action::Maximize||action==Action::Restore;
        if(action==Action::Close){
            bool ok=send(m.slot,packet(GUI_CLOSE,m.id()));
            if(ok)m.closeRequested=true;
            std::fprintf(stderr,"LINUX close app=%s view=%u requested=%d\n",code(w.app),m.id(),ok);
            return ok;
        }
        if(action==Action::Minimize){
            if(w.minimized)return true;
            if(focused==w.key)focus({});
            w.minimized=true;
            for(auto& popup:items)if(popup.window.popup&&popup.slot==m.slot&&popup.window.parent==w.key)
                send(m.slot,packet(GUI_CLOSE,popup.id()));
            return send(m.slot,packet(GUI_HIDDEN,m.id()));
        }
        if(w.minimized){
            w.minimized=false;
            m.pending=true;
        }
        if(action==Action::Maximize||action==Action::Restore){
            if(m.flags&GUI_FIXED)return false;
            if(action==Action::Maximize&&!w.maximized){
                m.normal=w.box;
                w.box=workspace::usable(ui.model.runtime.discover().area);
                w.maximized=true;
            }else if(action==Action::Restore&&w.maximized){
                w.box=m.normal;w.maximized=false;
            }
            m.resized=m.positioned=true;
            configure(ui,m);reposition(ui);
        }
        ui.windows.raise(w.key);
        focus(w.key);
        return true;
    }

    bool receive(UI& ui,int slot,const gui_packet& p,int fd){
        auto& peer=peers[slot];
        auto app=catalog[slot];
        auto k=identity(slot,p.id);
        auto m=find(k);
        if(p.magic!=GUI_MAGIC||((fd>=0)!=(p.type==GUI_FRAME)))return false;
        switch(p.type){
        case GUI_STYLE_SAVED:
            if(slot!=GUI_TERMINAL||!p.id||(p.code!=0&&p.code!=1))return false;
            if(p.id==styleRequest){
                styleResponse=p.id;styleSaved=p.code==1;
                if(styleSaved)applied=requested;
            }
            return true;
        case GUI_READY:
            if(p.code!=slot)return false;
            std::fprintf(stderr,"LINUX ready app=%s compositor=wlroots\n",code(app));
            if(peer.status!=Status::Starting)peer.status=Status::Idle;
            return true;
        case GUI_RUNNING:
            peer.status=Status::Starting;
            peer.running=true;peer.closedLast=false;peer.exitCode=0;
            peer.deadline=Clock::now()+std::chrono::seconds(90);
            std::fprintf(stderr,"LINUX process app=%s backend=%s\n",code(app),p.code?"xwayland":"wayland");
            return true;
        case GUI_FAULT:
            std::fprintf(stderr,"LINUX failure app=%s stage=%d\n",code(app),p.code);
            return false;
        case GUI_EXIT:
            std::fprintf(stderr,"LINUX exit app=%s code=%d\n",code(app),p.code);
            peer.running=false;peer.exitCode=p.code;
            peer.status=has(slot)?Status::Running:withoutWindows(false,p.code,peer.closedLast);
            peer.deadline={};
            return true;
        case GUI_MAP:
            if(p.id<=peer.newest||peer.mapped.size()>=GUI_MAX_WINDOWS)return false;
            peer.newest=p.id;
            peer.mapped.insert(p.id);
            return true;
        case GUI_GONE:
            if(!peer.mapped.erase(p.id))return false;
            if(m){
                std::fprintf(stderr,"LINUX unmapped app=%s view=%u popup=%d\n",code(app),p.id,m->window.popup);
                // GUI_EXIT may arrive before or after the last GUI_GONE.
                if(!m->window.popup)peer.closedLast=m->closeRequested;
                drop(k);
            }
            if(!has(slot)&&peer.status==Status::Running)
                peer.status=withoutWindows(peer.running,peer.exitCode,peer.closedLast);
            return true;
        case GUI_COPY_WAIT:
            if(p.code<=0||p.code>GUI_EDIT_WAIT_MS||p.value<=0)return false;
            if(m&&k==copyOwner&&p.value==pendingCopy)
                canvas::input::clipboard().queued(p.value,std::chrono::milliseconds(p.code));
            return true;
        case GUI_MOVE:
        case GUI_RESIZE:
            if(m&&held.key==k&&held.sent&&held.button==BTN_LEFT&&!m->window.popup&&
               !m->window.maximized&&(p.type==GUI_MOVE||!m->window.fixedSize)){
                held.action=p.type==GUI_MOVE?"linux/drag":"linux/resize";
                held.edges=p.code;
            }
            return true;
        case GUI_MINIMIZE:
        case GUI_MAXIMIZE:
            if(m&&m->window.key==focused)
                action(ui,*m,p.type==GUI_MINIMIZE?Action::Minimize:p.code?Action::Maximize:Action::Restore);
            return true;
        case GUI_FRAME:
            if(!peer.mapped.count(p.id))return false;
            break;
        default:return false;
        }
        auto pixels=importFrame(p,fd);
        if(!pixels||p.value<1||p.value>3)return false;
        bool first=!m;
        if(first){
            items.push_back({});
            m=&items.back();
            m->slot=slot;
            m->window={k,{},label(app),app};
            m->window.popup=p.flags&GUI_POPUP;
            m->window.parent=identity(slot,p.parent);
            if(m->window.popup&&(!p.parent||p.parent==p.id||!find(m->window.parent)))return false;
        }
        if(p.serial<=m->frame.serial||m->window.popup!=bool(p.flags&GUI_POPUP))return false;
        auto& w=m->window;
        const auto old=w.box;
        m->flags=p.flags;m->offsetX=p.x;m->offsetY=p.y;m->density=p.value;
        w.fixedSize=p.flags&GUI_FIXED;
        w.modal=(p.flags&GUI_MODAL)&&w.parent;
        m->frame={pixels,p.serial,p.width,p.height,{}};
        m->pending=true;
        place(ui,*m,first);
        if(!w.popup){
            placement|=first||w.box.x!=old.x||w.box.y!=old.y||w.box.w!=old.w||w.box.h!=old.h;
            reposition(ui);
        }
        if(first){
            peer.deadline={};
            peer.status=Status::Running;
            if(!w.popup&&ui.panel==demo::Panel::None&&!ui.typing&&!ui.reading&&!held.key){
                ui.windows.raise(k);
            }
        }
        return true;
    }
    bool drain(UI& ui,int slot){
        auto& peer=peers[slot];
        if(peer.fd<0)return false;
        bool changed=false;
        for(int i=0;i<32&&!peer.broken;++i){
            gui_packet p{};
            char text[GUI_TEXT_LIMIT];
            iovec io[]={{&p,sizeof p},{text,sizeof text}};
            union {cmsghdr align;char bytes[CMSG_SPACE(sizeof(int)*2)];} control{};
            msghdr msg{};
            msg.msg_iov=io;msg.msg_iovlen=2;
            msg.msg_control=control.bytes;msg.msg_controllen=sizeof control;
            auto n=recvmsg(peer.fd,&msg,MSG_CMSG_CLOEXEC|MSG_DONTWAIT);
            if(n<0&&(errno==EAGAIN||errno==EINTR))break;
            int fd=-1;
            bool copy=p.type==GUI_SELECTION;
            bool valid=n>=ssize_t(sizeof p)&&!(msg.msg_flags&(MSG_CTRUNC|MSG_TRUNC));
            if(copy)valid=valid&&p.magic==GUI_MAGIC&&p.value>0&&p.code>0&&
                p.code<=GUI_TEXT_LIMIT&&n==ssize_t(sizeof p)+p.code;
            else valid=valid&&n==sizeof p;
            if(n>0)for(auto c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
                if(c->cmsg_type!=SCM_RIGHTS||c->cmsg_level!=SOL_SOCKET||c->cmsg_len<CMSG_LEN(sizeof(int))){
                    valid=false;continue;
                }
                auto count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
                for(size_t j=0;j<count;++j){
                    int handle;
                    std::memcpy(&handle,CMSG_DATA(c)+j*sizeof(int),sizeof(int));
                    if(fd<0)fd=handle;
                    else{close(handle);valid=false;}
                }
            }
            if(copy&&valid&&fd<0){
                if(p.value==pendingCopy&&identity(slot,p.id)==copyOwner&&find(copyOwner)){
                    pendingCopy=0;
                    canvas::input::clipboard().deliver(p.value,std::string(text,p.code));
                }
            }else if(copy||!valid||!receive(ui,slot,p,fd))peer.broken=true;
            if(fd>=0)close(fd);
            changed=true;
        }
        if(peer.broken){
            close(peer.fd);peer.fd=-1;
            for(;;){
                auto i=std::find_if(items.begin(),items.end(),[&](auto& m){return m.slot==slot;});
                if(i==items.end())break;
                drop(i->window.key);
            }
            peer.status=Status::Failed;
            std::fprintf(stderr,"LINUX disconnected app=%s\n",code(catalog[slot]));
            changed=true;
        }else if(peer.status==Status::Starting&&Clock::now()>peer.deadline){
            peer.status=Status::Background;
            changed=true;
        }
        return changed;
    }
    void gesture(UI& ui,Managed& m,int x,int y){
        auto& w=m.window;
        if(w.maximized||w.popup)return;
        const auto a=workspace::usable(ui.model.runtime.discover().area);
        const int dx=int(std::lround((x-held.x)/ui.unit)),dy=int(std::lround((y-held.y)/ui.unit));
        auto b=held.origin;
        if(held.action=="linux/drag"){
            b.x=canvas::workspace::snap(b.x+dx,0,a.w-b.w);
            b.y=canvas::workspace::snap(b.y+dy,a.y,a.y+a.h-b.h);
        }else if(held.action=="linux/resize"&&!w.fixedSize){
            int edge=held.edges;
            if(!edge)edge=10;
            if(edge&8)b.w=canvas::workspace::snap(b.w+dx,30,a.w-b.x);
            if(edge&2)b.h=canvas::workspace::snap(b.h+dy,10,a.y+a.h-b.y);
            if(edge&4){
                int end=b.x+b.w;
                b.x=canvas::workspace::snap(b.x+dx,0,end-30);b.w=end-b.x;
            }
            if(edge&1){
                int end=b.y+b.h;
                b.y=canvas::workspace::snap(b.y+dy,a.y,end-10);b.h=end-b.y;
            }
            m.resized=true;
        }else return;
        m.positioned=true;
        w.box=b;
        reposition(ui);
    }
    void pointer(Managed& m,int type,int x,int y,int button=0,int value=0){
        auto& f=m.shown;
        if(!f.data||f.body.w<1||f.body.h<1)return;
        auto p=packet(type,m.id());
        p.x=int(std::floor(double(x-f.body.x)*f.width/f.body.w));
        p.y=int(std::floor(double(y-f.body.y)*f.height/f.body.h));
        p.serial=f.serial;
        p.code=button;
        p.value=value;
        send(m.slot,p);
    }
};

LinuxHost::LinuxHost()=default;
LinuxHost::~LinuxHost()=default;
void LinuxHost::start(UI& ui){
    const auto flag=getenv("AIOS_LINUX");
    if(!flag||std::strcmp(flag,"1")||!ui.cloud)return;
    unsetenv("AIOS_LINUX");
    state=std::make_unique<Impl>();
    ui.windows.external=this;
    ui.linuxHost=this;
    state->width=ui.W;
    state->height=ui.H-px(ui,workspace::top);
    state->scale=std::clamp(int(std::lround(100.*ui.unit/8)),100,300);
    const bool desktop=getenv("AIOS_APP_DESKTOP")!=nullptr;
    const int limit=getenv("AIOS_APP_LIBRARY")?GUI_COUNT:GUI_USER;
    for(int i=desktop?GUI_TERMINAL:0;i<limit;++i){
        int fd=GUI_FIRST+i,type=0;
        socklen_t size=sizeof type;
        if(!getsockopt(fd,SOL_SOCKET,SO_TYPE,&type,&size)&&type==SOCK_SEQPACKET){
            fcntl(fd,F_SETFD,FD_CLOEXEC);
            state->peers[i].fd=fd;
        }
    }
}

int LinuxHost::fd(int slot)const{return state?state->peers[slot].fd:-1;}
bool LinuxHost::tick(UI& ui){
    if(!state)return false;
    bool changed=false;
    if(ui.panel!=demo::Panel::None||ui.typing||ui.reading)blur();
    for(int i=0;i<GUI_COUNT;++i)changed|=state->drain(ui,i);
    return changed;
}
// Make a new frame the keyboard target only after publishing its pixels.
// Preserve an intentional blur when the user clicks empty space.
bool LinuxHost::syncFocus(UI& ui,Key previous){
    if(!state)return false;
    auto& s=*state;
    const Key top=ui.windows.focused();
    if(ui.dock.keys||ui.dock.showing()||ui.panel!=demo::Panel::None||ui.typing||ui.reading){
        if(s.focused){s.suspended=s.focused;s.focus({});}
        return false;
    }
    const bool activate=top!=previous||(top&&top==s.suspended);
    s.suspended={};
    if(!activate||s.held.key)return false;
    const auto before=s.focused;
    s.focus(top.kind==Kind::Linux?top:Key{});
    return s.focused&&s.focused!=before;
}
bool LinuxHost::arrangementFrame(Key key,Placement& p) const{
    auto m=state?state->find(key):nullptr;
    if(!m||m->closeRequested||m->window.minimized||m->window.popup||
       m->window.modal||!m->shown.body.w)return false;
    p={m->window.box,m->normal,m->window.maximized};
    return true;
}
void LinuxHost::arrangeFrame(UI& ui,Key key,Placement p){
    auto& m=*state->find(key); // validated on the same display thread
    m.window.box=p.box;m.normal=p.normal;m.window.maximized=p.full;
    m.positioned=m.resized=true;
    state->configure(ui,m);
    state->reposition(ui);
}
bool LinuxHost::takePlacementChange(){
    if(!state||!state->placement)return false;
    state->placement=false;
    return true;
}
bool LinuxHost::captured()const{return state&&state->held.key;}
bool LinuxHost::placing()const{
    return captured()&&(state->held.action=="linux/drag"||state->held.action=="linux/resize");
}
void LinuxHost::collect(vector<Window>& stack,std::array<Status,unsigned(App::Count)>& status)const{
    for(int i=0;i<GUI_COUNT;++i)status[unsigned(catalog[i])]=state->peers[i].status;
    for(auto& m:state->items)stack.push_back(m.window);
}
bool LinuxHost::launch(App app){
    if(!state)return false;
    for(int i=0;i<GUI_COUNT;++i)if(catalog[i]==app){
        auto& peer=state->peers[i];
        auto p=packet(GUI_LAUNCH);
        p.width=state->width;p.height=state->height;p.value=state->scale;
        if(state->has(i)||peer.status==Status::Absent||peer.status==Status::Starting||
           peer.status==Status::Background||!state->send(i,p))return false;
        peer.status=Status::Starting;
        peer.deadline=Clock::now()+std::chrono::seconds(90);
        return true;
    }
    return false;
}
bool LinuxHost::withdrawn(Key key)const{
    // The target was a presented window at submission. Only GUI_GONE erases
    // its mapping. A transport failure also drops pixels but cannot confirm.
    const auto slot=key.id>>32;
    const auto id=uint32_t(key.id);
    if(!state||slot>=GUI_COUNT||!id||identity(int(slot),id)!=key)return false;
    const auto& peer=state->peers[slot];
    return peer.fd>=0&&!peer.broken&&id<=peer.newest&&!peer.mapped.count(id);
}
bool LinuxHost::manage(UI& ui,Key key,Action action){
    if(auto m=state->find(key))return state->action(ui,*m,action);
    return false;
}
void LinuxHost::blur(){
    if(!state)return;
    state->suspended={};
    state->cancel();
    state->leave();
    state->focus({});
}
bool LinuxHost::accepts(Key key,int x,int y)const{
    auto m=state->find(key);
    return m&&m->shown.sample(x,y)>>24;
}

void LinuxHost::paint(UI& ui,Key key){
    auto m=state->find(key);
    if(!m||!m->frame.data)return;
    auto& w=m->window;
    auto& f=m->frame;
    Rect r=ui.physical(w.box);
    f.body=body(ui,w);
    if(r.w<=0||r.h<=0||f.body.w<=0||f.body.h<=0)return;
    m->painted=true;
    if(w.popup){
        blit(ui,f,r,0);
        ui.hits.push_back({r,"linux/content"});
        return;
    }
    const int radius=px(ui,2),size=px(ui,header);
    // Keep all client pixels and coordinates intact. On a floating window
    // the host controls live on a short tab, not another title bar.
    const int width=w.maximized?r.w:std::min(r.w,px(ui,12+(w.fixedSize?2:3)*buttonWidth));
    const Rect bar{r.x+(r.w-width)/2,r.y,width,size};
    const int rise=w.maximized?0:size-1;
    const Rect frame{r.x,r.y+rise,r.w,r.h-rise};
    const int target=px(ui,buttonWidth);
    Rect close{bar.x+bar.w-target-1,bar.y+1,target-1,size-2};
    Rect hide{close.x-target,bar.y+1,target-1,size-2};
    Rect fit{},grip{};
    if(!w.fixedSize){
        fit={hide.x-target,bar.y+1,target-1,size-2};
        if(!w.maximized)grip={r.x+r.w-px(ui,3),r.y+r.h-px(ui,3),px(ui,3),px(ui,3)};
    }
    native::FramePainter<UI> painter(ui);
    const bool active=ui.windows.pendingFocus()==key;
    const int corner=px(ui,1.45);
    const Rect cap{bar.x,bar.y,bar.w,bar.h+corner};
    if(!w.maximized)painter.framePanel(cap,active,corner,corner-1);
    painter.window(frame,f.body,active,[&]{blit(ui,f,frame,radius);},false);
    const int side=px(ui,2.1);
    drawAppIcon(ui,w.app,{bar.x+px(ui,1.15),bar.y+(size-side)/2,side,side});
    const int end=(fit.w?fit:hide).x;
    const int x=w.maximized?r.cx():(bar.x+px(ui,3.7)+end)/2;
    const int h=std::max(2,px(ui,.4)),half=px(ui,w.maximized?3.6:2.6);
    ui.box({x-half,bar.y+(size-h)/2,2*half,h},ui.darkChrome?0x6982a1:0xb5c4da,h/2);
    // On entry reveal the familiar symbols without moving the buttons.
    if(w.maximized||bar.contains(ui.mx,ui.my))painter.controls(r,fit,hide,close,grip,w.maximized);
    else{
        auto dot=[&](Rect button,RGB tint){
            if(!button.w)return;
            const int d=px(ui,1.47);
            ui.box({button.cx()-d/2,button.cy()-d/2,d,d},tint,d/2);
        };
        dot(fit,0x35b586);
        dot(hide,0xe7ab38);
        dot(close,0xf16c68);
        painter.controls(r,{},{},{},grip);
    }
    auto hit=[&](Rect area,const char* name){
        if(area.w)ui.hits.push_back({area,name,0,0,0,0,w.maximized?r:cap,w.maximized?radius:corner});
    };
    hit(bar,"linux/drag");
    ui.hits.push_back({f.body,"linux/content",0,0,0,0,frame,radius});
    if(grip.w)ui.hits.push_back({grip,"linux/resize",0,0,0,0,frame,radius});
    hit(fit,"linux/maximize");
    hit(hide,"linux/hide");
    hit(close,"linux/close");
}

void LinuxHost::presented(bool ok){
    for(auto& m:state->items){
        if(!ok||!m.painted||m.window.minimized||!m.frame.body.w){m.shown={};m.painted=false;continue;}
        m.painted=false;
        m.shown=m.frame;
        if(!m.pending)continue;
        auto p=packet(GUI_SHOWN,m.id());
        p.serial=m.shown.serial;
        if(!state->send(m.slot,p))continue;
        m.pending=false;
        if(!m.announced){
            const auto& w=m.window;
            std::fprintf(stderr,"LINUX presented app=%s view=%u backend=%s popup=%d fixed=%d buffer=%dx%d box=%d,%d,%d,%d\n",
                code(w.app),m.id(),m.flags&GUI_X11?"xwayland":"wayland",w.popup,w.fixedSize,
                m.shown.width,m.shown.height,w.box.x,w.box.y,w.box.w,w.box.h);
            m.announced=true;
        }
    }
}

std::string LinuxHost::inputFocus() const {
    if(!state||!state->focused)return {};
    auto m=state->find(state->focused);
    return m&&m->shown.data?state->focused.token():std::string{};
}

bool LinuxHost::terminalFocused()const{
    if(!state)return false;
    auto m=state->find(state->focused);
    return m&&m->shown.data&&m->slot==GUI_TERMINAL;
}
bool LinuxHost::terminalReady()const{
    return state&&fd(GUI_TERMINAL)>=0&&!state->peers[GUI_TERMINAL].broken&&
        state->peers[GUI_TERMINAL].status!=Status::Absent;
}
LinuxHost::Appearance LinuxHost::terminalStyle()const{
    return state?state->applied:Appearance{};
}
unsigned LinuxHost::appearance(Appearance style){
    if(!terminalReady()||style.theme<0||style.theme>3||style.points<10||style.points>28||
       style.cursor<0||style.cursor>2)return 0;
    auto p=packet(GUI_TERMINAL_STYLE);
    p.code=style.theme;p.value=style.points;p.x=style.cursor;
    if(!++state->styleRequest)++state->styleRequest;
    state->requested=style;p.serial=state->styleRequest;
    return state->send(GUI_TERMINAL,p)?p.serial:0;
}
int LinuxHost::styleReceipt(unsigned id)const{
    if(!id||!terminalReady()||id!=state->styleRequest)return -1;
    if(state->styleResponse!=id)return 0;
    return state->styleSaved?1:-1;
}
bool LinuxHost::installed(unsigned slot,const std::string& label){
    if(!state||slot>=installedLabels.size()||label.empty()||label.size()>64)return false;
    auto& peer=state->peers[GUI_USER+slot];
    if(peer.fd<0||peer.broken||peer.status!=Status::Absent)return false;
    installedLabels[slot]=label;
    peer.status=Status::Idle;
    return true;
}
bool LinuxHost::transfer(const canvas::native::Input& e){
    using Event=canvas::native::Input;
    if(!state||!e.transfer())return false;
    auto& s=*state;
    auto m=s.find(s.focused);
    if(!m||!m->shown.data||m->window.minimized)return false;
    auto p=packet(e.type==Event::Text?GUI_TEXT:e.type==Event::Paste?GUI_PASTE:
                  e.type==Event::Copy?GUI_COPY:GUI_CUT,m->id());
    if(e.selection()){
        if(e.value<=0)return false;
        p.value=e.value;
    }else{
        if(!canvas::input::cleanText(e.text)||e.text.size()>GUI_TEXT_LIMIT)return false;
        p.code=int(e.text.size());
    }
    if(!s.send(m->slot,p,e.text)){
        if(e.selection())canvas::input::clipboard().decline(e.value);
        return false;
    }
    if(e.selection()){
        s.pendingCopy=e.value;
        s.copyOwner=s.focused;
    }
    return true;
}

bool LinuxHost::input(UI& ui,const Input& e,bool& redraw){
    if(!state||ui.panel!=demo::Panel::None||ui.typing||ui.reading)return false;
    auto& s=*state;
    if(e.type==Input::Key||e.type==Input::KeyRepeat||e.type==Input::KeyUp){
        if(e.value>=KEY_F1&&e.value<=KEY_F7){
            if(e.type==Input::Key)blur();
            return false;
        }
        auto m=s.find(s.focused);
        if(!m||!m->shown.data)return false;
        if(e.type!=Input::KeyRepeat){
            auto p=packet(GUI_KEY,m->id());
            p.code=e.value;p.value=e.type==Input::Key;
            if(e.mods&canvas::input::capsMask)p.flags|=GUI_CAPS;
            if(e.mods&canvas::input::numMask)p.flags|=GUI_NUM;
            s.send(m->slot,p);
        }
        redraw=false;
        return true;
    }
    const bool down=e.type==Input::Down||e.type==Input::RightDown;
    const bool up=e.type==Input::Up||e.type==Input::RightUp;
    const bool move=e.type==Input::Move;
    const int button=e.type==Input::RightDown||e.type==Input::RightUp?BTN_RIGHT:BTN_LEFT;
    const auto hit=ui.hit(e.x,e.y);
    auto& g=s.held;
    if(auto m=s.find(g.key)){
        ui.mx=e.x;ui.my=e.y;
        if(move){
            const auto before=m->window.box;
            if(g.action=="linux/content")s.pointer(*m,GUI_MOTION,e.x,e.y);
            else s.gesture(ui,*m,e.x,e.y);
            const auto b=m->window.box;
            if(ui.hostCursor&&before.x==b.x&&before.y==b.y&&before.w==b.w&&before.h==b.h)
                redraw=false;
        }else if(up&&button==g.button){
            const auto w=m->window;
            if(g.sent)s.pointer(*m,GUI_BUTTON,e.x,e.y,g.button,0);
            if(g.action=="linux/drag"||g.action=="linux/resize"){
                s.gesture(ui,*m,e.x,e.y);
                if(g.action=="linux/resize"||m->flags&GUI_X11)s.configure(ui,*m);
                s.placement=true;
                const auto b=m->window.box;
                std::fprintf(stderr,"LINUX geometry app=%s view=%u box=%d,%d,%d,%d\n",code(w.app),m->id(),b.x,b.y,b.w,b.h);
            }else if(hit.window==g.key&&hit.action==g.action){
                if(g.action=="linux/close")s.action(ui,*m,Action::Close);
                if(g.action=="linux/hide")s.action(ui,*m,Action::Minimize);
                if(g.action=="linux/maximize")s.action(ui,*m,w.maximized?Action::Restore:Action::Maximize);
            }
            g={};
        }
        return true;
    }
    auto m=s.find(hit.window);
    if(s.over&&(hit.window!=s.over||hit.action!="linux/content"))s.leave();
    if(!m){
        if(down||e.type==Input::Wheel)s.focus({});
        return false;
    }
    ui.mx=e.x;ui.my=e.y;
    if(auto child=s.modal(m);child!=m){
        if(down){ui.windows.raise(child->window.key);s.focus(child->window.key);}
        return true;
    }
    const bool entered=s.over!=hit.window;
    if(hit.action=="linux/content")s.over=hit.window;
    if(down||e.type==Input::Wheel){
        Key root=m->window.key;
        for(int i=0;i<GUI_MAX_WINDOWS;++i){
            auto v=s.find(root);
            if(!v||!v->window.popup)break;
            root=v->window.parent;
        }
        ui.windows.raise(root);
        s.focus(root);
    }
    if(down){
        const bool client=hit.action=="linux/content";
        g={hit.window,hit.action,e.x,e.y,button,0,m->window.box,client};
        if(client)s.pointer(*m,GUI_BUTTON,e.x,e.y,button,1);
    }else if(hit.action=="linux/content"){
        if(move){
            s.pointer(*m,GUI_MOTION,e.x,e.y);
            // Clear the hover symbols once when leaving the grab tab. Moves
            // within the application continue to avoid a full redraw.
            if(ui.hostCursor&&!entered)redraw=false;
        }else if(e.type==Input::Wheel)s.pointer(*m,GUI_SCROLL,e.x,e.y,0,e.value);
    }
    return true;
}
} // namespace canvas::wm
