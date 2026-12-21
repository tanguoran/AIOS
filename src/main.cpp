#include "core.hpp"
#include "server.hpp"

#include <cstdio>
#include <string_view>
#include <sys/stat.h>

namespace {

// Do not accidentally write to the initramfs when mounting /data failed.
bool has_data_mount() {
    struct stat root{}, data{};
    return stat("/", &root) == 0 && lstat("/data", &data) == 0
        && S_ISDIR(data.st_mode) && data.st_dev != root.st_dev;
}

} // namespace

int main(int argc, char* argv[]) {
    umask(0077);
    if (argc == 2 && std::string_view(argv[1]) == "--guest") {
        if (!aios::started_by_init()) {
            std::fputs("Guest Core must run as a root child of BusyBox init.\n", stderr);
            return 1;
        }
        aios::Core core(true, has_data_mount() ? "/data/objects" : "");
        return aios::serve(core, "/run/aios.sock");
    }
    if (argc == 4 && std::string_view(argv[1]) == "--host") {
        aios::Core core(false, argv[3]);
        return aios::serve(core, argv[2]);
    }
    std::fputs("Usage: aios-core --guest | --host SOCKET DIRECTORY\n", stderr);
    return 2;
}
