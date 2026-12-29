#pragma once

#include "text.hpp"
#include "ai_limits.hpp"
#include "canvas_core.hpp"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <poll.h>
#include <string>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace demo {

// A request owns one connection. A deferred answer may send multiple packets.
class Questions {
public:
    static constexpr char path[] = "/run/aios-questions.sock";
    static constexpr std::size_t maxQuestion = ai::maxQuestionBytes;
    static constexpr std::size_t maxAnswer = 8192; // One packet, not the whole reply.
    int take() {
        int fd=peer_;
        peer_=-1;
        return fd;
    }

    Questions() = default;
    Questions(const Questions&) = delete;
    Questions& operator=(const Questions&) = delete;
    ~Questions() {
        drop();
        if (listener_ >= 0) close(listener_);
    }

    static bool valid(std::string_view text, std::size_t limit) {
        return text.size() <= limit && text.find_first_not_of(' ') != text.npos
            && aios::valid_text(text);
    }

    // Bind before dropping privileges. A pre-existing path is never replaced.
    bool open() {
#ifdef __linux__
        if (listener_ >= 0) return true;
        if (geteuid() != 0) return false;
        int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) return false;
        sockaddr_un addr{};
        addr.sun_family = AF_UNIX;
        std::strcpy(addr.sun_path, path);
        if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0
            || chown(path, 0, 1000) < 0 || chmod(path, 0660) < 0 || listen(fd, 4) < 0) {
            close(fd);
            return false;
        }
        listener_ = fd;
        return true;
#else
        return false;
#endif
    }

    template<class Handler>
    bool pollOne(Handler&& answer) {
#ifdef __linux__
        if (listener_ < 0 || geteuid() != 1000) return false;
        if (peer_ < 0) {
            peer_ = accept4(listener_, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (peer_ < 0) return false;
            ucred cred{};
            socklen_t size = sizeof(cred);
            if (getsockopt(peer_, SOL_SOCKET, SO_PEERCRED, &cred, &size) < 0
                || size != sizeof(cred) || cred.uid != 1000) {
                drop();
                return false;
            }
            // Bind the Core's executable check to this exact living peer.
#ifdef SO_PEERPIDFD
            constexpr int peerPidfd=SO_PEERPIDFD;
#else
            constexpr int peerPidfd=77; // Linux arm64 and x86-64.
#endif
            int fd=-1;
            size=sizeof(fd);
            if(getsockopt(peer_,SOL_SOCKET,peerPidfd,&fd,&size)<0||fd<0){
                drop();return false;
            }
            pollfd task{fd,POLLIN,0};
            bool trusted=size==sizeof(fd)&&poll(&task,1,0)==0&&canvas::CoreClient().trustedShell(cred.pid)&&
                poll(&task,1,0)==0;
            close(fd);
            if(!trusted){drop();return false;}
            // connect() may complete one frame before the first packet arrives.
            deadline_ = nowMs() + 250;
        } else if (nowMs() >= deadline_) {
            drop();
            return false;
        }
        // A client may have timed out while the user was interacting locally.
        // Do not apply a queued question once the requesting Shell has closed.
        pollfd pending{peer_, POLLIN, 0};
        if (poll(&pending, 1, 0) < 0 || (pending.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            drop();
            return false;
        }
        if (!(pending.revents & POLLIN)) return false;
        char packet[maxQuestion + 2];
        const auto n = recv(peer_, packet, sizeof(packet), MSG_DONTWAIT);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK))
            return false;
        if (n <= 1 || !valid({packet, static_cast<std::size_t>(n)}, maxQuestion+1)) {
            explicit_bzero(packet,sizeof(packet));
            drop();
            return false;
        }
        std::string frame(packet, static_cast<std::size_t>(n));
        explicit_bzero(packet,sizeof(packet));
        const auto reply = answer(frame);
        explicit_bzero(frame.data(),frame.size());
        if (peer_>=0 && valid(reply, maxAnswer))
            send(peer_, reply.data(), reply.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        drop();
        return true;
#else
        (void)answer;
        return false;
#endif
    }

private:
    int listener_ = -1;
    int peer_ = -1;
#ifdef __linux__
    std::int64_t deadline_ = 0;

    static std::int64_t nowMs() {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
    }
#endif

    void drop() {
        if (peer_ >= 0) close(peer_);
        peer_ = -1;
    }
};

} // namespace demo
