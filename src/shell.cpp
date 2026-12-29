#include "shell.hpp"
#include "canvas_questions.hpp"
#include "text.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/utsname.h>
#include <termios.h>
#include <unistd.h>

namespace aios {
namespace {

constexpr char version[] = "AIOS v0.0.6";
const char* runningVersion(){
    return access("/etc/aios-portable",F_OK)==0?"AIOS v0.0.7-preview.1":version;
}
constexpr char prompt[] = "AIOS > ";
constexpr std::size_t max_line = 4 + 32 + 1 + 256; // put KEY VALUE
// A canonical Linux tty can silently discard bytes beyond 4095. Reject a
// saturated line instead of interpreting a truncated instruction.
constexpr std::size_t max_console_line = 4094;
constexpr int timeout_ms = 2000;
bool guest_questions = false;

std::string_view trim(std::string_view line) {
    constexpr auto spaces = " \t\r";
    auto start = line.find_first_not_of(spaces);
    return start == line.npos ? std::string_view{} :
        line.substr(start, line.find_last_not_of(spaces) - start + 1);
}

long long now_ms() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000LL + ts.tv_nsec / 1000000;
}

bool ready(int fd, short events, long long deadline) {
    pollfd item{fd, events, 0};
    for (;;) {
        auto left = deadline - now_ms();
        if (left <= 0) return false;
        int n = poll(&item, 1, static_cast<int>(left));
        if (n < 0 && errno == EINTR) continue;
        return n > 0 && (item.revents & events);
    }
}

bool ask_canvas(std::string_view question) {
#ifdef __linux__
    using demo::Questions;
    if (!guest_questions || geteuid() != 1000) return false;
    int fd = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strcpy(addr.sun_path, Questions::path);
    // Linux AF_UNIX connects immediately or reports a full/unavailable listener.
    // Verify the listener's credentials from listen() before sending any text.
    ucred server{};
    socklen_t length = sizeof(server);
    char reply[Questions::maxAnswer + 1];
    bool success=false;
    if (connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0
        && getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &server, &length) == 0
        && length == sizeof(server) && server.uid == 0
        && send(fd, question.data(), question.size(), MSG_NOSIGNAL) == ssize_t(question.size())) {
        auto deadline=now_ms()+timeout_ms;
        bool streaming=false;
        for (;;) {
            pollfd fds[]={{fd,POLLIN,0},{streaming?STDIN_FILENO:-1,POLLIN,0}};
            const auto left=deadline-now_ms();
            if(left<=0)break;
            int result=poll(fds,2,int(left));
            if(result<0&&errno==EINTR)continue;
            if(result<=0)break;
            if(fds[1].revents&POLLIN){
                char line[512];
                const auto len=read(STDIN_FILENO,line,sizeof(line));
                if(len<0&&errno==EINTR)continue;
                if(len<=0)break;
                const auto input=line[len-1]=='\n'
                    ?trim({line,static_cast<std::size_t>(len-1)}):std::string_view{};
                if(input=="ai cancel"){
                    // Wait for the event loop to join the worker before reporting success.
                    if(send(fd,"@",1,MSG_NOSIGNAL)!=1)break;
                    std::puts("\nCancel requested.");
                }else if(input=="ai off"||input=="ai forget"||input=="ai share off"||
                         input=="ai context revoke"||input=="ai context share off"||
                         input=="ai context pause"||input=="ai context cancel"){
                    // A revocation must survive a race with the final stream packet.
                    // Submit it independently on a newly authenticated connection.
                    close(fd);
                    std::putchar('\n');
                    return ask_canvas("@"+std::string(input.substr(3)));
                }else{
                    std::puts("\nBusy. Type ai cancel or press Esc on the canvas.");
                }
            }
            if(!fds[0].revents)continue;
            const auto n=recv(fd,reply,sizeof(reply),0);
            if(n<=0||std::size_t(n)>Questions::maxAnswer||
               !aios::valid_text({reply,std::size_t(n)}))break;
            if(reply[0]=='+'){
                if(question=="@off"||question=="@forget"||question=="@share off"||
                   question.substr(0,9)=="@context ")break;
                if(!streaming)deadline=now_ms()+ai::turnTimeoutMs+10000;
                streaming=true;
                std::fwrite(reply+1,1,n-1,stdout);
                std::fflush(stdout);
                continue;
            }
            if(streaming)std::putchar('\n');
            std::printf("%.*s\n",int(n),reply);
            success=true;
            break;
        }
    }
    close(fd);
    return success;
#else
    (void)question;
    return false;
#endif
}

void input_key() {
#ifdef __linux__
    termios saved{};
    if(!guest_questions||tcgetattr(STDIN_FILENO,&saved)!=0){
        std::puts("A guest terminal is required.");
        return;
    }
    auto hidden=saved;
    hidden.c_lflag&=~(ECHO|ECHONL|ISIG);
    if(tcsetattr(STDIN_FILENO,TCSAFLUSH,&hidden)!=0)return;
    std::fputs("API key (hidden, session only): ",stdout);
    std::fflush(stdout);
    char input[512]={'!'};
    auto count=ready(STDIN_FILENO,POLLIN,now_ms()+60000)?read(STDIN_FILENO,input+1,sizeof(input)-1):-1;
    tcsetattr(STDIN_FILENO,TCSAFLUSH,&saved);
    std::putchar('\n');
    bool valid=count>1&&count<=257&&input[count]=='\n';
    for(int i=1;valid&&i<count;i++)valid=input[i]>' '&&input[i]<127;
    if(!valid)std::puts("Key entry cancelled.");
    else if(!ask_canvas({input,std::size_t(count)}))std::puts("Canvas unavailable.");
    explicit_bzero(input,sizeof(input));
#endif
}

int connect_core(const char* path) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
#ifdef __APPLE__
    address.sun_len = sizeof(address);
#endif
    if (std::strlen(path) >= sizeof(address.sun_path)) return -1;
    std::strcpy(address.sun_path, path);

    // BusyBox can start the shell before Core has created its socket.
    const auto deadline = now_ms() + timeout_ms;
    do {
        int fd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (fd < 0) return -1;
        if (fcntl(fd, F_SETFL, O_NONBLOCK) < 0) {
            close(fd);
            return -1;
        }
        if (connect(fd, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == 0)
            return fd;
        int error = errno;
        if (error == EINPROGRESS && ready(fd, POLLOUT, deadline)) {
            socklen_t size = sizeof(error);
            if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) == 0 && !error)
                return fd;
        }
        close(fd);
        if (error != ENOENT && error != ECONNREFUSED && error != EAGAIN) break;
        poll(nullptr, 0, 25);
    } while (now_ms() < deadline);
    return -1;
}

bool send_frame(int fd, std::string_view frame, long long deadline) {
    while (!frame.empty() && ready(fd, POLLOUT, deadline)) {
        auto n = send(fd, frame.data(), frame.size(), 0);
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
        if (n <= 0) return false;
        frame.remove_prefix(static_cast<std::size_t>(n));
    }
    return frame.empty();
}

void status() {
    utsname info{};
    std::puts("Core: running");
    if (uname(&info) == 0) {
        std::printf("Kernel: %s %s\nArchitecture: %s\n",
                    info.sysname, info.release, info.machine);
    } else {
        std::puts("Kernel information unavailable.");
    }
    std::printf("Shell PID: %ld\n", static_cast<long>(getpid()));
}

void uptime() {
#ifdef __linux__
    constexpr auto clock_id = CLOCK_BOOTTIME;
#else
    constexpr auto clock_id = CLOCK_MONOTONIC;
#endif
    timespec ts{};
    if (clock_gettime(clock_id, &ts) == 0)
        std::printf("Uptime: %lld s\n", static_cast<long long>(ts.tv_sec));
    else
        std::puts("Uptime unavailable.");
}

} // namespace

Shell::~Shell() { disconnect(); }

void Shell::disconnect() {
    if (socket_ >= 0) close(socket_);
    socket_ = -1;
    used_ = 0;
}

bool Shell::handle(std::string_view frame, Request* pending) {
    // Validate after reassembly: a UTF-8 character can straddle two reads.
    if (!valid_text(frame)) return false;
    if (frame.substr(0, 6) == "EVENT ") {
        if (!pending) std::putchar('\n');
    } else {
        if (!pending || pending->complete) return false;
        const bool ok = frame.substr(0, 3) == "OK ";
        if (!ok && frame.substr(0, 4) != "ERR ") return false;
        auto reply = frame.substr(ok ? 3 : 4);
        char id[16];
        std::snprintf(id, sizeof(id), "%u", pending->id);
        if (reply.substr(0, reply.find(' ')) != id) return false;
        pending->complete = true;
        pending->ok = ok;
        if (ok && std::strcmp(pending->capability, "system.status") == 0)
            status();
    }
    std::printf("%.*s\n", static_cast<int>(frame.size()), frame.data());
    if (!pending) std::fputs(prompt, stdout);
    return std::fflush(stdout) == 0;
}

bool Shell::receive(Request* pending) {
    // A read can split a frame or return an event and reply together.
    char bytes[512];
    auto count = recv(socket_, bytes, sizeof(bytes), 0);
    if (count < 0 && (errno == EAGAIN || errno == EINTR)) return true;
    if (count <= 0) return false;
    for (ssize_t i = 0; i < count; ++i) {
        char c = bytes[i];
        if (c == '\n') {
            if (!handle({frame_, used_}, pending)) return false;
            used_ = 0;
        } else {
            if (used_ == sizeof(frame_)) return false;
            frame_[used_++] = c;
        }
    }
    return true;
}

bool Shell::call(const char* capability, std::string_view args) {
    if (socket_ < 0) socket_ = connect_core(path_);
    if (socket_ < 0) {
        std::puts("Core unavailable.");
        return false;
    }
    Request request{next_id_, capability};
    next_id_ = next_id_ == 2147483647u ? 1 : next_id_ + 1;
    char frame[514];
    int n = std::snprintf(frame, sizeof(frame), "%u %s%s%.*s\n", request.id,
                          capability, args.empty() ? "" : " ",
                          static_cast<int>(args.size()), args.empty() ? "" : args.data());
    const auto deadline = now_ms() + timeout_ms;
    if (n > 0 && static_cast<std::size_t>(n) < sizeof(frame) &&
        send_frame(socket_, {frame, static_cast<std::size_t>(n)}, deadline)) {
        while (!request.complete && ready(socket_, POLLIN, deadline)) {
            if (!receive(&request)) break;
        }
    }
    if (!request.complete) {
        // Core may have committed the write already. Never replay it automatically.
        disconnect();
        std::puts("Core request failed. Outcome unknown. Subscriptions lost.");
    }
    return request.complete && request.ok;
}

void Shell::dispatch(std::string_view line) {
    line = trim(line);
    if (line.empty()) return;
    if (line == "help") {
        std::puts("Commands: help version status uptime clear reboot poweroff\n"
                  "          caps | put KEY VALUE | get KEY | list | watch | unwatch | admin");
        if (guest_questions) std::puts("          ask TEXT | ai help | files status\n"
            "          objects list | create timer SECONDS | create memo/check/counter\n"
            "          objects info/open/delete KEY | timer.pause/timer.start/timer.reset KEY [FIELD]");
    } else if(guest_questions&&line=="files status") {
        if(!ask_canvas("@files status"))std::puts("File service unavailable.");
    } else if(guest_questions&&line.substr(0,8)=="objects ") {
        if(!demo::Questions::valid(line,demo::Questions::maxQuestion))std::puts("Invalid object command.");
        else if(!ask_canvas("@"+std::string(line)))std::puts("System service unavailable.");
    } else if(guest_questions&&(line=="ai"||line=="ai help")) {
        std::puts("ai status | ai probe | ai endpoint HTTPS_BASE | ai model NAME | ai timeout MS\n"
                  "ai key (hidden prompt) | ai on | ai off | ai forget | ai cancel\n"
                  "ask TEXT | ai json QUESTION (requires a connected model)\n"
                  "ai verify-recovery QUESTION (test: omit final stream marker after commit)\n"
                  "ai share status (one question) | ai share off | ai visuals on\n"
                  "ai context status | explain | share once | share session | revoke | default\n"
                  "ai context pause | resume | cancel | select ID | pref SCOPE KEY VALUE\n"
                  "ai layout preview | accept | reject | undo | pin ID | unpin ID\n"
                  "ai canvas inspect | begin N | chunk HEX | apply\n"
                  "ai canvas preview local/REF NAME | page N | confirm NAME | restore NAME\n"
                  "Cloud sends questions, recent turns, window titles and bounds, and authorized tool results.");
    } else if(guest_questions&&line=="ai key") {
        input_key();
    } else if(guest_questions&&line.substr(0,3)=="ai ") {
        if(!demo::Questions::valid(line.substr(3),demo::Questions::maxQuestion))std::puts("Invalid AI command.");
        else if(!ask_canvas("@"+std::string(line.substr(3))))std::puts("Canvas unavailable.");
    } else if (line == "ask") {
        std::puts("Usage: ask TEXT");
    } else if (line.substr(0, 4) == "ask ") {
        auto question = trim(line.substr(4));
        if (!valid_text(line)) std::puts("Expected printable UTF-8.");
        else if (question.size() > demo::Questions::maxQuestion) std::puts("Question too long.");
        else if (!ask_canvas("?"+std::string(question))) std::puts("Canvas questions unavailable.");
    } else if (line == "version") {
        std::puts(runningVersion());
    } else if (line == "uptime") {
        uptime();
    } else if (line == "clear") {
        std::fputs("\033[2J\033[H", stdout);
    } else if (line == "status") {
        call("system.status");
    } else if (line == "caps") {
        call("capability.list");
    } else if (line == "list") {
        call("object.list");
    } else if (line == "watch") {
        call("event.subscribe");
    } else if (line == "unwatch") {
        call("event.unsubscribe");
    } else if (line == "admin") {
        call("admin.stats");
    } else if (line == "poweroff" || line == "reboot") {
        // Init may terminate us as soon as Core queues its reply.
        sigset_t block, previous;
        sigemptyset(&block);
        sigaddset(&block, SIGTERM);
        sigaddset(&block, SIGHUP);
        if (sigprocmask(SIG_BLOCK, &block, &previous) != 0) {
            std::perror("Cannot mask shutdown signals");
            return;
        }
        bool accepted = call(line == "poweroff" ? "system.poweroff" : "system.reboot");
        if (accepted) {
            disconnect();
            std::puts(line == "poweroff" ? "Powering off..." : "Rebooting...");
        }
        std::fflush(stdout);
        sigprocmask(SIG_SETMASK, &previous, nullptr);
        if (accepted) {
            // Do not process more input while init is shutting down. Recover
            // the console if Core acknowledged the request but init did not act.
            const auto deadline = now_ms() + 6000;
            for (;;) {
                auto remaining = deadline - now_ms();
                if (remaining <= 0) break;
                poll(nullptr, 0, static_cast<int>(remaining));
            }
            std::puts("Shutdown timed out. Console resumed.");
        }
    } else if (line.substr(0, 4) == "get " || line.substr(0, 4) == "put ") {
        if (!valid_text(line)) {
            std::puts("Expected printable UTF-8.");
            return;
        }
        call(line[0] == 'g' ? "object.get" : "object.put", trim(line.substr(4)));
    } else {
        std::puts("Unknown command. Type 'help'.");
    }
}

int Shell::run() {
    std::printf("Welcome to %s\n%s", runningVersion(), prompt);
    char line[max_console_line];
    std::size_t length = 0;
    bool overflow = false;
    while (std::fflush(stdout) == 0) {
        pollfd inputs[] = {{STDIN_FILENO, POLLIN, 0}, {socket_, POLLIN, 0}};
        if (poll(inputs, 2, -1) < 0) {
            if (errno == EINTR) continue;
            return 1;
        }
        if (inputs[1].revents && !receive(nullptr)) {
            disconnect();
            std::printf("\nCore disconnected. Subscriptions lost.\n%s", prompt);
        }
        if (!inputs[0].revents) continue;
        char bytes[512];
        auto count = read(STDIN_FILENO, bytes, sizeof(bytes));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) return count < 0 ? 1 : 0;
        for (ssize_t i = 0; i < count; ++i) {
            if (bytes[i] == '\n') {
                const std::string_view command(line,length);
                const bool question=guest_questions && (command.substr(0,4)=="ask " ||
                    command.substr(0,8)=="ai json " || command.substr(0,19)=="ai verify-recovery ");
                if (overflow || (length>max_line && !question)) std::puts("Command too long.");
                else dispatch({line, length});
                std::fputs(prompt, stdout);
                length = 0;
                overflow = false;
            } else if (length < sizeof(line)) {
                line[length++] = bytes[i];
            } else {
                overflow = true;
            }
        }
    }
    return 1;
}

} // namespace aios

int main(int argc, char** argv) {
    const char* path;
    if (argc == 3 && std::strcmp(argv[1], "--host") == 0) {
        path = argv[2];
    } else if (argc == 2 && std::strcmp(argv[1], "--guest") == 0) {
        if (setgroups(0, nullptr) || setgid(1000) || setuid(1000)) {
            std::perror("Cannot drop shell privileges");
            return 1;
        }
        path = "/run/aios.sock";
        aios::guest_questions = true;
    } else {
        std::fputs("Usage: aios-shell --guest | --host SOCKET\n", stderr);
        return 2;
    }
    signal(SIGPIPE, SIG_IGN);
    return aios::Shell(path).run();
}
