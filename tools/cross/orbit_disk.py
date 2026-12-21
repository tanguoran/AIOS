"""Make Orbit's read-only ext4 web volume entirely inside disposable QEMU guests."""
import argparse
import hashlib
import io
from pathlib import Path
import shlex
import subprocess
import tarfile
import tempfile

import image
from orbit_deps import ARCHES, lock_path
from orbit_root import clean, data_tar, packages, target

PLUGINS = frozenset("""
coreelements coretracers
app playback typefindfunctions autodetect subparse subenc
alsa audioconvert audioresample audiomixer audioparsers audiofx volume
videoconvertscale videorate videofilter compositor opengl
isomp4 matroska ogg videoparsersbad codectimestamper mse adaptivedemux2
openh264 de265 aom vpx faad mpg123 opus opusparse vorbis
""".split())
SIZE = 1024 * 1024 * 1024
EPOCH = 1797811200


def make_tar(arch, dest):
    # This tar is unpacked by Linux. Debian's case-sensitive names, execute
    # bits and absolute symlinks never have to exist on a Windows filesystem.
    plugin_dir = f"usr/lib/{arch}-linux-gnu/gstreamer-1.0/"
    needed = {f"libgst{name}.so" for name in PLUGINS}
    links, hardlinks = {}, {}
    files = set()
    with tarfile.open(dest, mode="w", format=tarfile.GNU_FORMAT) as out:
        def add(name, data=b"", directory=False):
            if name in files:
                return
            info = tarfile.TarInfo(name)
            info.mtime = EPOCH
            info.mode = 0o755 if directory else 0o644
            if directory:
                info.type = tarfile.DIRTYPE
            info.size = len(data)
            out.addfile(info, io.BytesIO(data))
            files.add(name)

        for role, package, pkg_name in packages(arch, "rm"):
            with data_tar(package) as archive:
                for m in archive:
                    name = clean(m.name)
                    if name == "." or name in files:
                        continue
                    if pkg_name == "fonts-noto-cjk" and not name.endswith((
                        "/NotoSansCJK-Regular.ttc", "/NotoSansCJK-Bold.ttc", "/copyright")):
                        continue
                    if name.startswith(plugin_dir) and not m.isdir():
                        filename = name.removeprefix(plugin_dir)
                        if filename not in needed:
                            continue
                        needed.remove(filename)
                    if m.isdir():
                        add(name, directory=True)
                    elif m.issym():
                        links[name] = m.linkname
                    elif m.islnk():
                        hardlinks[name] = target(name, m)
                    elif m.isfile():
                        m.name = name
                        m.uid = m.gid = 0
                        m.uname = m.gname = ""
                        m.mode &= 0o755
                        m.mtime = EPOCH
                        out.addfile(m, archive.extractfile(m))
                        files.add(name)
        if needed:
            raise RuntimeError(f"Missing GStreamer plugins: {sorted(needed)}")
        for name in ("dev/shm", "dev/snd", "proc", "run/orbit", "run/orbit-pids",
                     "tmp", "sys", "usr/bin", "etc/ssl/certs"):
            add(name, directory=True)
        for name in ("null", "zero", "urandom", "random", "full", "tty"):
            add("dev/" + name)
        add("etc/ssl/certs/ca-certificates.crt")
        add("usr/bin/web-runtime")
        add("etc/passwd", b"root:x:0:0:root:/:/bin/false\nweb:x:1002:1000:Web:/tmp/home:/bin/false\n")
        add("etc/group", b"root:x:0:\naios:x:1000:web\n")
        add("etc/hosts", b"127.0.0.1 localhost\n")
        add("etc/machine-id", b"f58e0688f4b943499d4ad92d9cd12a04\n")
        add("etc/asound.conf", b'pcm.!default { type plug slave.pcm "hw:0,0" }\n')
        links.update(bin="usr/bin", lib="usr/lib")
        if arch == "x86_64":
            links["lib64"] = "usr/lib64"
        # Create links last. BusyBox tar may decline absolute or parent links.
        for name, other in hardlinks.items():
            if name in files:
                continue
            if other not in files:
                raise ValueError(f"Unresolved hardlink: {name}")
            link = tarfile.TarInfo(name)
            link.type, link.linkname = tarfile.LNKTYPE, other
            out.addfile(link)
        lines = ["set -e"]
        for name, other in sorted(links.items()):
            if name not in files:
                lines.append("ln -s -- " + shlex.quote(other) + " " + shlex.quote(name))
        add(".orbit-links", ("\n".join(lines) + "\n").encode())
    print("WEB TAR", arch, len(files), "entries,", dest.stat().st_size // 1048576, "MiB", flush=True)


def helper(arch, tmp, action, populate):
    root, init = image.base(arch, tmp, seed=True)
    # Only a brand new zero-filled file in tmp is ever attached for writing.
    init += """mount -t proc proc /proc
mount -t sysfs sysfs /sys
/bin/busybox --install -s /bin
export E2FSPROGS_FAKE_TIME=1797811200
(
set -e
""" + action + """
echo ORBIT_DISK_OK
)
sync
poweroff -f
"""
    root.add("init", init, 0o100755)
    root.write(tmp / "helper.gz")
    arm = arch == "aarch64"
    cmd = [(image.QEMU / f"qemu-system-{arch}.exe").resolve(), "-L", (image.QEMU / "share").resolve(),
           "-nodefaults", "-display", "none", "-nic", "none", "-serial", "stdio", "-no-reboot",
           "-machine", ("virt" if arm else "q35") + ",accel=tcg", "-cpu", "cortex-a72" if arm else "max",
           "-m", "1024", "-smp", "2", "-kernel", "Image", "-initrd", "helper.gz",
           "-drive", "if=none,id=web,format=raw,file=web.img", "-device", "virtio-blk-pci,drive=web",
           "-append", "console=" + ("ttyAMA0" if arm else "ttyS0") + " rdinit=/init panic=1 loglevel=5"]
    if populate:
        cmd += ["-drive", "if=none,id=archive,format=raw,readonly=on,file=payload.tar",
                "-device", "virtio-blk-pci,drive=archive"]
    log = tmp.parent / ("web-assemble.log" if populate else "web-format.log")
    with log.open("wb") as stream:
        proc = subprocess.run(cmd, cwd=tmp, stdout=stream, stderr=subprocess.STDOUT, timeout=480)
    if proc.returncode or b"ORBIT_DISK_OK" not in log.read_bytes():
        raise RuntimeError(f"Orbit partition creation failed, see {log}")


def build_volume(arch):
    directory = image.BUILD / arch / "orbit"
    directory.mkdir(parents=True, exist_ok=True)
    key = hashlib.sha256(lock_path(arch).read_bytes() + Path(__file__).read_bytes() +
                         Path(__file__).with_name("orbit_root.py").read_bytes()).hexdigest()
    dest = directory / "web.img"
    stamp = directory / "web.sha256"
    if dest.is_file() and stamp.exists():
        with dest.open("rb") as f:
            if stamp.read_text().split() == [key, hashlib.file_digest(f, "sha256").hexdigest()]:
                return dest
    with tempfile.TemporaryDirectory(dir=directory) as folder:
        tmp = Path(folder)
        make_tar(arch, tmp / "payload.tar")
        disk = tmp / "web.img"
        with disk.open("xb") as f:
            f.truncate(SIZE)
        helper("x86_64", tmp, """uuid=cc42634d-81a3-451c-85ec-b9b4e773179a
/sbin/mke2fs -q -t ext4 -b 4096 -m 0 -O ^has_journal -U "$uuid" -L ORBITWEB -E hash_seed="$uuid",lazy_itable_init=0 /dev/vda
""", False)
        helper(arch, tmp, """mkdir /web
mount -t ext4 -o nosuid,nodev /dev/vda /web
cd /web
tar -xpf /dev/vdb
/bin/sh .orbit-links
rm .orbit-links
cd /
if test -d /web/usr/share/glib-2.0/schemas; then
    chroot /web /usr/bin/glib-compile-schemas /usr/share/glib-2.0/schemas
fi
test -x /web/usr/bin/bwrap
test -e /web/etc/ssl/certs/ca-certificates.crt
sync
umount /web
""", True)
        with disk.open("rb") as f:
            digest = hashlib.file_digest(f, "sha256").hexdigest()
        disk.replace(dest)
        stamp.write_text(key + " " + digest + "\n", encoding="ascii")
        print("WEB", arch, dest, digest, flush=True)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("arch", choices=ARCHES)
    build_volume(parser.parse_args().arch)
