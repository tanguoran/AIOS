#pragma once
#include "browser.hpp"
#include "surface.hpp"
#include <functional>
#include <string>

namespace orbit {
struct Session {
    Browser browser;
    Server web;
    State state;
    uint64_t action=0,attempt=0,received=0,stateSeq=0;
    uint64_t document=0,afterFrame=0;
    bool dirty=true,documentReady=false;
    std::function<bool(unsigned,const std::string&)> authorize;
    bool online=false;
    bool opening=false; // true only during an agent-authorized navigation
    bool start(bool publicWeb=false);
    void clear();
    // The first state notification follows WebKit initialization. There
    // cannot be a page frame yet on an empty, freshly opened session.
    bool ready() const { return web.connected() && stateSeq!=0; }
    void command(const std::string&,const std::string&);
    bool pump();
    std::string status() const;
};
}
