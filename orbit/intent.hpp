#pragma once
#include <string>
#include "viewport_scene.hpp"

namespace orbit {
// Available target for one user turn. Preparing the redacted question
// neither requests a browser action nor confers a navigation grant.
struct WebIntent {
    enum Target { None, Literal, Homepage };
    Target target=None;
    std::string address;
    std::string prepare(std::string& user,bool publicWeb=true,char mode=0);
    bool bindHostname(const std::string& hostname);
    std::string contract(char mode,bool bound,canvas::scene::Viewport desktop={160,100}) const;
    struct Plan { std::string ui,url; };
    std::string validate(const std::string& bytes,bool bound,Plan& result,bool scene=false) const;
private:
    std::string homepage;
};
}
