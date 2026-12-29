// Local App Surface transport. Only the two trusted UI processes receive frame
// descriptors. The WebKit content process has no access to this protocol.
#include "surface.hpp"
#include "input_text.hpp"
#include "site.hpp"
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fcntl.h>
#include <poll.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace orbit {
namespace {
using Clock = std::chrono::steady_clock;
// The sealed memfd extent is virtual. ftruncate and mmap leave unwritten
// pages sparse, so each slot consumes RAM only for the submitted rectangle.
constexpr size_t slotSize = size_t(surfaceMaxWidth) * surfaceMaxHeight * sizeof(uint32_t);
constexpr uint32_t protocol = 0x53460002;
constexpr uint32_t xrgb = 0x34325258; // DRM_FORMAT_XRGB8888, native little-endian.
constexpr unsigned maxPending = 64;
constexpr unsigned maxBatch = 24;
enum Kind : uint32_t {
    Hello = 1, Configure, Ready, Frame, Release, Presented, Event, Visibility,
    CloseRequest, Data, Selection
};

// Both ends are native processes from the same image. No pointer-bearing fields.
struct Packet {
    uint32_t version = protocol, size = 0;
    uint64_t epoch = 0, sequence = 0, config = 0, frame = 0, ticket[2] = {};
    uint32_t kind = 0, slot = 0, format = xrgb, stride = 0;
    int32_t w = 0, h = 0, type = 0, x = 0, y = 0, value = 0, mods = 0;
    uint32_t reserved = 0;
    char bytes[std::max<size_t>(surfaceMaxMessage,canvas::input::maxText)]{};
    size_t limit() const {
        return kind==Event || kind==Selection ? canvas::input::maxText : surfaceMaxMessage;
    }
    explicit Packet(Kind k = Hello) : kind(k) {}
};
constexpr size_t prefix = offsetof(Packet, bytes);
static_assert(prefix == 104, "Check the local wire layout");

uint64_t token() {
    uint64_t id;
    ssize_t count;
    do { count = getrandom(&id, sizeof(id), 0); } while (count < 0 && errno == EINTR);
    return count == sizeof(id) ? id : 0;
}

bool address(const char* path, sockaddr_un& a) {
    if (!path || *path != '/' || std::strlen(path) >= sizeof(a.sun_path)) return false;
    a.sun_family = AF_UNIX;
    std::strcpy(a.sun_path, path);
    return true;
}

bool authenticate(int fd, int uid) {
    ucred c{};
    socklen_t n = sizeof(c);
    if (uid < 0 || getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &c, &n) || n != sizeof(c) ||
        c.uid != uid_t(uid) || c.pid <= 0) return false;
#ifdef AIOS_ORBIT_TEST
    return c.uid == geteuid();
#else
    // The launcher writes this record before exec. Peer IDs alone are not
    // sufficient, as other processes (e.g. WebKit helpers) may share a UID.
    char path[80], wanted[32], actual[32];
    std::snprintf(path, sizeof(path), "/run/orbit-pids/%d", uid);
    int size = std::snprintf(wanted, sizeof(wanted), "%d\n", int(c.pid));
    int record = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (record < 0) return false;
    struct stat st{};
    bool matches = fstat(record, &st) == 0 && S_ISREG(st.st_mode) &&
                   st.st_uid == 0 && !(st.st_mode & 0022) &&
                   read(record, actual, sizeof(actual)) == size && !std::memcmp(actual, wanted, size);
    close(record);
    if (!matches) return false;
#ifdef SO_PEERPIDFD
    constexpr int peerPidFd = SO_PEERPIDFD;
#else
    constexpr int peerPidFd = 77; // Linux 6.18 arm64, older libc headers.
#endif
    int pidfd = -1;
    n = sizeof(pidfd);
    if (getsockopt(fd, SOL_SOCKET, peerPidFd, &pidfd, &n) || pidfd < 0) return false;
    pollfd peer{pidfd, POLLIN, 0};
    bool live = n == sizeof(pidfd) && ::poll(&peer, 1, 0) == 0;
    close(pidfd);
    return live;
#endif
}

struct Pool {
    int fds[2] = {-1, -1};
    void* pages[2] = {MAP_FAILED, MAP_FAILED};
    static constexpr int seals = F_SEAL_SEAL | F_SEAL_GROW | F_SEAL_SHRINK;
    void clear() {
        for (void*& p : pages) {
            if (p != MAP_FAILED) munmap(p, slotSize);
            p = MAP_FAILED;
        }
        for (int& fd : fds) {
            if (fd >= 0) close(fd);
            fd = -1;
        }
    }
    ~Pool() { clear(); }
    bool map(bool producer) {
        for (int i = 0; i < 2; ++i) {
            int& fd = fds[i];
            if (!producer) {
                fd = memfd_create("aios-surface", MFD_CLOEXEC | MFD_ALLOW_SEALING);
                if (fd < 0 || ftruncate(fd, slotSize) || fcntl(fd, F_ADD_SEALS, seals) < 0) return false;
            }
            struct stat st{};
            if (fd < 0 || fstat(fd, &st) || !S_ISREG(st.st_mode) ||
                st.st_size != off_t(slotSize) || fcntl(fd, F_GET_SEALS) != seals) return false;
            pages[i] = mmap(nullptr, slotSize, PROT_READ | (producer ? PROT_WRITE : 0), MAP_SHARED, fd, 0);
            if (pages[i] == MAP_FAILED) return false;
        }
        return true;
    }
};

// Always collect and dispose of unexpected descriptors, including malformed
// packets. MSG_TRUNC and MSG_CTRUNC invalidate the entire record.
struct Rights {
    int fds[2] = {-1, -1};
    unsigned count = 0;
    ~Rights() { for (int fd : fds) if (fd >= 0) close(fd); }
    bool extract(msghdr& msg) {
        bool valid = !(msg.msg_flags & (MSG_TRUNC | MSG_CTRUNC));
        for (auto* c = CMSG_FIRSTHDR(&msg); c; c = CMSG_NXTHDR(&msg, c)) {
            if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS ||
                c->cmsg_len < CMSG_LEN(0)) { valid = false; continue; }
            const auto len = c->cmsg_len - CMSG_LEN(0);
            if (len % sizeof(int)) valid = false;
            for (size_t pos = 0; pos + sizeof(int) <= len; pos += sizeof(int)) {
                int fd;
                std::memcpy(&fd, CMSG_DATA(c) + pos, sizeof(fd));
                if (count < 2) fds[count++] = fd;
                else { close(fd); valid = false; }
            }
        }
        return valid;
    }
};

struct Transport {
    int socket = -1;
    uint64_t epoch = 0, tx = 0, rx = 0;
    Pool pool;
    std::deque<std::string> messages;
    void reset() {
        if (socket >= 0) close(socket);
        socket = -1;
        epoch = tx = rx = 0;
        messages.clear();
        pool.clear();
    }
    ~Transport() { reset(); }

    bool write(Packet& p, const int* descriptors = nullptr) {
        if (socket < 0 || !epoch || p.size > p.limit()) return false;
        p.epoch = epoch;
        p.sequence = tx + 1;
        iovec iov{&p, prefix + p.size};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        alignas(cmsghdr) char control[CMSG_SPACE(2 * sizeof(int))]{};
        if (descriptors) {
            msg.msg_control = control;
            msg.msg_controllen = sizeof(control);
            auto* c = CMSG_FIRSTHDR(&msg);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(2 * sizeof(int));
            std::memcpy(CMSG_DATA(c), descriptors, 2 * sizeof(int));
        }
        ssize_t n;
        do { n = sendmsg(socket, &msg, MSG_DONTWAIT | MSG_NOSIGNAL); } while (n < 0 && errno == EINTR);
        if (n != ssize_t(iov.iov_len)) return false;
        ++tx;
        return true;
    }

    // 0 is an empty receive queue, -1 signals a closed or invalid stream.
    int read(Packet& p, Rights& rights) {
        alignas(cmsghdr) char control[CMSG_SPACE(2 * sizeof(int))]{};
        iovec iov{&p, sizeof(p)};
        msghdr msg{};
        msg.msg_iov = &iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control;
        msg.msg_controllen = sizeof(control);
        ssize_t n;
        do { n = recvmsg(socket, &msg, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); } while (n < 0 && errno == EINTR);
        if (n < 0) return (errno == EWOULDBLOCK || errno == EAGAIN) ? 0 : -1;
        if (!rights.extract(msg) || n < ssize_t(prefix) || p.version != protocol ||
            p.size > p.limit() || size_t(n) != prefix + p.size ||
            (p.kind != Data && p.kind != Event && p.kind != Selection && p.size && (p.kind != Frame || p.size > 253)) ||
            !p.epoch || p.format != xrgb ||
            (epoch && epoch != p.epoch) || p.sequence != rx + 1 || p.reserved) return -1;
        ++rx;
        return 1;
    }

    bool sendData(const std::string& text) {
        if (text.empty() || text.size() > surfaceMaxMessage) return false;
        Packet p(Data);
        p.size = uint32_t(text.size());
        std::memcpy(p.bytes, text.data(), p.size);
        return write(p);
    }
    bool data(const Packet& p) {
        if (!p.size || messages.size() >= maxPending) return false;
        messages.emplace_back(p.bytes, p.size);
        return true;
    }
    bool pop(std::string& text) {
        if (messages.empty()) return false;
        text = std::move(messages.front());
        messages.pop_front();
        return true;
    }
};
} // namespace

// The download lane uses the same root-owned pid records and live peer
// verification as the frame transport, including in standalone C/W mode.
bool runtimePeer(int fd,int uid){return authenticate(fd,uid);}

struct Server::State {
    Transport link;
    int listener = -1, peerUid = -1;
    uint64_t generation = 0; // Host-owned, survives disconnect and frame counter reset.
    std::string path;
    struct stat bound{};
    int w = 0, h = 0, shotW = 0, shotH = 0;
    int pendingCopy = 0;
    uint64_t config = 0, ready = 0, shot = 0, lastFrame = 0, shown = 0, firstFrame = 0;
    uint64_t tickets[2] = {};
    SurfacePixels snapshot;
    std::string label;
    bool visible = true, opened = false;
    Clock::time_point handshake{};
    ~State() {
        if (listener >= 0) close(listener);
        struct stat st{};
        if (!path.empty() && !lstat(path.c_str(), &st) && st.st_dev == bound.st_dev &&
            st.st_ino == bound.st_ino && S_ISSOCK(st.st_mode)) unlink(path.c_str());
    }

    bool offer() {
        if (!link.epoch || !w || !h) return true;
        pendingCopy = 0;
        Packet p(Configure);
        p.config = ++config;
        firstFrame = 0;
        p.w = w;
        p.h = h;
        p.stride = uint32_t(w * 4);
        p.value = visible;
        if (config == 1) {
            if (!link.pool.map(false)) return false;
            for (int i = 0; i < 2; ++i) {
                p.ticket[i] = tickets[i] = token();
                if (!tickets[i]) return false;
            }
        }
        return link.write(p, config == 1 ? link.pool.fds : nullptr);
    }
    bool consume(Packet& p) {
        if (!link.epoch) {
            if (p.kind != Hello || p.w != surfaceMaxWidth || p.h != surfaceMaxHeight) return false;
            link.epoch = p.epoch;
            return offer();
        }
        if (p.kind == Data) return link.data(p);
        if (p.config > config || !p.config) return false;
        if (p.kind == Selection) {
            if (!p.size || p.value <= 0) return false;
            // Late replies are harmless, even if a client was reconfigured.
            if (p.value == pendingCopy && p.config == config) {
                pendingCopy = 0;
                canvas::input::clipboard().deliver(p.value,std::string(p.bytes,p.size));
            }
            return true;
        }
        if (p.kind == Ready) {
            if (p.config <= ready || !validSurfaceSize(p.w, p.h)) return false;
            if (p.config == config && (p.w != w || p.h != h)) return false;
            ready = p.config;
            return true;
        }
        if (p.kind != Frame || p.slot >= 2 || p.config != ready || !validSurfaceSize(p.w, p.h) ||
            p.stride != uint32_t(p.w * 4) || p.frame <= lastFrame ||
            !tickets[p.slot] || p.ticket[0] != tickets[p.slot]) return false;
        lastFrame = p.frame;
        // A final frame may have been sent just before the client learned it
        // was hidden. Keep that snapshot for restoration, without presenting.
        bool use = p.config == config;
        if (use) {
            if (p.w != w || p.h != h) return false;
            auto* dest=snapshot.prepare(w,h);
            if (!dest) return false;
            std::memcpy(dest, link.pool.pages[p.slot], size_t(w) * h * sizeof(uint32_t));
            shot = p.frame;
            label.assign(p.bytes,p.size);
            if (!firstFrame) firstFrame = shot;
            shotW = w;
            shotH = h;
        }
        Packet reply(Release);
        reply.config = p.config;
        reply.frame = p.frame;
        reply.slot = p.slot;
        reply.value = use;
        // A new unpredictable ticket proves that the producer has consumed
        // this exact release before submitting the slot again.
        reply.ticket[0] = tickets[p.slot] = token();
        return reply.ticket[0] && link.write(reply);
    }
};

Server::Server() : state(new State) {}
Server::~Server() = default;

bool Server::listen(const char* path, int peerUid) {
    auto& s = *state;
    sockaddr_un a{};
    if (!address(path, a) || s.listener >= 0) return false;
    const int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    if (bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0) {
        // Recover only this service's stale socket. Never unlink another
        // user's socket or a live endpoint, even after an unclean exit.
        struct stat st{}, now{};
        bool stale = errno == EADDRINUSE && !lstat(path, &st) && S_ISSOCK(st.st_mode) &&
                     st.st_uid == geteuid() &&
                     connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) < 0 &&
                     errno == ECONNREFUSED && !lstat(path, &now) &&
                     now.st_dev == st.st_dev && now.st_ino == st.st_ino;
        if (!stale || unlink(path) || bind(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a))) {
            close(fd);
            return false;
        }
    }
    s.listener = fd;
    s.path = path;
    s.peerUid = peerUid;
    if (lstat(path, &s.bound) || chmod(path, 0660) || ::listen(fd, 4)) return false;
    return true;
}

int Server::fd() const { return state->link.socket >= 0 ? state->link.socket : state->listener; }
bool Server::connected() const { return state->link.socket >= 0 && state->link.epoch; }
bool Server::ready() const { return connected() && state->firstFrame && state->ready == state->config &&
                                   state->shotW == state->w && state->shotH == state->h; }
int Server::width() const { return state->shotW; }
int Server::height() const { return state->shotH; }
uint64_t Server::frame() const { return state->shot; }
const std::string& Server::frameLabel() const { return state->label; }
const uint32_t* Server::pixels() const { return state->shot ? state->snapshot.data() : nullptr; }
canvas::SurfaceFrame Server::snapshot() const {
    const auto& s = *state;
    return {connected() ? s.generation : 0, s.config, s.shot, pixels(),
            size_t(s.shotW) * s.shotH, s.shotW, s.shotH, s.visible && ready()};
}

void Server::disconnect() {
    auto& s = *state;
    s.link.reset();
    s.pendingCopy = 0;
    s.config = s.ready = s.shot = s.lastFrame = s.shown = s.firstFrame = 0;
    s.shotW = s.shotH = 0;
    s.opened = false;
    s.label.clear();
    s.snapshot.clear();
}

bool Server::poll() {
    auto& s = *state;
    if (s.listener < 0) return false;
    bool changed = false;
    if (s.link.socket < 0) {
        int fd = accept4(s.listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        if (fd < 0) return false;
        if (!authenticate(fd, s.peerUid)) { close(fd); return false; }
        ++s.generation;
        s.link.socket = fd;
        s.handshake = Clock::now() + std::chrono::seconds(2);
    }
    if (!s.link.epoch && Clock::now() >= s.handshake) { disconnect(); return true; }
    for (unsigned i = 0; i < maxBatch; ++i) {
        Packet p;
        Rights rights;
        int status = s.link.read(p, rights);
        if (status == 0) break;
        if (status < 0 || rights.count || !s.consume(p)) { disconnect(); return true; }
        if (p.kind != Ready) changed = true;
    }
    return changed;
}

bool Server::configure(int width, int height) {
    if (!validSurfaceSize(width, height)) return false;
    auto& s = *state;
    if (s.w == width && s.h == height) return true;
    s.w = width;
    s.h = height;
    if (s.offer()) return true;
    disconnect();
    return false;
}

bool Server::send(const std::string& text) { return state->link.sendData(text); }
bool Server::receive(std::string& text) { return state->link.pop(text); }

bool Server::input(const Input& in) {
    auto& s = *state;
    if (!connected()) return false;
    const bool cancel = in.type == Input::Cancel || (in.type == Input::Focus && !in.value);
    // The last written frame remains the input target while a client is
    // rendering its successor. A size/configuration change cancels this lease.
    if (!cancel && (!ready() || !s.visible || s.shown < s.firstFrame)) return false;
    Packet p(Event);
    p.config = s.config;
    p.frame = s.shown;
    p.type = in.type;
    p.x = in.x;
    p.y = in.y;
    p.value = in.value;
    p.mods = in.mods;
    if (in.carriesText()) {
        if (!canvas::input::cleanText(in.text) || in.text.size()>sizeof(p.bytes)) return false;
        p.size=uint32_t(in.text.size());
        std::memcpy(p.bytes,in.text.data(),p.size);
    }
    if (in.selection()) {
        if (in.value<=0) return false;
        s.pendingCopy=in.value;
    }
    if (s.link.write(p)) return true;
    if (in.type != Input::Move || (errno != EAGAIN && errno != EWOULDBLOCK)) disconnect();
    return false;
}

void Server::visibility(bool visible) {
    auto& s = *state;
    if (visible == s.visible) return;
    s.visible = visible;
    if (connected()) {
        Packet p(Visibility);
        p.value = visible;
        if (!s.link.write(p)) disconnect();
    }
}
void Server::closeRequest() {
    Packet p(CloseRequest);
    if (connected() && !state->link.write(p)) disconnect();
}
bool Server::openAddress(const std::string& url) {
    auto& s=*state;
    if (!connected() || s.opened || (!publicAddress(url) && !allowedAddress(url))) return false;
#ifndef AIOS_ORBIT_TEST
    // Only the standalone UI accepts a startup destination. The engine
    // socket has a separate authenticated action protocol.
    if (s.peerUid!=1001) return false;
#endif
    if (!s.link.sendData(url)) return false;
    s.opened=true;
    return true;
}
void Server::presented() {
    presented(state->shot);
}
void Server::presented(uint64_t frame) {
    auto& s = *state;
    if (!ready() || !s.visible || frame <= s.shown || frame > s.shot || frame < s.firstFrame) return;
    Packet p(Presented);
    p.config = s.config;
    p.frame = frame;
    if (!s.link.write(p)) disconnect();
    else s.shown = frame;
}

struct Client::State {
    Transport link;
    int w = 0, h = 0;
    uint64_t config = 0, sequence = 0, shown = 0;
    uint64_t tickets[2]{}, active[2]{};
    size_t written[2]{};
    bool visible = false, closing = false;
    std::deque<Input> events;

    // Reclaim the unused tail after a large shrink. Only the producer can
    // punch holes, and only after the compositor released that exact slot.
    // Failure to reclaim does not affect the lease or the next frame.
    void trim(unsigned slot) {
        const size_t bytes=size_t(w)*h*sizeof(uint32_t);
        if (active[slot] || written[slot]<=bytes+1024*1024) return;
        const long pageSize=sysconf(_SC_PAGESIZE);
        if (pageSize<=0) return;
        const size_t keep=(bytes+pageSize-1)/pageSize*pageSize;
        auto* page=static_cast<uint8_t*>(link.pool.pages[slot]);
        if (keep<written[slot] && !madvise(page+keep,written[slot]-keep,MADV_REMOVE))
            written[slot]=keep;
    }

    bool consume(Packet& p, Rights& rights) {
        if (rights.count && p.kind != Configure) return false;
        switch (p.kind) {
        case Configure: {
            if (p.config != config + 1 || !validSurfaceSize(p.w, p.h) || p.stride != uint32_t(p.w * 4) ||
                rights.count != (config ? 0u : 2u)) return false;
            if (!config) {
                for (int i = 0; i < 2; ++i) {
                    std::swap(link.pool.fds[i], rights.fds[i]);
                    tickets[i] = p.ticket[i];
                    if (!tickets[i]) return false;
                }
                if (!link.pool.map(true)) return false;
            }
            w = p.w;
            h = p.h;
            config = p.config;
            visible = p.value;
            trim(0);
            trim(1);
            events.clear();
            Packet response(Ready);
            response.w = w;
            response.h = h;
            response.config = config;
            return link.write(response);
        }
        case Release:
            if (p.slot >= 2 || !p.frame || p.frame != active[p.slot] ||
                !p.ticket[0] || !p.config || p.config > config) return false;
            active[p.slot] = 0;
            tickets[p.slot] = p.ticket[0];
            trim(p.slot);
            return true;
        case Presented:
            if (!p.frame || p.frame > sequence || p.frame <= shown || p.config > config) return false;
            shown = p.frame;
            return true;
        case Visibility:
            visible = p.value;
            return true;
        case CloseRequest:
            closing = true;
            return true;
        case Event: {
            if (p.type < Input::Move || p.type > Input::Cut || p.config != config ||
                p.frame != shown || (p.mods & ~63)) return false;
            Input event{Input::Type(p.type), p.x, p.y, p.value, p.mods};
            if (event.carriesText() != (p.size>0) || (event.selection()&&p.value<=0)) return false;
            if (p.size) {
                event.text.assign(p.bytes,p.size);
                if (!canvas::input::cleanText(event.text)) return false;
            }
            if (!events.empty() && event.type == Input::Move && events.back().type == Input::Move) {
                events.back() = event;
                return true;
            }
            if (events.size() >= maxPending) return false;
            events.push_back(event);
            return true;
        }
        case Data: return link.data(p);
        default: return false;
        }
    }
};

Client::Client() : state(new State) {}
Client::~Client() = default;
void Client::disconnect() { state.reset(new State); }
bool Client::connect(const char* path, int peerUid) {
    sockaddr_un a{};
    if (!address(path, a) || connected()) return false;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof(a)) || !authenticate(fd, peerUid)) {
        close(fd);
        return false;
    }
    state->link.socket = fd;
    state->link.epoch = token();
    Packet p(Hello);
    p.w = surfaceMaxWidth;
    p.h = surfaceMaxHeight;
    if (state->link.write(p)) return true;
    disconnect();
    return false;
}
int Client::fd() const { return state->link.socket; }
bool Client::connected() const { return fd() >= 0; }
bool Client::poll() {
    if (!connected()) return false;
    for (unsigned i = 0; i < maxBatch; ++i) {
        Packet p;
        Rights rights;
        int status = state->link.read(p, rights);
        if (!status) break;
        if (status < 0 || !state->consume(p, rights)) { disconnect(); return false; }
    }
    return true;
}
int Client::width() const { return state->w; }
int Client::height() const { return state->h; }
uint64_t Client::configuration() const { return state->config; }
bool Client::visible() const { return state->visible; }
bool Client::closing() const { return state->closing; }
bool Client::input(Input& ev) {
    if (state->events.empty()) return false;
    ev = state->events.front();
    state->events.pop_front();
    return true;
}
bool Client::selection(int request,const std::string& text) {
    if (!connected()||!state->config||request<=0||!canvas::input::cleanText(text))return false;
    Packet p(Selection);
    p.config=state->config;p.value=request;
    p.size=uint32_t(text.size());
    std::memcpy(p.bytes,text.data(),p.size);
    return state->link.write(p);
}
bool Client::send(const std::string& text) { return state->link.sendData(text); }
bool Client::receive(std::string& text) { return state->link.pop(text); }
uint64_t Client::presented() const { return state->shown; }
uint64_t Client::submitted() const { return state->sequence; }
bool Client::submit(const uint32_t* pixels, int width, int height, const std::string& label) {
    if (label.size()>253) return false;
    auto& s = *state;
    if (!pixels || !s.visible || s.closing || !s.config || width != s.w || height != s.h) return false;
    int slot = s.active[0] ? 1 : 0;
    if (s.active[slot]) return false;
    Packet p(Frame);
    p.size = uint32_t(label.size());
    std::memcpy(p.bytes,label.data(),label.size());
    p.slot = slot;
    p.ticket[0] = s.tickets[slot];
    p.config = s.config;
    p.w = width;
    p.h = height;
    p.stride = uint32_t(width * 4);
    p.frame = s.sequence + 1;
    const size_t bytes=size_t(width)*height*sizeof(uint32_t);
    std::memcpy(s.link.pool.pages[slot], pixels, bytes);
    s.written[slot]=std::max(s.written[slot],bytes);
    if (!s.link.write(p)) return false;
    s.active[slot] = ++s.sequence;
    return true;
}
} // namespace orbit
