#pragma once
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace orbit {
bool runtimePeer(int fd,int uid);
namespace download {
// One authenticated connection per proposal. Only "go" or EOF ever flows
// back. Directory references, edits and even the final name stay in Canvas.
constexpr const char* socketPath="/run/orbit/download.sock";
constexpr uint64_t capacity=16ull<<30;
constexpr uint64_t reserve=4ull<<20;
constexpr unsigned concurrent=4;
enum Event : uint32_t { Offer=1, Progress, Complete, Failed, Full, Invalid };
struct Message {
    uint32_t event=0,ask=0;
    uint64_t bytes=0;
    char name[256]{},host[254]{};
};
struct Channel {
    int fd=-1;
    Channel()=default;
    Channel(const Channel&)=delete;
    Channel& operator=(const Channel&)=delete;
    ~Channel(){reset();}
    void reset(){if(fd>=0)::close(fd);fd=-1;}
    bool open(bool listener){
        reset();
        fd=socket(AF_UNIX,SOCK_SEQPACKET|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
        if(fd<0)return false;
        sockaddr_un addr{};
        addr.sun_family=AF_UNIX;
        std::strcpy(addr.sun_path,socketPath);
        auto* address=reinterpret_cast<sockaddr*>(&addr);
        if(listener){
            if(!bind(fd,address,sizeof addr)&&!chmod(socketPath,0660)&&!listen(fd,8))return true;
        }else if(!connect(fd,address,sizeof addr)&&runtimePeer(fd,1000))return true;
        reset();return false;
    }
    bool send(const Message& m,int file=-1)const{
        iovec io{const_cast<Message*>(&m),sizeof m};
        msghdr header{};
        header.msg_iov=&io;
        header.msg_iovlen=1;
        alignas(cmsghdr) char extra[CMSG_SPACE(sizeof(int))]{};
        if(file>=0){
            header.msg_control=extra;header.msg_controllen=sizeof extra;
            auto* c=CMSG_FIRSTHDR(&header);
            c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));
            std::memcpy(CMSG_DATA(c),&file,sizeof file);
        }
        ssize_t n;
        do n=sendmsg(fd,&header,MSG_NOSIGNAL);while(n<0&&errno==EINTR);
        return n==ssize_t(sizeof m);
    }
    // 1 received, 0 would block, -1 malformed or disconnected. Reject and
    // close all descriptors in a malformed packet, including truncated ones.
    int read(Message& m,int& file)const{
        file=-1;
        iovec io{&m,sizeof m};
        msghdr header{};
        header.msg_iov=&io;header.msg_iovlen=1;
        alignas(cmsghdr) char extra[CMSG_SPACE(2*sizeof(int))]{};
        header.msg_control=extra;header.msg_controllen=sizeof extra;
        ssize_t n;
        do n=recvmsg(fd,&header,MSG_CMSG_CLOEXEC);while(n<0&&errno==EINTR);
        if(n<0)return errno==EAGAIN||errno==EWOULDBLOCK?0:-1;
        bool ok=n==ssize_t(sizeof m)&&!(header.msg_flags&(MSG_TRUNC|MSG_CTRUNC));
        for(auto* c=CMSG_FIRSTHDR(&header);c;c=CMSG_NXTHDR(&header,c)){
            if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS){ok=false;continue;}
            const size_t count=(c->cmsg_len-CMSG_LEN(0))/sizeof(int);
            for(size_t i=0;i<count;++i){
                int next;
                std::memcpy(&next,CMSG_DATA(c)+i*sizeof(int),sizeof next);
                if(file>=0){close(next);ok=false;}else file=next;
            }
        }
        if(ok&&m.bytes<=capacity&&(m.event==Complete)==(file>=0))return 1;
        if(file>=0)close(file);
        file=-1;
        return -1;
    }
};
} // namespace download
} // namespace orbit
