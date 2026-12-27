"""Opt-in, local-only Linux GUI runtime. Never put a vendor package in a release."""
import argparse
import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import io
from pathlib import Path
from shlex import quote
import tarfile
import tempfile

import image
from orbit_deps import ARCHES, ARCHIVE, CACHE, digest, fetch, records
from orbit_disk import EPOCH, helper
from orbit_root import clean, data_tar, install_headers, target

NATIVE = CACHE.parent / "native"
# WeChat for Linux 4.1.13.29 from the two links on https://linux.weixin.qq.com/
# The vendor reuses these names. Stop if an update would change the pinned bytes.
WECHAT = {
    "x86_64": ("WeChatLinux_x86_64.deb", "d5b21c6e21186a58b2c2fd41712a4ef90f9452735931a6b8500e85c5b0913b0b"),
    "aarch64": ("WeChatLinux_arm64.deb", "b9ee12ba417ff68840d57020ef7014abb23c7b4f4c00ce807672b100c90bc853"),
}
VENDOR = "https://dldir1v6.qq.com/weixin/Universal/Linux/"
HEADER = "xdg-shell-protocol.h"


def lock_path(arch):
    return Path(__file__).with_name(f"linux-{ARCHES[arch]}.lock")


def packages(arch):
    for role, sha, url in records(arch, lock_path(arch)):
        yield role, ARCHIVE / (sha + ".deb"), url.split("/")[-1].split("_")[0], sha, url
    name, sha = WECHAT[arch]
    yield "r", NATIVE / name, "wechat", sha, VENDOR + name


def download(arches):
    ARCHIVE.mkdir(parents=True, exist_ok=True)
    NATIVE.mkdir(parents=True, exist_ok=True)
    todo = {(dest, sha, url) for arch in arches for _, dest, _, sha, url in packages(arch)}
    with ThreadPoolExecutor(max_workers=8) as pool:
        list(pool.map(lambda args: fetch(*args), sorted(todo)))
    print("LINUX packages verified", len(todo), flush=True)


def sysroot(arch):
    base = NATIVE / arch
    required = {"libwlroots-0.20", "libwayland-server0", "libpixman-1-0",
                "libxkbcommon0", "libxcb1", "libdrm2"}
    selected = [(r, p, n) for r, p, n, _, _ in packages(arch) if "d" in r or n in required]
    key = hashlib.sha256((str(selected) + Path(__file__).with_name("orbit_root.py").read_text()).encode())
    root = base / "sysroot"
    stamp = base / "sysroot.txt"
    if not stamp.exists() or stamp.read_text() != key.hexdigest() or not root.is_dir():
        root.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=base) as tmp:
            count = install_headers(root, arch, selected, Path(tmp) / "part")
        print("LINUX sysroot", arch, count, flush=True)
        stamp.write_text(key.hexdigest(), encoding="ascii")
    return root


def keep(name, pkg):
    if name == "." or name.startswith(("usr/share/man/", "usr/share/info/")):
        return False
    if name.startswith(("usr/lib/locale/", "usr/share/locale/")):
        return name.split("/")[3].startswith(("C.", "zh_CN", "ja_JP", "en_US", "en_GB"))
    if pkg == "fonts-noto-cjk":
        return name.endswith(("/NotoSansCJK-Regular.ttc", "/NotoSansCJK-Bold.ttc", "/copyright"))
    return True


def locale_targets(deb):
    # locales-all shares LC_* via relative links across unrelated locales.
    extra = set()
    with data_tar(deb) as archive:
        for m in archive:
            name = clean(m.name)
            if (m.issym() or m.islnk()) and keep(name, "locales-all"):
                extra.add(target(name, m))
    return extra


def make_tar(arch, path):
    files, links, hard = set(), {}, {}
    with tarfile.open(path, "w", format=tarfile.GNU_FORMAT) as out:
        def add(name, data=None, mode=0o644):
            if name in files:
                return
            m = tarfile.TarInfo(name)
            m.mtime, m.mode = EPOCH, mode
            if data is None:
                m.mode, m.type, data = 0o755, tarfile.DIRTYPE, b""
            m.size = len(data)
            out.addfile(m, io.BytesIO(data))
            files.add(name)

        for role, deb, pkg, _, _ in packages(arch):
            if "r" not in role:
                continue
            extra = locale_targets(deb) if pkg == "locales-all" else set()
            with data_tar(deb) as archive:
                for m in archive:
                    name = clean(m.name)
                    if name in files or not (keep(name, pkg) or name in extra):
                        continue
                    if m.isdir():
                        add(name)
                    elif m.issym():
                        links[name] = m.linkname
                    elif m.islnk():
                        hard[name] = target(name, m)
                    elif m.isfile():
                        m.name, m.mtime, m.uid, m.gid = name, EPOCH, 0, 0
                        m.uname = m.gname = ""
                        m.mode &= 0o755
                        out.addfile(m, archive.extractfile(m))
                        files.add(name)
        for name in ("dev/shm", "proc", "run", "sys", "tmp", "home", "var/tmp", "etc", "usr/bin"):
            add(name)
        for name in ("null", "zero", "urandom", "random", "full", "tty"):
            add("dev/" + name, b"")
        add("usr/bin/aios-wayland", b"", 0o755)
        add("etc/passwd", b"root:x:0:0:root:/:/bin/false\n"
            b"wx:x:1010:1010:Linux:/home/app:/bin/false\ngtk:x:1011:1011:Linux:/home/app:/bin/false\n")
        add("etc/group", b"root:x:0:\nwx:x:1010:\ngtk:x:1011:\n")
        add("etc/hosts", b"127.0.0.1 localhost aios\n")
        add("etc/machine-id", b"")
        # Empty bind targets. Only the opt-in WeChat namespace mounts real
        # resolver settings and the guest CA bundle over these files.
        add("etc/resolv.conf", b"")
        add("etc/ssl")
        add("etc/ssl/certs")
        add("etc/ssl/certs/ca-certificates.crt", b"")
        links["etc/ssl/cert.pem"] = "certs/ca-certificates.crt"
        links.update(bin="usr/bin", lib="usr/lib", sbin="usr/sbin")
        if arch == "x86_64":
            links["lib64"] = "usr/lib64"
        # Only data.tar is unpacked. No Debian maintainer scripts or arbitrary Exec.
        links["usr/bin/sh"] = "dash"
        links["usr/bin/wechat"] = "/opt/wechat/wechat"
        for name, other in hard.items():
            if name in files:
                continue
            if other not in files:
                raise RuntimeError(f"Unresolved hardlink {name} -> {other}")
            item = tarfile.TarInfo(name)
            item.type, item.linkname = tarfile.LNKTYPE, other
            out.addfile(item)
            files.add(name)
        # Links are created after tar extraction. No writing through a package symlink.
        lines = ["set -e"]
        for name, other in sorted(links.items()):
            if name not in files:
                lines.append(f"ln -s -- {quote(other)} {quote(name)}")
        add(".links", ("\n".join(lines) + "\n").encode())
    print("LINUX tar", arch, len(files), path.stat().st_size // 1048576, "MiB", flush=True)


def build_volume(arch):
    folder = image.BUILD / arch / "linux"
    folder.mkdir(parents=True, exist_ok=True)
    dest, stamp, header = folder / "linux.img", folder / "linux.sha256", folder / HEADER
    source = lock_path(arch).read_bytes() + Path(__file__).read_bytes()
    key = hashlib.sha256(source + Path(__file__).with_name("orbit_root.py").read_bytes()).hexdigest()
    if dest.is_file() and header.is_file() and stamp.exists():
        if stamp.read_text().split() == [key, digest(dest), digest(header)]:
            return dest
    with tempfile.TemporaryDirectory(dir=folder) as directory:
        tmp = Path(directory)
        payload = tmp / "payload.tar"
        make_tar(arch, payload)
        disk = tmp / "web.img"  # helper() uses a fixed name in a fresh temporary directory
        with disk.open("xb") as f:
            f.truncate((payload.stat().st_size // (64 << 20) + 6) * (64 << 20))
        helper("x86_64", tmp, """uuid=30d0cd65-9b90-4985-a35b-894dd66180e1
/sbin/mke2fs -q -t ext4 -b 4096 -m 0 -O ^has_journal -U "$uuid" -L AIOSLINUX -E hash_seed="$uuid",lazy_itable_init=0 /dev/vda
""", False)
        helper(arch, tmp, """mkdir /linux
mount -t ext4 -o nosuid,nodev /dev/vda /linux
cd /linux
tar -xpf /dev/vdb
/bin/sh .links
rm .links
test -x opt/wechat/wechat
test -x usr/bin/gtk3-widget-factory
test -x usr/bin/Xwayland
test -x usr/bin/xkbcomp
grep -q '^Exec=/usr/bin/wechat ' usr/share/applications/wechat.desktop
chroot /linux /usr/bin/glib-compile-schemas /usr/share/glib-2.0/schemas
chroot /linux /usr/bin/update-mime-database /usr/share/mime
for query in usr/lib/*-linux-gnu/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders; do
    chroot /linux "/$query" --update-cache
done
chroot /linux /usr/bin/wayland-scanner server-header <usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml >/tmp/xdg.h
echo HEADER_BEGIN
base64 /tmp/xdg.h
echo HEADER_END
cd /
sync
umount /linux
""", True)
        log = (folder / "web-assemble.log").read_bytes()
        data = log.split(b"HEADER_BEGIN", 1)[1].split(b"HEADER_END", 1)[0]
        source = base64.b64decode(b"".join(data.split()), validate=True)
        if b"struct xdg_toplevel_interface" not in source:
            raise RuntimeError("Incomplete wayland-scanner output")
        header.write_bytes(source)
        checksum = digest(disk)
        disk.replace(dest)
        stamp.write_text(f"{key} {checksum} {digest(header)}\n", encoding="ascii")
        print("LINUX", arch, dest, checksum, flush=True)
    return dest


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("arch", choices=ARCHES)
    name = parser.parse_args().arch
    download([name])
    sysroot(name)
    build_volume(name)
