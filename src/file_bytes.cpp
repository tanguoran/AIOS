#include "file_store.hpp"
#include "file_channel.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <fcntl.h>
#include <linux/fs.h>
#include <linux/openat2.h>
#include <sys/random.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace aios::files {
namespace {
constexpr Number unit = 64 * 1024;
constexpr char digits[] = "0123456789abcdef";

// An immutable blob contains 64 KiB blocks, each followed by its CRC-32.
// Verifying a small range never requires scanning the rest of the file.
uint32_t update_crc(uint32_t crc, const char* p, size_t count) {
    static const auto table = [] {
        std::array<uint32_t,256> result{};
        for (unsigned i = 0; i < result.size(); ++i) {
            uint32_t value = i;
            for (int k = 0; k < 8; ++k)
                value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0u);
            result[i] = value;
        }
        return result;
    }();
    crc = ~crc;
    while (count--) crc = table[(crc ^ static_cast<unsigned char>(*p++)) & 255u] ^ (crc >> 8);
    return ~crc;
}

bool write_all(int fd, const char* data, size_t n) {
    while (n) {
        ssize_t put = write(fd, data, n);
        if (put < 0 && errno == EINTR) continue;
        if (put <= 0) return false;
        data += put;
        n -= put;
    }
    return true;
}

int local_open(int directory, const string& name, bool create) {
    open_how how{};
    how.flags = O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK | (create ? O_CREAT | O_EXCL | O_WRONLY : O_RDONLY);
    how.mode = create ? 0600 : 0;
    how.resolve = RESOLVE_BENEATH | RESOLVE_NO_SYMLINKS | RESOLVE_NO_XDEV;
    return int(syscall(SYS_openat2, directory, name.c_str(), &how, sizeof(how)));
}

Number physical(Number n) { return n + (n + unit - 1) / unit * 4; }
} // namespace

string hex(std::string_view bytes) {
    string out;
    out.reserve(bytes.size()*2);
    for (unsigned char byte : bytes) {
        out.push_back(digits[byte >> 4]);
        out.push_back(digits[byte & 15]);
    }
    return out;
}

bool decode(const string& input, string& bytes) {
    if (input.empty() || input.size() % 2 || input.size() > size_t(max_chunk*2)) return false;
    auto nibble = [](char c)->int {
        if ('0' <= c && c <= '9') return c-'0';
        if ('a' <= c && c <= 'f') return c-'a'+10;
        if ('A' <= c && c <= 'F') return c-'A'+10;
        return -1;
    };
    bytes.clear();
    for (size_t i = 0; i < input.size(); i += 2) {
        int a = nibble(input[i]), b = nibble(input[i+1]);
        if (a < 0 || b < 0) return false;
        bytes.push_back(char(a*16+b));
    }
    return true;
}

string token() {
    char bytes[16];
    ssize_t got;
    do got = getrandom(bytes, sizeof(bytes), 0); while (got < 0 && errno == EINTR);
    return got == sizeof(bytes) ? hex({bytes,sizeof(bytes)}) : string{};
}

Number available() {
    struct statvfs info{};
    return statvfs("/", &info) == 0 ? Number(info.f_bavail * info.f_frsize) : -1;
}

string file_error() {
    if (errno == ENOSPC || errno == EDQUOT) return "no_space";
    return errno == EROFS ? "read_only" : "storage_io";
}

BlobWriter::BlobWriter(int directory, Number length) : dir(directory), blob(token()), total(length) {
    if (!key(blob) || total < 0 || total > max_bytes) { errno = EINVAL; return; }
    if (physical(length) + reserve_bytes > available()) { errno = ENOSPC; return; }
    fd = local_open(dir, "tmp." + blob, true);
    if (fd < 0) return;
    // Reserve ext4 space, including all block checksums, before accepting data.
    if (total && fallocate(fd, 0, 0, physical(total))) {
        int code = errno;
        close(fd);
        fd = -1;
        unlinkat(dir, ("tmp." + blob).c_str(), 0);
        errno = code;
    }
}

BlobWriter::~BlobWriter() {
    if (fd >= 0) {
        close(fd);
        if (!published) unlinkat(dir, ("tmp." + blob).c_str(), 0);
    }
}

string BlobWriter::append(const string& bytes) {
    if (published || fd < 0 || bytes.size() > size_t(total-received)) return "invalid_length";
    size_t cursor = 0;
    while (cursor < bytes.size()) {
        auto length = std::min<size_t>(bytes.size()-cursor, unit - received % unit);
        if (!write_all(fd, bytes.data()+cursor, length)) return file_error();
        crc = update_crc(crc, bytes.data()+cursor, length);
        received += length;
        cursor += length;
        if (received == total || received % unit == 0) {
            char check[4];
            for (int i = 0; i < 4; ++i) check[i] = char(crc >> (8*i));
            if (!write_all(fd, check, sizeof(check))) return file_error();
            crc = 0;
        }
    }
    return {};
}

string BlobWriter::publish() {
    if (received != total) return "incomplete";
    if (published || fd < 0) return "invalid_stream";
    if (fsync(fd) || syscall(SYS_renameat2, dir, ("tmp."+blob).c_str(),
                             dir, blob.c_str(), RENAME_NOREPLACE)) return file_error();
    published = true;
    if (fsync(dir)) return file_error();
    return {};
}

string read_blob(int dir, const string& blob, Number total, Number offset, Number size, string& bytes) {
    if (!key(blob) || total < 0 || total > max_bytes) return "corrupt";
    if (offset < 0 || offset > total || size < 1 || size > Number(block_limit)) return "invalid_range";
    int fd = local_open(dir, blob, false);
    if (fd < 0) return "corrupt";
    struct stat st{};
    bool valid = fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == geteuid() &&
                 st.st_nlink == 1 && st.st_size == physical(total);
    bytes.clear();
    Number end = std::min(total, offset + size);
    std::array<char,unit+4> block;
    while (valid && offset < end) {
        Number i = offset / unit;
        Number count = std::min(total - i*unit, unit);
        ssize_t got;
        do got = pread(fd, block.data(), count+4, i*(unit+4)); while (got < 0 && errno == EINTR);
        if (got != count+4) { valid = false; break; }
        uint32_t sum = update_crc(0, block.data(), count);
        for (int j = 0; j < 4; ++j)
            if (block[count+j] != char(sum >> (8*j))) valid = false;
        if (!valid) break;
        Number take = std::min(end-offset, count-offset%unit);
        bytes.append(block.data()+offset%unit, take);
        offset += take;
    }
    close(fd);
    return valid ? string{} : "corrupt";
}
} // namespace aios::files
