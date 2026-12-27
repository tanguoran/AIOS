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


def bridge_args(arch):
    usr = linux_disk.sysroot(arch) / "usr"
    target = f"{arch}-linux-gnu"
    inc = usr / "include"
    lib = usr / "lib" / target
    out = directory(arch)
    args = [ZIG, "cc", "-target", target + ".2.39", "-std=gnu11", "-O2", "-s", "-fPIE", "-pie",
            "-Wall", "-Wextra", "-Werror=implicit-function-declaration", "-DWLR_USE_UNSTABLE",
            "-D_GNU_SOURCE", "-Isrc", "-I", out, "-isystem", inc / "wlroots-0.20",
            "-isystem", inc / "pixman-1", "-isystem", inc / "libdrm",
            "-idirafter", inc, "-idirafter", inc / target, "linuxgui/bridge.c",
            "-Wl,--allow-shlib-undefined", "-L", lib,
            "-lwlroots-0.20", "-lwayland-server", "-lxkbcommon", "-lpixman-1", "-lm"]
    return args


def compile_linux(arch):
    env, cxx, _ = toolchain(arch)
    out = directory(arch)
    args = bridge_args(arch)
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        for name, command in (("linux-launch", [*cxx, "-s", "-Wall", "-Wextra", "linuxgui/launch.cpp"]),
                              ("aios-wayland", args)):
            staged = Path(tmp) / name
            subprocess.run([*command, "-o", staged], env=env, check=True)
            if name == "linux-launch":
                verify_elf(arch, staged.read_bytes())
            else:
                needed = verify_dynamic(arch, staged.read_bytes(), "libwlroots-0.20.so")
                print("WAYLAND", arch, *needed, flush=True)
            staged.replace(out / name)


def overlay(arch, root):
    folder = directory(arch)
    extra = image.Archive()
    for name in ("linux-launch", "aios-wayland"):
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
    initrd, volume = folder / "initrd.gz", folder / "linux.img"
    if not all(entry.is_file() for entry in (initrd, volume, folder / "initrd.sha256", folder / "linux.sha256")):
        raise RuntimeError(f"Run AIOS.cmd linux-build {arch} first")
    if ((folder / "initrd.sha256").read_text().split() != [root.name, linux_disk.digest(initrd)]
            or (folder / "linux.sha256").read_text().split()[1:2] != [linux_disk.digest(volume)]):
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
        print(f"Online Orbit and WeChat. WeChat home: {profile} ({wechat_profile.GIB} GiB sparse).")
        print("DeepSeek: " + ("configured" if enabled else "off for this boot"))
    else:
        attach(args, volume)
        print("Offline AIOS Linux lab. Application homes are temporary.")
    machine = args[args.index("-machine")+1]
    print(f"F7 opens the Dock. {cpus} vCPU, {memory} MiB, {vm.size_text(size)}, {machine}", flush=True)
    if enabled:
        return deepseek.start(vm.PROJECT, args)
    return subprocess.run(args).returncode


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
