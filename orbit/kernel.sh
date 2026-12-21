#!/bin/bash
# Run in the separate ARM64 Lima build directory.
set -euo pipefail
test -f ../export/linux.config
echo "b726a4d15cf9ae06219b56d87820776e34d89fbc137e55fb54a9b9c3015b8f1e  ../dl/linux/linux-6.18.7.tar.xz" | sha256sum -c -
if [[ ! -f linux-6.18.7/Makefile ]]; then tar xf ../dl/linux/linux-6.18.7.tar.xz; fi
cp ../export/linux.config linux-6.18.7/.config
cd linux-6.18.7
scripts/config --set-str LOCALVERSION "-aios-orbit" -e NAMESPACES -e NET_NS -e UTS_NS \
    -e PID_NS -e SYSVIPC -e IPC_NS -e USER_NS -e SECCOMP -e SECCOMP_FILTER \
    -e TMPFS -e TMPFS_XATTR -e MEMFD_CREATE -e UNIX -e EXT4_FS -e DEVTMPFS \
    -e SOUND -e SND -e SND_PCM -e SND_PCI -e SND_HDA_INTEL -e SND_HDA_GENERIC \
    -e SND_HDA_CODEC_GENERIC -e SND_HDA_CODEC_HDMI
export ARCH=arm64 KBUILD_BUILD_TIMESTAMP="2026-12-21 00:00:00 UTC"
export KBUILD_BUILD_USER=aios KBUILD_BUILD_HOST=orbit
make olddefconfig
for feature in USER_NS NET_NS PID_NS UNIX SECCOMP_FILTER EXT4_FS SND_HDA_INTEL SND_PCM; do
    grep -Fxq "CONFIG_$feature=y" .config
done
make -j8 Image
