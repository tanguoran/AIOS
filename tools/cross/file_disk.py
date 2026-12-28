"""Private paired data volumes. Only the explicit initializer starts a formatter."""
from contextlib import contextmanager
import json
import os
from pathlib import Path
import stat
import struct
import subprocess
import tempfile
import uuid

GIB = 16
PROFILES = ("base", "A", "B", "C", "W", "WA", "WB", "WA-scene", "linux", "linux-online")


def state_disk(state, arch, profile):
    if arch not in ("x86_64", "aarch64") or profile not in PROFILES:
        raise ValueError("Unknown file volume configuration")
    if profile.startswith("linux"):
        return state / f"{profile}-{arch}.img"
    return (state / arch if profile == "base" else state / arch / "orbit" / profile) / "objects.img"


def folder(objects):
    return objects.with_suffix(".files")


def regular(path):
    info = path.lstat()
    if (not stat.S_ISREG(info.st_mode) or info.st_nlink != 1 or
            getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError(f"Expected one local file: {path}")
    return info


def identity(objects, arch, profile):
    info = regular(objects)
    if info.st_size != 32 << 20 or not info.st_ino:
        raise ValueError("Unexpected object volume")
    # Store only a host-local identity, never the contents or a host path.
    return dict(version=1, arch=arch, profile=profile, device=str(info.st_dev), inode=str(info.st_ino))


def validate_image(path):
    regular(path)
    with path.open("rb") as stream:
        buf = stream.read(104)
    if len(buf) == 104:
        magic, version, offset, length, bits, size, crypt = struct.unpack_from(">4sIQIIQI", buf)
        features, = struct.unpack_from(">Q", buf, 72)
        if (magic == b"QFI\xfb" and version == 3 and bits == 16 and size == GIB << 30
                and offset == length == crypt == 0 and not features & ~1):
            return
    raise ValueError("Unexpected file volume header, backing file or external data")


def verify(objects, arch, profile):
    root = folder(objects)
    mode = root.lstat()
    if (not stat.S_ISDIR(mode.st_mode) or
            getattr(mode, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT):
        raise ValueError("Invalid file volume directory")
    record = root / "pair.json"
    if regular(record).st_size > 1024:
        raise ValueError("Oversized file volume metadata")
    pair = json.loads(record.read_text(encoding="ascii"))
    if not isinstance(pair, dict) or not isinstance(pair.get("uuid"), str):
        raise ValueError("Invalid volume metadata")
    volume_id = uuid.UUID(pair.pop("uuid")).hex
    if pair != identity(objects, arch, profile):
        raise ValueError("File volume belongs to another object disk or launch profile")
    if regular(root / "lease").st_size != 1:
        raise ValueError("Invalid file volume lease")
    image = root / "volume.qcow2"
    validate_image(image)
    return image, volume_id


def create(objects, arch, profile):
    """Publish the image and binding together, never touch an existing volume."""
    import image
    from orbit_disk import helper
    pair = identity(objects, arch, profile)
    destination = folder(objects)
    if os.path.lexists(destination):
        return verify(objects, arch, profile)
    volume_id = uuid.uuid4()
    print(f"FILES {arch} {profile}: preparing {GIB} GiB sparse ext4 volume", flush=True)
    with tempfile.TemporaryDirectory(dir=objects.parent) as scratch:
        tmp = Path(scratch)
        fresh = tmp / "web.img"  # The existing offline helper has one fixed writable drive.
        subprocess.run([image.QEMU / "qemu-img.exe", "create", "-q", "-f", "qcow2",
                        "-o", "compat=1.1,cluster_size=65536", fresh, f"{GIB}G"], check=True)
        # The pinned e2fsprogs package only exists in the x86 seed image.
        # As with the object and Linux disks, ext4 is shared by both targets.
        helper("x86_64", tmp, f"""unset E2FSPROGS_FAKE_TIME
/sbin/mke2fs -q -t ext4 -b 4096 -i 65536 -m 0 -J size=64 -L AIOSFILES -U {volume_id} -E lazy_itable_init=1,lazy_journal_init=1 /dev/vda
mkdir /files
mount -t ext4 -o nodev,nosuid,noexec /dev/vda /files
chmod 0711 /files
echo {volume_id.hex} >/files/identity
chmod 0400 /files/identity
mkdir /files/private
chmod 0700 /files/private
echo {volume_id.hex} >/files/private/fresh
chmod 0600 /files/private/fresh
chown 1005:1005 /files/private /files/private/fresh
sync
umount /files
""", False, qcow=True)
        validate_image(fresh)
        if identity(objects, arch, profile) != pair:
            raise ValueError("Object disk changed while initializing")
        staged = tmp / "pair"
        staged.mkdir()
        fresh.rename(staged / "volume.qcow2")
        (staged / "pair.json").write_text(json.dumps(dict(pair, uuid=volume_id.hex)) + "\n",
                                          encoding="ascii")
        (staged / "lease").write_bytes(b"0")
        if os.path.lexists(destination):
            raise FileExistsError(destination)
        staged.rename(destination)
    return verify(objects, arch, profile)


@contextmanager
def lease(objects):
    """Hold a writer lease for the lifetime of the launched VM."""
    path = folder(objects) / "lease"
    if regular(path).st_size != 1:
        raise ValueError("Invalid file volume lease")
    with path.open("r+b") as stream:
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError as error:
            raise RuntimeError("File volume already in use") from error
        yield


def append_drive(args, volume, volume_id, *, read_only=False):
    if (args[-2] != "-append" or "aios.files=" in args[-1]
            or uuid.UUID(volume_id).hex != volume_id):
        raise ValueError("Invalid file volume launch")
    path = str(volume.resolve()).replace(",", ",,")
    mode = "readonly=on," if read_only else ""
    args[-2:-2] = ["-drive", f"if=none,id=files,format=qcow2,{mode}file={path}",
                   "-device", "virtio-blk-pci,drive=files,serial=AIOSF" + volume_id[:15]]
    args[-1] += " aios.files=" + volume_id


@contextmanager
def attached(args, objects, arch, profile):
    if not os.path.lexists(folder(objects)):
        yield
        return
    # Missing or mismatched media must not break the rest of the desktop.
    try:
        volume, volume_id = verify(objects, arch, profile)
        info = regular(volume)
        # Windows' read-only attribute is visible even on hosts where the
        # access check returns a writable mode. Preserve it when opening QEMU.
        read_only = (not info.st_mode & 0o222 or
                     bool(getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_READONLY))
    except (OSError, ValueError):
        print("AIOS Files offline. Check file volume and object disk pairing.", flush=True)
        yield
        return
    with lease(objects):
        append_drive(args, volume, volume_id, read_only=read_only)
        yield
