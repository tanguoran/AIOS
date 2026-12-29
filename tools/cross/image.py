"""Pack an allowlisted AIOS initramfs and a separate empty object volume."""
import gzip
import hashlib
from pathlib import Path
import shutil
import struct
import subprocess
import tarfile
import tempfile

from compile_guest import BUILD, CACHE, PROGRAMS, packages, verify_elf

OUT = Path("out/cross")
QEMU = CACHE / "qemu"
DISK_BYTES = 32 * 1024 * 1024


class Archive:
    def __init__(self):
        self.data = bytearray()
        self.names = set()

    def add(self, name, content=b"", mode=0o100644, device=(0, 0)):
        if isinstance(content, str):
            content = content.encode()
        parent = name.rpartition("/")[0]
        if parent and parent not in self.names:
            self.add(parent, mode=0o40755)
        if name in self.names:
            raise ValueError(f"Duplicate entry {name}")
        self.names.add(name)
        path = name.encode() + b"\0"
        fields = (len(self.names), mode, 0, 0, 1, 0, len(content), 0, 0, *device, len(path), 0)
        self.data.extend(b"070701" + b"".join(f"{n:08x}".encode() for n in fields) + path)
        self.data.extend(b"\0" * (-len(self.data) % 4))
        self.data.extend(content)
        self.data.extend(b"\0" * (-len(self.data) % 4))

    def write(self, path):
        self.add("TRAILER!!!", mode=0)
        path.write_bytes(gzip.compress(self.data, compresslevel=3, mtime=0))


def kernel(tar, arch, root, output, drivers):
    binary = tar.extractfile("boot/vmlinuz-virt").read()
    if arch == "aarch64":
        # Alpine wraps the compressed Image in an EFI zboot stub.
        if binary[4:8] == b"zimg" and binary[24:28] == b"gzip":
            offset, size = struct.unpack_from("<II", binary, 8)
            binary = gzip.decompress(binary[offset:offset + size])
        if binary[56:60] != b"ARM\x64":
            raise ValueError("Invalid ARM64 Image")
    elif binary[514:518] != b"HdrS":
        raise ValueError("Invalid x86 bzImage")
    (output / "Image").write_bytes(binary)
    index = next(m for m in tar if m.name.endswith("/modules.dep"))
    prefix = index.name.removesuffix("modules.dep")
    deps = dict(line.split(":", 1) for line in tar.extractfile(index).read().decode().splitlines())
    ordered = []

    def visit(path):
        if path not in ordered:
            for dep in deps[path].split():
                visit(dep)
            ordered.append(path)

    for driver in drivers:
        visit(next(key for key in deps if key.endswith(f"/{driver}.ko.gz")))
    script = ""
    for path in ordered:
        filename = "lib/modules/" + path.split("/")[-1].removesuffix(".gz")
        root.add(filename, gzip.decompress(tar.extractfile(prefix + path).read()))
        script += f"/bin/busybox insmod /{filename} || exit 1\n"
    return script


def base(arch, output, seed=False, orbit=False):
    root = Archive()
    for name in ("bin", "sbin", "dev", "etc", "proc", "sys", "run", "tmp", "data"):
        root.add(name, mode=0o40755)
    root.add("dev/console", mode=0o20600, device=(5, 1))
    init = "#!/bin/sh\nexport PATH=/sbin:/bin:/usr/sbin:/usr/bin\n"
    init += "mount -t devtmpfs devtmpfs /dev || exit 1\nexec </dev/console >/dev/console 2>&1\n"
    if seed:
        init += "echo AIOS_HELPER_STARTED\n"
    drivers = ["virtio_blk", "ext4"]
    if not seed:
        drivers += ["virtio_snd", "evdev", "virtio_input", "virtio-gpu", "virtio_net", "af_packet",
                    "virtio-rng", "qemu_fw_cfg", "xhci-pci", "hid-generic", "usbhid"]
    for src in packages(arch):
        with tarfile.open(src, ignore_zeros=True) as tar:
            if src.name.startswith("linux-virt-"):
                init += kernel(tar, arch, root, output, drivers)
            elif src.name.startswith("busybox-static-"):
                busybox = tar.extractfile("bin/busybox.static").read()
                verify_elf(arch, busybox)
                root.add("bin/busybox", busybox, 0o100755)
            elif src.name.startswith("ca-certificates-"):
                ca = "etc/ssl/certs/ca-certificates.crt"
                root.add(ca, tar.extractfile(ca).read())
            elif seed and src.name.startswith(("musl-", "e2fsprogs-", "libblkid-", "libuuid-",
                                              "libcom_err-", "libeconf-")):
                for m in tar:
                    if ".so." in m.name or m.name in ("sbin/mke2fs", "etc/mke2fs.conf"):
                        if m.issym():
                            root.add(m.name, m.linkname, 0o120777)
                        elif m.isfile():
                            root.add(m.name, tar.extractfile(m).read(), 0o100755)
    for name in ("sh mount hostname sync mkdir sleep mv rm kill umount cat").split():
        root.add("bin/" + name, "busybox", 0o120777)
    for name in "init ip ifconfig udhcpc poweroff".split():
        root.add("sbin/" + name, "../bin/busybox", 0o120777)
    return root, init


def boot_helper(arch, args, tmp, log, timeout):
    """Only for offline TCG tests and creation of new disks, never a live VM."""
    def boot(command):
        with log.open("wb") as output:
            return subprocess.run(command, cwd=tmp, stdout=output, stderr=subprocess.STDOUT, timeout=timeout)

    result = boot(args)
    if arch == "x86_64":
        # On busy Windows hosts the emulated PIT can fail its early kernel
        # check. Only this specific pre-init panic is safe to retry. Never
        # replay the formatter, a failed test, or any user-space action.
        with log.open("rb") as stream:
            start = stream.read(8192)
        if (b"Kernel panic - not syncing: IO-APIC + timer doesn't work!" in start
                and b"setup_IO_APIC+" in start and b"AIOS_HELPER_STARTED" not in start):
            print("x86_64 helper: early IO-APIC timer panic before init, retrying once", flush=True)
            log.with_suffix(".preinit.log").write_bytes(start)
            # A new disk can be formatted under instruction-based virtual time.
            # Another long host scheduling pause must not skew the same PIT
            # check again. Keep ordinary timing for diskless assertion suites.
            retry = args
            if "-drive" in args and "-icount" not in args:
                retry = [*args, "-icount", "shift=2"]
            result = boot(retry)
    return result


def template():
    # This helper VM can only see a newly-created file in a private temporary
    # directory. Its formatter and startup code never enter either release.
    path = BUILD / "data-empty.img.gz"
    if path.exists():
        return path
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        tmp = Path(folder)
        root, init = base("x86_64", tmp, seed=True)
        init += """mount -t proc proc /proc
mount -t sysfs sysfs /sys
export E2FSPROGS_FAKE_TIME=1781643700
uuid=0c916fa8-b799-4e2a-8023-db21e7000002
if /sbin/mke2fs -q -t ext4 -b 4096 -U "$uuid" -L AIOSDATA -E hash_seed="$uuid",lazy_itable_init=0,lazy_journal_init=0 /dev/vda; then
    sync
    echo AIOS_TEMPLATE_OK
fi
poweroff -f
"""
        root.add("init", init, 0o100755)
        root.write(tmp / "init.gz")
        with (tmp / "empty.img").open("xb") as file:
            file.truncate(DISK_BYTES)
        log = BUILD / "template.log"
        result = boot_helper("x86_64", [
            (QEMU / "qemu-system-x86_64.exe").resolve(), "-L", (QEMU / "share").resolve(),
            "-nodefaults", "-nic", "none", "-display", "none", "-serial", "stdio",
            "-machine", "q35,accel=tcg", "-cpu", "max", "-m", "512", "-no-reboot",
            "-drive", "if=none,id=empty,format=raw,file=empty.img",
            "-device", "virtio-blk-pci,drive=empty", "-kernel", "Image", "-initrd", "init.gz",
            "-append", "console=ttyS0 rdinit=/init panic=1"], tmp, log, timeout=75)
        raw = (tmp / "empty.img").read_bytes()
        if (result.returncode or b"AIOS_TEMPLATE_OK" not in log.read_bytes() or
                len(raw) != DISK_BYTES or raw[1080:1082] != b"\x53\xef"):
            raise RuntimeError("Empty volume creation failed, see build/cross/template.log")
        (tmp / "seed.gz").write_bytes(gzip.compress(raw, mtime=0))
        (tmp / "seed.gz").replace(path)
    return path


def digest_file(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def assemble(arch, output, orbit=False):
    shutil.copyfile(template(), output / "data-empty.img.gz")
    root, init = base(arch, output, orbit=orbit)
    root.add("init", init + "exec /sbin/init\n", 0o100755)
    root.add("etc/hostname", "aios\n")
    root.add("etc/resolv.conf", "/run/resolv.conf", 0o120777)
    for name in ("inittab", "aios-data", "aios-net", "aios-display", "aios-dhcp"):
        data = (Path("board/virt/overlay/etc") / name).read_bytes().replace(b"\r\n", b"\n")
        if orbit and name == "aios-display":
            data = b"#!/bin/sh\nexec /usr/bin/orbit-launch\n"
        root.add("etc/" + name, data, 0o100644 if name == "inittab" else 0o100755)
    # A host-only GTK module sits beside the kernel, outside both guest volumes.
    import vm
    shutil.copyfile(BUILD / vm.GTK_KEYBOARD, output / vm.GTK_KEYBOARD)
    files = ("Image", "rootfs.cpio.gz", "data-empty.img.gz", "rootfs.list", vm.GTK_KEYBOARD)
    sources = {name: BUILD / arch for name in PROGRAMS}
    if orbit:
        from orbit_compile import PROGRAMS as browser
        from orbit_deps import lock_path
        from orbit_web import verify_web
        binaries = BUILD / arch / "orbit"
        sources = {"aios-shell": BUILD / arch, "aios-files": BUILD / arch, **dict.fromkeys(browser, binaries)}
        for runtime in ("web-runtime", "cards-runtime"):
            data = (binaries / runtime).read_bytes()
            verify_web(arch, data)
            root.add("usr/bin/" + runtime, data, 0o100755)
        root.add("etc/cards-passwd", b"root:x:0:0:root:/:/bin/false\n"
                                     b"cards:x:1004:1000:Cards:/tmp/home:/bin/false\n")
        shutil.copyfile(binaries / "web.img", output / "web.img")
        shutil.copyfile(lock_path(arch), output / "packages.lock")
        files += ("web.img", "packages.lock")
    for name, source in sources.items():
        data = (source / f"{name}.stripped").read_bytes()
        verify_elf(arch, data)
        root.add("usr/bin/" + name, data, 0o100755)
    for name in ("media.bin", "type.bin", "ime.bin", "INPUT-NOTICES.txt"):
        root.add("usr/share/aios/" + name, (BUILD / name).read_bytes())
    import voice
    voice.install(arch, root)
    root.write(output / "rootfs.cpio.gz")
    (output / "rootfs.list").write_text("\n".join(sorted(root.names)) + "\n", newline="\n")
    (output / "SHA256SUMS").write_text("".join(
        f"{digest_file(output / name)}  {name}\n"
        for name in files), newline="\n")


def pack(arch, orbit=False):
    # QEMU on Windows keeps its initramfs mapped. Publish a complete immutable
    # set, then atomically select it for subsequent boots. Never touch state/.
    parent = OUT / ("orbit" if orbit else "images") / arch
    parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=parent) as staging:
        stage = Path(staging)
        output = stage / "image"
        output.mkdir()
        assemble(arch, output, orbit=orbit)
        digest = hashlib.sha256((output / "SHA256SUMS").read_bytes()).hexdigest()
        version = parent / digest
        if version.exists():
            for path in output.iterdir():
                if digest_file(version / path.name) != digest_file(path):
                    raise ValueError(f"Inconsistent cached image: {version}")
        else:
            output.rename(version)
        pointer = stage / "current.txt"
        pointer.write_text(digest + "\n", newline="\n")
        pointer.replace(parent / "current.txt")
    print("PACK", arch, version, flush=True)


if __name__ == "__main__":
    print(template())
