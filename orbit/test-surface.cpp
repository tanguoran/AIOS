// Run in a Linux build VM. No framebuffer, installed app or credentials needed.
#ifndef AIOS_ORBIT_TEST
#error Compile the transport and this test with -DAIOS_ORBIT_TEST.
#endif

#include "surface.hpp"
#include <array>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <dirent.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
using namespace orbit;

int descriptorCount() {
    DIR* dir = opendir("/proc/self/fd");
    assert(dir);
    int count = 0;
    while (readdir(dir)) ++count;
    closedir(dir);
    return count;
}

void exchange(const char* path) {
    Server server;
    assert(server.listen(path, geteuid()));
    assert(server.configure(100, 80));
    assert(!server.configure(0, 1) && !server.configure(surfaceMaxWidth+1, 1));
    assert(!server.configure(100, surfaceMaxHeight+1));
    constexpr int w = 100, h = 80;
    Client client;
    assert(client.connect(path, geteuid()));
    assert(server.poll() && !server.ready());
    assert(client.poll() && client.width() == w && client.height() == h);
    assert(!server.poll() && !server.ready());
    assert(!server.input({Input::Down}));
    std::vector<uint32_t> src(w*h, 0x123456);
    assert(!client.submit(src.data(), w-1, h));
    assert(!client.submit(nullptr, w, h));
    assert(client.submit(src.data(), w, h));
    src.back() = 0xabcdef;
    assert(client.submit(src.data(), w, h));
    assert(!client.submit(src.data(), w, h));
    assert(server.poll() && server.ready() && server.frame() == 2);
    assert(server.width() == w && server.height() == h);
    assert(server.pixels()[0] == 0x123456 && server.pixels()[w*h-1] == 0xabcdef);
    assert(client.poll() && !client.presented());
    assert(!server.input({Input::Down}));
    // Both slots released before any screen write. A new producer frame
    // cannot modify the compositor's own immutable snapshot.
    src.back() = 0;
    assert(client.submit(src.data(), w, h));
    assert(server.pixels()[w*h-1] == 0xabcdef);
    server.presented(2);
    assert(server.poll() && server.frame() == 3);
    assert(client.poll() && client.presented() == 2 && client.submitted() == 3);
    assert(server.input({Input::Focus, 0, 0, 1}));
    assert(server.input({Input::Move, 2, 3}));
    assert(server.input({Input::Move, 3, 4}));
    assert(server.input({Input::Down, 3, 4}));
    assert(server.input({Input::Up, 3, 4}));
    assert(server.input({Input::KeyDown, 0, 0, 37, 1}));
    assert(server.input({Input::KeyUp, 0, 0, 37, 1}));
    assert(server.input({Input::Wheel, 7, 6, -1}));
    assert(server.input({Input::Cancel}));
    server.presented();
    assert(client.poll() && client.presented() == 3);
    Input ev;
    assert(client.input(ev) && ev.type == Input::Focus && ev.value);
    assert(client.input(ev) && ev.type == Input::Move && ev.x == 3 && ev.y == 4);
    assert(client.input(ev) && ev.type == Input::Down);
    assert(client.input(ev) && ev.type == Input::Up);
    assert(client.input(ev) && ev.type == Input::KeyDown && ev.value == 37 && ev.mods == 1);
    assert(client.input(ev) && ev.type == Input::KeyUp);
    assert(client.input(ev) && ev.type == Input::Wheel && ev.value == -1);
    assert(client.input(ev) && ev.type == Input::Cancel && !client.input(ev));
    std::string payload(surfaceMaxMessage,'q'), copy;
    assert(!server.send(payload+"!"));
    assert(server.send(payload) && client.poll() && client.receive(copy) && copy == payload);
    assert(!client.receive(copy));
    assert(!client.send("") && !client.send(payload+"!"));
    assert(client.send("ack") && server.poll() && server.receive(copy) && copy == "ack");
    server.visibility(false);
    assert(client.poll() && !client.visible() && !client.submit(src.data(), w, h));
    assert(!server.input({Input::Down}));
    server.visibility(true);
    assert(client.poll() && client.visible());

    // A frame in flight for the old size must be released and never shown.
    assert(client.submit(src.data(), w, h));
    assert(server.configure(90, 72) && server.configure(85, 68) && server.configure(w, h));
    assert(server.poll() && !server.ready() && server.frame() == 3);
    assert(client.poll() && !server.poll() && !server.ready());
    assert(client.submit(src.data(), w, h) && server.poll() && server.ready());
    assert(server.frame() == 5);
    server.presented(3);
    assert(!server.input({Input::Down}));
    server.presented();
    assert(server.input({Input::Down}));
    assert(client.poll() && client.presented() == 5);
    server.closeRequest();
    assert(client.poll() && client.closing());
    client.disconnect();
    assert(server.poll() && !server.connected() && !server.pixels());
}

void reject(const char* path) {
    Server server;
    Client client;
    assert(server.listen(path, geteuid()));
    assert(server.configure(40, 30));
    assert(client.connect(path, geteuid()));
    assert(server.poll() && client.poll());
    assert(!server.poll());
    std::vector<uint32_t> src(1200, 0);
    assert(client.submit(src.data(),40,30));
    // Capture and corrupt a frame's stride in the private local test socket.
    std::array<char,104> packet{};
    assert(recv(server.fd(), packet.data(), packet.size(), 0) == ssize_t(packet.size()));
    packet[68] ^= 1;
    assert(send(client.fd(), packet.data(), packet.size(), MSG_NOSIGNAL) == ssize_t(packet.size()));
    assert(server.poll() && !server.connected() && !server.ready());
    assert(!client.poll());
    assert(client.connect(path, geteuid()) && server.poll() && client.poll());
    std::string oversized(surfaceMaxMessage+200,'q');
    assert(send(client.fd(), oversized.data(), oversized.size(), MSG_NOSIGNAL) == ssize_t(oversized.size()));
    assert(server.poll() && !server.connected() && !server.pixels());
    assert(!client.poll());
}

void waitPacket(int fd) {
    pollfd p{fd,POLLIN,0};
    assert(::poll(&p,1,2000) == 1 && (p.revents & POLLIN));
}

void acrossProcesses(const char* path) {
    // Fork before creating any socket so no process inherits another's endpoint.
    int sync[2];
    assert(pipe(sync) == 0);
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        close(sync[1]);
        char start;
        assert(read(sync[0], &start, 1) == 1);
        close(sync[0]);
        Client app;
        assert(app.connect(path,geteuid()));
        waitPacket(app.fd());
        assert(app.poll() && app.width() == 640 && app.height() == 480);
        std::vector<uint32_t> page(640*480,0x56789a);
        assert(app.submit(page.data(),640,480));
        for (int i = 0; i < 4 && !app.presented(); i++) {
            waitPacket(app.fd());
            assert(app.poll());
        }
        assert(app.presented() == 1);
        _exit(0);
    }
    close(sync[0]);
    Server host;
    assert(host.listen(path, geteuid()) && host.configure(640,480));
    assert(write(sync[1], "x", 1) == 1);
    close(sync[1]);
    for (int i = 0; i < 6 && !host.ready(); i++) {
        waitPacket(host.fd());
        host.poll();
    }
    assert(host.ready() && host.pixels()[640*480-1] == 0x56789a);
    host.presented();
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    assert(host.poll() && !host.connected());
}
}

int main() {
    char dir[] = "/tmp/orbit-test-XXXXXX";
    assert(mkdtemp(dir));
    const std::string path = std::string(dir)+"/app.sock";
    int original = descriptorCount();
    for (int i = 0; i < 20; ++i) {
        exchange(path.c_str());
        assert(descriptorCount() == original);
    }
    {
        orbit::Server host;
        orbit::Client invalid;
        assert(host.listen(path.c_str(), geteuid()+1));
        assert(invalid.connect(path.c_str(), geteuid()));
        assert(!host.poll() && !host.connected() && !invalid.poll());
    }
    reject(path.c_str());
    acrossProcesses(path.c_str());
    assert(descriptorCount() == original);
    assert(rmdir(dir) == 0);
    std::puts("App Surface: 20 reconnects, reconfigure, frame leases, input, controls, "
              "identity rejection, damaged packet, cross-process wake and descriptor recovery passed");
}
