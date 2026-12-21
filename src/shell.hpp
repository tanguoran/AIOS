#pragma once

#include <cstddef>
#include <string_view>

namespace aios {

// One IPC connection owns one subscription and at most one outstanding request.
class Shell {
public:
    explicit Shell(const char* path) : path_(path) {}
    ~Shell();
    Shell(const Shell&) = delete;
    Shell& operator=(const Shell&) = delete;
    int run();

private:
    struct Request {
        unsigned id;
        const char* capability;
        bool complete = false;
        bool ok = false;
    };

    void dispatch(std::string_view line);
    bool call(const char* capability, std::string_view args = {});
    bool receive(Request* pending);
    bool handle(std::string_view frame, Request* pending);
    void disconnect();

    const char* path_;
    int socket_ = -1;
    unsigned next_id_ = 1;
    // object.list can return all 64 keys, plus a reply prefix.
    char frame_[64 * 33 + 32];
    std::size_t used_ = 0;
};

} // namespace aios
