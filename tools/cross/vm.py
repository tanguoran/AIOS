"""Start AIOS in a native QEMU window, offline unless explicitly requested."""
import argparse
import gzip
import hashlib
import os
from pathlib import Path
import re
import stat
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
STANDALONE = (HERE / "arch.txt").is_file()
PROJECT = HERE if STANDALONE else HERE.parents[1]
ARCHES = ("x86_64", "aarch64")
DEFAULT_RESOLUTION = (1280, 800)
PRESETS = ((1024, 768), (1280, 720), DEFAULT_RESOLUTION, (1366, 768),
           (1440, 900), (1600, 900), (1920, 1080), (1920, 1200),
           (2560, 1440), (2560, 1600), (3440, 1440), (3840, 2160))


def parse_resolution(text):
    match = re.fullmatch(r"([1-9][0-9]{2,3})[ \t]*[xX×][ \t]*([1-9][0-9]{2,3})", text.strip())
    if not match:
        raise ValueError("Expected WIDTHxHEIGHT, e.g. 1920x1080")
    width, height = map(int, match.groups())
    if not (800 <= width <= 3840 and 600 <= height <= 2160):
        raise ValueError("Width must be 800..3840 and height 600..2160")
    return width, height


def size_text(size):
    return f"{size[0]}x{size[1]}"


def resolution_path():
    # One host preference for both architectures. Never store it on a guest disk.
    return (HERE if STANDALONE else PROJECT / "out/cross") / "state/resolution.txt"


def saved_resolution():
    path = resolution_path()
    try:
        return parse_resolution(path.read_text(encoding="utf-8-sig"))
    except FileNotFoundError:
        return DEFAULT_RESOLUTION
    except ValueError as error:
        print(f"Invalid {path}: {error}. Using {size_text(DEFAULT_RESOLUTION)}.", file=sys.stderr)
        return DEFAULT_RESOLUTION


def choose_resolution():
    print(f"\n  AIOS  |  分辨率设置    当前 {size_text(saved_resolution())}\n")
    for number, size in enumerate(PRESETS, 1):
        print(f"  {number:2}.  {size_text(size):<12}", end="\n" if number % 3 == 0 else "")
    print("\n  输入编号或自定义宽x高，如 1920x1080。输入 0 恢复默认，直接回车取消。")
    while True:
        try:
            value = input("  选择 > ").strip()
        except (EOFError, KeyboardInterrupt):
            return None
        if not value:
            return None
        if value == "0":
            return "reset"
        if value in map(str, range(1, len(PRESETS) + 1)):
            return size_text(PRESETS[int(value) - 1])
        try:
            return size_text(parse_resolution(value))
        except ValueError:
            print("  请输入有效尺寸，宽度 800 至 3840，高度 600 至 2160。")


def configure_resolution(argv):
    parser = argparse.ArgumentParser(prog="resolution", description="Set the default for future graphical boots.")
    parser.add_argument("value", nargs="?", metavar="WIDTHxHEIGHT|choose|reset")
    value = parser.parse_args(argv).value
    path = resolution_path()
    if value is None:
        print(f"Resolution: {size_text(saved_resolution())}  |  {path}")
        return 0
    interactive = value == "choose"
    if interactive:
        value = choose_resolution()
        if value is None:
            return 0
    if value == "reset":
        path.unlink(missing_ok=True)
        size = DEFAULT_RESOLUTION
    else:
        try:
            size = parse_resolution(value)
        except ValueError as error:
            parser.error(str(error))
        path.parent.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=path.parent) as temp:
            staged = Path(temp) / "resolution.txt"
            staged.write_text(size_text(size) + "\n", encoding="ascii", newline="\n")
            staged.replace(path)
    if interactive:
        print(f"\n  已保存 {size_text(size)}。下次启动 AIOS 生效，无需重新编译。")
    else:
        print(f"Next graphical boot: {size_text(size)}")
    return 0


def add_resolution_option(parser):
    def parse(text):
        try:
            return parse_resolution(text)
        except ValueError as error:
            raise argparse.ArgumentTypeError(str(error)) from error
    parser.add_argument("--resolution", type=parse, metavar="WIDTHxHEIGHT",
                        help="Override the guest framebuffer size for this launch only")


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
            network=False, resolution=DEFAULT_RESOLUTION, guest_cursor=False, deepseek=False):
    if deepseek and (mode != "canvas02" or terminal or test_port or debug):
        raise ValueError("DeepSeek requires a dedicated graphical session")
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
    if network or deepseek:
        if mode != "canvas02":
            raise ValueError("--network requires Canvas 0.2")
        cmdline += " aios.net=1"
        nat = "user,id=nat,ipv6=off"
        args += ["-netdev", nat, "-device", "virtio-net-pci,netdev=nat,romfile="]
        if deepseek:
            cmdline += " aios.deepseek=1"
            # Private stdin/stdout pipes belong exclusively to the key port.
            args += ["-chardev", "stdio,id=aioskey,mux=off,signal=off",
                     "-device", "virtio-serial-pci,id=keybus",
                     "-device", "virtserialport,bus=keybus.0,nr=1,chardev=aioskey,name=org.aios.deepseek"]
    else:
        args += ["-nic", "none"]
    if mode != "serial":
        width, height = resolution
        if mode == "canvas02":
            cmdline += " aios.canvas02=1"
        cmdline += f" aios.canvas={'1' if mode == '1' else 'protocol'} video={width}x{height}-32"
        args += ["-device", f"virtio-gpu-pci,xres={width},yres={height}",
                 "-device", "virtio-tablet-pci", "-device", "virtio-keyboard-pci"]
    if test_port:
        args += ["-display", "none", "-serial", "stdio", "-qmp", f"tcp:127.0.0.1:{test_port}"]
    elif mode == "serial":
        args += ["-display", "none", "-serial", "mon:stdio"]
    else:
        if os.name == "nt":
            display = "gtk,zoom-to-fit=on"
            # Pair the GTK cursor and the guest flag. The legacy canvas draws
            # its own pointer and the headless tests need a visible guest one.
            if mode in ("canvas02", "protocol") and not guest_cursor:
                display += ",show-cursor=on"
                cmdline += " aios.host_cursor=1"
            args += ["-display", display]
        args += ["-serial", "stdio" if terminal else "vc"]
    if debug:
        cmdline += " nokaslr"
        args += ["-S", "-gdb", "tcp:127.0.0.1:1234"]
    return [*args, "-append", cmdline]


def run(argv=None):
    argv = sys.argv[1:] if argv is None else argv
    if argv[:1] == ["resolution"]:
        return configure_resolution(argv[1:])
    if argv[:1] == ["deepseek"]:
        import deepseek
        return deepseek.settings(PROJECT, argv[1:])
    parser = argparse.ArgumentParser(prog="vm.py" if STANDALONE else "AIOS.cmd run",
                                     epilog="Use the resolution command to save a default.")
    default = (HERE / "arch.txt").read_text().strip() if (HERE / "arch.txt").exists() else ARCHES[0]
    parser.add_argument("arch", choices=ARCHES, default=default, nargs="?")
    parser.add_argument("--mode", choices=["canvas02", "protocol", "1", "serial"], default="canvas02")
    parser.add_argument("--debug", action="store_true")
    parser.add_argument("--terminal", action="store_true")
    parser.add_argument("--network", action="store_true", help="Opt in to QEMU user-mode NAT")
    parser.add_argument("--deepseek", action="store_true",
                        help="Start Canvas 0.2 with DeepSeek Flash (Windows, one-time enrollment)")
    parser.add_argument("--guest-cursor", action="store_true",
                        help="Draw the pointer inside AIOS instead of using the Windows cursor")
    add_resolution_option(parser)
    args = parser.parse_args(argv)
    arch = args.arch
    if args.mode == "serial" and args.resolution:
        parser.error("--resolution requires a graphical mode")
    if args.deepseek and (os.name != "nt" or args.mode != "canvas02" or args.debug or args.terminal):
        parser.error("--deepseek requires Windows Canvas 0.2 without --terminal or --debug")
    resolution = args.resolution or (DEFAULT_RESOLUTION if args.mode == "serial" else saved_resolution())
    verify(arch)
    disk = HERE / "state/objects.img" if STANDALONE else PROJECT / "out/cross/state" / arch / "objects.img"
    provision(arch, disk)
    display = "serial" if args.mode == "serial" else size_text(resolution)
    print(f"AIOS {arch}  |  {display}  |  {disk}", flush=True)
    if args.debug:
        print("Paused before boot. GDB target remote 127.0.0.1:1234", flush=True)
    launch = command(arch, disk, mode=args.mode, debug=args.debug, terminal=args.terminal,
                     network=args.network, resolution=resolution,
                     guest_cursor=args.guest_cursor, deepseek=args.deepseek)
    if args.deepseek:
        import deepseek
        return deepseek.start(PROJECT, launch)
    return subprocess.call(launch)


if __name__ == "__main__":
    sys.exit(run())
