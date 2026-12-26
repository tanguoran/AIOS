#pragma once

#include "text.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <sys/types.h>

namespace aios {

namespace prefab_wire {
constexpr std::size_t max_data = 16 * 1024;
inline bool name(std::string_view key) {
    return !key.empty() && key.size() <= 24 &&
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == key.npos;
}
// The trusted runtime validates and sanitizes the definition before saving
// and validates it again on import. Core treats it as an opaque, bounded line.
inline bool data(std::string_view value) {
    return value.size() >= 2 && value.size() <= max_data && value.front() == '{'
        && value.back() == '}' && valid_text(value);
}
} // namespace prefab_wire

// Owned by one serialized server. The caller supplies the authenticated peer UID.
class Store {
public:
    enum class Kind { ordinary, prefab, widget };
    explicit Store(const std::string& directory, Kind kind = Kind::ordinary);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    bool ready() const { return directory_ >= 0; }

    // Empty error on success. Output parameters change only on success.
    std::string put(uid_t uid, const std::string& key, const std::string& value,
                    uint64_t& revision);
    std::string get(uid_t uid, const std::string& key, std::string& value,
                    uint64_t& revision);
    std::string list(uid_t uid, std::string& keys);
    // Remove a superseded P1 snapshot only as part of confirmed deletion
    // of its migrated system object. No general IPC delete endpoint.
    bool retireWidget(uid_t uid, const std::string& key);

private:
    int directory_ = -1;
    const Kind kind_;
};

} // namespace aios
