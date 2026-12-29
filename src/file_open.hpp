#pragma once
#include "app_info.hpp"
#include "display.hpp"
#include "folder_view.hpp"
#include <memory>

namespace demo {struct UI;}
namespace canvas::wm {class LinuxHost;}
namespace demo::opening {
using folder::Entry;
using std::string;
enum class Stage {Read,Check,Confirm,Install,Installed,Text,Image,Error};
struct View {
    Stage stage=Stage::Read;
    Entry source;
    string text,reason;
    size_t begin=0,end=0;
    std::vector<size_t> previous;
    std::vector<uint32_t> pixels;
    int w=0,h=0;
    apps::Info info{};
    unsigned slot=apps::capacity;
    uint64_t progress=0;
    bool online=false,existing=false,unflushed=false;
};
class Manager {
    struct Impl;
    std::unique_ptr<Impl> p;
public:
    explicit Manager(UI&);
    ~Manager();
    void start(canvas::wm::LinuxHost&);
    int fd()const;
    bool input(const canvas::Input&,bool& redraw);
    bool tick(Entry);
    bool reading()const;
    // A separate, single-use read. No preview conversion or installation.
    bool prepare(const Entry&);
    void abandon();
    bool receive(string& bytes,string& error);
    unsigned takeLaunch();
};
}
