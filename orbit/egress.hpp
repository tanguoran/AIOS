#pragma once
#include "site.hpp"
#include <cstdint>

namespace orbit {
// Host byte order. Conservative subset of the IANA IPv4 special-use registry.
// This profile deliberately has no numeric URLs, IPv6, or direct local routes.
inline bool internetIPv4(uint32_t ip) {
    const unsigned a=ip>>24, b=(ip>>16)&255, c=(ip>>8)&255;
    if(!a||a==10||a==127||a>=224)return false;
    if(a==100&&b>=64&&b<=127)return false;
    if(a==169&&b==254)return false;
    if(a==172&&b>=16&&b<=31)return false;
    if(a==192&&(b==168||(b==0&&(c==0||c==2))||(b==88&&c==99)))return false;
    if(a==198&&(b==18||b==19||(b==51&&c==100)))return false;
    return !(a==203&&b==0&&c==113);
}

inline std::string connectHost(std::string_view request) {
    const auto end=request.find("\r\n");
    if(end==request.npos||request.substr(0,8)!="CONNECT "||
       request.size()>8192||request.find('\0')!=request.npos||
       request.find("\r\n\r\n")+4!=request.size())return {};
    auto line=request.substr(0,end);
    auto space=line.find(' ',8);
    if(space==line.npos||space<=12||
       (line.substr(space)!=" HTTP/1.1"&&line.substr(space)!=" HTTP/1.0")||
       line.substr(space-4,4)!=":443")return {};
    auto name=line.substr(8,space-12);
    return publicName(name)?std::string(name):std::string{};
}
}
