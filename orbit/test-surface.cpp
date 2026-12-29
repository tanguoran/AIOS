// Packed pixel tests run natively on Windows too. The socket, memfd and
// process tests require Linux. No framebuffer, installed app or credentials.
#ifndef AIOS_ORBIT_TEST
#error Compile the transport and this test with -DAIOS_ORBIT_TEST.
#endif
#ifdef NDEBUG
#error This test requires assertions.
#endif

#include "surface.hpp"
#include "input_text.hpp"
#include "surface_group.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <vector>
#ifdef __linux__
#include <dirent.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
using namespace orbit;

void packedPixels() {
    SurfacePixels frame;
    assert(!frame.data() && !frame.prepare(0,800) && !frame.prepare(3841,1) &&
           !frame.prepare(1,2161) && !frame.prepare(-1,-1));
    for (auto dims : {std::array<int,2>{1280,800}, {1920,1080}, {2560,1440},
                      {3440,1440}, {3839,2159}, {3840,2160}, {800,600}}) {
        const int w=dims[0],h=dims[1];
        const size_t row=size_t(w)*4, stride=row+16;
        // Cover padded lines and a last line with no padding, exactly as
        // accepted from a borrowed WPE buffer. Use a nonaligned base.
        const size_t bytes=stride*(h-1)+row;
        std::vector<uint8_t> raw(bytes+1,0xab);
        auto* p=raw.data()+1;
        auto put=[&](int x,int y,uint32_t color){
            std::memcpy(p+stride*y+4*x,&color,4);
        };
        for (int y=0;y<h;++y) {
            put(0,y,0xff000000u+unsigned(y));
            put(w-1,y,0xffabcdefu-unsigned(y));
        }
        put(w/2,h/2,0x80201008u);
        put(w/2+1,h/2,0);
        assert(!frame.copyArgb(nullptr,bytes,stride,w,h));
        assert(!frame.copyArgb(p,bytes-1,stride,w,h));
        assert(!frame.copyArgb(p,bytes,row-1,w,h));
        assert(!frame.copyArgb(p,bytes,SIZE_MAX,w,h));
        assert(frame.copyArgb(p,bytes,stride,w,h));
        std::fill(raw.begin(),raw.end(),0);
        const auto* pixels=frame.data();
        for (int y=0;y<h;++y) {
            assert(pixels[y*w]==0xff000000u+unsigned(y));
            assert(pixels[(y+1)*w-1]==0xffabcdefu-unsigned(y));
        }
        assert(pixels[(h/2)*w+w/2]==0xff9f8f87u);
        assert(pixels[(h/2)*w+w/2+1]==0xffffffffu);
    }
    frame.clear();
    assert(!frame.data());
}

#ifdef __linux__
int descriptorCount() {
    DIR* dir = opendir("/proc/self/fd");
    assert(dir);
    int count = 0;
    while (readdir(dir)) ++count;
    closedir(dir);
    return count;
}

void largeFrame(const char* path) {
    Server server;
    Client client;
    constexpr int w=3840,h=2160;
    assert(server.listen(path,geteuid()) && server.configure(w,h));
    assert(client.connect(path,geteuid()) && server.poll() && client.poll());
    assert(client.width()==w && client.height()==h);
    std::vector<uint32_t> src(size_t(w)*h,0xffbada55u);
    src.front()=0xff123456u;
    src.back()=0xffabcdefu;
    assert(client.submit(src.data(),w,h));
    assert(server.poll() && server.ready() && server.width()==w && server.height()==h);
    assert(std::memcmp(server.pixels(),src.data(),src.size()*4)==0);
    server.presented();
    assert(server.input({Input::Down,w-1,h-1}));
    Input event;
    assert(client.poll() && client.input(event) && event.x==w-1 && event.y==h-1);

    // Reconfigure with both full-resolution frames still leased. The client
    // must not trim a slot until its release, or reuse either old frame.
    assert(client.submit(src.data(),w,h) && client.submit(src.data(),w,h));
    assert(server.configure(801,603) && client.poll());
    assert(!client.submit(src.data(),801,603) && !server.input({Input::Up,w-1,h-1}));
    assert(server.poll() && !server.ready() && client.poll());
    src[801*603-1]=0xff332211u;
    assert(client.submit(src.data(),801,603) && server.poll() && server.ready());
    assert(server.pixels()[801*603-1]==0xff332211u);
    server.presented(1);
    assert(!server.input({Input::Down,800,602}));
    server.presented();
    assert(server.input({Input::Down,800,602}) && client.poll() && client.input(event));
    assert(event.x==800 && event.y==602);
    assert(server.configure(w,h) && client.poll());
    assert(client.submit(src.data(),w,h) && server.poll() && server.ready());
    assert(std::memcmp(server.pixels(),src.data(),src.size()*4)==0);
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
    const auto configured=client.configuration();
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
    auto& board=canvas::input::clipboard();
    board.clear();
    const int ticket=board.request();
    // A surface cannot publish a selection without this server requesting
    // one first, even with a guessed number from the most recent gesture.
    assert(client.selection(ticket,"unsolicited")&&server.poll()&&board.text.empty());
    assert(server.input({Input::Text,0,0,0,0,"こんにちは"}));
    assert(server.input({Input::Paste,0,0,0,0,"a\n中文"}));
    const std::string longPaste(canvas::input::maxText,'x');
    assert(server.input({Input::Paste,0,0,0,0,longPaste}));
    assert(!server.input({Input::Paste,0,0,0,0,longPaste+"x"}));
    assert(!server.input({Input::Text,0,0,0,0,std::string("\xc0\xaf",2)}));
    assert(server.input({Input::Copy,0,0,ticket}));
    assert(client.poll()&&client.input(ev)&&ev.type==Input::Text&&ev.text=="こんにちは");
    assert(client.input(ev)&&ev.type==Input::Paste&&ev.text=="a\n中文");
    assert(client.input(ev)&&ev.type==Input::Paste&&ev.text==longPaste);
    assert(client.input(ev)&&ev.type==Input::Copy&&ev.value==ticket&&!client.input(ev));
    assert(!client.selection(ticket,std::string("\0",1))&&!client.selection(ticket,longPaste+"x"));
    assert(client.selection(ticket+1,"stale")&&server.poll()&&board.text.empty());
    assert(client.selection(ticket,"文字列")&&server.poll()&&board.text=="文字列");
    assert(client.selection(ticket,"repeat")&&server.poll()&&board.text=="文字列");
    assert(!server.receive(copy)); // the App/WidgetSDK message queue never sees this payload
    board.clear();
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
    assert(client.configuration()==configured+3 && client.width()==w && client.height()==h);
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

void freshSession(const char* path) {
    Server listener;
    assert(listener.listen(path,geteuid()) && listener.configure(640,480));
    for(const std::string url:{"http://127.0.0.1:8777/buffers","https://example.org/"}) {
        Client app;
        assert(!listener.openAddress(url));
        assert(app.connect(path,geteuid()) && listener.poll() && app.poll());
        assert(!listener.frame() && !listener.pixels() && !listener.ready());
        assert(!app.presented() && !app.submitted() && app.configuration()==1);
        assert(app.width()==640 && app.height()==480);
        std::string received;
        assert(!app.receive(received));
        assert(!listener.openAddress("http://example.org/"));
        assert(!listener.openAddress("https://127.0.0.1/"));
        assert(listener.openAddress(url) && !listener.openAddress(url));
        assert(app.poll() && app.receive(received) && received==url && !app.receive(received));
        std::vector<uint32_t> pixels(640*480,0x123456);
        assert(app.submit(pixels.data(),640,480) && listener.poll() && listener.ready());
        listener.closeRequest();
        listener.disconnect();
        assert(!app.poll() || app.closing());
    }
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

// Exercise the real seqpacket + memfd path. Each source has its own
// connection, configuration, slots, frame numbering and input stream.
void compositedCard(const std::string& path) {
    Server base, top;
    Client a, b;
    const auto other=path+".top";
    assert(base.listen(path.c_str(),geteuid()) && top.listen(other.c_str(),geteuid()));
    assert(base.configure(8,6) && top.configure(5,4));
    assert(a.connect(path.c_str(),geteuid()) && b.connect(other.c_str(),geteuid()));
    assert(base.poll() && top.poll() && a.poll() && b.poll());
    uint32_t blue[48], red[20];
    std::fill_n(blue,48,0x3366cc);
    std::fill_n(red,20,0xe04736);
    red[1]=0x884411;
    assert(a.submit(blue,8,6) && b.submit(red,5,4) && base.poll() && top.poll());
    canvas::SurfaceGroup group;
    canvas::Raster dst(12,10);
    dst.clip={1,1,10,8};
    const canvas::Rect body{2,2,8,6}, overlay{6,4,5,4};
    auto pixel=[&](int x,int y){return dst.pixels[y*dst.W+x];};
    auto paint=[&](bool second) {
        group.begin(body);
        assert(group.draw(dst,base,body));
        if (second) assert(group.draw(dst,top,overlay));
    };
    paint(false);
    assert(pixel(6,4)==blue[0] && !pixel(1,2));
    assert(!group.input({Input::Down,4,4}));
    group.presented(true);
    assert(a.poll() && a.presented()==1 && b.poll() && !b.presented());
    paint(true);
    assert(pixel(5,4)==blue[0] && pixel(7,4)==red[1] && !pixel(10,4));
    group.presented(false);
    assert(b.poll() && !b.presented() && !group.input({Input::Down,7,4}));
    paint(true);
    // A newly arrived frame must not be acknowledged for a previous draw.
    red[1]=0x226699;
    assert(b.submit(red,5,4) && top.poll());
    group.presented(true);
    assert(b.poll() && b.presented()==1 && pixel(7,4)==0x884411);
    paint(true);
    group.presented(true);
    assert(b.poll() && b.presented()==2 && a.poll() && a.presented()==1);
    assert(pixel(7,4)==red[1] && pixel(5,4)==blue[0]);
    assert(!group.input({Input::Down,10,4}));
    assert(group.input({Input::Down,7,4}) && group.captured());
    assert(group.input({Input::Move,3,3}) && group.input({Input::Up,3,3}));
    assert(!group.captured() && group.input({Input::KeyDown,0,0,30}));
    Input e;
    assert(b.poll() && b.input(e) && e.type==Input::Focus && e.value);
    assert(b.input(e) && e.type==Input::Down && e.x==1 && e.y==0);
    assert(b.input(e) && e.type==Input::Move && e.x==-3 && e.y==-1);
    assert(b.input(e) && e.type==Input::Up && e.x==-3 && e.y==-1);
    assert(b.input(e) && e.type==Input::KeyDown && e.value==30 && !b.input(e));
    assert(a.poll() && !a.input(e));
    // Transparent input margins fall through even when the pixels overlap.
    group.begin(body);
    assert(group.draw(dst,base,body));
    assert(group.draw(dst,top,overlay,canvas::Rect{7,4,2,2},128));
    assert(pixel(7,4)==canvas::blend(blue[0],red[1],128));
    group.presented(true);
    assert(group.input({Input::Down,6,4}) && group.input({Input::Up,6,4}));
    assert(a.poll() && a.input(e) && e.type==Input::Focus && e.value);
    assert(a.input(e) && e.type==Input::Down && e.x==4 && e.y==2);
    assert(a.input(e) && e.type==Input::Up && !a.input(e));
    assert(b.poll() && b.input(e) && e.type==Input::Cancel);
    assert(b.input(e) && e.type==Input::Focus && !e.value && !b.input(e));
    // No input or receipts for a superseded layout, even after an ABA resize.
    assert(group.input({Input::Down,7,4}));
    paint(true);
    assert(top.configure(6,4) && top.configure(5,4) && b.poll());
    assert(b.submit(red,5,4) && top.poll());
    group.presented(true);
    assert(!group.captured() && !group.input({Input::Up,7,4}));
    assert(!group.input({Input::Down,7,4}) && b.poll() && b.presented()==2);
    paint(true);
    group.presented(true);
    assert(b.poll() && b.presented()==3);
    assert(group.input({Input::Down,7,4}));
    const auto old=top.snapshot().generation;
    b.disconnect();
    assert(top.poll() && !top.connected());
    assert(b.connect(other.c_str(),geteuid()) && top.poll() && b.poll());
    assert(b.submit(red,5,4) && top.poll() && top.snapshot().generation!=old);
    assert(!group.input({Input::Up,5,4}) && !group.input({Input::KeyDown,0,0,30}));
    assert(b.poll() && !b.input(e) && !b.presented());
    paint(false);
    group.presented(true);
    assert(group.input({Input::Down,7,4}) && group.input({Input::Up,7,4}));
    group.clear();
    assert(!group.focused() && !group.input({Input::Down,7,4}));
    std::puts("SurfaceGroup: independent frames, clipping, capture, focus, resize and reconnect passed");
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
#endif
}

int main() {
    packedPixels();
    std::puts("App Surface packed ARGB, stride validation, alpha and native pixels through 3840x2160 passed");
#ifdef __linux__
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
    freshSession(path.c_str());
    largeFrame(path.c_str());
    compositedCard(path);
    acrossProcesses(path.c_str());
    assert(descriptorCount() == original);
    assert(rmdir(dir) == 0);
    std::puts("App Surface: 20 reconnects, reconfigure, frame leases, input, controls, "
              "identity rejection, damaged packet, cross-process wake and descriptor recovery passed");
#endif
}
