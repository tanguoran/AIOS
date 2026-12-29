#pragma once
#include "display.hpp"
#include "native_event.hpp"
#include "linux_wire.h"
#include "window_manager.hpp"
#include <memory>

namespace canvas::wm {
// Only the trusted display owner has these endpoints. Trial renderers,
// the model, WebKit and Linux clients never receive the file descriptors.
class LinuxHost final : public External {
    struct Impl;
    std::unique_ptr<Impl> state;
public:
    LinuxHost();
    ~LinuxHost() override;
    void start(demo::UI&);
    int fd(int slot) const;
    bool tick(demo::UI&);
    bool syncFocus(demo::UI&,Key previous);
    bool captured() const;
    bool placing() const;
    bool arrangementFrame(Key,Placement&) const;
    void arrangeFrame(demo::UI&,Key,Placement);
    bool takePlacementChange();
    std::string inputFocus() const;
    bool terminalFocused() const;
    struct Appearance {int theme=0,points=13,cursor=0;};
    bool terminalReady() const;
    Appearance terminalStyle() const;
    unsigned appearance(Appearance);
    int styleReceipt(unsigned serial) const;
    bool installed(unsigned slot,const std::string& label);
    bool transfer(const canvas::native::Input&);
    bool input(demo::UI&,const Input&,bool& redraw);
    void collect(vector<Window>&,std::array<Status,unsigned(App::Count)>&) const override;
    void paint(demo::UI&,Key) override;
    bool launch(App) override;
    bool manage(demo::UI&,Key,Action) override;
    bool withdrawn(Key) const override;
    void blur() override;
    void presented(bool) override;
    bool accepts(Key,int,int) const override;
};
}
