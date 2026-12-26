#include "server.hpp"
#include "core.hpp"
#include "text.hpp"

#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace aios {
namespace {

constexpr std::size_t max_clients = 16;
constexpr std::size_t max_line = 512;
constexpr std::size_t max_output = 64 * 1024;
constexpr std::size_t runtime_line = 48 * 1024 + 32;
static_assert(runtime_line < max_output, "One complete prefab must fit in the reply queue");
volatile sig_atomic_t stopping = 0;

void stop(int) {
    stopping = 1;
}

bool nonblocking(int fd) {
    const int flags = fcntl(fd, F_GETFL);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

#ifdef __linux__
bool protocol_runtime(int socket_fd, pid_t pid) {
#if defined(SO_PEERPIDFD) || defined(__aarch64__) || defined(__x86_64__)
    if (!trusted_program(pid, "/usr/bin/aios-protocol")) return false;

    // Confirm that the socket's original peer is alive, excluding PID reuse.
#if defined(SO_PEERPIDFD)
    constexpr int peer_pidfd = SO_PEERPIDFD;
#else
    constexpr int peer_pidfd = 77; // Linux arm64 and x86-64 ABI, older libc headers.
#endif
    int fd = -1;
    socklen_t length = sizeof(fd);
    if (getsockopt(socket_fd, SOL_SOCKET, peer_pidfd, &fd, &length) != 0 || fd < 0)
        return false;
    pollfd peer{fd, POLLIN, 0};
    const bool alive = length == sizeof(fd) && poll(&peer, 1, 0) == 0;
    close(fd);
    return alive;
#else
    (void)socket_fd;
    (void)pid;
    return false;
#endif
}
#endif

bool peer_identity(int fd, Session& peer, bool guest) {
#ifdef __linux__
    ucred cred{};
    socklen_t length = sizeof(cred);
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &length) != 0
        || length != sizeof(cred)) {
        return false;
    }
    peer.uid = cred.uid;
    peer.protocol_runtime = guest && cred.uid == 1000 && protocol_runtime(fd, cred.pid);
    return true;
#else
    gid_t gid;
    return !guest && getpeereid(fd, &peer.uid, &gid) == 0;
#endif
}

bool same_socket(const char* path, const struct stat& original) {
    struct stat current{};
    return lstat(path, &current) == 0 && S_ISSOCK(current.st_mode)
        && current.st_dev == original.st_dev && current.st_ino == original.st_ino;
}

// Recover from a crash without replacing a live listener, symlink or regular file.
bool remove_stale(const sockaddr_un& address) {
    struct stat original{};
    const auto* path = address.sun_path;
    if (lstat(path, &original) != 0 || !S_ISSOCK(original.st_mode)
        || original.st_uid != geteuid()) {
        return false;
    }
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (fd < 0) {
        return false;
    }
    const bool stale = nonblocking(fd)
        && connect(fd, reinterpret_cast<const sockaddr*>(&address), sizeof(address)) < 0
        && errno == ECONNREFUSED;
    close(fd);
    return stale && same_socket(path, original) && unlink(path) == 0;
}

bool bind_listener(int fd, const char* path, bool guest, struct stat& bound) {
    sockaddr_un address{};
    if (!*path || std::strlen(path) >= sizeof(address.sun_path)) {
        errno = ENAMETOOLONG;
        return false;
    }
    address.sun_family = AF_UNIX;
#ifdef __APPLE__
    address.sun_len = sizeof(address);
#endif
    std::strcpy(address.sun_path, path);
    const auto* addr = reinterpret_cast<const sockaddr*>(&address);
    if (bind(fd, addr, sizeof(address)) < 0) {
        if (errno != EADDRINUSE || !remove_stale(address)
            || bind(fd, addr, sizeof(address)) < 0) {
            return false;
        }
    }
    if (lstat(path, &bound) != 0 || !S_ISSOCK(bound.st_mode)) {
        return false;
    }
    if (guest && chown(path, 0, 1000) != 0) {
        return false;
    }
    return chmod(path, guest ? 0660 : 0600) == 0 && listen(fd, max_clients) == 0;
}

struct Client {
    int fd = -1;
    Session peer{};
    std::string line;
    bool invalid = false;
    std::string output;
    PowerAction pending = PowerAction::none;

    void disconnect() {
        if (fd != -1) {
            close(fd);
            *this = Client{};
        }
    }

    void enqueue(const std::string& data) {
        if (data.size() > max_output - output.size()) {
            disconnect();
        } else {
            output += data;
        }
    }
};

using Clients = std::array<Client, max_clients>;

void accept_one(int listener, Clients& clients, bool guest) {
    const int fd = accept(listener, nullptr, nullptr);
    if (fd < 0) {
        return;
    }
    Session peer;
    if (nonblocking(fd) && peer_identity(fd, peer, guest)) {
        for (auto& client : clients) {
            if (client.fd < 0) {
                client.fd = fd;
                client.peer = peer;
                return;
            }
        }
    }
    close(fd);
}

void dispatch(Core& core, Clients& clients, Client& requester) {
    if (requester.invalid || !valid_text(requester.line)) {
        requester.enqueue("ERR 0 invalid\n");
        return;
    }
    const uid_t uid = requester.peer.uid;
    std::size_t subscribers = 0;
    for (const auto& client : clients) {
        if (client.peer.subscribed && client.peer.uid == uid) {
            ++subscribers;
        }
    }
    auto result = core.dispatch(requester.peer, requester.line, subscribers);
    if (!result.event.empty()) {
        for (auto& client : clients) {
            if (client.peer.subscribed && client.peer.uid == uid) {
                client.enqueue(result.event);
            }
        }
    }
    if (requester.fd >= 0) {
        requester.pending = result.power;
        if (result.power != PowerAction::none) {
            requester.peer.subscribed = false;
        }
        requester.enqueue(result.reply);
    }
}

void receive(Core& core, Clients& clients, Client& client) {
    // One chunk per poll round limits work done on behalf of a single sender.
    char chunk[128];
    const ssize_t size = recv(client.fd, chunk, sizeof(chunk), 0);
    if (size < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
        return;
    }
    if (size <= 0) {
        client.disconnect();
        return;
    }
    for (ssize_t i = 0; i < size; ++i) {
        const auto byte = static_cast<unsigned char>(chunk[i]);
        if (byte == '\n') {
            dispatch(core, clients, client);
            client.line.clear();
            client.invalid = false;
            if (client.fd < 0 || client.pending != PowerAction::none) {
                return;
            }
        } else if (client.line.size() >= (client.peer.protocol_runtime ? runtime_line : max_line)) {
            client.invalid = true;
        } else if (!client.invalid) {
            client.line.push_back(static_cast<char>(byte));
        }
    }
}

void flush(Core& core, Client& client) {
    const ssize_t size = send(client.fd, client.output.data(), client.output.size(), 0);
    if (size < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) {
        return;
    }
    if (size <= 0) {
        client.disconnect();
        return;
    }
    client.output.erase(0, static_cast<std::size_t>(size));
    if (client.output.empty() && client.pending != PowerAction::none) {
        // Queue the complete reply in the kernel before asking PID 1 to shut down.
        if (!core.signal_init(client.pending)) {
            std::fputs("Could not signal init.\n", stderr);
        }
        client.disconnect();
    }
}

bool run(Core& core, int listener, Clients& clients) {
    std::array<pollfd, max_clients + 1> fds{};
    while (!stopping) {
        core.tick();
        fds.back() = {listener, POLLIN, 0};
        for (std::size_t i = 0; i < clients.size(); ++i) {
            const Client& client = clients[i];
            const short interest = client.output.empty() ? POLLIN : POLLOUT;
            fds[i] = {client.fd, interest, 0};
        }
        if (poll(fds.data(), fds.size(), 500) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        for (std::size_t i = 0; i < clients.size(); ++i) {
            auto& client = clients[i];
            const short events = fds[i].revents;
            if (client.fd < 0) {
                continue;
            }
            if (events & (POLLERR | POLLNVAL)) {
                client.disconnect();
            } else if (events & POLLIN) {
                receive(core, clients, client);
            } else if (events & POLLOUT) {
                flush(core, client);
            } else if (events & POLLHUP) {
                client.disconnect();
            }
        }
        if (fds.back().revents & POLLIN) {
            accept_one(listener, clients, core.guest());
        }
    }
    return true;
}

} // namespace

int serve(Core& core, const char* path) {
    signal(SIGPIPE, SIG_IGN);
    signal(SIGTERM, stop);
    signal(SIGINT, stop);
    struct stat bound{};
    Clients clients{};
    const int fd = socket(AF_UNIX, SOCK_STREAM, 0);
    const bool success = fd >= 0 && nonblocking(fd) && bind_listener(fd, path, core.guest(), bound)
        && run(core, fd, clients);
    if (!success) {
        std::perror("aios-core");
    }
    for (auto& client : clients) {
        client.disconnect();
    }
    if (fd >= 0) {
        close(fd);
    }
    if (same_socket(path, bound)) {
        unlink(path);
    }
    return success ? 0 : 1;
}

} // namespace aios
