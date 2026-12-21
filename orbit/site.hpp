#pragma once
#include <string>
#include <string_view>

namespace orbit {
constexpr const char* origin="http://127.0.0.1:8777";
// Only DNS names. Let WebKit canonicalize international names to ASCII
// before navigation. The network broker rechecks the resolved addresses.
inline bool publicName(std::string_view host) {
    if(host.size()>253 || host.find('.')==host.npos)return false;
    std::string name(host);
    bool letters=false;
    size_t part=0;
    for(size_t i=0;i<name.size();++i) {
        char& c=name[i];
        if(c>='A'&&c<='Z')c+='a'-'A';
        if(c=='.'){
            if(!part||name[i-1]=='-')return false;
            part=0; letters=false;
            continue;
        }
        if(++part>63)return false;
        if(c>='a'&&c<='z')letters=true;
        else if(!(c>='0'&&c<='9') && !(c=='-'&&part>1))return false;
    }
    if(!letters||part<2||name.back()=='-')return false;
    // Reject hexadecimal address components used by legacy IPv4 parsers.
    if(name.compare(name.size()-part,2,"0x")==0)return false;
    for(std::string_view suffix:{".local",".localhost",".internal",".home.arpa",".lan",
                                 ".onion",".invalid",".test",".example",".arpa"}){
        if(name.size()>=suffix.size() && name.compare(name.size()-suffix.size(),suffix.size(),suffix)==0)
            return false;
    }
    return true;
}
inline const char* publicAddressIssue(std::string_view url) {
    if(url.empty()||url.size()>2048)return "invalid_url";
    if(url.substr(0,8)!="https://")return "scheme";
    for(unsigned char c:url)if(c<=32||c>=127||c=='\\'||c=='"')return "invalid_url";
    auto rest=url.substr(8);
    auto name=rest.substr(0,rest.find_first_of("/?#"));
    if(name.find('@')!=name.npos)return "invalid_url";
    if(name.empty()||name.front()=='[')return "host";
    if(name.size()>4 && name.substr(name.size()-4)==":443")name.remove_suffix(4);
    if(name.find(':')!=name.npos)return "port";
    return publicName(name)?nullptr:"host";
}
inline std::string_view publicHost(std::string_view url) {
    if(publicAddressIssue(url))return {};
    auto rest=url.substr(8);
    return rest.substr(0,rest.find_first_of(":/?#"));
}
inline bool publicAddress(std::string_view url){return !publicAddressIssue(url);}
// Only fixed error tokens may cross into the host, status console or AI context.
inline bool runtimeStatus(std::string_view code) {
    for (auto known: {"", "tls", "network", "process", "http", "renderer", "unsupported",
                      "policy", "method", "scheme", "host", "port", "forbidden", "invalid_url"})
        if (code == known) return true;
    return false;
}
inline bool allowedAddress(std::string_view value) {
    if (value==origin) return true;
    if(value.substr(0,std::char_traits<char>::length(origin))!=origin)return false;
    auto path=value.substr(std::char_traits<char>::length(origin));
    return path=="/"||path=="/buffers"||path=="/redirect"||path=="/slow"||path=="/missing"||path=="/media.mp4";
}
}
