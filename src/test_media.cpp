#include "media.hpp"

#include <array>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>

namespace {

// Reference channel means measured independently with FFmpeg in RGB24.
void verifyColors(const uint32_t* pixels, int count, std::array<int, 3> expected) {
    long long sum[3]{};
    for (int i = 0; i < count; ++i) {
        assert((pixels[i] >> 24) == 0);
        for (int c = 0; c < 3; ++c) sum[c] += (pixels[i] >> (16 - c * 8)) & 255;
    }
    for (int c = 0; c < 3; ++c) assert(std::abs(sum[c] / count - expected[c]) <= 3);
}

uint64_t fingerprint(const uint32_t* pixels) {
    uint64_t hash = 0;
    for (int i = 0; i < 1280 * 720; i += 997) hash = hash * 31 + pixels[i];
    return hash;
}

} // namespace

int main(int argc, char** argv) {
    canvas::Media media;
    assert(!media.photo(0) && !media.frame(0));
    if (argc == 2 && std::strcmp(argv[1], "--expect-invalid") == 0) {
        return media.open() ? 1 : 0;
    }
    if (!media.open()) return 1;
    assert(media.open());
    assert(!media.photo(-1) && !media.photo(3) && !media.frame(-1) && !media.frame(200));
    assert(!media.photoWidth(3) && !media.photoHeight(-1));
    const int heights[] = {1600, 1489, 1600};
    const std::array<int, 3> colors[] = {{85, 125, 143}, {62, 83, 104}, {60, 112, 141}};
    for (int i = 0; i < 3; ++i) {
        assert(media.photoWidth(i) == 2400 && media.photoHeight(i) == heights[i]);
        const auto* pixels = media.photo(i);
        assert(pixels && pixels == media.photo(i));
        verifyColors(pixels, 2400 * heights[i], colors[i]);
    }
    std::set<uint64_t> hashes;
    uint64_t first = 0;
    using Clock = std::chrono::steady_clock;
    const auto start = Clock::now();
    for (int i = 0; i < 200; ++i) {
        const auto* pixels = media.frame(i);
        assert(pixels && pixels == media.frame(i));
        if (!i) {
            first = fingerprint(pixels);
            verifyColors(pixels, 1280 * 720, {92, 123, 131});
        }
        hashes.insert(fingerprint(pixels));
    }
    const auto elapsed = std::chrono::duration<double>(Clock::now() - start).count();
    assert(hashes.size() == 200);
    assert(fingerprint(media.frame(0)) == first);
    std::printf("Media OK: 3 photos, 200 unique frames, %.2f ms/frame (decode + checks)\n",
                elapsed * 1000 / 200);
}
