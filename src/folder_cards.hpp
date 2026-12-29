#pragma once
#include "desktop_client.hpp"
#include "display.hpp"
#include "folder_jobs.hpp"
#include "window_manager.hpp"
#include <utility>

namespace demo::folder {
class Controller {
    UI& ui;
    Board& board;
    Jobs jobs;
    Entry opening,attachment;
    canvas::DesktopSlot slot{"folders"};
    cp::Id nextId=0;
    Time nextProbe{},saveAfter{};
    bool dirty=false,placement=false,valid=false;
    struct Press {
        cp::Id id=0,revision=0;
        int x=0,y=0,mods=0;
        string action;
        cp::Box origin;
        bool moved=false;
    } press;

    void load(Card&,bool reset=false,bool delayed=false);
    void refresh(Card&);
    void received(Result&);
    void change(Card&,Work,string value={},bool enabled=false);
    void page(Card&,int step);
    void scroll(Card&,int step);
    void locate(Card&,Location,bool remember=true);
    void visit(Card&,const string& dir,string select={});
    void history(Card&,bool forward);
    void open(const Card* source,const string& dir={},int x=-1,int y=-1);
    void action(Card&,const string&,int mods=0);
    void edit(Card&,Edit);
    void finish(Card&,bool accept);
    void message(Card&,const string&);
    void resize(Card&);
    Card* focused()const;
    void modified(){dirty=placement=true;}
public:
    explicit Controller(UI&);
    void start();
    void root();
    void revealFile(const string& root,const string& dir,const string& selected);
    Entry takeAttachment(){return std::exchange(attachment,Entry{});}
    Entry takeOpen(){return std::exchange(opening,Entry{});}
    void filesChanged(){nextProbe={};}
    void presented();
    void arrangeFrame(Card&,canvas::wm::Placement);
    bool activate(canvas::wm::Key);
    void blur();
    void cancel();
    bool captured()const{return press.id!=0;}
    bool pointer(const canvas::Input&,bool& redraw);
    bool key(const canvas::Input&,bool& redraw);
    string focus()const;
    canvas::input::Editor* editor()const;
    void edited();
    bool tick();
    int timeout(int ms);
    bool takePlacement(){return std::exchange(placement,false);}
};
} // namespace demo::folder
