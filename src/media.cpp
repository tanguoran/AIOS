#include "media.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 2400
#if defined(__aarch64__) && defined(__ARM_NEON)
#define STBI_NEON
#endif
#define STB_IMAGE_IMPLEMENTATION
// JPEG-only builds leave an unused parameter in stb's 16-bit format probe.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "stb_image.h"
#pragma GCC diagnostic pop

#ifndef AIOS_MEDIA_PATH
#define AIOS_MEDIA_PATH "/usr/share/aios/media.bin"
#endif

namespace canvas {
namespace {

constexpr char path[] = AIOS_MEDIA_PATH;
constexpr char magic[] = "AIOSMJ01";
constexpr std::size_t maxSize = 25000000;
constexpr int photoHeights[] = {1600, 1489, 1600};

// The pack is byte-aligned. Do not cast an unaligned length to uint32_t*.
uint32_t read32(const unsigned char* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
           (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

uint32_t crc32(const unsigned char* data, std::size_t length) {
    static constexpr auto table = [] {
        std::array<uint32_t, 256> result{};
        for (uint32_t i = 0; i < result.size(); ++i) {
            uint32_t v = i;
            for (int b = 0; b < 8; ++b) v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0);
            result[i] = v;
        }
        return result;
    }();
    uint32_t crc = UINT32_MAX;
    for (std::size_t i = 0; i < length; ++i) {
        crc = table[(crc ^ data[i]) & 255] ^ (crc >> 8);
    }
    return ~crc;
}

} // namespace

Media::~Media() {
    if (mapping_) munmap(mapping_, size_);
}

bool Media::open() {
    if (mapping_) return true;
    int fd = ::open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) {
        std::perror(path);
        return false;
    }
    struct stat info{};
    if (fstat(fd, &info) < 0 || !S_ISREG(info.st_mode) || info.st_size < 8 ||
        info.st_size > static_cast<off_t>(maxSize)) {
        std::fprintf(stderr, "%s: invalid media file or size\n", path);
        close(fd);
        return false;
    }
    const auto size = static_cast<std::size_t>(info.st_size);
    void* data = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
    if (data == MAP_FAILED) std::perror(path);
    close(fd);
    if (data == MAP_FAILED) return false;
    if (!indexPack(static_cast<const unsigned char*>(data), size)) {
        munmap(data, size);
        return false;
    }
    mapping_ = data;
    size_ = size;
    return true;
}

bool Media::indexPack(const unsigned char* data, std::size_t size) {
    if (std::memcmp(data, magic, 8) != 0) {
        std::fprintf(stderr, "%s: expected %s header\n", path, magic);
        return false;
    }
    std::size_t offset = 8;
    for (int i = 0; i < photos + frames; ++i) {
        if (size - offset < 8) {
            std::fprintf(stderr, "%s: missing entry %d\n", path, i);
            return false;
        }
        const auto bytes = read32(data + offset);
        const auto crc = read32(data + offset + 4);
        offset += 8;
        const auto* jpeg = data + offset;
        int w, h, channels;
        if (bytes < 4 || bytes > size - offset || crc32(jpeg, bytes) != crc ||
            !stbi_info_from_memory(jpeg, static_cast<int>(bytes), &w, &h, &channels) ||
            channels != 3 || w != (i < photos ? photoWidth(i) : 1280) ||
            h != (i < photos ? photoHeight(i) : 720)) {
            std::fprintf(stderr, "%s: corrupt JPEG, CRC or dimensions at entry %d\n", path, i);
            return false;
        }
        entries_[i] = {jpeg, static_cast<int>(bytes)};
        offset += bytes;
    }
    if (offset != size) std::fprintf(stderr, "%s: trailing bytes in media pack\n", path);
    return offset == size;
}

bool Media::decode(int entry, std::unique_ptr<uint32_t[]>& pixels) {
    const Entry& src = entries_[entry];
    int w, h, channels;
    auto* rgba = stbi_load_from_memory(src.data, src.size, &w, &h, &channels, STBI_rgb_alpha);
    if (!rgba) {
        auto reason = stbi_failure_reason();
        std::fprintf(stderr, "%s: JPEG %d: %s\n", path, entry, reason ? reason : "decode failed");
        return false;
    }
    if (w != (entry < photos ? photoWidth(entry) : 1280) ||
        h != (entry < photos ? photoHeight(entry) : 720)) {
        std::fprintf(stderr, "%s: unexpected decoded size of JPEG %d\n", path, entry);
        stbi_image_free(rgba);
        return false;
    }
    const auto count = static_cast<std::size_t>(w) * h;
    if (!pixels) pixels.reset(new (std::nothrow) uint32_t[count]);
    if (!pixels) {
        stbi_image_free(rgba);
        std::fprintf(stderr, "%s: no memory for JPEG %d\n", path, entry);
        return false;
    }
    // Four-channel decode enables stb_image's SIMD color conversion.
    auto* dst = pixels.get();
    for (std::size_t i = 0; i < count; ++i) {
        const auto* p = rgba + 4 * i;
        dst[i] = uint32_t(p[0]) << 16 | uint32_t(p[1]) << 8 | uint32_t(p[2]);
    }
    stbi_image_free(rgba);
    return true;
}

int Media::photoWidth(int index) const {
    return index >= 0 && index < photos ? 2400 : 0;
}

int Media::photoHeight(int index) const {
    return index >= 0 && index < photos ? photoHeights[index] : 0;
}

const uint32_t* Media::photo(int index) {
    if (!mapping_ || index < 0 || index >= photos) return nullptr;
    auto& p = photos_[index];
    if (!p && !decode(index, p)) return nullptr;
    return p.get();
}

const uint32_t* Media::frame(int index) {
    if (!mapping_ || index < 0 || index >= frames) return nullptr;
    if (index != current_) {
        if (!decode(photos + index, frame_)) return nullptr;
        current_ = index;
    }
    return frame_.get();
}

} // namespace canvas
