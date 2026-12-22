#pragma once

#include "native_view.hpp"

namespace canvas::native {

// One dispatcher per view. The host supplies the enabled controls and local
// shortcuts. It owns the meaning and validation of every submitted command.
class Interaction {
public:
    bool input(View&, const Input&);
    void focus(View&, const Id&);
    // Call before replacing the layout. A surviving editor keeps its selection
    // while the old pointer capture and physical key ownership are discarded.
    void cancel(View&, bool relayout=false);

    std::function<void(const Id&)> activate, escape, blur;
    std::function<void(const Id&, const Input&)> forward;

private:
    enum Owner : unsigned char { Free, Local, External, Suppressed };
    std::array<Owner,768> keys_{};
    int anchorX_=0;
    bool dragging_=false;

    void key(View&, const Input&);
    void trigger(View&, Id);
    void send(const View&, Id, Input);
};

} // namespace canvas::native
