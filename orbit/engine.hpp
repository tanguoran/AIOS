#pragma once

#include "api.hpp"
#include <memory>

namespace orbit {

// Owned and pumped on the Web Runtime's GLib thread. No WebKit handles cross
// the service boundary. The frame callback borrows its pixels for this call.
// Return false for backpressure. Only the newest frame is retried.
class Engine {
    struct Impl;
    std::unique_ptr<Impl> impl;

public:
    Engine();
    ~Engine();
    Engine(const Engine&) = delete;
    Engine& operator=(const Engine&) = delete;

    std::function<bool(const uint32_t*, int, int)> frame;
    std::function<void(std::string, bool, bool, bool, std::string)> state;
    std::function<bool(const std::string&)> allowed;
    std::function<void(int,const std::string&)> selection;

    // Configure before start(). The network session cannot switch profiles.
    void setPublic(bool enabled);
    bool start(int width, int height);
    void resize(int width, int height);
    void visibility(bool visible);
    void input(const Input&);
    void navigate(const std::string& url,bool user=false,bool ask=false);
    void back();
    void forward();
    void reload();
    void stop();
    void tick();
    // Changes on each main-document commit, including same-URL reloads.
    uint64_t documentEpoch() const;
};

} // namespace orbit
