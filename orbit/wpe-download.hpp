#pragma once
// Included by the browsing engine only. This code has no Core client, file
// volume paths or WebView scripting interface.
#include "download_wire.hpp"
#include "site.hpp"
#include "text.hpp"
#include <wpe/webkit.h>
#include <algorithm>
#include <memory>
#include <sys/statvfs.h>
#include <vector>

namespace orbit::download {

inline bool attachment(WebKitURIResponse* response){
    auto* headers=response?webkit_uri_response_get_http_headers(response):nullptr;
    auto* value=headers?soup_message_headers_get_one(headers,"Content-Disposition"):nullptr;
    if(!value)return false;
    while(g_ascii_isspace(*value))++value;
    if(g_ascii_strncasecmp(value,"attachment",10))return false;
    value+=10;
    while(g_ascii_isspace(*value))++value;
    return !*value||*value==';';
}

inline std::string fileName(const char* input){
    std::string s=input?input:"";
    if(auto slash=s.find_last_of("/\\");slash!=std::string::npos)s.erase(0,slash+1);
    if(!aios::valid_text(s))return "download";
    for(char& c:s)if(strchr(":*?\"<>|",c))c='_';
    auto first=s.find_first_not_of(" .");
    if(first==s.npos)return "download";
    s=s.substr(first,s.find_last_not_of(" .")-first+1);
    if(s.size()>255){
        auto dot=s.find_last_of('.');
        auto ext=dot!=s.npos&&s.size()-dot<=32?s.substr(dot):"";
        size_t n=255-ext.size();
        while(n&&(uint8_t(s[n])&0xc0)==0x80)--n;
        s=s.substr(0,n)+ext;
    }
    return s;
}

// WebKit fetches only once with its existing cookies, TLS validation and
// egress policy. The destination callback can wait for the local picker.
class Transfer {
    WebKitDownload* item;
    bool online,ask,offered=false,started=false;
    Channel wire;
    std::string path;
    uint64_t length=0;
    bool known=false;
    gint64 progressAt=0;
    bool enough(uint64_t received){
        struct statvfs v{};
        if(statvfs("/tmp/incoming",&v))return false;
        // The private spool and final checksummed blob coexist until commit.
        auto needed=std::max(received,length);
        return needed<=capacity&&v.f_bavail*v.f_frsize>=
            reserve+needed+(needed-received)+(needed+65535)/65536*4;
    }
    void fail(Event code,bool cancel){
        if(done)return;
        done=true;
        if(wire.fd>=0)wire.send({code});
        wire.reset();
        if(cancel)webkit_download_cancel(item);
    }
    void propose(const char* suggestion){
        if(done||offered)return;
        auto* response=webkit_download_get_response(item);
        auto* url=response?webkit_uri_response_get_uri(response):nullptr;
        if(!response||!url||!(online?publicAddress(url):allowedAddress(url))||
           webkit_uri_response_get_status_code(response)!=200)return fail(Invalid,true);
        auto* headers=webkit_uri_response_get_http_headers(response);
        // A content encoding can make the HTTP length differ from file size.
        known=headers&&soup_message_headers_get_encoding(headers)==SOUP_ENCODING_CONTENT_LENGTH&&
              !soup_message_headers_get_one(headers,"Content-Encoding");
        if(known)length=soup_message_headers_get_content_length(headers);
        if(!wire.open(false))return fail(Failed,true);
        Message m{Offer,ask,length>capacity?0:length};
        auto name=fileName(suggestion);
        std::memcpy(m.name,name.data(),name.size());
        const std::string host=online?std::string(publicHost(url)):"";
        std::memcpy(m.host,host.data(),host.size());
        if(!wire.send(m))return fail(Failed,true);
        offered=true;
        if(length>capacity)fail(Full,true);
    }
    void progress(){
        if(done||!started)return;
        const auto count=webkit_download_get_received_data_length(item);
        const auto now=g_get_monotonic_time();
        if(count>capacity||(known&&count>length))return fail(Invalid,true);
        if(now<progressAt)return;
        progressAt=now+150000;
        if(!enough(count))return fail(Full,true);
        if(!wire.send({Progress,0,count}))fail(Failed,true);
    }
    void complete(){
        if(done)return;
        if(!started)return fail(Failed,false);
        const auto bytes=webkit_download_get_received_data_length(item);
        // Remove the name before crossing the boundary. Only a read-only,
        // unlinked regular file can be consumed by the trusted importer.
        int file=open(path.c_str(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
        struct stat st{};
        const bool valid=file>=0&&!fstat(file,&st)&&S_ISREG(st.st_mode)&&st.st_uid==1002&&
            st.st_nlink==1&&st.st_size>=0&&uint64_t(st.st_size)==bytes&&bytes<=capacity&&
            (!known||bytes==length)&&!unlink(path.c_str());
        if(valid){
            path.clear();
            wire.send({Complete,0,bytes},file);
            done=true;
            wire.reset();
        }else fail(Invalid,false);
        if(file>=0)close(file);
    }
public:
    bool done=false;
    Transfer(WebKitDownload* d,bool network,bool choose):item(d),online(network),ask(choose){
        g_object_ref(item);
        webkit_download_set_allow_overwrite(item,FALSE);
        g_signal_connect(item,"decide-destination",G_CALLBACK(+[](
            WebKitDownload*,const gchar* name,Transfer* self)->gboolean{
            self->propose(name);
            return TRUE; // suppress the default destination, including on failure
        }),this);
        g_signal_connect(item,"received-data",G_CALLBACK(+[](
            WebKitDownload*,guint64,Transfer* self){self->progress();}),this);
        g_signal_connect(item,"failed",G_CALLBACK(+[](
            WebKitDownload*,GError*,Transfer* self){self->fail(Failed,false);}),this);
        g_signal_connect(item,"finished",G_CALLBACK(+[](
            WebKitDownload*,Transfer* self){self->complete();}),this);
    }
    ~Transfer(){
        g_signal_handlers_disconnect_by_data(item,this);
        if(!done)webkit_download_cancel(item);
        g_object_unref(item);
        if(!path.empty())unlink(path.c_str());
    }
    void tick(){
        if(done||!offered)return;
        char response[2]{};
        auto n=recv(wire.fd,response,sizeof response,MSG_DONTWAIT);
        if(n<0&&(errno==EAGAIN||errno==EINTR))return;
        if(n!=1||response[0]!='Y'||started)return fail(Failed,true);
        if(access("/tmp/incoming",W_OK))return fail(Failed,true);
        if(!enough(0))return fail(Full,true);
        char* id=g_uuid_string_random();
        path=std::string("/tmp/incoming/")+id;
        g_free(id);
        started=true;
        webkit_download_set_destination(item,path.c_str());
    }
};

struct Transfers {
    std::vector<std::unique_ptr<Transfer>> items;
    std::string uri;
    gint64 expires=0;
    bool ask=false;
    void clear(){uri.clear();expires=0;ask=false;}
    bool pending()const{return !uri.empty()&&g_get_monotonic_time()<expires;}
    void allow(const char* target,bool choose){
        uri=target;ask=choose;expires=g_get_monotonic_time()+30*G_USEC_PER_SEC;
    }
    bool matches(const char* target)const{return target&&pending()&&uri==target;}
    bool start(WebKitDownload* item,bool online){
        auto* request=webkit_download_get_request(item);
        if(!request||!matches(webkit_uri_request_get_uri(request))||items.size()>=concurrent)return false;
        items.push_back(std::make_unique<Transfer>(item,online,ask));
        clear();
        return true;
    }
    void tick(){
        for(auto& i:items)i->tick();
        items.erase(std::remove_if(items.begin(),items.end(),[](const auto& i){return i->done;}),items.end());
    }
};
} // namespace orbit::download
