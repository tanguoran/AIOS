"""GPT and FAT32 writer for the two AIOS removable-media UEFI targets.

Only flat files, two subdirectories and short ASCII file names are needed.
All sizes and LBAs refer to 512-byte sectors, including at the backup GPT.
"""
from pathlib import Path
from struct import pack_into
import uuid
from zlib import crc32

SECTOR = 512
MIB = 1 << 20
ESP_BYTES = 128 * MIB
BASIC = "0fc63daf-8483-4772-8e79-3d69d8477de4"
ESP = "c12a7328-f81f-11d2-ba4b-00a0c93ec93b"
LABELS = ("AIOSBOOT", "AIOSDATA", "ORBITWEB", "AIOSLINUX", "AIOSFILES")


def gpt(lengths):
    """Return 1 MiB bookends for a concatenation of five contiguous partitions."""
    if len(lengths) != len(LABELS) or any(n <= 0 or n % MIB for n in lengths):
        raise ValueError("Invalid GPT partition lengths")
    disk = uuid.uuid4().bytes_le
    first = MIB // SECTOR
    last = (2 * MIB + sum(lengths)) // SECTOR - 1
    entries = bytearray(128 * 128)
    for n, (name, length) in enumerate(zip(LABELS, lengths)):
        after = first + length // SECTOR
        kind = uuid.UUID(ESP if n == 0 else BASIC).bytes_le
        attrs = 1 << 60 if n in (2, 3) else 0
        pack_into("<16s16sQQQ72s", entries, 128*n, kind, uuid.uuid4().bytes_le,
                  first, after - 1, attrs, name.encode("utf-16le"))
        first = after

    def header(here, other, table):
        buf = bytearray(SECTOR)
        pack_into("<8sIIIIQQQQ16sQIII", buf, 0, b"EFI PART", 0x10000, 92, 0, 0, here, other,
                  34, last - 33, disk, table, 128, 128, crc32(entries))
        pack_into("<I", buf, 16, crc32(buf[:92]))
        return buf

    start = bytearray(MIB)
    pack_into("<B3sB3sII", start, 446, 0, b"\x00\x02\x00", 0xee, b"\xff"*3, 1, min(last, 0xffffffff))
    start[510:512] = b"\x55\xaa"
    start[512:1024] = header(1, last, 2)
    start[1024:1024+len(entries)] = entries
    end = bytearray(MIB)
    end[-33*SECTOR:-SECTOR] = entries
    end[-SECTOR:] = header(last, 1, last-32)
    return start, end


def esp(dest: Path, arch, loader, linux, initrd):
    """UEFI FAT32 volume with a default boot path and a Linux EFI stub."""
    if arch not in ("x86_64", "aarch64") or not (loader.startswith(b"MZ") and linux.startswith(b"MZ")):
        raise ValueError("Missing EFI images")
    sectors = ESP_BYTES // SECTOR
    reserved = 32
    fat_length = (sectors - reserved + 2 + 129) // 130
    data = reserved + fat_length * 2
    clusters = sectors - data
    if clusters < 65525 or (clusters + 2) * 4 > fat_length * SECTOR:
        raise ValueError("Invalid FAT32 geometry")
    boot = bytearray(SECTOR)
    pack_into("<3s8sHBHBHHBHHHII", boot, 0, b"\xeb\x58\x90", b"AIOS    ", SECTOR, 1,
              reserved, 2, 0, 0, 0xf8, 0, 63, 255, MIB // SECTOR, sectors)
    pack_into("<IHHIHH", boot, 36, fat_length, 0, 0, 2, 1, 6)
    pack_into("<BBBI11s8s", boot, 64, 0x80, 0, 0x29, 0x41494f53, b"AIOSBOOT   ", b"FAT32   ")
    boot[510:] = b"\x55\xaa"
    info = bytearray(SECTOR)
    pack_into("<I", info, 0, 0x41615252)
    fat = bytearray(fat_length * SECTOR)
    pack_into("<II", fat, 0, 0x0ffffff8, 0xffffffff)
    free = 2
    with dest.open("xb") as f:
        f.truncate(ESP_BYTES)

        def put(sector, blob):
            f.seek(sector * SECTOR)
            f.write(blob)

        def allocate(blob):
            nonlocal free
            start = free
            free += (len(blob) + SECTOR - 1) // SECTOR
            if free > clusters + 2 or start == free:
                raise ValueError("EFI payload does not fit partition")
            for index in range(start, free):
                pack_into("<I", fat, index*4, index+1 if index+1 < free else 0x0fffffff)
            put(data+start-2, blob)
            return start

        def entry(name, cluster, size=0, attr=0x10):
            e = bytearray(32)
            if len(name) > 11:
                raise ValueError("Expected a short EFI filename")
            e[:11] = name.encode("ascii").ljust(11)
            e[11] = attr
            for offset in (16, 18, 24):
                pack_into("<H", e, offset, (2026-1980)*512+12*32+21)
            pack_into("<H", e, 20, cluster >> 16)
            pack_into("<HI", e, 26, cluster & 65535, size)
            return e

        def regular(name, blob):
            return entry(name, allocate(blob), len(blob), 0x20)

        root, efi, sub = (allocate(bytes(SECTOR)) for _ in range(3))
        put(data, entry("AIOSBOOT", 0, attr=8) + entry("EFI", efi) +
            regular("LINUX   EFI", linux) + regular("INITRD", initrd))
        put(data+1, entry(".", efi) + entry("..", 0) + entry("BOOT", sub))
        filename = "BOOTAA64EFI" if arch == "aarch64" else "BOOTX64 EFI"
        put(data+2, entry(".", sub) + entry("..", efi) + regular(filename, loader))
        pack_into("<IIII", info, 484, 0x61417272, clusters+2-free, free, 0)
        pack_into("<I", info, 508, 0xaa550000)
        for copy in (0, 6):
            put(copy, boot)
            put(copy+1, info)
        for offset in (reserved, reserved + fat_length):
            put(offset, fat)
