#include "store.hpp"
#include "text.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <dirent.h>
#include <fcntl.h>
#include <string_view>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace aios {
namespace {

constexpr size_t max_keys = 64;
constexpr size_t max_key = 32;
constexpr size_t max_value = 256;
constexpr int open_dir = O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW;
constexpr char pending[] = ".pending";

struct Descriptor {
    explicit Descriptor(int n) : fd(n) {}
    Descriptor(const Descriptor&) = delete;
    Descriptor& operator=(const Descriptor&) = delete;
    ~Descriptor() { if (fd >= 0) close(fd); }

    int release() {
        int n = fd;
        fd = -1;
        return n;
    }
    int fd;
};

bool valid_key(std::string_view key) {
    return !key.empty() && key.size() <= max_key &&
        key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")
            == key.npos;
}

bool valid_value(std::string_view value, Store::Kind kind) {
    if (kind != Store::Kind::ordinary) return prefab_wire::data(value);
    return !value.empty() && value.size() <= max_value && valid_text(value);
}

// Use canonical lowercase hex so distinct keys survive case-insensitive volumes.
constexpr std::string_view hex = "0123456789abcdef";

std::string filename(uid_t uid, std::string_view key) {
    std::string result = std::to_string(uid) + "-";
    for (unsigned char c : key) {
        result += hex[c >> 4];
        result += hex[c & 15];
    }
    return result;
}

bool decode_key(std::string_view encoded, std::string& key) {
    if (encoded.size() > 2 * max_key || encoded.size() % 2) return false;
    for (size_t i = 0; i < encoded.size(); i += 2) {
        auto hi = hex.find(encoded[i]);
        auto lo = hex.find(encoded[i + 1]);
        if (hi == hex.npos || lo == hex.npos) return false;
        key += static_cast<char>((hi << 4) | lo);
    }
    return valid_key(key);
}

bool private_file(const struct stat& st) {
    return S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
           (st.st_mode & 07777) == 0600 && st.st_nlink == 1;
}

int open_store(const std::string& path) {
    if (path.empty() || path.find('\0') != std::string::npos) return -1;
    const bool absolute = path.front() == '/';
    Descriptor parent(open(absolute ? "/" : ".", open_dir));
    if (parent.fd < 0) return -1;

    // O_NOFOLLOW protects only the final component of a single openat call.
    size_t start = absolute ? 1 : 0;
    for (;;) {
        auto end = path.find('/', start);
        auto part = path.substr(start, end - start);
        if (part.empty() || part == ".." || part == ".") return -1;
        if (end == path.npos) break;
        int next = openat(parent.fd, part.c_str(), open_dir);
        if (next < 0) return -1;
        close(parent.fd);
        parent.fd = next;
        start = end + 1;
    }

    const char* leaf = path.c_str() + start;
    if (mkdirat(parent.fd, leaf, 0700) < 0 && errno != EEXIST) return -1;
    Descriptor dir(openat(parent.fd, leaf, open_dir));
    struct stat st{};
    if (dir.fd < 0 || fstat(dir.fd, &st) < 0 || st.st_uid != geteuid() ||
        (st.st_mode & 07777) != 0700 || flock(dir.fd, LOCK_EX | LOCK_NB) < 0 ||
        fsync(parent.fd) < 0) return -1;

    // Only the lock holder may discard an interrupted pre-rename write.
    if (fstatat(dir.fd, pending, &st, AT_SYMLINK_NOFOLLOW) == 0) {
        if (!private_file(st) || unlinkat(dir.fd, pending, 0) < 0) return -1;
    } else if (errno != ENOENT) {
        return -1;
    }
    return dir.release();
}

// AIO1 | big-endian revision (8) | UTF-8 value | big-endian CRC-32 (4).
// Include the canonical filename in the checksum to detect misplaced records.
constexpr size_t header = 12;
constexpr size_t trailer = 4;

uint32_t checksum(const std::string& name, const std::string& body) {
    uint32_t crc = UINT32_MAX;
    for (unsigned char byte : name + body) {
        crc ^= byte;
        for (int i = 0; i < 8; ++i) {
            crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0u);
        }
    }
    return ~crc;
}

std::string encode(const std::string& name, const std::string& value, uint64_t revision) {
    std::string body = "AIO1";
    for (int shift = 56; shift >= 0; shift -= 8) {
        body += static_cast<char>(revision >> shift);
    }
    body += value;
    auto crc = checksum(name, body);
    for (int shift = 24; shift >= 0; shift -= 8) {
        body += static_cast<char>(crc >> shift);
    }
    return body;
}

std::string load(int dir, const std::string& name, std::string& value, uint64_t& revision, Store::Kind kind) {
    struct stat st{};
    if (fstatat(dir, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) < 0) {
        return errno == ENOENT ? "not_found" : "storage";
    }
    const size_t limit = kind == Store::Kind::ordinary ? max_value : prefab_wire::max_data;
    if (!private_file(st) || st.st_size <= static_cast<off_t>(header + trailer) ||
        st.st_size > static_cast<off_t>(header + limit + trailer)) return "corrupt";

    Descriptor file(openat(dir, name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    if (file.fd < 0) return "storage";
    struct stat current{};
    if (fstat(file.fd, &current) < 0) return "storage";
    if (current.st_dev != st.st_dev || current.st_ino != st.st_ino ||
        current.st_size != st.st_size || !private_file(current)) return "corrupt";

    std::string body(static_cast<size_t>(st.st_size), '\0');
    for (size_t i = 0; i < body.size();) {
        ssize_t n = read(file.fd, body.data() + i, body.size() - i);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return "storage";
        if (n == 0) return "corrupt";
        i += static_cast<size_t>(n);
    }
    uint64_t number = 0;
    for (size_t i = 4; i < header; ++i) {
        number = (number << 8) | static_cast<unsigned char>(body[i]);
    }
    auto payload = body.substr(header, body.size() - header - trailer);
    if (!number || !valid_value(payload, kind) || body != encode(name, payload, number)) {
        return "corrupt";
    }
    value = payload;
    revision = number;
    return {};
}

std::string scan(int dir, uid_t uid, std::vector<std::string>& keys, Store::Kind kind) {
    // A dup would share the previous scan's directory offset.
    Descriptor fd(openat(dir, ".", open_dir));
    if (fd.fd < 0) return "storage";
    DIR* entries = fdopendir(fd.fd);
    if (!entries) return "storage";
    fd.release();
    const auto prefix = std::to_string(uid) + "-";
    std::string error;
    for (;;) {
        errno = 0;
        auto* entry = readdir(entries);
        if (!entry) {
            if (errno) error = "storage";
            break;
        }
        const std::string_view name(entry->d_name);
        if (name.substr(0, prefix.size()) != prefix) continue;
        std::string key;
        if (keys.size() == max_keys || !decode_key(name.substr(prefix.size()), key)) {
            error = "corrupt";
            break;
        }
        std::string value;
        uint64_t revision;
        error = load(dir, entry->d_name, value, revision, kind);
        if (!error.empty()) break;
        keys.push_back(key);
    }
    closedir(entries);
    return error;
}

bool persist(int dir, const std::string& name, const std::string& record) {
    Descriptor file(openat(dir, pending, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600));
    if (file.fd < 0) return false;
    size_t written = 0;
    while (written < record.size()) {
        ssize_t n = write(file.fd, record.data() + written, record.size() - written);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        written += static_cast<size_t>(n);
    }
    if (written != record.size() || fsync(file.fd) < 0 || close(file.release()) < 0 ||
        renameat(dir, pending, dir, name.c_str()) < 0) {
        unlinkat(dir, pending, 0);
        return false;
    }
    // A failure here means the new revision may be visible but not durable.
    return fsync(dir) == 0;
}

} // namespace

Store::Store(const std::string& directory, Kind kind) : directory_(open_store(directory)), kind_(kind) {}
Store::~Store() { if (ready()) close(directory_); }

std::string Store::put(uid_t uid, const std::string& key, const std::string& value,
                       uint64_t& revision) {
    if (!ready()) return "storage";
    if (!valid_key(key) || !valid_value(value, kind_)) return "invalid";
    if (kind_ == Kind::prefab && !prefab_wire::name(key)) return "invalid";
    const auto name = filename(uid, key);
    std::string old;
    uint64_t previous = 0;
    auto error = load(directory_, name, old, previous, kind_);
    if (error == "not_found") {
        std::vector<std::string> keys;
        error = scan(directory_, uid, keys, kind_);
        if (!error.empty()) return error;
        if (keys.size() == max_keys) return "limit";
    } else if (!error.empty()) {
        return error;
    }
    // The exclusive directory lock and serialized dispatcher cover check + persist.
    if (kind_ == Kind::prefab && previous) return "conflict";
    if (previous == UINT64_MAX) return "limit";
    if (!persist(directory_, name, encode(name, value, previous + 1))) return "storage";
    revision = previous + 1;
    return {};
}

std::string Store::get(uid_t uid, const std::string& key, std::string& value,
                       uint64_t& revision) {
    if (!ready()) return "storage";
    if (!valid_key(key)) return "invalid";
    if (kind_ == Kind::prefab && !prefab_wire::name(key)) return "invalid";
    return load(directory_, filename(uid, key), value, revision, kind_);
}

std::string Store::list(uid_t uid, std::string& keys) {
    if (!ready()) return "storage";
    std::vector<std::string> names;
    auto error = scan(directory_, uid, names, kind_);
    if (!error.empty()) return error;
    std::sort(names.begin(), names.end());
    keys.clear();
    for (const auto& name : names) {
        if (!keys.empty()) keys += ' ';
        keys += name;
    }
    return {};
}

bool Store::retireWidget(uid_t uid, const std::string& key) {
    if (!ready() || kind_!=Kind::widget || !valid_key(key)) return false;
    const auto name=filename(uid,key);
    struct stat st{};
    if (fstatat(directory_,name.c_str(),&st,AT_SYMLINK_NOFOLLOW)<0) return errno==ENOENT;
    return private_file(st) && unlinkat(directory_,name.c_str(),0)==0 && fsync(directory_)==0;
}

} // namespace aios
