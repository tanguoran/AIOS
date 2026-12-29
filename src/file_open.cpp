// Local preview and installation stay on the desktop. Only an explicit
// attachment submission may forward a separate Core-verified byte snapshot.
#include "file_open.hpp"
#include "app_install.hpp"
#include "canvas_core.hpp"
#include "file_blocks.hpp"
#include "cloud_media.hpp"
#include "protocol_ui.hpp"
#ifdef AIOS_ORBIT
#include "linux_host.hpp"
#endif
#include <atomic>
#include <fcntl.h>
#include <nlohmann/json.hpp>
#include <pthread.h>
#include <sys/mman.h>
#include <linux/input-event-codes.h>
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_MAX_DIMENSIONS 8192
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

namespace demo::opening {
namespace {
using Json=nlohmann::json;
using canvas::Input;
using apps::Op;
using apps::Error;

string diagnostic(Error e){
    switch(e){
        case Error::Invalid:return "安装包不完整或格式无效，请重新下载。";
        case Error::Arch:
#ifdef __aarch64__
            return "架构不匹配，请下载 ARM64（arm64）版本。";
#else
            return "架构不匹配，请下载 x86-64（amd64）版本。";
#endif
        case Error::Large:return "安装包上限 512 MiB，解包后上限 1.5 GiB。";
        case Error::Unsupported:return "没有可用的 Linux 图形入口。暂不支持脚本安装或系统服务。";
        case Error::Already:return "此应用已安装。可从 F7「全部应用」打开。";
        case Error::Full:return "已达到本机 6 个安装位置的上限。";
        case Error::Storage:return "无法写入应用区，请检查文件卷和剩余空间。";
        case Error::Changed:return "文件或确认已失效，请重新打开。";
        case Error::Library:return "运行环境缺少应用依赖的共享库，未安装。";
        default:return "安装服务已断开，请重新启动后在程序坞检查。";
    }
}
string extension(const string& name){
    auto dot=name.rfind('.');
    string ext=dot==string::npos?"":name.substr(dot+1);
    for(auto& ch:ext)if(ch>='A'&&ch<='Z')ch+='a'-'A';
    return ext;
}
string caption(const apps::Info& info){
    string name=info.name;
    if(name=="google-chrome-stable")return "Google Chrome";
    if(name=="netsurf-gtk")return "NetSurf";
    if(name=="l3afpad")return "L3afpad";
    return name;
}
struct Reader {
    Entry source;
    bool package=false,recheck=false,started=false,raw=false;
    std::atomic<bool> stop{false},finished{false};
    std::atomic<uint64_t> count{0};
    int fd=-1;
    int w=0,h=0;
    string reason,text;
    std::vector<uint32_t> pixels;
    pthread_t thread{};
    canvas::CoreClient core;
    ~Reader(){
        stop=true;
        if(started)pthread_join(thread,nullptr);
        if(fd>=0)close(fd);
    }
    Json call(const Json& q,int attach=-1){
        auto j=Json::parse(core.files(q.dump(-1,' ',true),attach),nullptr,false);
        if(!j.is_object()||j.value("status","")!="ok")return Json::object();
        return j;
    }
    bool current(){
        auto r=call({{"op","node.stat"},{"node_ref",source.id}});
        if(!r.contains("node")||!r["node"].is_object())return false;
        auto& item=r["node"];
        return item.value("node_ref","")==source.id&&item.value("name","")==source.name&&
            item.value("parent_ref","")==source.parent&&!item.contains("trashed")&&
            item.value("node_rev",int64_t(-1))==source.revision&&
            item.value("content_rev",int64_t(-1))==source.content&&item.value("bytes",int64_t(-1))==source.bytes;
    }
    string preview(){
        auto* ptr=reinterpret_cast<const stbi_uc*>(text.data());
        int channels;
        if(stbi_info_from_memory(ptr,int(text.size()),&w,&h,&channels)){
            if(w<1||h<1||int64_t(w)*h>16000000)return "图片尺寸超出预览范围。";
            auto* data=stbi_load_from_memory(ptr,int(text.size()),&w,&h,&channels,STBI_rgb_alpha);
            if(!data)return "图片无法解码。";
            pixels.resize(w*h);
            for(size_t i=0;i<pixels.size();++i){
                auto* p=data+i*4;
                unsigned rgb=(unsigned(p[0])<<16)|(unsigned(p[1])<<8)|p[2];
                pixels[i]=canvas::blend(0xffffff,rgb,p[3]);
            }
            stbi_image_free(data);
            text.clear();
            return {};
        }
        if(text.rfind("\xef\xbb\xbf",0)==0)text.erase(0,3);
        std::string_view part(text);
        while(!part.empty()){
            auto next=part.find_first_of("\r\n\t");
            if(!aios::valid_text(part.substr(0,next)))
                return "暂不支持这一格式。可预览 UTF-8 文本、PNG 和 JPEG 图片。";
            if(next==part.npos)break;
            part.remove_prefix(next+1);
        }
        text=canvas::input::normalize(text,true);
        return {};
    }
    string read(){
        if(!current())return diagnostic(Error::Changed);
        if(recheck)return {};
        fd=memfd_create("aios-open",MFD_CLOEXEC|MFD_ALLOW_SEALING);
        if(fd<0||ftruncate(fd,source.bytes)||fcntl(fd,F_ADD_SEALS,aios::files::fixed))
            return "无法准备文件读取缓冲区。";
        auto r=call({{"op","read.open"},{"node_ref",source.id}});
        auto stream=r.value("stream_ref","");
        if(stream.empty())return "文件无法读取，请检查文件卷。";
        struct End {
            Reader& self;string& stream;
            ~End(){self.call({{"op","read.close"},{"stream_ref",stream}});}
        } guard{*this,stream};
        auto block=std::min<int64_t>(aios::files::block_limit,r.value("max_block",0));
        if(block<1||r.value("bytes",int64_t(-1))!=source.bytes||r.value("content_rev",int64_t(-1))!=source.content)
            return diagnostic(Error::Changed);
        for(int64_t i=0;i<source.bytes;){
            if(stop)return {};
            auto len=std::min(source.bytes-i,block);
            auto reply=call({{"op","read.block"},{"stream_ref",stream},{"offset",i},{"length",len}},fd);
            if(reply.value("offset",int64_t(-1))!=i||reply.value("length",int64_t(-1))!=len)
                return "文件读取中断或校验失败。";
            i+=len;count=i;
        }
        if(stop)return {};
        if(!current())return diagnostic(Error::Changed);
        if(fcntl(fd,F_ADD_SEALS,aios::files::frozen)<0)return "无法锁定所选文件版本。";
        if(raw||!package){
            text.resize(source.bytes);
            if(pread(fd,text.data(),text.size(),0)!=source.bytes)return "文件读取中断。";
            close(fd);fd=-1;
            return raw?string{}:preview();
        }
        return {};
    }
    bool start(const Entry& e,bool check){
        source=e;package=extension(e.name)=="deb";recheck=check;
        started=pthread_create(&thread,nullptr,[](void* data)->void* {
            auto& job=*static_cast<Reader*>(data);
            job.reason=job.read();
            job.finished=true;
            return nullptr;
        },this)==0;
        return started;
    }
};
}
struct Manager::Impl {
    UI& ui;
    View v;
    std::unique_ptr<Reader> reader,attachment;
    int channel=-1;
    unsigned serial=0,launchSlot=apps::capacity;
    bool online=false;
    string pressed;
    folder::Time deadline{},nextPaint{};
#ifdef AIOS_ORBIT
    canvas::wm::LinuxHost* host=nullptr;
#endif
    explicit Impl(UI& u):ui(u){}
    ~Impl(){if(channel>=0)close(channel);}
    void error(const string& why){
        v.stage=Stage::Error;v.reason=why;
        pressed.clear();deadline={};
    }
    bool transmit(Op op,int fd=-1){
        if(channel>=0&&apps::send(channel,{apps::magic,op,serial},fd))return true;
        error(diagnostic(Error::Timeout));return false;
    }
    void closeView(){
        if(v.stage==Stage::Install)return;
        if(reader)reader->stop=true;
        if(v.stage==Stage::Check||v.stage==Stage::Confirm||(reader&&reader->recheck))transmit(Op::Cancel);
        ui.panel=Panel::None;ui.fileView=nullptr;pressed.clear();v={};deadline={};
    }
    void begin(bool check){
        v.stage=Stage::Read;
        v.progress=0;
        reader=std::make_unique<Reader>();
        if(!reader->start(v.source,check)){
            error("后台读取器暂不可用。");reader.reset();
        }
    }
    void open(Entry source){
        ui.panel=Panel::File;ui.fileView=&v;
        ui.focus.clear();ui.ime.reset();ui.dock.fold();
        v={};v.source=std::move(source);v.online=online;
        if(!++serial)++serial;
        auto ext=extension(v.source.name);
        if(reader){error("正在结束上一次读取，请稍后重试。");return;}
        if(ext=="deb"){
            if(channel<0){error("安装需要 Linux 运行环境和可写的「我的文件」卷。");return;}
            if(v.source.bytes<=0){error(diagnostic(Error::Invalid));return;}
            if(uint64_t(v.source.bytes)>apps::maxBytes){error(diagnostic(Error::Large));return;}
        }else if(v.source.bytes>32*1024*1024){
            error("本机预览支持 32 MiB 以内的文本和图片。");return;
        }
        begin(false);
    }
    void action(const string& command){
        if(command=="open/close"){closeView();return;}
        if(command=="open/install"&&v.stage==Stage::Confirm&&!reader){
            begin(true);return;
        }
#ifdef AIOS_ORBIT
        if(command=="open/run"&&v.stage==Stage::Installed&&host&&v.slot<apps::capacity){
            launchSlot=v.slot;
            closeView();
            return;
        }
#endif
        if(v.stage!=Stage::Text)return;
        if(command=="open/next"&&v.end>v.begin&&v.end<v.text.size()){
            v.previous.push_back(v.begin);v.begin=v.end;
        }else if(command=="open/prev"&&!v.previous.empty()){
            v.begin=v.previous.back();v.previous.pop_back();
        }
    }
    bool input(const Input& e,bool& redraw){
        if(ui.panel!=Panel::File)return false;
        redraw=true;
        if(e.type==Input::Cancel){pressed.clear();return true;}
        if(e.type==Input::Key){
            if(e.value==KEY_ESC)closeView();
            else if(e.value==KEY_RIGHT||e.value==KEY_PAGEDOWN)action("open/next");
            else if(e.value==KEY_LEFT||e.value==KEY_PAGEUP)action("open/prev");
        }else if(e.type==Input::Wheel)action(e.value<0?"open/next":"open/prev");
        else if(e.type==Input::Down)pressed=ui.hit(e.x,e.y).action;
        else if(e.type==Input::Up){
            auto cmd=std::exchange(pressed,{});
            if(!cmd.empty()&&ui.hit(e.x,e.y).action==cmd)action(cmd);
        }
        return true;
    }
    void readDone(Reader& r){
        if(!r.reason.empty()){
            if(r.recheck)transmit(Op::Cancel);
            error(r.reason);return;
        }
        if(r.package){
            if(!transmit(r.recheck?Op::Confirm:Op::Probe,r.fd))return;
            v.stage=r.recheck?Stage::Install:Stage::Check;
            v.progress=0;
            deadline=folder::Clock::now()+std::chrono::seconds(r.recheck?600:60);
        }else{
            v.pixels=std::move(r.pixels);v.text=std::move(r.text);v.w=r.w;v.h=r.h;
            v.stage=v.pixels.empty()?Stage::Text:Stage::Image;
        }
    }
    bool tick(Entry source){
        bool changed=false;
        const auto now=folder::Clock::now();
        if(reader&&reader->finished){
            if(!reader->stop&&ui.panel==Panel::File){readDone(*reader);changed=true;}
            reader.reset();
        }else if(reader&&!reader->stop&&now>=nextPaint){
            v.progress=reader->count.load();
            nextPaint=now+std::chrono::milliseconds(125);changed=true;
        }
        if(!source.id.empty()&&ui.panel==Panel::None){open(std::move(source));changed=true;}
        for(int n=0;channel>=0&&n<32;++n){
            apps::Message m;
            int got=apps::receive(channel,m);
            if(got==0)break;
            if(got<0){
                close(channel);channel=-1;
                if(ui.panel==Panel::File&&(v.stage==Stage::Check||v.stage==Stage::Install||v.stage==Stage::Confirm))
                    error(diagnostic(Error::Timeout));
                return true;
            }
            if(m.op==Op::Catalog||m.op==Op::Done||m.op==Op::Existing){
                if(m.slot>=apps::capacity||!apps::valid(m.info))continue;
#ifdef AIOS_ORBIT
                if(host)changed|=host->installed(m.slot,caption(m.info));
#endif
                if(m.op==Op::Catalog)continue;
            }
            if(m.token!=serial||ui.panel!=Panel::File)continue;
            if(m.op==Op::Failed){error(diagnostic(m.error));}
            else if(m.op==Op::Preview&&v.stage==Stage::Check&&apps::valid(m.info)){
                v.info=m.info;v.stage=Stage::Confirm;
                deadline=now+std::chrono::seconds(290);
            }else if(m.op==Op::Progress&&v.stage==Stage::Install){
                v.progress=m.info.bytes;
            }else if((m.op==Op::Done&&v.stage==Stage::Install)||(m.op==Op::Existing&&v.stage==Stage::Check)){
                v.existing=m.op==Op::Existing;v.unflushed=m.error==Error::Unflushed;
                v.slot=m.slot;v.info=m.info;v.stage=Stage::Installed;deadline={};
            }else continue;
            changed=true;
        }
        if(deadline!=folder::Time{}&&now>=deadline&&ui.panel==Panel::File){
            if(v.stage==Stage::Confirm){transmit(Op::Cancel);error(diagnostic(Error::Changed));}
            else error(diagnostic(Error::Timeout));
            changed=true;
        }
        return changed;
    }
};
Manager::Manager(UI& u):p(std::make_unique<Impl>(u)){}
Manager::~Manager()=default;
bool Manager::reading()const{return p->reader!=nullptr||p->attachment!=nullptr;}
bool Manager::prepare(const Entry& e){
    if(reading()||e.folder||e.id.empty()||e.bytes<=0)return false;
    const auto kind=ai::mediaFormat(ai::extension(e.name));
    if(kind==ai::FileType::Unsupported||uint64_t(e.bytes)>
       (kind==ai::FileType::Image?ai::maxImageBytes:ai::maxDocumentBytes))return false;
    auto job=std::make_unique<Reader>();
    job->raw=true;
    if(!job->start(e,false))return false;
    p->attachment=std::move(job);
    return true;
}
void Manager::abandon(){
    if(p->attachment)p->attachment->stop=true;
}
bool Manager::receive(string& bytes,string& error){
    if(!p->attachment||!p->attachment->finished)return false;
    auto job=std::move(p->attachment);
    if(job->stop)return false;
    error=std::move(job->reason);
    if(error.empty())bytes=std::move(job->text);
    return true;
}
unsigned Manager::takeLaunch(){return std::exchange(p->launchSlot,apps::capacity);}
int Manager::fd()const{return p->channel;}
bool Manager::input(const Input& e,bool& redraw){return p->input(e,redraw);}
bool Manager::tick(Entry source){return p->tick(std::move(source));}
#ifdef AIOS_ORBIT
void Manager::start(canvas::wm::LinuxHost& host){
    if(!getenv("AIOS_APP_LIBRARY")||host.fd(GUI_TERMINAL)<0)return;
    int type=0,fd=GUI_INSTALLER_FD;
    socklen_t n=sizeof type;
    if(getsockopt(fd,SOL_SOCKET,SO_TYPE,&type,&n)||type!=SOCK_SEQPACKET||fcntl(fd,F_SETFD,FD_CLOEXEC))return;
    p->host=&host;p->channel=fd;
    p->online=getenv("AIOS_LINUX_NET")!=nullptr;
}
#endif
} // namespace demo::opening
