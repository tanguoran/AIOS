// Included only in a temporary test compositor, after entry into the
// unprivileged test namespaces. Only the synthetic marker is read back.
#include "linux_wire.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ftw.h>
#include <linux/magic.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/statfs.h>
#include <unistd.h>

static void require_test(int ok, int phase) {
    if (!ok) {
        fprintf(stderr, "TEST Linux profile failure=%d\n", phase);
        _exit(126);
    }
}

// UDP connect asks the kernel to select a route, without sending a packet.
static int routable(const char *address) {
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    require_test(fd >= 0, 1);
    struct sockaddr_in dst = {.sin_family=AF_INET, .sin_port=htons(443)};
    require_test(inet_pton(AF_INET, address, &dst.sin_addr) == 1, 2);
    int result = connect(fd, (struct sockaddr *)&dst, sizeof(dst)) == 0;
    close(fd);
    return result;
}

// Check for a nonempty non-cache file created during an anonymous test
// session. Do not open application files or log paths, names, or values.
static int application_file(const char *path, const struct stat *st, int type, struct FTW *state) {
    (void)state;
    return type == FTW_F && st->st_size > 0 && strcmp(path, "/home/app/.aios-test-marker")
        && !strstr(path, "/.cache/");
}

__attribute__((constructor)) static void probe_linux_home(void) {
    struct statfs fs;
    require_test(!statfs("/home/app", &fs) && !access("/home/app", W_OK), 3);
    require_test(!if_nametoindex("eth0") && access("/data", F_OK) && access("/run/orbit", F_OK)
        && access("/dev/vda", F_OK) && access("/dev/vdd", F_OK) && access("/dev/input", F_OK)
        && access("/run/aios-wechat-stop", F_OK), 4);
    struct if_nameindex *interfaces = if_nameindex();
    require_test(interfaces != NULL, 15);
    int external = 0;
    for (struct if_nameindex *it = interfaces; it->if_index; ++it)
        if (strcmp(it->if_name, "lo")) ++external;
    if_freenameindex(interfaces);
    if (getuid() == gui_apps[GUI_GTK].uid) {
        require_test(fs.f_type == TMPFS_MAGIC && external == 0
            && !routable("1.1.1.1") && !getenv("AIOS_SESSION_STOP"), 5);
        fprintf(stderr, "TEST GTK ephemeral offline\n");
        return;
    }
    require_test(fs.f_type == EXT4_SUPER_MAGIC && external == 1 && getenv("AIOS_SESSION_STOP"), 6);
    require_test(routable("1.1.1.1") && routable("10.73.0.3")
        && !routable("10.73.0.2") && !routable("10.0.2.2") && !routable("169.254.169.254")
        && !routable("192.168.1.1") && !routable("172.16.0.1"), 7);
    require_test(!access("/etc/ssl/certs/ca-certificates.crt", R_OK), 8);
    if (getuid() != gui_apps[GUI_WX].uid) {
        int slot = GUI_TERMINAL;
        while (slot < GUI_COUNT && gui_apps[slot].uid != getuid()) ++slot;
        require_test(slot < GUI_COUNT && access("/home/app/.aios-test-marker", F_OK)
            && access("/run/aios-linux-stop-2", F_OK) && access("/dev/vde", F_OK), 16);
        // Every app writes the same private name. If two homes alias, at
        // least one owner check or reopen reads another process's marker.
        const char *marker = "/home/app/.slot-test";
        int out = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (out >= 0) {
            require_test(write(out, &slot, sizeof(slot)) == sizeof(slot) && !close(out), 17);
        } else {
            require_test(errno == EEXIST, 18);
            int in = open(marker, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
            int saved = -1;
            require_test(in >= 0 && read(in, &saved, sizeof(saved)) == sizeof(saved)
                && saved == slot && !close(in), 19);
        }
        fprintf(stderr, "TEST independent network and home app=%s %s\n",
                gui_apps[slot].key, out < 0 ? "restored" : "written");
        return;
    }
    int id = open("/etc/machine-id", O_RDONLY | O_CLOEXEC);
    char expected[33], saved[33];
    require_test(id >= 0 && read(id, expected, sizeof(expected)) == sizeof(expected), 9);
    close(id);
    // A tiny test file alone would pass even on the 32 MiB object volume.
    // Check usable free blocks too, and exercise a sparse offset over 4 GiB.
    require_test((unsigned long long)fs.f_bavail * fs.f_bsize >= (60ULL << 30), 14);
    const off_t offset = (off_t)5 << 30;
    const char *marker = "/home/app/.aios-test-marker";
    int out = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (out >= 0) {
        require_test(pwrite(out, expected, sizeof(expected), offset) == sizeof(expected) && !close(out), 10);
        fprintf(stderr, "TEST WeChat independent network, profile written\n");
    } else {
        require_test(errno == EEXIST, 11);
        int in = open(marker, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
        require_test(in >= 0 && pread(in, saved, sizeof(saved), offset) == sizeof(saved)
            && !memcmp(saved, expected, sizeof(saved)), 12);
        close(in);
        require_test(nftw("/home/app", application_file, 8, FTW_PHYS | FTW_MOUNT) == 1, 13);
        fprintf(stderr, "TEST WeChat independent network, profile restored with application files\n");
    }
}
