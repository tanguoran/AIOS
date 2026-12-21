#pragma once

#include "api.hpp"
#include <memory>

namespace orbit {
// One nonblocking, local-only surface per connection. Pixel memory is owned by
// the server, inputs by the compositor. No endpoint owns a framebuffer device.
constexpr int surfaceMaxWidth = 1280, surfaceMaxHeight = 800;
constexpr unsigned surfaceMaxMessage = 4096;

class Server {
    struct State;
    std::unique_ptr<State> state;
public:
    Server();
    ~Server();
    bool listen(const char* path, int peerUid);
    bool configure(int width, int height); // Can precede connection.
    int fd() const;                        // Current accept or packet descriptor.
    bool poll();                           // True on a change requiring repaint.
    bool connected() const;
    bool ready() const;
    int width() const;
    int height() const;
    const uint32_t* pixels() const;         // Private snapshot until next poll.
    uint64_t frame() const;
    const std::string& frameLabel() const;
    bool input(const Input&);
    void presented();                      // After successful output only.
    void presented(uint64_t frame);        // Nested compositor, acknowledge the exact source.
    void visibility(bool visible);
    void closeRequest();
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
    bool visible() const;
    bool closing() const;
    bool input(Input&);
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
