#pragma once

#include <cstdint>
#include <string_view>

namespace aios {

// Validate one UTF-8 line. Callers enforce their own byte limit and emptiness rules.
inline bool valid_text(std::string_view text) {
    while (!text.empty()) {
        unsigned char first = text.front();
        text.remove_prefix(1);
        if (first < 0x20 || first == 0x7f) return false;
        if (first < 0x80) continue;
        if (first < 0xc2 || first > 0xf4) return false;

        unsigned count = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
        if (text.size() < count) return false;
        uint32_t cp = first & (0x3f >> count);
        for (unsigned i = 0; i < count; ++i) {
            unsigned char byte = text[i];
            if ((byte & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (byte & 0x3f);
        }
        text.remove_prefix(count);
        if ((count == 2 && cp < 0x800) || (count == 3 && cp < 0x10000) ||
            (cp >= 0xd800 && cp <= 0xdfff) || cp > 0x10ffff) return false;

        // Reject C1, line/paragraph separators and directional formatting controls.
        if (cp < 0xa0 || cp == 0x061c || cp == 0x200e || cp == 0x200f ||
            (cp >= 0x2028 && cp <= 0x202e) || (cp >= 0x2066 && cp <= 0x206f)) {
            return false;
        }
    }
    return true;
}

inline bool valid_multiline(std::string_view text) {
    for (;;) {
        const auto end = text.find_first_of("\t\r\n");
        if (!valid_text(text.substr(0, end))) return false;
        if (end == std::string_view::npos) return true;
        text.remove_prefix(end + 1);
    }
}

} // namespace aios
