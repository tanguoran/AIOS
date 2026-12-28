#!/bin/bash
# Executed only inside the dedicated Debian builder, in ~/aios.
set -euo pipefail
[[ "$PWD" == "$HOME/aios" && -f br/Makefile && -f .ready ]]
export BR2_DL_DIR="$PWD/dl" HOST_CFLAGS=-O1
source_tree=$(dirname "$(dirname "$0")")
exec 9>.build.lock
flock -n 9 || { echo "An AIOS build is already running." >&2; exit 1; }

# Buildroot does not automatically invalidate reverse dependencies.
# The local package is always rebuilt. The overlay is copied with --ignore-times.
# Full clean if the build configuration changes or an overlay path disappears.
reconfigure=false
for path in configs Config.in external.mk external.desc; do
    if ! diff -qr "external/$path" "$source_tree/$path" >/dev/null 2>&1; then
        reconfigure=true
    fi
done
while IFS= read -r -d '' path; do
    if [[ ! -e "$source_tree/${path#external/}" ]]; then reconfigure=true; fi
done < <(test ! -d external/board/virt/overlay || find external/board/virt/overlay -mindepth 1 -print0)
if [[ -f output/.config ]]; then
    if $reconfigure; then
        make -C output clean
    elif ! cmp -s external/board/virt/linux.config "$source_tree/board/virt/linux.config"; then
        make -C output linux-dirclean
    fi
fi
rsync -a --delete "$source_tree/" external/
make -C br BR2_EXTERNAL="$PWD/external" O="$PWD/output" aios_defconfig
grep -qx 'BR2_PACKAGE_AIOS_CORE=y' output/.config
make -C output aios-core-dirclean
make -C output BR2_PRIMARY_SITE=https://sources.buildroot.net \
    BR2_WGET='wget -nd -t 2 -T 25'

kernel=$(sed -n 's/^BR2_LINUX_KERNEL_CUSTOM_VERSION_VALUE="\(.*\)"/\1/p' output/.config)
linux=output/build/linux-$kernel
mkdir -p export
cp output/images/{Image,rootfs.cpio.gz} "$linux/vmlinux" export/
cp "$linux/.config" export/linux.config
for flag in UNIX VIRTIO_BLK VIRTIO_PCI PCI_HOST_GENERIC EXT4_FS DRM_VIRTIO_GPU DRM_FBDEV_EMULATION FB_DEVICE INPUT_EVDEV USB_HID USB_XHCI_PCI INET PACKET VIRTIO_NET HW_RANDOM_VIRTIO FW_CFG_SYSFS; do
    grep -Fxq "CONFIG_$flag=y" export/linux.config || { echo "Missing CONFIG_$flag"; exit 1; }
done
cp output/.config export/buildroot.config
cp output/build/busybox-*/.config export/busybox.config
make -s -C output show-info > export/packages.json
dpkg-query -W > export/builder-packages.tsv
readelf -hld output/target/usr/bin/aios-core > export/core-elf.txt
grep -q 'Machine:.*AArch64' export/core-elf.txt
gzip -dc export/rootfs.cpio.gz | cpio -it --quiet | sed 's|^\./||' > export/rootfs.list
if grep -E '(^|/)(\._.*|\.DS_Store)$' export/rootfs.list; then
    echo "Unexpected macOS metadata in target image." >&2
    exit 1
fi
for member in init bin/busybox sbin/init etc/inittab etc/aios-data etc/aios-display \
    usr/bin/aios-{core,shell,canvas,protocol} usr/share/aios/{media,type,ime}.bin usr/share/aios/INPUT-NOTICES.txt; do
    grep -Fxq "$member" export/rootfs.list
done
(
    cd export
    # Create a reproducible *empty* template, never format a live disk.
    seed=$(mktemp ./seed.XXXXXX)
    trap 'rm -f -- "$seed"' EXIT
    truncate -s 32M "$seed"
    uuid=0c916fa8-b799-4e2a-8023-db21e7000002
    E2FSPROGS_FAKE_TIME=1781643700 /usr/sbin/mke2fs -q -t ext4 -b 4096 \
        -U "$uuid" -L AIOSDATA -E hash_seed="$uuid",lazy_itable_init=0,lazy_journal_init=0 "$seed"
    /usr/sbin/e2fsck -fn "$seed"
    gzip -nc "$seed" > data-empty.img.gz
    sha256sum Image rootfs.cpio.gz data-empty.img.gz vmlinux *.config *.json *.tsv *.txt *.list > SHA256SUMS
)
