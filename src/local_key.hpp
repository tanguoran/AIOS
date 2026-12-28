#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <pthread.h>
#include <string_view>

namespace ai {

// Owned by the trusted input session. No reference to these buffers goes to
// the canvas, the shared editor, the object database or a registered tool.
class LocalKey {
public:
    enum class State { Unavailable, Empty, Saved, Invalid };
    enum class Result { Idle, Busy, Ready, Failed, Wrong, InvalidInput, Mismatch, Exists };
    static constexpr size_t limit=256, minPass=12, maxPass=128;
    LocalKey()=default;
    LocalKey(const LocalKey&)=delete;
    LocalKey& operator=(const LocalKey&)=delete;
    ~LocalKey();
    void openVolume(); // before privilege drop, only for the local UID 1000
    State state() const;
    bool erase();
    void reset();
    bool edit(int field,char ascii); // 0 clears, '\b' erases one character
    size_t length(int field) const;
    Result begin(bool create);
    Result poll();
    bool busy()const{return running;}
    std::string_view secret()const;
private:
    int dir=-1;
    struct Entry {
        std::array<unsigned char,limit> data{};
        size_t used=0;
        void wipe();
    };
    std::array<Entry,3> fields{};
    pthread_t worker{};
    bool running=false,creating=false;
    Result result=Result::Idle;
    std::atomic<bool> done{false};
    Result process();
    static void* work(void*);
};

} // namespace ai
