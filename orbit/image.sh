#!/bin/bash
# Pack a dedicated overlay from the verified AIOS export, never the user's disk.
set -euo pipefail
test -f ../export/rootfs.cpio.gz
mkdir -p export
if ! test -s linux-6.18.7/arch/arm64/boot/Image || [[ project/orbit/kernel.sh -nt linux-6.18.7/arch/arm64/boot/Image ]]; then
    bash project/orbit/kernel.sh >kernel.log 2>&1 || { tail -50 kernel.log; exit 1; }
fi
if ! test -s export/web.img || [[ project/orbit/disk.sh -nt export/web.img || project/orbit/packages.py -nt export/web.img || project/orbit/media.sh -nt export/web.img ]] || ! cmp -s <(sha256sum project/orbit/packages.lock | cut -d' ' -f1) .media-image; then
    bash project/orbit/disk.sh
fi
python3 project/tools/sqlite_source.py sqlite
# Reuse the pinned binaries, voice allowlist and license notices from the
# Windows cross builds. Keep the audio software out of the browser volume.
python3 -B project/tools/cross/voice.py --arch aarch64 --overlay export/voice
make -j6 -f project/orbit/Build.mk
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -DAIOS_ORBIT_TEST -Iproject/src -Iproject/orbit \
    project/orbit/{surface,test-surface}.cpp -o test-surface
./test-surface
cp linux-6.18.7/arch/arm64/boot/Image export/
cp linux-6.18.7/.config export/linux.config
cp project/orbit/packages.lock export/
root=$(mktemp -d "$PWD/init.XXXXXXXX")
trap 'rm -rf "$root"' EXIT
(
    cd "$root"
    # Linux initramfs accepts concatenated archives. Preserve the original
    # device nodes and ownership without extracting them on the build host.
    mkdir -p usr/bin etc
    install -m 0755 ../bin/* usr/bin/
    printf '%s\n' 'root:x:0:0:root:/:/bin/false' 'cards:x:1004:1000:Cards:/tmp/home:/bin/false' >etc/cards-passwd
    printf '%s\n' '#!/bin/sh' 'exec /usr/bin/orbit-launch' >etc/aios-display
    chmod 755 etc/aios-display
    find . -exec touch -d @1797811200 {} +
    find usr etc -print0 | LC_ALL=C sort -z | cpio --quiet --null -o -H newc --reproducible --owner=0:0 >overlay.cpio.tmp
    cat ../../export/rootfs.cpio.gz >../export/rootfs.cpio.gz
    gzip -nc -3 overlay.cpio.tmp >>../export/rootfs.cpio.gz
    cat ../export/voice.cpio.gz >>../export/rootfs.cpio.gz
    cpio --quiet -it <overlay.cpio.tmp >../export/overlay.list
)
cd export
cat ../../export/rootfs.list overlay.list voice.list | LC_ALL=C sort -u >rootfs.list
sha256sum Image rootfs.cpio.gz web.img linux.config packages.lock rootfs.list >SHA256SUMS
cat SHA256SUMS
