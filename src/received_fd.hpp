#pragma once
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>

// Check all ancillary data, including malformed or zero-length messages:
// recvmsg may already have installed descriptors in the receiving process.
namespace aios::ipc {
inline bool take_fd(msghdr& msg,int* receiver){
    bool ok=!(msg.msg_flags&(MSG_CTRUNC|MSG_TRUNC));
    int take=-1;
#if defined(__clang__) && defined(__linux__)
    // musl's CMSG_NXTHDR compares socklen_t to a pointer difference.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wsign-compare"
#endif
    for(auto* c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)){
#if defined(__clang__) && defined(__linux__)
#pragma clang diagnostic pop
#endif
        if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS||c->cmsg_len<CMSG_LEN(sizeof(int))){
            ok=false;continue;
        }
        size_t bytes=c->cmsg_len-CMSG_LEN(0);
        if(bytes%sizeof(int))ok=false;
        for(size_t i=0;i+sizeof(int)<=bytes;i+=sizeof(int)){
            int fd;
            std::memcpy(&fd,reinterpret_cast<char*>(CMSG_DATA(c))+i,sizeof fd);
            if(!receiver||take>=0){close(fd);ok=false;}else take=fd;
        }
    }
    if(!ok){if(take>=0)close(take);return false;}
    if(receiver)*receiver=take;
    return true;
}
} // namespace aios::ipc
