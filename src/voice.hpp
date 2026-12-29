#pragma once
#include <array>
#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <sys/types.h>

namespace demo::voice {
// Bound both the leading silence and the trailing quiet interval. Work in
// samples, not compositor ticks, so repaint and emulated CPU speed do not
// change the end of a spoken sentence.
class Detector {
public:
    enum State { Waiting, Hearing, Ready, Empty };
    State feed(std::string_view);
    std::string take();
    int level=0;
private:
    State state=Waiting;
    std::string pcm;
    size_t first=0, processed=0;
    double noise=45;
    unsigned voiced=0, quiet=0, stable=0;
    double trough=0, crest=0, peak=0;
    static constexpr size_t frame=640; // 20 ms at 16 kHz, mono signed 16 LE
};

class Device {
    using Clock=std::chrono::steady_clock;
    using Time=Clock::time_point;
    pid_t player=-1,synth=-1,recorder=-1;
    Time began{},lastAudio{};
    int pipeIn=-1;
    Detector detector;
    bool failed=false;
public:
    enum Event { None, Spoken, NoVoice, NoDevice, PlaybackFailed };
    Device()=default;
    Device(const Device&)=delete;
    Device& operator=(const Device&)=delete;
    ~Device();
    bool listen();
    bool read(const std::string&);
    void stop();
    bool speaking() const {return player>0||synth>0;}
    bool listening() const {return pipeIn>=0;}
    int level() const {return detector.level;}
    Event tick(std::string& wave);
};
} // namespace demo::voice
