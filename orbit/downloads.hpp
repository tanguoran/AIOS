#pragma once
#include "folder_jobs.hpp"
#include "display.hpp"
#include <memory>

namespace demo {
struct UI;
namespace folder {class Controller;}
namespace downloads {
using std::string;
using std::vector;
enum class Phase { Requested, Checking, Choosing, Receiving, Saving, Saved, Cancelled, Failed };
struct Row {
    cp::Id id=0;
    Phase state=Phase::Requested;
    string name,host,place,problem;
    uint64_t total=0,progress=0;
    bool active()const{return state<Phase::Saved;}
};
constexpr int perPage=4, directories=6;
struct View {
    vector<Row> rows;
    int page=0;
    bool ask=false,valid=false,active=false,attention=false;
    string error;
    struct Picker {
        cp::Id id=0;
        string host,notice;
        canvas::input::Editor name,directory;
        bool busy=false,creating=false;
        folder::Result folder;
        canvas::input::Editor& field(){return creating?directory:name;}
    } picker;
};
class Manager {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    Manager(UI&,folder::Controller&);
    ~Manager();
    void start();
    bool tick(bool allowPrompt);
    bool input(const canvas::Input&);
    bool captured()const;
    bool busy()const;
    int fd()const;
    void cancelPress();
    string focus()const;
    canvas::input::Editor* editor()const;
    void edited();
};
} // namespace downloads
} // namespace demo
