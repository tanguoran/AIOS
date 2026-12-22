#pragma once
namespace canvas::native {
struct Input {
    enum Type : int { Move, Down, Up, Wheel, KeyDown, KeyUp, Focus, Cancel };
    Type type = Move;
    int x=0, y=0, value=0, mods=0;
};

} // namespace canvas::native
