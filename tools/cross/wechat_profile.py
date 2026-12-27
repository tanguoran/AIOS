"""Create a private, sparse WeChat home. Never format an existing user image."""
import os
from pathlib import Path
import stat
import struct
import subprocess
import tempfile
import uuid

import image
from orbit_disk import helper

GIB = 64


def validate(disk):
    # Accept only local, standalone qcow2 v3 volumes. Reject a backing path,
    # encryption, an external data file, corruption, or a substituted link.
    info = disk.lstat()
    if stat.S_ISREG(info.st_mode) and info.st_nlink == 1:
        with disk.open("rb") as stream:
            header = stream.read(104)
        if len(header) == 104:
            magic, version, backing, name_len, bits, size, crypt = struct.unpack_from(">4sIQIIQI", header)
            features, = struct.unpack_from(">Q", header, 72)
            if (magic == b"QFI\xfb" and version == 3 and backing == name_len == crypt == 0
                    and bits == 16 and size == GIB << 30 and features & ~1 == 0):
                return
    raise ValueError(f"Unexpected WeChat disk {disk}. Left untouched. Check your backup before continuing.")


def provision(disk):
    disk.parent.mkdir(parents=True, exist_ok=True)
    if not os.path.lexists(disk):
        print(f"Creating a separate {GIB} GiB sparse WeChat disk (first launch only)...", flush=True)
        with tempfile.TemporaryDirectory(dir=disk.parent) as folder:
            tmp = Path(folder)
            fresh = tmp / "web.img"
            subprocess.run([image.QEMU / "qemu-img.exe", "create", "-q", "-f", "qcow2",
                            "-o", "compat=1.1,cluster_size=65536", fresh, f"{GIB}G"], check=True)
            # The only writable drive in this offline formatter is fresh.
            helper("x86_64", tmp, f"""unset E2FSPROGS_FAKE_TIME
/sbin/mke2fs -q -t ext4 -b 4096 -i 65536 -m 0 -J size=64 -L AIOSWECHAT -U {uuid.uuid4()} -E lazy_itable_init=1,lazy_journal_init=1 /dev/vda
mkdir /profile
mount -t ext4 -o nodev,nosuid,noexec /dev/vda /profile
mkdir /profile/app
chown 1010:1010 /profile/app
chmod 0700 /profile/app
echo {uuid.uuid4().hex} >/profile/machine-id
chmod 0444 /profile/machine-id
sync
umount /profile
""", False, qcow=True)
            validate(fresh)
            try:
                # Publish once. A concurrent launcher can never be overwritten.
                if os.name == "nt":
                    os.rename(fresh, disk)
                else:
                    os.link(fresh, disk)
            except FileExistsError:
                pass
    validate(disk)
