#pragma once

#include "api.hpp"
#include "native_instance.hpp"
#include <memory>

namespace orbit {
// A standalone editor for a new session. No previous URL, page or history is
// bound. The host moves the strip using its handle and owns session creation.
class QuickBar {
    std::unique_ptr<canvas::native::Instance> ui_;
    int width_=0,height_=0;
    std::string error_;
    void refresh();
public:
    static constexpr int handleWidth=canvas::native::dragHandleWidth;
    bool idle() const { return !ui_ || ui_->view.focus.empty(); }
    void draw(canvas::Raster&,canvas::Rect);
    // Local coordinates. Only an explicit successful submit produces a URL.
    bool input(const Input&,bool online,std::string& committed);
};
} // namespace orbit
