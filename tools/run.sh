#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
qemu=.cache/qemu/bin/qemu-system-aarch64
if [[ ! -x "$qemu" ]]; then
    tools/setup-qemu.sh
fi
images=out/images
opts=(-nodefaults -nic none -display none -monitor none)
serial=mon:stdio
disk=out/state/objects.img
case "${1:-run}" in
    run) accel=${ACCEL:-hvf} ;;
    test) accel=${ACCEL:-hvf}; serial=stdio; disk=${2:?test disk required} ;;
    debug)
        accel=tcg
        disk=${2:-$disk}
        opts+=(-S -gdb tcp:127.0.0.1:1234)
        echo "Paused before boot. Connect a debugger to 127.0.0.1:1234 with $images/vmlinux."
        ;;
    *) echo "Usage: $0 run|test|debug" >&2; exit 2 ;;
esac
case "$accel" in
    hvf) cpu=host ;;
    tcg) cpu=cortex-a72 ;;
    *) echo "Use ACCEL=hvf or ACCEL=tcg" >&2; exit 2 ;;
esac
if [[ "$disk" != none ]]; then
    python3 tools/data_disk.py "$disk"
    opts+=(-drive "if=none,id=objects,format=raw,file=$disk"
           -device virtio-blk-pci,drive=objects)
fi
exec "$qemu" -machine "virt,accel=$accel" -cpu "$cpu" -smp 2 -m 512 \
    -serial "$serial" \
    -kernel "$images/Image" -initrd "$images/rootfs.cpio.gz" \
    -append "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init loglevel=7" \
    "${opts[@]}"
