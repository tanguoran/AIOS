#pragma once
#include <string>
namespace canvas::native {
struct Input {
    enum Type : int { Move, Down, Up, Wheel, KeyDown, KeyUp, Focus, Cancel, Text, Paste, Copy, Cut };
    Type type = Move;
    int x=0, y=0, value=0, mods=0;
    std::string text{};
    bool transfer() const {return type>=Text&&type<=Cut;}
    bool carriesText() const {return type==Text||type==Paste;}
    bool selection() const {return type==Copy||type==Cut;}
};

} // namespace canvas::native
