#pragma once

#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sound/asound.h>
#include <unistd.h>

// The dedicated QEMU hda-output codec boots muted with both gains at zero.
// Only initialize this guest's output once. A subsequent Orbit session must
// preserve any changed gain or mute state, including an intentional silence.
inline void initializePlayback() {
    int fd = open("/dev/snd/controlC0", O_RDWR | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return;
    snd_ctl_card_info card{};
    constexpr char output[] = "HDA:1af40012,";
    if (ioctl(fd, static_cast<int>(SNDRV_CTL_IOCTL_CARD_INFO), &card) < 0 ||
        std::strcmp(reinterpret_cast<const char*>(card.driver), "HDA-Intel") ||
        std::memcmp(card.components, output, sizeof(output) - 1)) {
        close(fd);
        return;
    }

    constexpr char marker[] = "/run/orbit-playback-initialized";
    int once = open(marker, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (once < 0) {
        close(fd);
        return;
    }
    close(once);

    // Use named ALSA mixer controls, never numerical IDs or capture paths.
    auto setStereo = [fd](const char* name, int type, long max, long gain) {
        snd_ctl_elem_info info{};
        info.id.iface = SNDRV_CTL_ELEM_IFACE_MIXER;
        std::snprintf(reinterpret_cast<char*>(info.id.name), sizeof(info.id.name), "%s", name);
        if (ioctl(fd, static_cast<int>(SNDRV_CTL_IOCTL_ELEM_INFO), &info) < 0 ||
            info.type != type || info.count != 2 || info.value.integer.min != 0 ||
            info.value.integer.max != max || !(info.access & SNDRV_CTL_ELEM_ACCESS_WRITE))
            return false;
        snd_ctl_elem_value value{};
        value.id = info.id;
        value.value.integer.value[0] = value.value.integer.value[1] = gain;
        return ioctl(fd, static_cast<int>(SNDRV_CTL_IOCTL_ELEM_WRITE), &value) >= 0;
    };
    // Set the gain below maximum before opening the playback switch.
    if (!setStereo("Master Playback Volume", SNDRV_CTL_ELEM_TYPE_INTEGER, 74, 68) ||
        !setStereo("Master Playback Switch", SNDRV_CTL_ELEM_TYPE_BOOLEAN, 1, 1)) {
        unlink(marker);
        std::fputs("Orbit: virtual playback mixer unavailable\n", stderr);
    }
    close(fd);
}
