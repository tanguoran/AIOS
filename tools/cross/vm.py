"""Start AIOS in a native QEMU window, offline unless explicitly requested."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
STANDALONE = (HERE / "arch.txt").is_file()
PROJECT = HERE if STANDALONE else HERE.parents[1]
ARCHES = ("x86_64", "aarch64")


def folder(arch):
    if STANDALONE:
        return HERE
    parent = PROJECT / "out/cross/images" / arch
    digest = (parent / "current.txt").read_text().strip()
    if len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
        raise ValueError("Invalid current image ID")
    root = parent / digest
    if hashlib.sha256((root / "SHA256SUMS").read_bytes()).hexdigest() != digest:
        raise ValueError("Image manifest mismatch")
    return root


def verify(arch):
    root = folder(arch)
    sums = {name: sha for sha, name in (s.split() for s in
            (root / "SHA256SUMS").read_text().splitlines())}
    for name in ("Image", "rootfs.cpio.gz", "data-empty.img.gz", "rootfs.list"):
        if hashlib.sha256((root / name).read_bytes()).hexdigest() != sums[name]:
            raise ValueError(f"Invalid {name}")
    with (root / "Image").open("rb") as f:
        header = f.read(520)
    if not (header[56:60] == b"ARM\x64" if arch == "aarch64" else header[514:518] == b"HdrS"):
        raise ValueError("Incorrect kernel architecture")


def provision(arch, disk):
    disk.parent.mkdir(parents=True, exist_ok=True)
    if not os.path.lexists(disk):
        data = gzip.decompress((folder(arch) / "data-empty.img.gz").read_bytes())
        if len(data) != 32*1024*1024 or data[1080:1082] != b"\x53\xef":
            raise ValueError("Invalid ext4 template")
        with tempfile.TemporaryDirectory(dir=disk.parent) as temp:
            seed = Path(temp) / "empty.img"
            seed.write_bytes(data)
            try:
                # Windows rename fails if the destination already exists.
                if os.name == "nt":
                    os.rename(seed, disk)
                else:
                    os.link(seed, disk)
            except FileExistsError:
                pass
    info = disk.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_size != 32*1024*1024:
        raise ValueError(f"Unexpected data disk {disk}, left untouched")


def command(arch, disk, *, mode="canvas02", test_port=None, debug=False, terminal=False,
            network=False):
    root = folder(arch)
    exe = f"qemu-system-{arch}"
    local = PROJECT / ".cache/win/qemu"
    args = [local / (exe + ".exe"), "-L", local / "share"] if (
        os.name == "nt" and (local / (exe + ".exe")).is_file()) else [exe]
    arm = arch == "aarch64"
    machine, cpu, console = ("virt", "cortex-a72", "ttyAMA0") if arm else ("q35", "max", "ttyS0")
    cmdline = f"console={console},115200 rdinit=/init loglevel=6 fbcon=map:9 vt.global_cursor_default=0"
    args += ["-name", f"AIOS {arch}", "-nodefaults", "-monitor", "none",
             "-machine", machine + ",accel=tcg", "-cpu", cpu, "-smp", "2", "-m", "1024",
             "-kernel", root / "Image", "-initrd", root / "rootfs.cpio.gz",
             "-drive", "if=none,id=objects,format=raw,file=" + str(disk.resolve()).replace(",", ",,"),
             "-device", "virtio-blk-pci,drive=objects", "-device", "virtio-rng-pci"]
    if network:
        if mode != "canvas02":
            raise ValueError("--network requires Canvas 0.2")
        cmdline += " aios.net=1"
        nat = "user,id=nat,ipv6=off"
        args += ["-netdev", nat, "-device", "virtio-net-pci,netdev=nat,romfile="]
    else:
        args += ["-nic", "none"]
    if mode != "serial":
        if mode == "canvas02":
            cmdline += " aios.canvas02=1"
        cmdline += f" aios.canvas={'1' if mode == '1' else 'protocol'} video=1280x800-32"
        args += ["-device", "virtio-gpu-pci,xres=1280,yres=800",
                 "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci"]
    if test_port:
        args += ["-display", "none", "-serial", "stdio", "-qmp", f"tcp:127.0.0.1:{test_port}"]
    elif mode == "serial":
        args += ["-display", "none", "-serial", "mon:stdio"]
    else:
        if os.name == "nt":
            args += ["-display", "gtk,zoom-to-fit=on"]
        args += ["-serial", "stdio" if terminal else "vc"]
    if debug:
        cmdline += " nokaslr"
        args += ["-S", "-gdb", "tcp:127.0.0.1:1234"]
    return [*args, "-append", cmdline]


def run(argv=None):
    parser = argparse.ArgumentParser()
    default = (HERE / "arch.txt").read_text().strip() if (HERE / "arch.txt").exists() else ARCHES[0]
    parser.add_argument("arch", choices=ARCHES, default=default, nargs="?")
    parser.add_argument("--mode", choices=["canvas02", "protocol", "1", "serial"], default="canvas02")
    parser.add_argument("--debug", action="store_true")
    parser.add_argument("--terminal", action="store_true")
    parser.add_argument("--network", action="store_true", help="Opt in to QEMU user-mode NAT")
    args = parser.parse_args(argv)
    arch = args.arch
    verify(arch)
    disk = HERE / "state/objects.img" if STANDALONE else PROJECT / "out/cross/state" / arch / "objects.img"
    provision(arch, disk)
    print(f"AIOS {arch}  |  {disk}", flush=True)
    if args.debug:
        print("Paused before boot. GDB target remote 127.0.0.1:1234", flush=True)
    return subprocess.call(command(arch, disk, mode=args.mode, debug=args.debug,
                                   terminal=args.terminal, network=args.network))


if __name__ == "__main__":
    sys.exit(run())
