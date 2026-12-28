"""Inspect the actual ARM64 Image and newc archive without unpacking as root."""
import gzip
from pathlib import Path
import posixpath
import stat
import struct
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def read_newc(data):
    # newc headers are 6 bytes of magic, then 13 hexadecimal fields.
    files = {}
    offset = 0
    while True:
        require(data[offset:offset + 6] == b"070701", "Expected a newc header")
        fields = [int(data[i:i + 8], 16) for i in range(offset + 6, offset + 110, 8)]
        mode, size, major, minor, length = (fields[i] for i in (1, 6, 9, 10, 11))
        offset += 110
        name = data[offset:offset + length - 1].decode().removeprefix("./")
        if name == "TRAILER!!!":
            return files
        offset = (offset + length + 3) & ~3
        require(offset + size <= len(data), f"Truncated file: {name}")
        files[name] = (mode, (major, minor), data[offset:offset + size])
        offset = (offset + size + 3) & ~3


def check(images):
    with (images / "Image").open("rb") as kernel:
        require(kernel.read(64)[56:60] == b"ARM\x64", "Invalid ARM64 Image magic")
    with gzip.open(images / "rootfs.cpio.gz") as archive:
        files = read_newc(archive.read())
    _, _, dictionary = files["usr/share/aios/ime.bin"]
    require(dictionary.startswith(b"AIOSIME1") and len(dictionary) >= 12 and
            0 < int.from_bytes(dictionary[8:12], "little") <= (len(dictionary)-12)//4,
            "Missing or malformed offline input index")
    require(b"Mozc.LICENSE" in files["usr/share/aios/INPUT-NOTICES.txt"][2]
            and b"Rime.LICENSE" in files["usr/share/aios/INPUT-NOTICES.txt"][2],
            "Missing input dictionary notices")
    mode, device, _ = files["dev/console"]
    require(stat.S_ISCHR(mode) and device == (5, 1), "Expected /dev/console c 5 1")
    for name in ("init", "bin/busybox", "usr/bin/aios-core", "usr/bin/aios-shell",
                 "usr/bin/aios-canvas", "usr/bin/aios-protocol", "usr/bin/aios-files"):
        mode, _, data = files[name]
        require(stat.S_ISREG(mode) and mode & 0o111, f"Not executable: {name}")
        if name == "init":
            require(data.startswith(b"#!/bin/sh") and b"exec /sbin/init" in data,
                    "Unexpected early init")
        else:
            require(data.startswith(b"\x7fELF\x02\x01") and
                    struct.unpack_from("<H", data, 18)[0] == 183,
                    f"Expected little-endian ELF64 AArch64: {name}")
            # Check the ELF64 program headers for PT_INTERP and PT_DYNAMIC.
            start, = struct.unpack_from("<Q", data, 32)
            stride, count = struct.unpack_from("<HH", data, 54)
            require(stride >= 56 and count and start + stride * count <= len(data),
                    f"Invalid program headers: {name}")
            types = {struct.unpack_from("<I", data, start + i * stride)[0] for i in range(count)}
            require(1 in types and types.isdisjoint({2, 3}), f"Expected static ELF: {name}")
    for name in ("sbin/init", "bin/sh", "bin/mount", "bin/hostname", "bin/sync",
                 "bin/mkdir", "bin/sleep", "sbin/ip", "sbin/ifconfig", "sbin/udhcpc"):
        mode, _, link = files[name]
        target = posixpath.normpath(posixpath.join("/", posixpath.dirname(name), link.decode()))
        require(stat.S_ISLNK(mode) and target == "/bin/busybox", f"Broken applet: {name}")
    require(b"BEGIN CERTIFICATE" in files["etc/ssl/certs/ca-certificates.crt"][2], "Missing CA bundle")
    require(files["etc/resolv.conf"][2].endswith(b"/run/resolv.conf"), "Unexpected DNS configuration")
    for name in ("etc/inittab", "etc/aios-data", "etc/aios-display", "etc/aios-net", "etc/aios-dhcp"):
        expected = (Path("board/virt/overlay") / name).read_bytes()
        require(files[name][2] == expected, f"Stale /{name}")
    require(not any(name.startswith("data/objects") for name in files), "User data in initramfs")
    print(f"PASS ARM64 kernel and {len(files)} initramfs entries, including static "
          "Core, Shell, Canvas and Protocol")


if __name__ == "__main__":
    check(Path(sys.argv[1]) if len(sys.argv) > 1 else Path("out/images"))
