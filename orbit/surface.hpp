#pragma once

#include "api.hpp"
#include "surface_source.hpp"
#include <cstring>
#include <memory>
#include <new>

namespace orbit {
// One nonblocking, local-only surface per connection. Pixel memory is owned by
// the server, inputs by the compositor. No endpoint owns a framebuffer device.
// Capacity of the transport, independent of the host's current viewport.
constexpr int surfaceMaxWidth = 3840, surfaceMaxHeight = 2160;
constexpr unsigned surfaceMaxMessage = 4096;
constexpr bool validSurfaceSize(int w, int h) {
    return w > 0 && h > 0 && w <= surfaceMaxWidth && h <= surfaceMaxHeight;
}

// Packed XRGB storage used by the runtime and the compositor. There is no
// allocation before the first real frame. Do not value-initialize a full
// screen immediately before overwriting it with pixels from the producer.
class SurfacePixels {
    std::unique_ptr<uint32_t[]> data_;
    size_t capacity_=0;
public:
    const uint32_t* data() const { return data_.get(); }
    void clear() { data_.reset(); capacity_=0; }
    uint32_t* prepare(int w, int h) {
        if (!validSurfaceSize(w,h)) return nullptr;
        const size_t count=size_t(w)*h;
        if (capacity_<count || capacity_>count*2) {
            auto* next=new(std::nothrow) uint32_t[count];
            if (!next) return nullptr;
            data_.reset(next);
            capacity_=count;
        }
        return data_.get();
    }
    bool copyArgb(const uint8_t* source, size_t bytes, size_t stride, int w, int h) {
        if (!source || !validSurfaceSize(w,h)) return false;
        const size_t row=size_t(w)*sizeof(uint32_t);
        // The final row need not have trailing padding. Check before doing
        // any multiplication with the external stride.
        if (stride<row || bytes<row || (h>1 && stride>(bytes-row)/size_t(h-1))) return false;
        auto* dest=prepare(w,h);
        if (!dest) return false;
        for (int y=0; y<h; ++y,dest+=w) {
            std::memcpy(dest,source+size_t(y)*stride,row);
            for (int x=0; x<w; ++x) {
                // Premultiplied ARGB over white, in host-endian XRGB.
                const uint32_t uncovered=255u-(dest[x]>>24);
                if (uncovered) dest[x]=0xff000000u | (dest[x]+uncovered*0x010101u);
            }
        }
        return true;
    }
};

class Server final : public canvas::SurfaceSource {
    struct State;
    std::unique_ptr<State> state;
public:
    Server();
    ~Server() override;
    bool listen(const char* path, int peerUid);
    bool configure(int width, int height) override; // Can precede connection.
    canvas::SurfaceFrame snapshot() const override;
    int fd() const;                        // Current accept or packet descriptor.
    bool poll();                           // True on a change requiring repaint.
    bool connected() const;
    bool ready() const;
    int width() const;
    int height() const;
    const uint32_t* pixels() const;         // Private snapshot until next poll.
    uint64_t frame() const;
    const std::string& frameLabel() const;
    bool input(const Input&) override;
    void presented();                      // After successful output only.
    void presented(uint64_t frame) override;
    void visibility(bool visible) override;
    void closeRequest() override;
    // Forward one confirmed initial destination to a new standalone UI.
    bool openAddress(const std::string&);
    bool send(const std::string&);
    bool receive(std::string&);
    void disconnect();                     // Listener and desired size survive.
};

class Client {
    struct State;
    std::unique_ptr<State> state;
public:
    Client();
    ~Client();
    bool connect(const char* path, int peerUid);
    int fd() const;
    bool poll();                           // True while still connected.
    bool connected() const;
    int width() const;                     // Zero until configured.
    int height() const;
    uint64_t configuration() const;
    bool visible() const;
    bool closing() const;
    bool input(Input&);
    bool selection(int request,const std::string& text);
    // Submit packed XRGB8888. Keep the newest revision pending if both slots
    // are in use. Try again after processing Release via poll().
    bool submit(const uint32_t* pixels, int width, int height, const std::string& label={});
    uint64_t submitted() const;
    uint64_t presented() const;
    bool send(const std::string&);
    bool receive(std::string&);
    void disconnect();
};
} // namespace orbit
