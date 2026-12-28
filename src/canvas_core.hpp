#pragma once

#include "store.hpp"
#include "file_channel.hpp"
#include <cerrno>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <limits>
#include <poll.h>
#include <string_view>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace canvas {

class CoreClient {
public:
    std::string settings(const std::string& packet){
        auto result=request("1 system.settings "+packet+"\n",600);
        if(result.substr(0,5)!="OK 1 ")return {};
        return std::string(result.substr(5));
    }
    std::string desktop(const std::string& packet){
        return largeRequest("system.desktop",packet);
    }
    std::string files(const std::string& packet,int bufferFd=-1){
        if(packet.size()>48*1024||packet.find_first_of("\r\n")!=std::string::npos)return {};
        return largeRequest("system.files",packet,10000,bufferFd);
    }
    std::string personal(const std::string& packet){
        return largeRequest("system.objects",packet);
    }
private:
    std::string largeRequest(const std::string& name,const std::string& packet,int timeoutMs=1200,int bufferFd=-1){
        std::string wire(64*1024,'\0');
        auto result=request("1 "+name+" "+packet+"\n",timeoutMs,&wire,bufferFd);
        if(result.substr(0,5)!="OK 1 ")return {};
        return std::string(result.substr(5));
    }
public:
#ifdef AIOS_WEB_CARDS
    std::string widgetProgress(const std::string& command){
        std::string wire(aios::prefab_wire::max_data+16,'\0');
        auto result=request("1 widget.progress "+command+"\n",500,&wire);
        if(result=="OK 1")return "empty";
        if(result.substr(0,5)!="OK 1 ")return {};
        return std::string(result.substr(5));
    }
#endif
#ifdef AIOS_ORBIT
    bool webAccess(char mode, const std::string& requestText, const std::string& expected) {
        return request(std::string("1 web.access ")+mode+" "+requestText+"\n",250)
            == "OK 1 "+expected;
    }
#endif
    // Questions checks the original peer pidfd before and after this lookup.
    bool trustedShell(pid_t pid) {
        if (pid <= 1) return false;
        char line[64];
        std::snprintf(line, sizeof(line), "1 session.check_shell %ld\n", static_cast<long>(pid));
        return request(line, 100) == "OK 1";
    }

    // Only this allowlisted field may cross the inference boundary.
    const char* storageState() {
        auto reply=request("1 system.status\n");
        if(reply.substr(0,5)!="OK 1 ")return nullptr;
        if(reply.find(" storage=ready")!=reply.npos)return "ready";
        if(reply.find(" storage=unavailable")!=reply.npos)return "unavailable";
        return nullptr;
    }
    int loadChecks() {
        auto reply = request("1 object.get canvas_checks\n");
        if (reply == "ERR 1 not_found") return 1;
        auto split = reply.rfind(' ');
        if (split == reply.npos || !validRevision(reply.substr(0, split))) return -1;
        auto value = reply.substr(split + 1);
        if (value.size() != 1 || value[0] < '0' || value[0] > '7') return -1;
        return value[0] - '0';
    }

    bool saveChecks(int mask) {
        if (mask < 0 || mask > 7) return false;
        char line[48];
        std::snprintf(line, sizeof(line), "1 object.put canvas_checks %d\n", mask);
        return validRevision(request(line));
    }

    bool loadAlarm(bool& enabled, int& minute, unsigned& rev) {
        auto reply = request("1 clock.alarm.get\n");
        constexpr std::string_view prefix = "OK 1 ";
        if (reply.substr(0, prefix.size()) != prefix) return false;
        reply.remove_prefix(prefix.size());
        const auto split = reply.find(' ');
        unsigned revision = 0, value = 0;
        if (split == reply.npos || !decimal(reply.substr(0, split), revision)) return false;
        reply.remove_prefix(split + 1);
        if (reply.size() < 3 || (reply[0] != '0' && reply[0] != '1') || reply[1] != ' '
            || !decimal(reply.substr(2), value) || value >= 1440) return false;
        if (!revision && (reply[0] != '0' || value != 420)) return false;
        enabled = reply[0] == '1';
        minute = static_cast<int>(value);
        rev = revision;
        return true;
    }

    // Invoke only from the trusted confirmation handler, with the values shown.
    // On failure read back the state; never retry a write automatically.
    bool saveAlarm(bool enabled, int minute, unsigned expectedRev, unsigned& newRev) {
        if (minute < 0 || minute >= 1440 || expectedRev == std::numeric_limits<unsigned>::max())
            return false;
        char line[64];
        std::snprintf(line, sizeof(line), "1 clock.alarm.set %u %d %d\n",
                      expectedRev, int(enabled), minute);
        char receipt[48];
        std::snprintf(receipt, sizeof(receipt), "OK 1 %u %d %d",
                      expectedRev + 1, int(enabled), minute);
        if (request(line) != receipt) return false;
        newRev = expectedRev + 1;
        return true;
    }

    bool poweroff() { return request("1 system.poweroff\n") == "OK 1"; }

    bool savePrefab(const std::string& name, const std::string& data) {
        if (!aios::prefab_wire::name(name) || !aios::prefab_wire::data(data)) return false;
        return request("1 canvas.prefab.save " + name + " " + data + "\n") == "OK 1";
    }

    bool loadPrefab(const std::string& name, std::string& data) {
        if (!aios::prefab_wire::name(name)) return false;
        constexpr std::string_view prefix = "OK 1 ";
        std::string wire(prefix.size() + aios::prefab_wire::max_data + 1, '\0');
        const auto result = request("1 canvas.prefab.load " + name + "\n", 2000, &wire);
        if (result.substr(0, prefix.size()) != prefix) return false;
        const auto value = result.substr(prefix.size());
        if (!aios::prefab_wire::data(value)) return false;
        data.assign(value.data(), value.size());
        return true;
    }

private:
    char buffer_[512];

    static bool decimal(std::string_view text, unsigned& value) {
        if (text.empty() || (text.size() > 1 && text.front() == '0')) return false;
        const auto end = text.data() + text.size();
        const auto parsed = std::from_chars(text.data(), end, value);
        return parsed.ec == std::errc{} && parsed.ptr == end;
    }

    static bool validRevision(std::string_view reply) {
        constexpr std::string_view prefix = "OK 1 canvas_checks ";
        if (reply.substr(0, prefix.size()) != prefix) return false;
        uint64_t revision = 0;
        auto end = reply.data() + reply.size();
        auto parsed = std::from_chars(reply.data() + prefix.size(), end, revision);
        return parsed.ec == std::errc{} && parsed.ptr == end && revision > 0;
    }

    static int64_t nowMs() {
        timespec t{};
        clock_gettime(CLOCK_MONOTONIC, &t);
        return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
    }

    // One request per connection. Only retry before sending any bytes.
    std::string_view request(std::string_view line, int timeoutMs = 2000, std::string* wire = nullptr,int bufferFd=-1) {
        if (geteuid() != 1000) return {};
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::strcpy(address.sun_path, "/run/aios.sock");
        const auto deadline = nowMs() + timeoutMs;
        while (nowMs() < deadline) {
            int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            if (fd < 0) return {};
            if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {
                close(fd);
                return {};
            }
            if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0) {
#ifdef __linux__
                // A replacement socket must not be able to approve its own client.
                ucred server{};
                socklen_t size = sizeof(server);
                if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &server, &size) != 0
                    || size != sizeof(server) || server.uid != 0) {
                    close(fd);
                    return {};
                }
#endif
                auto reply = exchange(fd, line, deadline, wire ? wire->data() : buffer_,
                                      wire ? wire->size() : sizeof(buffer_),bufferFd);
                close(fd);
                return reply;
            }
            const int error = errno;
            close(fd);
            // Core may still be binding the socket and setting its permissions.
            if (error != ENOENT && error != ECONNREFUSED && error != EAGAIN &&
                error != EACCES && error != EINTR) break;
            poll(nullptr, 0, 20);
        }
        return {};
    }

    std::string_view exchange(int fd, std::string_view line, int64_t deadline, char* buffer, size_t capacity,int bufferFd) {
        size_t used = 0;
        while (used < capacity) {
            auto remaining = deadline - nowMs();
            if (remaining <= 0) break;
            const short interest = line.empty() ? POLLIN : POLLOUT;
            pollfd p{fd, interest, 0};
            int ready = poll(&p, 1, int(remaining));
            if (ready < 0 && errno == EINTR) continue;
            if (ready <= 0 || !(p.revents & interest)) break;
            ssize_t n;
            if(line.empty())n=recv(fd,buffer+used,capacity-used,0);
            else if(bufferFd<0)n=send(fd,line.data(),line.size(),MSG_NOSIGNAL);
            else{
                iovec part{const_cast<char*>(line.data()),line.size()};
                msghdr message{};message.msg_iov=&part;message.msg_iovlen=1;
                n=aios::files::send_with_buffer(fd,message,bufferFd,MSG_NOSIGNAL);
                if(n>0)bufferFd=-1;
            }
            if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
            if (n <= 0) break;
            if (!line.empty()) {
                line.remove_prefix(size_t(n));
            } else {
                used += size_t(n);
                if (buffer[used - 1] == '\n') return {buffer, used - 1};
            }
        }
        return {};
    }
};

} // namespace canvas
