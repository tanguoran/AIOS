#pragma once
// Private AIOS display <-> installer channel. Only Probe takes a descriptor.
// Every other message refers to the installer's one frozen candidate by token.
#include "linux_wire.h"
#include "received_fd.hpp"
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

namespace apps {
constexpr unsigned magic=0x53495001;
constexpr unsigned capacity=GUI_COUNT-GUI_USER;
constexpr uint64_t maxBytes=512ull<<20;
enum class Op:unsigned {Probe=1,Confirm,Cancel,Catalog,Preview,Done,Failed,Progress,Existing};
enum class Error:unsigned {None,Invalid,Arch,Large,Unsupported,Already,Full,Storage,Changed,Library,Timeout,Unflushed};
struct Info {
    char name[65]{},version[65]{},arch[16]{};
    uint64_t bytes=0;
};
struct Message {
    unsigned tag=magic;
    Op op=Op::Failed;
    unsigned token=0,slot=capacity;
    Error error=Error::None;
    Info info{};
};
inline bool atom(const char* s,size_t size,bool version=false){
    size_t n=strnlen(s,size);
    const char* alphabet=version?"0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.:+-~":
                                 "0123456789abcdefghijklmnopqrstuvwxyz.+-";
    return n&&n<size&&strspn(s,alphabet)==n&&(version||(s[0]!='-'&&s[0]!='.'&&s[0]!='+'));
}
inline bool valid(const Info& m){
    return atom(m.name,sizeof m.name)&&atom(m.version,sizeof m.version,true)&&atom(m.arch,sizeof m.arch);
}
inline bool send(int sock,const Message& msg,int fd=-1){
    iovec iov{const_cast<Message*>(&msg),sizeof msg};
    msghdr h{};h.msg_iov=&iov;h.msg_iovlen=1;
    alignas(cmsghdr) char buf[CMSG_SPACE(sizeof(int))]{};
    if(fd>=0){
        h.msg_control=buf;h.msg_controllen=sizeof buf;
        auto* c=CMSG_FIRSTHDR(&h);c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;
        c->cmsg_len=CMSG_LEN(sizeof(int));std::memcpy(CMSG_DATA(c),&fd,sizeof fd);
    }
    ssize_t written;
    do written=sendmsg(sock,&h,MSG_DONTWAIT|MSG_NOSIGNAL);while(written<0&&errno==EINTR);
    return written==sizeof msg;
}
// 1 message, 0 would block, -1 peer gone or invalid. Close unexpected rights.
inline int receive(int sock,Message& m,int* incoming=nullptr){
    iovec iov{&m,sizeof m};
    alignas(cmsghdr) char buf[CMSG_SPACE(sizeof(int)*2)]{};
    msghdr h{};h.msg_iov=&iov;h.msg_iovlen=1;h.msg_control=buf;h.msg_controllen=sizeof buf;
    ssize_t got;
    do got=recvmsg(sock,&h,MSG_CMSG_CLOEXEC|MSG_DONTWAIT);while(got<0&&errno==EINTR);
    if(got<0)return (errno==EAGAIN||errno==EWOULDBLOCK)?0:-1;
    const bool ok=got==sizeof m&&m.tag==magic;
    int take=-1;
    if(!aios::ipc::take_fd(h,ok&&incoming&&m.op==Op::Probe?&take:nullptr)||
       !ok||(m.op==Op::Probe)!=(take>=0))return -1;
    if(incoming)*incoming=take;
    return 1;
}
}
