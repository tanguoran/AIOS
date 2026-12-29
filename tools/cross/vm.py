"""Start a base or Orbit AIOS guest in a native QEMU window."""
import argparse
import configparser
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
ORBIT_MODES = ("C", "A", "B", "W", "WA", "WB")
GTK_KEYBOARD = "aios-gtk-keyboard.dll"
# DirectSoundCapture can abort QEMU before boot on playback-only Windows
# machines, even with in.voices=0. SDL opens only the requested stream.
WINDOWS_AUDIO = "sdl,in.voices=0"
VOICE_AUDIO = "sdl,in.voices=1"
BASE_RESOURCES = (2, 1024)
ORBIT_RESOURCES = (2, 3072)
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


def state_dir():
    return (HERE if STANDALONE else PROJECT / "out/cross") / "state"


def saved_resources(orbit=False):
    """Load this host's per-guest limits for interactive boots only."""
    path = state_dir() / "resources.ini"
    profile = "orbit" if orbit else "base"
    defaults = ORBIT_RESOURCES if orbit else BASE_RESOURCES
    settings = configparser.ConfigParser(interpolation=None)
    try:
        with path.open(encoding="utf-8-sig") as stream:
            settings.read_file(stream)
        if profile not in settings:
            return defaults
        cpus = settings.getint(profile, "cpus")
        memory_mib = settings.getint(profile, "memory_mib")
        if cpus < 1 or memory_mib < 1:
            raise ValueError("Expected positive CPU and memory sizes")
        return cpus, memory_mib
    except FileNotFoundError:
        return defaults
    except (OSError, ValueError, configparser.Error):
        print(f"Invalid {path} [{profile}]. Using {defaults[0]} vCPU / {defaults[1]} MiB.",
              file=sys.stderr)
        return defaults


def resolution_path():
    # One host preference for both architectures. Never store it on a guest disk.
    return state_dir() / "resolution.txt"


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


def folder(arch, orbit=False):
    if STANDALONE:
        return HERE
    parent = PROJECT / "out/cross" / ("orbit" if orbit else "images") / arch
    digest = (parent / "current.txt").read_text().strip()
    if len(digest) != 64 or any(c not in "0123456789abcdef" for c in digest):
        raise ValueError("Invalid current image ID")
    root = parent / digest
    if hashlib.sha256((root / "SHA256SUMS").read_bytes()).hexdigest() != digest:
        raise ValueError("Image manifest mismatch")
    return root


def verify(arch, orbit=False):
    root = folder(arch, orbit)
    sums = {name: sha for sha, name in (s.split() for s in
            (root / "SHA256SUMS").read_text().splitlines())}
    files = ("Image", "rootfs.cpio.gz", "data-empty.img.gz", "rootfs.list")
    if orbit:
        files += ("web.img", "packages.lock")
    for name in files:
        digest = hashlib.sha256()
        with (root / name).open("rb") as f:
            for chunk in iter(lambda: f.read(1024 * 1024), b""):
                digest.update(chunk)
        if digest.hexdigest() != sums.get(name):
            raise ValueError(f"Invalid {name}")
    with (root / "Image").open("rb") as f:
        header = f.read(520)
    if not (header[56:60] == b"ARM\x64" if arch == "aarch64" else header[514:518] == b"HdrS"):
        raise ValueError("Incorrect kernel architecture")
    return root


def guest_environment(args):
    """Limit host IME isolation to the GTK process for this verified generation."""
    if (os.name != "nt" or "-display" not in args or "-kernel" not in args or
            args[args.index("-display")+1].split(",")[0] != "gtk"):
        return None
    root = Path(args[args.index("-kernel")+1]).parent.resolve()
    module = root / GTK_KEYBOARD
    manifest = root / "SHA256SUMS"
    records = manifest.read_text().splitlines() if manifest.is_file() else ()
    if not module.exists():
        if any(line.endswith("  " + GTK_KEYBOARD) for line in records):
            raise ValueError(f"Missing AIOS GTK keyboard module: {module}")
        return None  # Older releases do not include this host adapter.
    # GTK parses a semicolon-separated module list on Windows. Never let
    # a directory name introduce an additional module or a search path.
    if ";" in str(module) or module.is_symlink() or not module.is_file():
        raise ValueError("Invalid AIOS GTK module path")
    digest = hashlib.sha256(module.read_bytes()).hexdigest()
    if f"{digest}  {GTK_KEYBOARD}" not in records:
        raise ValueError("Invalid AIOS GTK keyboard module")
    return dict(os.environ, GTK3_MODULES=str(module))


def provision(arch, disk, orbit=False, *, root=None):
    disk.parent.mkdir(parents=True, exist_ok=True)
    if not os.path.lexists(disk):
        if os.path.lexists(disk.with_suffix(".files")):
            raise ValueError(f"Paired object disk {disk} missing. Restore it before starting this profile.")
        root = root if root is not None else folder(arch, orbit)
        data = gzip.decompress((root / "data-empty.img.gz").read_bytes())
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
            network=False, resolution=DEFAULT_RESOLUTION, guest_cursor=False, deepseek=False,
            orbit=None, scene=False, audio_file=None, root=None, cpus=None, memory_mib=None,
            accelerate=False):
    if orbit is not None and (orbit not in ORBIT_MODES or mode != "canvas02"):
        raise ValueError("Invalid Orbit mode")
    if scene and orbit != "WA":
        raise ValueError("External controls require Orbit WA")
    if deepseek and orbit in ("C", "W"):
        raise ValueError("Manual Orbit sessions do not accept credentials")
    if audio_file and not (test_port and orbit):
        raise ValueError("WAV output is only supported for Orbit tests")
    if deepseek and (mode != "canvas02" or terminal or test_port or debug):
        raise ValueError("DeepSeek requires a dedicated graphical session")
    root = root if root is not None else folder(arch, orbit=bool(orbit))
    exe = f"qemu-system-{arch}"
    local = PROJECT / ".cache/win/qemu"
    args = [local / (exe + ".exe"), "-L", local / "share"] if (
        os.name == "nt" and (local / (exe + ".exe")).is_file()) else [exe]
    arm = arch == "aarch64"
    machine, cpu, console = ("virt", "cortex-a72", "ttyAMA0") if arm else ("q35", "max", "ttyS0")
    # QEMU chooses the accelerator before boot. Never restart a guest or
    # repeat a key handshake if an already-running VM encounters an error.
    accel = "whpx:tcg" if accelerate and os.name == "nt" and not arm and not debug else "tcg"
    if accel == "whpx:tcg":
        # Use the standard x86-64 model without requesting nested AMD SVM.
        cpu = "qemu64,-svm"
    cmdline = f"console={console},115200 rdinit=/init loglevel=6 fbcon=map:9 vt.global_cursor_default=0"
    name = f"AIOS {arch}" + (f" Orbit {orbit}" if orbit else "")
    default_cpus, default_memory = ORBIT_RESOURCES if orbit else BASE_RESOURCES
    if cpus is None:
        cpus = default_cpus
    if memory_mib is None:
        memory_mib = default_memory
    args += ["-name", name, "-nodefaults", "-monitor", "none",
             "-machine", machine + ",accel=" + accel, "-cpu", cpu, "-smp", str(cpus), "-m", str(memory_mib),
             "-kernel", root / "Image", "-initrd", root / "rootfs.cpio.gz",
             "-drive", "if=none,id=objects,format=raw,file=" + str(disk.resolve()).replace(",", ",,"),
             "-device", "virtio-blk-pci,drive=objects", "-device", "virtio-rng-pci"]
    if orbit:
        cmdline += f" aios.orbit={orbit}" + (" aios.scene=1" if scene else "")
        network = network or orbit.startswith("W")
        web = str(root / "web.img").replace(",", ",,")
        args += ["-drive", "if=none,id=web,format=raw,readonly=on,file=" + web,
                 "-device", "virtio-blk-pci,drive=web"]
    # QEMU assigns streams=3 as two outputs and one input. Only the
    # trusted AIOS UI gets the capture node. Keep manual Orbit output-only.
    voice = mode == "canvas02" and bool(deepseek or network and orbit not in ("W", "C"))
    if orbit or voice:
        backend = {"win32": VOICE_AUDIO if voice else WINDOWS_AUDIO,
                   "darwin": "coreaudio"}.get(sys.platform, "sdl")
        if audio_file:
            backend = ("wav,out.frequency=48000,out.channels=2,out.format=s16,path=" +
                       str(Path(audio_file).resolve()).replace(",", ",,"))
        elif test_port:
            backend = "none"
        args += ["-audiodev", backend + ",id=sound",
                 "-device", f"virtio-sound-pci,audiodev=sound,streams={3 if voice else 1}"]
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
    if orbit and os.name == "nt":
        # Use QEMU's in-process virtqueue notifications. On Windows TCG,
        # event handles can become invalid during VirtIO device teardown.
        devices = ["blk", "rng", "sound"]
        if network or deepseek:
            devices.append("net")
        if deepseek:
            devices.append("serial")
        for device in devices:
            args += ["-global", f"virtio-{device}-pci.ioeventfd=off"]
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
    parser.add_argument("--tcg", action="store_true",
                        help="Force software emulation for this boot, including Windows x86-64")
    parser.add_argument("--terminal", action="store_true")
    parser.add_argument("--network", action="store_true", help="Opt in to QEMU user-mode NAT")
    image = parser.add_mutually_exclusive_group()
    image.add_argument("--orbit", choices=ORBIT_MODES,
                       help="Orbit C/A/B (isolated sites), W/WA/WB (public HTTPS)")
    image.add_argument("--base", action="store_true",
                       help="Use the original Canvas image and object disk even with --deepseek")
    parser.add_argument("--scene", action="store_true", help="Enable WA external controls")
    parser.add_argument("--deepseek", action="store_true",
                        help="Start Canvas 0.2 with DeepSeek Flash (Windows, one-time enrollment)")
    parser.add_argument("--guest-cursor", action="store_true",
                        help="Draw the pointer inside AIOS instead of using the Windows cursor")
    add_resolution_option(parser)
    args = parser.parse_args(argv)
    arch = args.arch
    orbit = args.orbit
    bundled = STANDALONE and any((HERE / name).is_file() for name in ("packages.lock", "web.img"))
    installed = bundled if STANDALONE else (PROJECT / "out/cross/orbit" / arch / "current.txt").is_file()
    if not orbit and args.deepseek and installed and not args.base:
        orbit = "WA"
    if bundled and not orbit and not args.base:
        orbit = "W"
    if STANDALONE and (arch != default or bool(orbit) != bundled):
        parser.error("This standalone package does not include the selected image")
    if orbit and not installed:
        parser.error(f"Build Orbit first: AIOS.cmd orbit-build {arch}")
    if orbit and args.mode != "canvas02":
        parser.error("--orbit requires Canvas 0.2")
    if args.scene and orbit != "WA":
        parser.error("--scene requires --orbit WA")
    if args.deepseek and orbit in ("C", "W"):
        parser.error("Use --orbit WA or WB with --deepseek")
    if args.mode == "serial" and args.resolution:
        parser.error("--resolution requires a graphical mode")
    if args.deepseek and (os.name != "nt" or args.mode != "canvas02" or args.debug or args.terminal):
        parser.error("--deepseek requires Windows Canvas 0.2 without --terminal or --debug")
    resolution = args.resolution or (DEFAULT_RESOLUTION if args.mode == "serial" else saved_resolution())
    cpus, memory_mib = saved_resources(orbit)
    state = state_dir() if STANDALONE else state_dir() / arch
    # A concurrent build can publish another current.txt during verification.
    # Pin the verified generation for the disk template, kernel and web volume.
    root = verify(arch, orbit=True) if orbit else verify(arch)
    if orbit:
        state = state / "orbit" / (orbit + ("-scene" if args.scene else ""))
    disk = state / "objects.img"
    provision(arch, disk, root=root)
    display = "serial" if args.mode == "serial" else size_text(resolution)
    print(f"AIOS {arch}  |  {cpus} vCPU  |  {memory_mib} MiB  |  {display}  |  {disk}", flush=True)
    if orbit == "W":
        print("Orbit  |  Ctrl+L 输入网址，例如 www.kernel.org，回车打开。F2 收起，F1 恢复。", flush=True)
    elif orbit in ("WA", "WB") and args.deepseek:
        print("Orbit  |  启用云端后按 / 输入 open www.kernel.org in orbit 并回车。", flush=True)
    if args.debug:
        print("Paused before boot. GDB target remote 127.0.0.1:1234", flush=True)
    launch = command(arch, disk, mode=args.mode, debug=args.debug, terminal=args.terminal,
                     network=args.network, resolution=resolution,
                     guest_cursor=args.guest_cursor, deepseek=args.deepseek,
                     orbit=orbit, scene=args.scene, root=root, cpus=cpus, memory_mib=memory_mib,
                     accelerate=not args.tcg)
    import file_disk
    profile = (orbit or "base") + ("-scene" if args.scene else "")
    if profile == "WA" and not STANDALONE:
        import linux_guest
        if linux_guest.reuse(arch, root, launch):
            print("Linux | Ctrl+Alt+T 终端，F7 全部应用。可从我的文件打开 .deb 软件包。", flush=True)
    with file_disk.attached(launch, disk, arch, profile):
        if args.deepseek:
            import deepseek
            return deepseek.start(PROJECT, launch)
        return subprocess.call(launch, env=guest_environment(launch))


if __name__ == "__main__":
    sys.exit(run())
