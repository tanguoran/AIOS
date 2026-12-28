// Only the init hook mounts a pre-paired ext4 volume. The long-lived process
// drops all privileges and serves one authenticated owner via a private fd.
#include "file_channel.hpp"
#include "file_store.hpp"
#include "file_home.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <grp.h>
#include <linux/fs.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/stat.h>

namespace {
using namespace aios::files;
using std::string;
constexpr uid_t storage_uid = 1005;
constexpr unsigned mount_flags = MS_NODEV | MS_NOSUID | MS_NOEXEC;

string read_small(const string& name, size_t limit = 128) {
    int fd = open(name.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return {};
    string result(limit + 1, 0);
    auto size = read(fd, result.data(), result.size());
    close(fd);
    if (size <= 0 || size > ssize_t(limit)) return {};
    result.resize(size);
    if (result.back() == '\n') result.pop_back();
    return result;
}

bool volume_id(const string& id) {
    return id.size() == 32 && id.find_first_not_of("0123456789abcdef") == string::npos;
}

// Only the release initramfs carries this file. A command-line flag alone
// must not switch a developer guest from separate disks to partitions.
bool portable() {
    return access("/etc/aios-portable", F_OK) == 0;
}

bool device_name(const string& name) {
    // The three-byte stamp records the whole disk in the GPT profile.
    if (portable()) return name == "vda";
    return name.size() == 3 && name[0] == 'v' && name[1] == 'd' && name[2] >= 'b' && name[2] <= 'z';
}

bool paired(const string& path, const string& id, bool& readonly, bool& needs_replay) {
    int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return false;
    struct stat st{};
    int ro = 0;
    unsigned char sb[136]{};
    bool ok = fstat(fd, &st) == 0 && S_ISBLK(st.st_mode) && ioctl(fd, BLKROGET, &ro) == 0 &&
              pread(fd, sb, sizeof(sb), 1024) == sizeof(sb);
    close(fd);
    if (!ok || sb[56] != 0x53 || sb[57] != 0xef || std::memcmp(sb + 120, "AIOSFILES", 10)) return false;
    constexpr char digits[] = "0123456789abcdef";
    for (unsigned i = 0; i < 16; ++i) {
        auto b = sb[104 + i];
        if (id[i*2] != digits[b >> 4] || id[i*2+1] != digits[b & 15]) return false;
    }
    readonly = ro != 0;
    // EXT4_FEATURE_INCOMPAT_RECOVER. A forced read-only noload mount
    // must not expose an un-replayed catalog after power loss.
    needs_replay = (sb[96] & 4) != 0;
    return true;
}

string file_device(const string& name) {
    return "/dev/" + name + (portable() ? "5" : "");
}

// Disk order and labels are a format, not a discovery heuristic. Check
// every role before writing anything. Never let a missing disk fall back
// to the old unpartitioned layout or a developer's data volume.
bool check_boot_disk() {
    const auto id = read_small("/etc/aios-portable");
    if (!volume_id(id)) return false;
    const char* names[] = {"AIOSBOOT", "AIOSDATA", "ORBITWEB", "AIOSLINUX", "AIOSFILES"};
    for (int i = 1; i <= 5; ++i) {
        const auto dev = "vda" + std::to_string(i);
        const auto sys = "/sys/block/vda/" + dev + "/";
        if (read_small(sys + "partition") != std::to_string(i)) return false;
        const auto event = "\n" + read_small(sys + "uevent", 1024) + "\n";
        if (event.find(string("\nPARTNAME=") + names[i-1] + "\n") == string::npos) return false;
        int fd = open(("/dev/" + dev).c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
        if (fd < 0) return false;
        int ro = 0, one = 1;
        struct stat st{};
        bool ok = !fstat(fd, &st) && S_ISBLK(st.st_mode);
        if (i != 1) {
            unsigned char sb[136]{};
            ok = ok && pread(fd, sb, sizeof sb, 1024) == sizeof sb && sb[56] == 0x53 && sb[57] == 0xef &&
                 !std::memcmp(sb + 120, names[i-1], std::strlen(names[i-1]) + 1);
        }
        const bool immutable = i == 1 || i == 3 || i == 4;
        if (ok && immutable) ok = !ioctl(fd, BLKROSET, &one);
        ok = ok && !ioctl(fd, BLKROGET, &ro) && bool(ro) == immutable;
        close(fd);
        if (!ok) return false;
    }
    bool ro = false, replay = false;
    return paired(file_device("vda"), id, ro, replay) && !ro;
}

bool mount_matches(const string& id) {
    struct stat root{}, data{}, volume{}, dir{}, marker{};
    return volume_id(id) && !lstat("/", &root) && !lstat("/data", &data) &&
           !lstat("/files", &volume) && S_ISDIR(volume.st_mode) && volume.st_uid == 0 &&
           !(volume.st_mode & 0022) && volume.st_dev != root.st_dev && data.st_dev != root.st_dev &&
           volume.st_dev != data.st_dev &&
           !lstat("/files/identity", &marker) && S_ISREG(marker.st_mode) && marker.st_uid == 0 &&
           !(marker.st_mode & 0022) && marker.st_nlink == 1 && read_small("/files/identity") == id &&
           !lstat("/files/private", &dir) && S_ISDIR(dir.st_mode) && dir.st_uid == storage_uid &&
           dir.st_gid == storage_uid && (dir.st_mode & 07777) == 0700 && dir.st_dev == volume.st_dev;
}

bool stamp(const string& value) {
    int fd = open(stamp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) return false;
    bool ok = write(fd, value.data(), value.size()) == ssize_t(value.size());
    close(fd);
    if (!ok) unlink(stamp_path);
    return ok;
}

int unavailable(const char* reason) {
    stamp(reason);
    std::printf("AIOS: files offline (%s)\n", reason);
    return 0;
}

int mount_volume() {
    auto line = " " + read_small("/proc/cmdline", 4096) + " ";
    auto start = line.find(" aios.files=");
    if (start == string::npos) return 0;
    start += std::strlen(" aios.files=");
    auto id = line.substr(start, line.find(' ', start) - start);
    if (!volume_id(id) || line.find(" aios.files=", start) != string::npos) return unavailable("invalid_pair");
    if (access("/run/aios-mounted", F_OK)) return unavailable("no_objects");
    string name;
    if (portable()) {
        if (id != read_small("/etc/aios-portable")) return unavailable("invalid_pair");
        name = "vda";
    } else {
        DIR* block = opendir("/sys/block");
        if (!block) return unavailable("no_device");
        int matches = 0;
        while (auto* entry = readdir(block)) {
            string candidate = entry->d_name;
            if (device_name(candidate) && read_small("/sys/block/" + candidate + "/serial") == "AIOSF" + id.substr(0,15)) {
                ++matches;
                name = candidate;
            }
        }
        closedir(block);
        if (matches != 1) return unavailable(matches ? "ambiguous_device" : "no_device");
    }
    string device = file_device(name);
    bool ro = false, needs_replay = false;
    if (!paired(device, id, ro, needs_replay)) return unavailable("wrong_volume");
    if (ro && needs_replay) return unavailable("recovery_required");
    if (mkdir("/files", 0700) && errno != EEXIST) return unavailable("mount_failed");
    if (mount(device.c_str(), "/files", "ext4", mount_flags | (ro ? MS_RDONLY : 0), ro ? "noload" : nullptr))
        return unavailable("mount_failed");
    if (!mount_matches(id) || !prepare_home(ro) || !stamp(name + (ro ? "R" : "W") + id)) {
        umount("/files");
        return unavailable("wrong_identity");
    }
    std::printf("AIOS: file volume paired (%s)\n", ro ? "ro" : "rw");
    return 0;
}

int stop_volume() {
    auto status = read_small(stamp_path);
    if (status.size() != 36 || !device_name(status.substr(0,3)) || !mount_matches(status.substr(4))) return 0;
    sync();
    if (status[3] == 'W' && mount(file_device(status.substr(0,3)).c_str(), "/files", "ext4",
                                  MS_REMOUNT | MS_RDONLY | mount_flags, nullptr)) return 1;
    std::puts("AIOS: file volume read-only");
    return 0;
}

int serve() {
    const auto parent = getppid();
    ucred peer{};
    socklen_t n = sizeof(peer);
    if (parent <= 1 || getsockopt(worker_fd, SOL_SOCKET, SO_PEERCRED, &peer, &n) ||
        peer.uid || peer.pid != parent) return 1;
    auto status = read_small(stamp_path);
    if (status.size() != 36 || !device_name(status.substr(0,3)) ||
        (status[3] != 'W' && status[3] != 'R') || !mount_matches(status.substr(4))) return 1;
    int dir = open("/files/private", O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (dir < 0 || flock(dir, LOCK_EX | LOCK_NB)) return 1;
    const int home_fd=home_channel(status[3]=='R');
    if (fchdir(dir) || chroot(".") || chdir("/") ||
        setgroups(0,nullptr) || setresgid(storage_uid,storage_uid,storage_uid) ||
        setresuid(storage_uid,storage_uid,storage_uid) || prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0) ||
        prctl(PR_SET_PDEATHSIG,SIGKILL) || getppid() != parent) return 1;
    // Keep the exclusive directory lock until all statements have closed.
    {
        FileStore store(status.substr(4), status[3] == 'R',home_fd);
        uint64_t ticket = 0;
        string input;
        for (;;) {
            pollfd incoming{worker_fd,POLLIN,0};
            int ready = poll(&incoming,1,5000);
            if (ready < 0 && errno==EINTR) continue;
            if (!ready) { store.expire(); continue; }
            int buffer=-1;
            if (ready < 0 || !receive_packet(worker_fd,ticket,input,&buffer)) break;
            auto result = store.call(input,buffer);
            if(buffer>=0)close(buffer);
            if (!send_packet(worker_fd, ticket, result)) break;
        }
    }
    close(dir);
    return 0;
}
} // namespace

int main(int argc, char* argv[]) {
    if (geteuid() != 0 || argc != 2) return 1;
    umask(0077);
    if (!std::strcmp(argv[1], "--check-boot-disk")) {
        if (check_boot_disk()) return 0;
        std::puts("AIOS: portable system disk check failed");
        return 1;
    }
    if (!std::strcmp(argv[1], "--mount")) return mount_volume();
    if (!std::strcmp(argv[1], "--stop")) return stop_volume();
    if (!std::strcmp(argv[1], "--serve")) return serve();
    return 1;
}
