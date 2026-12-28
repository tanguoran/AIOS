#include "display.hpp"

#include <algorithm>
#include <atomic>
#include <pthread.h>
#include <sys/eventfd.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <new>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace canvas {
namespace {

constexpr int maxDevices = 16;
constexpr int batch = 32;
constexpr int maxWake = 32;
constexpr int scanIntervalMs = 750;

int64_t nowMs() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000LL + t.tv_nsec / 1000000;
}

bool writeAt(int fd, const void* data, size_t size, off_t offset) {
    auto p = static_cast<const unsigned char*>(data);
    while (size) {
        ssize_t n = pwrite(fd, p, size, offset);
        if (n < 0 && errno == EINTR) continue;
        if (n == 0) errno = EIO;
        if (n <= 0) return false;
        p += n;
        size -= n;
        offset += n;
    }
    return true;
}

bool channel(fb_bitfield field) {
    return field.length == 8 && field.offset <= 24 && !field.msb_right;
}

int scale(const input_absinfo& axis, int span) {
    const int64_t range = int64_t(axis.maximum) - axis.minimum;
    const auto v = std::clamp(axis.value, axis.minimum, axis.maximum);
    return int(((int64_t(v) - axis.minimum) * (span - 1) + range / 2) / range);
}

struct Device {
    int fd = -1;
    unsigned number = 0;
    input_absinfo ax{}, ay{};
    bool absolute = false;
    bool moved = false;
    bool down = false;
    bool pressed = false;
    bool secondary = false, secondaryDown = false;
    bool dropped = false;
    int64_t dx = 0, dy = 0, wheel = 0;
    input_event queued[batch]{};
    int first=0,count=0;

    bool before(const Device& other) const {
        const auto& a=queued[first];
        const auto& b=other.queued[other.first];
        return a.input_event_sec!=b.input_event_sec?a.input_event_sec<b.input_event_sec:
               a.input_event_usec<b.input_event_usec;
    }

    void axes() {
        absolute = ioctl(fd, static_cast<int>(EVIOCGABS(ABS_X)), &ax) >= 0 && ax.maximum > ax.minimum &&
                   ioctl(fd, static_cast<int>(EVIOCGABS(ABS_Y)), &ay) >= 0 && ay.maximum > ay.minimum;
    }
};

} // namespace

struct Display::State {
    int fb = -1;
    int w = 0, h = 0;
    int x = 0, y = 0;
    bool positioned = false;
    unsigned stride = 0;
    off_t origin = 0;
    unsigned red = 0, green = 0, blue = 0;
    uint32_t alpha = 0;
    uint32_t* converted = nullptr;
    bool writeFailed = false;

    Device devices[maxDevices];
    int64_t scanAt = 0;
    bool accessWarning = false;

    // Each raw event produces at most a move, a button edge and a wheel delta.
    Input pending[batch * 3 + maxDevices]; // also allow disconnect/cancel events
    int head = 0, tail = 0;

    // evdev queues can overflow while the compositor copies a large frame.
    // The worker owns all devices and pending[]. Only the UI reads incoming[].
    // A bounded pipe preserves input order across devices without taking a
    // rendering lock. Writes fit PIPE_BUF and always contain whole records.
    int inputPipe[2]{-1,-1},stop=-1;
    pthread_t worker{};
    std::atomic<bool> ending{false};
    bool buffered=false,overflowReported=false;
    Input incoming[512]{};
    int front=0,end=0;
    bool readInput(Input&,int,const int*,int);
    bool receive(Input&,int,const int*,int);
    void pump();

    ~State() {
        if(buffered){
            ending.store(true);
            eventfd_write(stop,1);
            pthread_join(worker,nullptr);
        }
        if(stop>=0)close(stop);
        for(int fd:inputPipe)if(fd>=0)close(fd);
        for (auto& d : devices)
            if (d.fd >= 0) close(d.fd);
        if (fb >= 0) close(fb);
        delete[] converted;
    }

    bool configure();
    bool draw(const uint32_t* pixels);
    void scan();
    void process(Device& d, const input_event& raw);
    void readDevice(Device& d, short events);
    void emit(Input::Type type, int value = 0) {
        pending[tail++] = {type, x, y, value};
    }
};

bool Display::State::configure() {
    fb_var_screeninfo v{};
    fb_fix_screeninfo f{};
    for (int attempt = 0; attempt < 50; ++attempt) {
        fb = ::open("/dev/fb0", O_RDWR | O_CLOEXEC);
        if (fb >= 0 && ioctl(fb, FBIOGET_VSCREENINFO, &v) == 0) {
            // With fbcon disabled no console has committed the initial KMS mode.
            // Reapply the selected mode once, even if its dimensions match.
            v.activate = FB_ACTIVATE_NOW | FB_ACTIVATE_FORCE;
            if (ioctl(fb, FBIOPUT_VSCREENINFO, &v) == 0 &&
                ioctl(fb, FBIOGET_FSCREENINFO, &f) == 0) break;
        }
        const int error = errno;
        if (fb >= 0) close(fb);
        fb = -1;
        if (attempt == 49 || error == EACCES) {
            std::fprintf(stderr, "canvas: /dev/fb0: %s\n", std::strerror(error));
            return false;
        }
        poll(nullptr, 0, 100);
    }
    std::fprintf(stderr, "canvas: fb0 %.16s %ux%u %u bpp stride=%u RGB offsets=%u,%u,%u\n",
                 f.id, v.xres, v.yres, v.bits_per_pixel, f.line_length,
                 v.red.offset, v.green.offset, v.blue.offset);
    const uint64_t right = (uint64_t(v.xoffset) + v.xres) * 4;
    const uint64_t bottom = uint64_t(v.yoffset) + v.yres;
    if (v.bits_per_pixel != 32 || f.type != FB_TYPE_PACKED_PIXELS ||
        f.visual != FB_VISUAL_TRUECOLOR || !channel(v.red) || !channel(v.green) ||
        !channel(v.blue) || (v.transp.length && !channel(v.transp)) ||
        !v.xres || !v.yres || right > f.line_length || bottom > v.yres_virtual ||
        (bottom - 1) * f.line_length + right > f.smem_len) {
        std::fputs("canvas: unsupported framebuffer layout\n", stderr);
        return false;
    }
    w = int(v.xres);
    h = int(v.yres);
    x = w / 2;
    y = h / 2;
    stride = f.line_length;
    origin = off_t(v.yoffset) * stride + v.xoffset * 4;
    red = v.red.offset;
    green = v.green.offset;
    blue = v.blue.offset;
    if (v.transp.length) alpha = 255u << v.transp.offset;
    if (red != 16 || green != 8 || blue != 0 || alpha) {
        converted = new (std::nothrow) uint32_t[w];
        if (!converted) return false;
    }
    return true;
}

bool Display::State::draw(const uint32_t* pixels) {
    // fb_write schedules DRM damage immediately. The mmap path batches dirty
    // pages for HZ/20 ticks on Linux 6.18's DRM shmem fbdev emulation.
    const size_t rowBytes = size_t(w) * sizeof(uint32_t);
    if (!converted && rowBytes == stride)
        return writeAt(fb, pixels, rowBytes * h, origin);

    for (int row = 0; row < h; ++row, pixels += w) {
        if (converted) {
            for (int col = 0; col < w; ++col) {
                const uint32_t c = pixels[col];
                converted[col] = (((c >> 16) & 255) << red) |
                                 (((c >> 8) & 255) << green) |
                                 ((c & 255) << blue) | alpha;
            }
        }
        if (!writeAt(fb, converted ? converted : pixels, rowBytes,
                     origin + off_t(row) * stride)) return false;
    }
    return true;
}

void Display::State::scan() {
    scanAt = nowMs() + scanIntervalMs;
    DIR* dir = opendir("/dev/input");
    if (!dir) return;
    while (auto* entry = readdir(dir)) {
        unsigned number;
        char extra;
        if (std::sscanf(entry->d_name, "event%u%c", &number, &extra) != 1) continue;
        Device* slot = nullptr;
        bool known = false;
        for (auto& d : devices) {
            if (d.fd >= 0 && d.number == number) known = true;
            if (d.fd < 0) slot = &d;
        }
        if (known || !slot) continue;
        int fd = openat(dirfd(dir), entry->d_name, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0) {
            if (errno == EACCES && !accessWarning) {
                std::perror("canvas: evdev permission");
                accessWarning = true;
            }
            continue;
        }
        slot->fd = fd;
        slot->number = number;
        // Use the same monotonic timestamp domain on keyboard and tablet.
        const int clockId=CLOCK_MONOTONIC;
        ioctl(fd,static_cast<int>(EVIOCSCLOCKID),&clockId);
        slot->axes();
        char name[128]{};
        ioctl(fd, static_cast<int>(EVIOCGNAME(sizeof(name) - 1)), name);
        std::fprintf(stderr, "canvas: event%u %s%s\n", number, name,
                     slot->absolute ? " (absolute)" : "");
    }
    closedir(dir);
}

void Display::State::process(Device& d, const input_event& raw) {
    if (raw.type == EV_SYN && raw.code == SYN_DROPPED) {
        if(!overflowReported){
            std::fputs("canvas: evdev overrun, resynchronizing input\n",stderr);
            overflowReported=true;
        }
        d.dropped = true;
        d.dx = d.dy = d.wheel = 0;
        emit(Input::Cancel);
        return;
    }
    const bool report = raw.type == EV_SYN && raw.code == SYN_REPORT;
    if (d.dropped) {
        if (!report) return;
        d.axes();
        d.moved = d.absolute;
        unsigned char keys[(KEY_CNT + 7) / 8]{};
        ioctl(d.fd, static_cast<int>(EVIOCGKEY(sizeof(keys))), keys);
        d.secondaryDown = d.secondary = (keys[BTN_RIGHT / 8] & (1u << (BTN_RIGHT % 8))) != 0;
        d.pressed = (keys[BTN_LEFT / 8] & (1u << (BTN_LEFT % 8))) ||
                    (keys[BTN_TOUCH / 8] & (1u << (BTN_TOUCH % 8)));
        // Do not turn the resynchronized button state into a fresh click.
        d.down = d.pressed;
        d.dropped = false;
    }

    if (raw.type == EV_ABS && d.absolute) {
        if (raw.code == ABS_X) d.ax.value = raw.value;
        else if (raw.code == ABS_Y) d.ay.value = raw.value;
        else return;
        d.moved = true;
    } else if (raw.type == EV_REL) {
        if (raw.code == REL_X) d.dx += raw.value;
        if (raw.code == REL_Y) d.dy += raw.value;
        // Standard evdev devices also send legacy ticks for high-res scrolling.
        if (raw.code == REL_WHEEL) d.wheel += raw.value;
    } else if (raw.type == EV_KEY) {
        if (raw.code == BTN_LEFT || raw.code == BTN_TOUCH) {
            d.pressed = raw.value != 0;
        } else if (raw.code == BTN_RIGHT) {
            d.secondary = raw.value != 0;
        } else if (raw.code < BTN_MISC && raw.value >= 0 && raw.value <= 2) {
            emit(raw.value == 0 ? Input::KeyUp : raw.value == 2 ? Input::KeyRepeat : Input::Key, raw.code);
        }
    } else if (report) {
        // Some tablets send BTN_LEFT before their coordinates in one packet.
        const int oldX = x, oldY = y;
        if (d.moved) {
            x = scale(d.ax, w);
            y = scale(d.ay, h);
        }
        x = int(std::clamp<int64_t>(x + d.dx, 0, w - 1));
        y = int(std::clamp<int64_t>(y + d.dy, 0, h - 1));
        // The boot-time screen centre is synthetic. Announce a real first
        // position even when its rounded coordinates equal that centre.
        if (x != oldX || y != oldY || (!positioned && (d.moved || d.dx || d.dy))) {
            positioned = true;
            emit(Input::Move);
        }
        if (d.pressed != d.down) emit(d.pressed ? Input::Down : Input::Up);
        if (d.secondary != d.secondaryDown) emit(d.secondary ? Input::RightDown : Input::RightUp);
        d.secondaryDown = d.secondary;
        if (d.wheel) emit(Input::Wheel, int(std::clamp<int64_t>(d.wheel, -32767, 32767)));
        d.down = d.pressed;
        d.dx = d.dy = d.wheel = 0;
        d.moved = false;
    }
}

void Display::State::readDevice(Device& d, short events) {
    if (events & POLLIN) {
        ssize_t n = read(d.fd, d.queued, sizeof(d.queued));
        if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
        if (n > 0) {
            d.first=0;
            d.count=int(size_t(n)/sizeof(input_event));
            return;
        }
    }
    emit(Input::Cancel);
    std::fprintf(stderr, "canvas: event%u disconnected\n", d.number);
    close(d.fd);
    d = Device{};
    scanAt = 0;
}

Display::~Display() { delete state_; }

bool Display::open() {
    if (state_) return true;
    State* s = new (std::nothrow) State;
    if (!s || !s->configure()) {
        delete s;
        return false;
    }
    // UTM enumerates the tablet and mouse before the keyboard. Device
    // numbers are not stable. Open the actual input capabilities as root
    // before the caller permanently drops privileges.
    // A Q35 firmware boot can expose a legacy i8042 keyboard and a USB
    // tablet first. The actual USB keyboard follows on a later event node.
    // After dropping privileges, even a rescan cannot open that root device.
    const bool portable=access("/etc/aios-portable",F_OK)==0;
    const auto deadline=nowMs()+4000;
    for(;;){
        s->scan();
        bool pointer=false,keyboard=false,absolute=false,modernKeyboard=false;
        for(const auto& d:s->devices){
            if(d.fd<0)continue;
            unsigned char keys[(KEY_CNT+7)/8]{};
            if(ioctl(d.fd,static_cast<int>(EVIOCGBIT(EV_KEY,sizeof(keys))),keys)<0)continue;
            auto has=[&](unsigned code){return (keys[code/8]&(1u<<(code%8)))!=0;};
            if(has(BTN_LEFT)||has(BTN_TOUCH)){
                pointer=true;
                absolute|=d.absolute;
            }
            if(has(KEY_A)&&has(KEY_ENTER)){
                keyboard=true;
                input_id id{};
                if(ioctl(d.fd,static_cast<int>(EVIOCGID),&id)>=0&&id.bustype!=BUS_I8042)
                    modernKeyboard=true;
            }
        }
        if(pointer&&keyboard&&(!portable||(absolute&&modernKeyboard)))break;
        if(nowMs()>=deadline){
            std::fprintf(stderr,"canvas: input timeout pointer=%d keyboard=%d\n",pointer,keyboard);
            break;
        }
        poll(nullptr,0,50);
    }
    state_ = s;
    return true;
}

int Display::width() const { return state_ ? state_->w : 0; }
int Display::height() const { return state_ ? state_->h : 0; }

bool Display::present(const uint32_t* pixels) {
    if (!state_ || !pixels) return false;
    const bool failed = !state_->draw(pixels);
    if (failed && !state_->writeFailed) std::perror("canvas: fb0 write");
    state_->writeFailed = failed;
    return !failed;
}

bool Display::bufferInput() {
    if(!state_)return false;
    auto& s=*state_;
    if(s.buffered)return true;
    if(s.stop>=0||pipe2(s.inputPipe,O_CLOEXEC|O_NONBLOCK)!=0)return false;
    s.stop=eventfd(0,EFD_CLOEXEC|EFD_NONBLOCK);
    if(s.stop<0)return false;
    if(pthread_create(&s.worker,nullptr,[](void* raw)->void* {
        static_cast<State*>(raw)->pump();
        return nullptr;
    },&s)!=0)return false;
    s.buffered=true;
    return true;
}

void Display::State::pump(){
    static_assert(sizeof pending<=4096);
    while(!ending.load()){
        Input ev;
        if(!readInput(ev,-1,&stop,1))continue;
        const auto first=head-1;
        const auto bytes=(tail-first)*sizeof(Input);
        while(!ending.load()){
            const auto n=write(inputPipe[1],pending+first,bytes);
            if(n==ssize_t(bytes))break;
            if(n<0&&errno==EINTR)continue;
            if(n<0&&errno==EAGAIN){
                pollfd fds[]={{inputPipe[1],POLLOUT,0},{stop,POLLIN,0}};
                poll(fds,2,-1);
                continue;
            }
            std::fputs("canvas: input channel failed\n",stderr);
            return;
        }
        head=tail;
    }
}

bool Display::peek(Input& ev) const {
    if(!state_)return false;
    auto& s=*state_;
    if(s.buffered){
        if(s.front==s.end)return false;
        ev=s.incoming[s.front];
    }else{
        if(s.head==s.tail)return false;
        ev=s.pending[s.head];
    }
    return true;
}

void Display::coalesceMoves(Input& move) {
    if(!state_||move.type!=Input::Move)return;
    auto& s=*state_;
    Input nextMove;
    while(peek(nextMove)&&nextMove.type==Input::Move){
        move=nextMove;
        if(s.buffered)++s.front;
        else ++s.head;
    }
}

bool Display::next(Input& ev, int timeoutMs) {
    return state_&&state_->receive(ev,timeoutMs,nullptr,0);
}
#ifdef AIOS_ORBIT
bool Display::next(Input& ev, int timeoutMs, int wakeFd) {
    return next(ev,timeoutMs,&wakeFd,wakeFd>=0 ? 1 : 0);
}
bool Display::next(Input& ev,int timeoutMs,const int* wakeFds,int count) {
    return state_&&state_->receive(ev,timeoutMs,wakeFds,count);
}
#endif

bool Display::State::receive(Input& ev,int timeoutMs,const int* wakeFds,int count) {
    if(count<0||count>maxWake||(count&&!wakeFds))return false;
    if(!buffered)return readInput(ev,timeoutMs,wakeFds,count);
    if(front==end){
        pollfd fds[1+maxWake]={{inputPipe[0],POLLIN,0}};
        for(int i=0;i<count;++i)fds[1+i]={wakeFds[i],POLLIN,0};
        if(poll(fds,count+1,timeoutMs)<=0||!(fds[0].revents&POLLIN))return false;
        auto n=read(inputPipe[0],incoming,sizeof incoming);
        if(n<=0||n%sizeof(Input))return false;
        front=0;
        end=int(size_t(n)/sizeof(Input));
    }
    ev=incoming[front++];
    return true;
}

bool Display::State::readInput(Input& ev,int timeoutMs,const int* wakeFds,int count) {
    auto& s=*this;
    const int64_t deadline = nowMs() + timeoutMs;
    while (s.head == s.tail) {
        s.head = s.tail = 0;
        const auto now = nowMs();
        if (now >= s.scanAt) s.scan();
        pollfd fds[maxDevices + maxWake];
        bool queued=false;
        for (int i = 0; i < maxDevices; ++i) {
            const auto& d=s.devices[i];
            const bool ready=d.first<d.count;
            queued|=ready;
            fds[i] = {ready?-1:d.fd, POLLIN, 0};
        }
        for (int i=0;i<count;++i) fds[maxDevices+i]={wakeFds[i],POLLIN,0};
        auto wake = timeoutMs < 0 ? s.scanAt : std::min(s.scanAt, deadline);
        int n = poll(fds, maxDevices + count, queued?0:int(std::max<int64_t>(0, wake - now)));
        if (n < 0) return false;
        if (n > 0) {
            for (int i = 0; i < maxDevices; ++i)
                if(fds[i].revents)s.readDevice(s.devices[i],fds[i].revents);
        }
        // A busy frame may queue a click on one fd and typing on another.
        // Preserve the producer's order instead of delivering a later key to
        // the previously focused surface. Refill a full batch before passing
        // any unread events on that device.
        for (int i=0;i<batch;++i) {
            Device* first=nullptr;
            for(auto& d:s.devices)
                if(d.first<d.count&&(!first||d.before(*first)))first=&d;
            if(!first)break;
            s.process(*first,first->queued[first->first++]);
            if(first->first==batch)break;
        }
        if (s.tail==0) {
            for (int i=0;i<count;++i) if (fds[maxDevices+i].revents) return false;
            if (timeoutMs>=0 && nowMs()>=deadline) return false;
        }
    }
    ev = s.pending[s.head++];
    return true;
}

} // namespace canvas
