#pragma once
#include <algorithm>

namespace canvas::input {
// The upper bits travel with each event. Losing focus between modifier
// press/release must not leave Shift or Ctrl stuck in a particular surface.
inline constexpr int capsMask=16, numMask=32;
inline char keypad(int key,bool shift,int locks){
    if(key<71||key>83||shift==bool(locks&numMask))return 0;
    const char c="789 456 1230."[key-71];
    return c==' '?0:c;
}
inline char printable(int key,bool shift,int locks=0) {
    if((locks&capsMask)&&((key>=16&&key<=25)||(key>=30&&key<=38)||(key>=44&&key<=50)))
        shift=!shift;
    if(auto c=keypad(key,shift,locks))return c;
    if(key>=2&&key<=13)return (shift?"!@#$%^&*()_+":"1234567890-=")[key-2];
    if(key>=16&&key<=27)return (shift?"QWERTYUIOP{}":"qwertyuiop[]")[key-16];
    if(key>=30&&key<=41)return (shift?"ASDFGHJKL:\"~":"asdfghjkl;'\x60")[key-30];
    if(key>=43&&key<=53)return (shift?"|ZXCVBNM<>?":"\\zxcvbnm,./")[key-43];
    switch(key) {
    case 57:return ' ';
    case 55:return '*';
    case 74:return '-';
    case 78:return '+';
    case 98:return '/';
    default:return 0;
    }
}

// The physical modifier state lives above every surface. The two sides of
// each modifier are independent, including on simultaneous key presses.
struct Keyboard {
    unsigned bits=0;
    int locks=numMask;
    bool consumed[768]{};
    void reset(){bits=0;std::fill_n(consumed,768,false);}
    int mods()const{return int(bool(bits&3))|(int(bool(bits&12))<<1)|(int(bool(bits&48))<<2);}
    void update(int code,bool down,bool repeat=false) {
        if(down&&!repeat){
            if(code==58)locks^=capsMask;
            if(code==69)locks^=numMask;
        }
        unsigned mask=code==42?1:code==54?2:code==29?4:code==97?8:code==56?16:code==100?32:0;
        if(down)bits|=mask;else bits&=~mask;
    }
    bool swallow(int code,bool up,bool repeat) {
        if(code<0||code>=768)return false;
        bool used=consumed[code]&&(up||repeat);
        if(!repeat)consumed[code]=false;
        return used;
    }
    void take(int code){if(code>=0&&code<768)consumed[code]=true;}
};
} // namespace canvas::input
