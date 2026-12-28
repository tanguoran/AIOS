#pragma once
#include "received_fd.hpp"
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

namespace aios::files {
// The transport is a private SOCK_SEQPACKET pair. Tickets belong to a single
// Core process and are independent of client fds, request IDs and file IDs.
constexpr size_t packet_limit = 60 * 1024;
constexpr int worker_fd = 3;
constexpr const char* stamp_path = "/run/aios-files";

constexpr size_t block_limit=1024*1024;

// SCM_RIGHTS is accepted only on the authenticated desktop's first bytes and
// Core's private file channel. Never accept descriptor arrays or forward a
// malformed message. The owner of a successful receipt closes the one fd.
inline ssize_t send_with_buffer(int socket,msghdr& msg,int buffer,int flags){
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]{};
    if(buffer>=0){
        msg.msg_control=control;msg.msg_controllen=sizeof control;
        auto* c=CMSG_FIRSTHDR(&msg);
        c->cmsg_level=SOL_SOCKET;c->cmsg_type=SCM_RIGHTS;c->cmsg_len=CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(c),&buffer,sizeof buffer);
    }
    ssize_t sent;
    do sent=sendmsg(socket,&msg,flags);while(sent<0&&errno==EINTR);
    return sent;
}
inline ssize_t receive_with_buffer(int socket,msghdr& msg,int* buffer){
    alignas(cmsghdr) char control[CMSG_SPACE(2*sizeof(int))]{};
    msg.msg_control=control;msg.msg_controllen=sizeof control;
    int flags=0;
#ifdef __linux__
    flags=MSG_CMSG_CLOEXEC;
#endif
    ssize_t size;
    do size=recvmsg(socket,&msg,flags);while(size<0&&errno==EINTR);
    if(size<0)return size;
    if(!ipc::take_fd(msg,size?buffer:nullptr)){errno=EBADMSG;return -1;}
    return size;
}
inline bool send_packet(int fd, uint64_t ticket, std::string_view data,int buffer=-1) {
    if (!ticket || data.empty() || data.size() > packet_limit) return false;
    iovec vec[] = {{&ticket, sizeof(ticket)}, {const_cast<char*>(data.data()), data.size()}};
    msghdr msg{};
    msg.msg_iov = vec;
    msg.msg_iovlen = 2;
    auto sent=send_with_buffer(fd,msg,buffer,0);
    return sent == ssize_t(sizeof(ticket) + data.size());
}

inline bool receive_packet(int fd, uint64_t& ticket, std::string& data,int* buffer=nullptr) {
    data.resize(packet_limit);
    iovec vec[] = {{&ticket, sizeof(ticket)}, {data.data(), data.size()}};
    msghdr msg{};
    msg.msg_iov = vec;
    msg.msg_iovlen = 2;
    auto size=receive_with_buffer(fd,msg,buffer);
    if (size <= ssize_t(sizeof(ticket)) || !ticket) {
        if(size>0&&buffer&&*buffer>=0){close(*buffer);*buffer=-1;}
        return false;
    }
    data.resize(size - sizeof(ticket));
    return true;
}
} // namespace aios::files
