#pragma once
#include <string>

namespace orbit {
// Local state for one user turn. Only the redacted question and the
// declaration contract cross the inference boundary.
struct WebIntent {
    enum Target { None, Literal, Homepage };
    Target target=None;
    bool relevant=false, layout=false, layoutTopic=false;
    std::string address;
    std::string prepare(std::string& user,bool publicWeb=true);
    bool needsBinding(bool ready) const {
        return relevant && (!ready || layout || target!=None);
    }
    std::string contract(char mode,bool bound) const;
    struct Plan { std::string ui,url; };
    std::string validate(const std::string& bytes,bool bound,Plan& result) const;
};
}
