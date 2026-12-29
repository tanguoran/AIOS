// No microphone, speaker, key or network. Split samples across read boundaries
// just like a non-blocking pipe, including boundaries inside a 16-bit sample.
#include "voice.hpp"
#include <cassert>
#include <cstdint>
#include <cstdio>

using demo::voice::Detector;
static std::string frames(int count,int level,int dc=0){
    std::string data;
    for(int i=0;i<count*320;++i){
        auto sample=std::uint16_t(dc+(i%32<16?level:-level));
        data.push_back(char(sample));
        data.push_back(char(sample>>8));
    }
    return data;
}
static std::uint32_t le(const std::string& data,size_t i){
    std::uint32_t n=0;
    for(int j=3;j>=0;--j)n=n*256+std::uint8_t(data.at(i+j));
    return n;
}
int main(){
    Detector d;
    assert(d.feed(frames(399,0,2048))==Detector::Waiting);
    assert(d.feed(frames(1,0))==Detector::Empty&&d.take().empty());
    d={};
    assert(d.feed(frames(400,420))==Detector::Empty); // constant background
    d={};
    assert(d.feed(frames(60,430))==Detector::Waiting);
    assert(d.feed(frames(10,4000))==Detector::Hearing);
    assert(d.feed(frames(50,430))==Detector::Hearing);
    assert(d.feed(frames(1,430))==Detector::Ready);
    assert(!d.take().empty());
    assert(d.feed(frames(3,9000)+frames(397,20))==Detector::Empty); // short impact
    d={};
    const auto audio=frames(30,5)+frames(8,5400)+frames(32,20)+frames(9,3200)+frames(51,0);
    for(size_t offset=0;offset<audio.size();offset+=997){
        const auto state=d.feed(std::string_view(audio).substr(offset,997));
        if(offset+997>=audio.size())assert(state==Detector::Ready);
        else assert(state!=Detector::Ready&&state!=Detector::Empty);
    }
    auto wav=d.take();
    assert(wav.substr(0,4)=="RIFF"&&wav.substr(8,8)=="WAVEfmt "&&wav.substr(36,4)=="data");
    assert(le(wav,4)+8==wav.size()&&le(wav,40)+44==wav.size());
    assert(le(wav,24)==16000&&le(wav,28)==32000&&wav[22]==1&&wav[34]==16);
    assert(wav.substr(44)==audio.substr(15*640,(15+8+32+9+12)*640));
    assert(d.take().empty());
    assert(d.feed(frames(8,4500)+frames(51,500))==Detector::Ready);
    assert(!d.take().empty()); // speech to nonzero background
    assert(d.feed(frames(5500,3200))==Detector::Ready);
    assert(d.take().size()==44+5500*640);
    std::puts("PASS VAD silence, hum, DC, gaps, pause, WAV bounds and rearming");
}
