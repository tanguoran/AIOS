#include "server.hpp"
#include "core.hpp"
#include "text.hpp"
#include "file_channel.hpp"

#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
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
    uint64_t file_ticket = 0;
    std::string file_id;
    int buffer = -1;
    void release_buffer(){if(buffer>=0){close(buffer);buffer=-1;}}

    void disconnect() {
        if (fd != -1) {
            release_buffer();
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

// Do not wait for file writes, SQLite or a full disk in the Core event loop.
// Only this private channel connects the file worker to the authenticated IPC.
class FileWorker {
    using Clock = std::chrono::steady_clock;
    int fd_ = -1;
    pid_t child_ = -1;
    uint64_t ticket_ = 0;
    std::string offline_ = "no_volume";
    bool restartable_ = false;
    Clock::time_point retry_{};

    static void finish(Client& client, const std::string& payload) {
        auto reply = "OK " + client.file_id + " " + payload + "\n";
        client.file_ticket = 0;
        client.file_id.clear();
        client.enqueue(reply);
    }
    void start() {
#ifdef __linux__
        retry_ = Clock::now()+std::chrono::seconds(1);
        int marker = open(files::stamp_path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        if (marker < 0) return;
        char buf[64]{};
        auto count = read(marker, buf, sizeof(buf));
        close(marker);
        offline_ = "worker_unavailable";
        if (count != 36) {
            if (count > 0 && count < 32 && std::string_view(buf,count).find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyz_") == std::string_view::npos)
                offline_.assign(buf,count);
            return;
        }
        restartable_ = true;
        int pair[2];
        if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) return;
        if (nonblocking(pair[0])) child_ = fork();
        if (!child_) {
            close(pair[0]);
            if (dup2(pair[1], files::worker_fd) < 0 || fcntl(files::worker_fd, F_SETFD, 0)) _exit(1);
            int null_fd = open("/dev/null", O_RDWR | O_CLOEXEC);
            if (null_fd < 0) _exit(1);
            for (int stream=0; stream<3; ++stream) if (dup2(null_fd, stream) < 0) _exit(1);
            // In particular, do not inherit the Core listener or object DB.
#ifdef SYS_close_range
            if (syscall(SYS_close_range, 4u, ~0u, 0u) < 0)
#endif
            {
                const auto limit = sysconf(_SC_OPEN_MAX);
                if (limit < 0) _exit(1);
                for (int n = 4; n < limit; ++n) close(n);
            }
            execl("/usr/bin/aios-files", "aios-files", "--serve", static_cast<char*>(nullptr));
            _exit(1);
        }
        close(pair[1]);
        if (child_ > 0) fd_ = pair[0];
        else close(pair[0]);
#endif
    }
public:
    explicit FileWorker(bool guest) { if (guest) start(); }
    ~FileWorker() { stop(); }
    int fd() const { return fd_; }
    void stop(bool shutdown_requested = true) {
        if (shutdown_requested) restartable_=false;
        if (fd_ >= 0) shutdown(fd_, SHUT_WR);
        if (child_ <= 0) return;
        for (unsigned i = 0; i < 250; ++i) {
            // Drain replies while closing so accepted commits can finish.
            // After power loss the durable receipt remains authoritative.
            uint64_t ignored=0;
            std::string data;
            while (fd_>=0 && files::receive_packet(fd_,ignored,data)) {}
            auto waited = waitpid(child_, nullptr, WNOHANG);
            if (waited == child_ || (waited < 0 && errno == ECHILD)) {
                child_ = -1;
                break;
            }
            usleep(20000);
        }
        if (fd_ >= 0) { close(fd_); fd_=-1; }
        if (child_>0) {
            kill(child_, SIGKILL);
            while (waitpid(child_, nullptr, 0) < 0 && errno == EINTR) {}
            child_ = -1;
        }
    }
    void submit(Client& client, const Response& result) {
        client.file_id = result.file_call;
        // Accept a fresh request after a worker failure. Never re-send the
        // previous call or recover its transient plan/stream credentials.
        if (fd_<0 && restartable_ && Clock::now()>=retry_) start();
        if (fd_ < 0) {
            finish(client, "{\"status\":\"offline\",\"error\":\"" + offline_ + "\"}");
        } else if (files::send_packet(fd_, ++ticket_, result.reply,client.buffer)) {
            client.file_ticket = ticket_;
        } else {
            finish(client, R"({"status":"rejected","error":"busy"})");
        }
    }
    void receive(Clients& clients) {
        uint64_t ticket = 0;
        std::string data;
        if (!files::receive_packet(fd_,ticket,data) || !valid_text(data)) {
            stop(false);
            for (auto& client : clients) if (client.file_ticket)
                finish(client, R"({"status":"unknown","error":"worker_unavailable"})");
            return;
        }
        for (auto& client : clients) if (client.file_ticket == ticket) {
            finish(client, data);
            return;
        }
        // Caller disconnected. Never deliver a late reply to a reused fd.
    }
};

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

void dispatch(Core& core, Clients& clients, Client& requester, FileWorker& files) {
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
    if (!result.file_call.empty()) {
        files.submit(requester, result);
        return;
    }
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

void receive(Core& core, Clients& clients, Client& client, FileWorker& files) {
    // One chunk per poll round limits work done on behalf of a single sender.
    char chunk[4096];
    iovec part{chunk,client.peer.protocol_runtime ? sizeof chunk : size_t(128)};
    msghdr msg{};msg.msg_iov=&part;msg.msg_iovlen=1;
    int passed=-1;
    const ssize_t size = files::receive_with_buffer(client.fd,msg,
        client.peer.protocol_runtime && client.buffer<0 && client.line.empty() ? &passed : nullptr);
    if(passed>=0)client.buffer=passed;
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
            dispatch(core, clients, client, files);
            client.release_buffer();
            client.line.clear();
            client.invalid = false;
            if (client.fd < 0 || client.pending != PowerAction::none || client.file_ticket) {
                return;
            }
        } else if (client.line.size() >= (client.peer.protocol_runtime ? runtime_line : max_line)) {
            client.invalid = true;
        } else if (!client.invalid) {
            client.line.push_back(static_cast<char>(byte));
        }
    }
}

void flush(Core& core, Client& client, FileWorker& files) {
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
        files.stop();
        if (!core.signal_init(client.pending)) {
            std::fputs("Could not signal init.\n", stderr);
        }
        client.disconnect();
    }
}

bool run(Core& core, int listener, Clients& clients) {
    FileWorker files(core.guest());
    std::array<pollfd, max_clients + 2> fds{};
    while (!stopping) {
        core.tick();
        fds.back() = {listener, POLLIN, 0};
        fds[max_clients] = {files.fd(), POLLIN, 0};
        for (std::size_t i = 0; i < clients.size(); ++i) {
            const Client& client = clients[i];
            const short interest = client.file_ticket ? 0 : client.output.empty() ? POLLIN : POLLOUT;
            fds[i] = {client.fd, interest, 0};
        }
        if (poll(fds.data(), fds.size(), 500) < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (fds[max_clients].revents) files.receive(clients);
        for (std::size_t i = 0; i < clients.size(); ++i) {
            auto& client = clients[i];
            const short events = fds[i].revents;
            if (client.fd < 0) {
                continue;
            }
            if (events & (POLLERR | POLLNVAL)) {
                client.disconnect();
            } else if (events & POLLIN) {
                receive(core, clients, client, files);
            } else if (events & POLLOUT) {
                flush(core, client, files);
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
