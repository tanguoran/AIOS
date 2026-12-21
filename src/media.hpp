#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace canvas {

// Single render thread. All surfaces are tightly packed row-major 0x00RRGGBB.
class Media {
public:
    Media() = default;
    ~Media();
    Media(const Media&) = delete;
    Media& operator=(const Media&) = delete;

    bool open();

    // Everest, Yulong, Matterhorn. A decoded photo stays valid until destruction.
    const uint32_t* photo(int index);
    int photoWidth(int index) const;
    int photoHeight(int index) const;

    // 200 independent 1280x720 frames at 25 fps. Valid until the next frame().
    // Invalid indices and decode failures return nullptr for both accessors.
    const uint32_t* frame(int index);

private:
    struct Entry {
        const unsigned char* data;
        int size;
    };

    static constexpr int photos = 3;
    static constexpr int frames = 200;
    void* mapping_ = nullptr;
    std::size_t size_ = 0;
    Entry entries_[photos + frames]{};
    std::unique_ptr<uint32_t[]> photos_[photos];
    std::unique_ptr<uint32_t[]> frame_;
    int current_ = -1;

    bool indexPack(const unsigned char* data, std::size_t size);
    bool decode(int entry, std::unique_ptr<uint32_t[]>& pixels);
};

} // namespace canvas
