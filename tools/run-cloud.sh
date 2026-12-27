#!/bin/bash
# Direct QEMU launch. The independent UTM export has no key attachment.
set -euo pipefail
umask 077
key=${AIOS_KEY_FILE:-"$HOME/.config/aios/deepseek.key"}
[[ "$key" = /* ]] || key="$PWD/$key"
cd "$(dirname "$0")/.."
qemu=.cache/qemu/bin/qemu-system-aarch64
if [[ ! -x "$qemu" ]]; then
    tools/setup-qemu.sh
fi
accel=${ACCEL:-hvf}
case "$accel" in
    hvf) cpu=host ;;
    tcg) cpu=cortex-a72 ;;
    *) echo "Use ACCEL=hvf or ACCEL=tcg" >&2; exit 2 ;;
esac

display=${AIOS_DISPLAY:-auto}
if [[ "$display" == auto ]]; then
    if "$qemu" -display help 2>&1 | grep -qw cocoa; then
        display=cocoa
    else
        display=vnc
    fi
fi
case "$display" in
    cocoa|none) opts=(-display "$display") ;;
    vnc)
        # The UTM framework has no Cocoa frontend. Never listen on the LAN.
        opts=(-display none -vnc 127.0.0.1:7)
        echo "QEMU graphics at vnc://127.0.0.1:5907 (local, no password). Serial stays here." >&2
        ;;
    *) echo "Use AIOS_DISPLAY=auto, cocoa, vnc or none" >&2; exit 2 ;;
esac

disk=out/state/cloud.img
python3 tools/data_disk.py "$disk"
if [[ -n "${AIOS_KEY_FILE:-}" || -e "$key" || -L "$key" ]]; then
    if [[ ! -f "$key" || -L "$key" ]]; then
        echo "AIOS key must be a regular file, not a symbolic link." >&2
        exit 1
    fi
    # Check the same opened file QEMU reads, including when its path changes.
    exec 9<"$key"
    python3 -B - "$key" <<'PY'
import os
from pathlib import Path
import stat
import sys

sys.path.insert(0, "tools")
from credentials import require_external

require_external(Path(sys.argv[1]))
info = os.fstat(9)
if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid()
        or stat.S_IMODE(info.st_mode) != 0o600 or not 0 < info.st_size <= 4096):
    raise SystemExit("Expected a small nonempty key file owned by you with mode 0600.")
PY
    opts+=(-fw_cfg name=opt/aios/key,file=/dev/fd/9)
fi
unset AIOS_KEY_FILE key

exec "$qemu" -nodefaults -monitor none -serial stdio "${opts[@]}" \
    -machine "virt,accel=$accel" -cpu "$cpu" -smp 2 -m 768 \
    -kernel out/images/Image -initrd out/images/rootfs.cpio.gz \
    -append "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init loglevel=6 aios.canvas=protocol aios.net=1 video=1280x800-32" \
    -drive "if=none,id=objects,format=raw,file=$disk" -device virtio-blk-pci,drive=objects \
    -netdev user,id=nat,ipv6=off -device virtio-net-pci,netdev=nat,romfile= \
    -device virtio-rng-pci -device virtio-gpu-pci,xres=1280,yres=800 \
    -device qemu-xhci,id=xhci -device usb-tablet,bus=xhci.0 -device usb-kbd,bus=xhci.0
