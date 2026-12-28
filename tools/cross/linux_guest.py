"""Build and launch independent offline and networked Linux GUI profiles."""
import argparse
from pathlib import Path
import shutil
import subprocess
import tempfile

from compile_guest import BUILD, ZIG, verify_elf
import image
import linux_disk
from orbit_compile import toolchain
from orbit_web import verify_dynamic
import vm
import wechat_profile


def directory(arch):
    return BUILD / arch / "linux"


def bridge_args(arch, *, portable=False):
    usr = linux_disk.sysroot(arch) / "usr"
    target = f"{arch}-linux-gnu"
    inc = usr / "include"
    lib = usr / "lib" / target
    out = BUILD / arch / "portable" if portable else directory(arch)
    args = [ZIG, "cc", "-target", target + ".2.39", "-std=gnu11", "-O2", "-s", "-fPIE", "-pie",
            "-Wall", "-Wextra", "-Werror=implicit-function-declaration", "-DWLR_USE_UNSTABLE",
            "-D_GNU_SOURCE", "-Isrc", "-I", out, "-isystem", inc / "wlroots-0.20",
            "-isystem", inc / "pixman-1", "-isystem", inc / "libdrm",
            "-idirafter", inc, "-idirafter", inc / target, "linuxgui/bridge.c",
            "-Wl,--allow-shlib-undefined", "-L", lib,
            "-lwlroots-0.20", "-lwayland-server", "-lxkbcommon", "-lpixman-1", "-lm"]
    return args


def client_args(arch, name):
    usr = linux_disk.sysroot(arch) / "usr"
    target = f"{arch}-linux-gnu"
    inc = usr / "include"
    lib = usr / "lib" / target
    link = ["-Wl,--allow-shlib-undefined", "-L", lib]
    common = ["-target", target + ".2.39", "-O2", "-s", "-fPIE", "-pie",
              "-Wall", "-Wextra", "-D_GNU_SOURCE", "-Isrc", "-idirafter", inc, "-idirafter", inc / target]
    if name == "aios-apps":
        return [ZIG, "c++", *common, "-std=c++17", "-fno-rtti", "-fno-exceptions",
                "linuxgui/installer.cpp", *link, lib / "libarchive.so.13"]
    headers = ("gtk-3.0", "glib-2.0", "atk-1.0", "pango-1.0", "cairo", "gdk-pixbuf-2.0",
               "harfbuzz", "vte-2.91", "freetype2")
    libs = ("libvte-2.91.so.0", "libgtk-3.so.0", "libgdk-3.so.0", "libgio-2.0.so.0",
            "libgobject-2.0.so.0", "libglib-2.0.so.0", "libpango-1.0.so.0")
    return [ZIG, "cc", *common, "-std=gnu11", "-Werror=implicit-function-declaration",
            *[v for h in headers for v in ("-isystem", inc / h)],
            "-isystem", lib / "glib-2.0/include", "linuxgui/terminal.c", *link,
            *(lib / so for so in libs)]


def compile_linux(arch, *, portable=False):
    env, cxx, _ = toolchain(arch)
    out = BUILD / arch / "portable" if portable else directory(arch)
    args = bridge_args(arch, portable=portable)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        for name, command in (("linux-launch", [*cxx, "-s", "-Wall", "-Wextra", "linuxgui/launch.cpp"]),
                              ("aios-wayland", args), ("aios-terminal", client_args(arch, "aios-terminal")),
                              ("aios-apps", client_args(arch, "aios-apps"))):
            staged = Path(tmp) / name
            subprocess.run([*command, "-o", staged], env=env, check=True)
            if name == "linux-launch":
                verify_elf(arch, staged.read_bytes())
            else:
                require = {"aios-wayland": "libwlroots-0.20.so", "aios-terminal": "libvte-2.91.so",
                           "aios-apps": "libarchive.so"}[name]
                needed = verify_dynamic(arch, staged.read_bytes(), require)
                print(name, arch, *needed, flush=True)
            staged.replace(out / name)


def overlay(arch, root, *, volume_id=None):
    folder = BUILD / arch / "portable" if volume_id else directory(arch)
    extra = image.Archive()
    if volume_id:
        extra.add("etc/aios-portable", volume_id + "\n", 0o100400)
    for name in ("linux-launch", "aios-wayland", "aios-terminal", "aios-apps"):
        extra.add("usr/bin/" + name, (folder / name).read_bytes(), 0o100755)
    init = Path("board/virt/overlay/etc/inittab").read_text(encoding="utf-8")
    stop = "::shutdown:/bin/sh /etc/aios-data stop"
    if init.count(stop) != 1:
        raise RuntimeError("Expected exactly one object shutdown hook")
    extra.add("etc/inittab", init.replace(stop, "::shutdown:/usr/bin/linux-launch --flush\n" + stop))
    extra.add("etc/aios-display", "#!/bin/sh\nexec /usr/bin/linux-launch\n", 0o100755)
    with tempfile.TemporaryDirectory(dir=folder) as tmp:
        addition = Path(tmp) / "additional.gz"
        staged = Path(tmp) / "initrd.gz"
        extra.write(addition)
        with staged.open("wb") as out:
            for part in (root / "rootfs.cpio.gz", addition):
                with part.open("rb") as source:
                    shutil.copyfileobj(source, out)
        staged.replace(folder / "initrd.gz")
    stamp = folder / "initrd.sha256"
    stamp.write_text(f"{root.name} {linux_disk.digest(folder / 'initrd.gz')}\n", encoding="ascii")


def artifacts(arch):
    root = vm.verify(arch, orbit=True)
    folder = directory(arch)
    initrd, volume = folder / "initrd.gz", folder / linux_disk.VOLUME
    if not all(entry.is_file() for entry in (initrd, volume, folder / "initrd.sha256", folder / linux_disk.STAMP)):
        raise RuntimeError(f"Run AIOS.cmd linux-build {arch} first")
    if ((folder / "initrd.sha256").read_text().split() != [root.name, linux_disk.digest(initrd)]
            or (folder / linux_disk.STAMP).read_text().split()[1:2] != [linux_disk.digest(volume)]):
        raise RuntimeError(f"Stale Linux guest. Run AIOS.cmd linux-build {arch}")
    return root, initrd, volume


def attach(args, volume):
    # Accept only the private, offline A profile produced by vm.command.
    # A later launcher change must not silently add a NIC or a key port.
    flags = args[-1].split() if len(args) >= 2 and args[-2] == "-append" else []
    if ([v for k, v in zip(args, args[1:]) if k == "-nic"] != ["none"]
            or any(opt in args for opt in ("-netdev", "-net", "-chardev"))
            or [f for f in flags if f.startswith("aios.orbit=")] != ["aios.orbit=A"]
            or any(f.startswith(("aios.net=", "aios.deepseek=")) for f in flags)):
        raise ValueError("Linux lab requires an isolated A guest")
    path = str(volume.resolve()).replace(",", ",,")
    args[-2:-2] = ["-drive", "if=none,id=linux,format=raw,readonly=on,file=" + path,
                   "-device", "virtio-blk-pci,drive=linux"]
    args[args.index("-name") + 1] = args[args.index("-name") + 1].replace("Orbit A", "Linux apps (offline)")


def attach_online(args, volume, profile):
    flags = args[-1].split() if len(args) >= 2 and args[-2] == "-append" else []
    if ([v for k, v in zip(args, args[1:]) if k == "-netdev"] != ["user,id=nat,ipv6=off"]
            or any(opt in args for opt in ("-nic", "-net"))
            or [f for f in flags if f.startswith("aios.orbit=")] != ["aios.orbit=WA"]
            or [f for f in flags if f.startswith("aios.net=")] != ["aios.net=1"]
            or any(f.startswith("aios.wechat=") for f in flags)):
        raise ValueError("Online Linux apps require a dedicated WA guest")
    if volume.resolve() == profile.resolve():
        raise ValueError("WeChat must have a separate disk")
    readonly = str(volume.resolve()).replace(",", ",,")
    home = str(profile.resolve()).replace(",", ",,")
    args[-2:-2] = [
        "-drive", "if=none,id=linux,format=raw,readonly=on,file=" + readonly,
        "-device", "virtio-blk-pci,drive=linux",
        "-drive", "if=none,id=wechat,format=qcow2,file=" + home,
        "-device", "virtio-blk-pci,drive=wechat",
        "-netdev", "user,id=wxnet,ipv6=off,net=10.73.0.0/24,host=10.73.0.2,dns=10.73.0.3",
        "-device", "virtio-net-pci,netdev=wxnet,mac=52:54:00:77:58:01,romfile="]
    args[-1] += " aios.wechat=online"
    name = args.index("-name") + 1
    args[name] = args[name].replace("Orbit WA", "Linux apps (online)")


def attach_apps(args, desktop=None):
    """One private NIC per active namespace. No sharing with Orbit or WeChat."""
    flags = args[-1].split() if len(args) >= 2 and args[-2] == "-append" else []
    netdevs = [v for k, v in zip(args, args[1:]) if k == "-netdev"]
    expected = ["user,id=nat,ipv6=off"]
    if desktop is None:
        expected += ["user,id=wxnet,ipv6=off,net=10.73.0.0/24,host=10.73.0.2,dns=10.73.0.3"]
    if (netdevs != expected or any(opt in args for opt in ("-nic", "-net"))
            or [f for f in flags if f.startswith("aios.orbit=")] != ["aios.orbit=WA"]
            or [f for f in flags if f.startswith("aios.wechat=")] != ([] if desktop else ["aios.wechat=online"])
            or [f for f in flags if f.startswith("aios.net=")] != ["aios.net=1"]
            or any(f.startswith(("aios.apps=", "aios.files=")) for f in flags)):
        raise ValueError("Application networking requires an unmodified WA or Linux online profile")
    if desktop is not None:
        volume = str(desktop.resolve()).replace(",", ",,")
        args[-2:-2] = ["-drive", "if=none,id=linux,format=raw,readonly=on,file=" + volume,
                       "-device", "virtio-blk-pci,drive=linux"]
    for slot in range(2, 9):
        args[-2:-2] = ["-netdev", f"user,id=client{slot},ipv6=off,net=10.73.0.0/24,host=10.73.0.2,dns=10.73.0.3",
                       "-device", f"virtio-net-pci,netdev=client{slot},mac=52:54:00:77:58:{slot:02x},romfile="]
    args[-1] += " aios.apps=" + ("desktop" if desktop else "online")


def reuse(arch, root, args):
    if not (directory(arch) / linux_disk.STAMP).is_file():
        return False
    try:
        expected, initrd, volume = artifacts(arch)
        if expected != root:
            raise RuntimeError("Orbit revision changed during startup")
    except (OSError, ValueError, RuntimeError) as exc:
        print(f"Linux runtime unavailable ({exc}). Run AIOS.cmd linux-build {arch} to refresh.")
        return False
    attach_apps(args, volume)
    args[args.index("-initrd") + 1] = initrd
    return True


def add_options(parser):
    parser.add_argument("--online", action="store_true",
                        help="Use a separate WA desktop, WeChat network and persistent WeChat home")
    parser.add_argument("--no-deepseek", action="store_true",
                        help="Skip automatic DeepSeek enrollment lookup for this boot")
    parser.add_argument("--tcg", action="store_true", help="Disable Windows hardware acceleration")


def run(arch, size, *, online=False, no_deepseek=False, tcg=False):
    root, initrd, volume = artifacts(arch)
    prefix = "linux-online" if online else "linux"
    disk = vm.state_dir() / f"{prefix}-{arch}.img"
    vm.provision(arch, disk, root=root)
    cpus, memory = vm.saved_resources(orbit=True)
    enabled = False
    if online:
        profile = vm.state_dir() / f"wechat-{arch}.qcow2"
        wechat_profile.provision(profile)
        if not no_deepseek:
            import deepseek
            enabled = deepseek.enrolled(vm.PROJECT)
    args = vm.command(arch, disk, orbit="WA" if online else "A", root=root, resolution=size,
                      cpus=cpus, memory_mib=memory, accelerate=not tcg, deepseek=enabled)
    args[args.index("-initrd") + 1] = initrd
    if online:
        attach_online(args, volume, profile)
        attach_apps(args)
        print(f"Online Orbit, WeChat, Terminal and installed apps. WeChat home: {profile} ({wechat_profile.GIB} GiB sparse).")
        print("DeepSeek: " + ("configured" if enabled else "off for this boot"))
    else:
        attach(args, volume)
        print("Offline Linux. WeChat uses a temporary home. Terminal persists with a paired writable Files volume.")
    machine = args[args.index("-machine")+1]
    print(f"F7 opens the Dock. Ctrl+Alt+T opens Terminal. {cpus} vCPU, {memory} MiB, {vm.size_text(size)}, {machine}", flush=True)
    import file_disk
    # Attach last. The web, Linux app and WeChat volumes keep their device order.
    with file_disk.attached(args, disk, arch, prefix):
        if enabled:
            return deepseek.start(vm.PROJECT, args)
        return subprocess.run(args, env=vm.guest_environment(args)).returncode


def build(arch):
    root = vm.verify(arch, orbit=True)
    linux_disk.download([arch])
    linux_disk.build_volume(arch)
    compile_linux(arch)
    overlay(arch, root)
    print("LINUX lab ready", arch, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["build", "compile", "run"])
    parser.add_argument("arch", choices=vm.ARCHES)
    vm.add_resolution_option(parser)
    add_options(parser)
    options = parser.parse_args()
    if options.action == "run":
        raise SystemExit(run(options.arch, options.resolution or vm.saved_resolution(), online=options.online,
                             no_deepseek=options.no_deepseek, tcg=options.tcg))
    if options.action == "compile":
        compile_linux(options.arch)
        overlay(options.arch, vm.verify(options.arch, orbit=True))
    else:
        build(options.arch)
