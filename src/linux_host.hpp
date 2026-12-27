#pragma once
#include "display.hpp"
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
    bool takePlacementChange();
    bool input(demo::UI&,const Input&,bool& redraw);
    void collect(vector<Window>&,std::array<Status,unsigned(App::Count)>&) const override;
    void paint(demo::UI&,Key) override;
    bool launch(App) override;
    bool manage(demo::UI&,Key,Action) override;
    void blur() override;
    void presented(bool) override;
    bool accepts(Key,int,int) const override;
};
}
