"""Windows entry for the two Linux virtual hardware targets."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import zipfile

from compile_guest import CACHE, PROGRAMS, compile_guest
import vm


def release(arch, orbit=False):
    # Include only verified system images and the empty template, never a live disk.
    root = vm.verify(arch, orbit=orbit)
    directory = Path("out/releases")
    directory.mkdir(parents=True, exist_ok=True)
    suffix = "-orbit" if orbit else ""
    dest = directory / f"AIOS-v0.0.6-{arch}{suffix}-qemu.zip"
    stage = dest.with_suffix(".tmp")
    with zipfile.ZipFile(stage, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3) as z:
        files = ("Image", "rootfs.cpio.gz", "rootfs.list", "data-empty.img.gz", "SHA256SUMS")
        if orbit:
            files += ("web.img", "packages.lock")
        for name in files:
            z.write(root / name, name)
        for launcher in ("vm.py", "deepseek.py", "win_key.py"):
            z.write("tools/cross/" + launcher, launcher)
        z.write("tools/cross/packages.json", "packages.json")
        z.write("LICENSE", "LICENSE")
        z.write(CACHE / "OFL.txt", "OFL.txt")
        z.write("docs/learning/33-windows-cross.md", "README.md")
        z.writestr("arch.txt", arch + "\n")
    with zipfile.ZipFile(stage) as z:
        if z.testzip() is not None:
            raise ValueError("Invalid release zip")
    stage.replace(dest)
    with dest.open("rb") as stream:
        sha = hashlib.file_digest(stream, "sha256").hexdigest()
    dest.with_suffix(".zip.sha256").write_text(f"{sha}  {dest.name}\n", newline="\n")
    print("RELEASE", dest, sha, flush=True)


def main():
    if sys.argv[1:2] in (["resolution"], ["deepseek"]):
        return vm.run(sys.argv[1:])
    if len(sys.argv) == 1:
        import deepseek
        return vm.run(["--deepseek"] if deepseek.enrolled(vm.PROJECT) else [])
    if sys.argv[1] == "run":
        return vm.run(sys.argv[2:])
    parser = argparse.ArgumentParser(prog="AIOS.cmd", description=__doc__)
    commands = parser.add_subparsers(dest="action", required=True)
    commands.add_parser("test-capabilities", help="Check the registered capability catalog and its documentation")
    projection = commands.add_parser("test-projection", help="Check saved card recovery after injected failures")
    if sys.argv[1] == "test-projection":
        import projection_test
        projection_test.arguments(projection)
        args = parser.parse_args()
        return projection_test.run(args.arch, args.fault)
    for action in ("build", "test", "test-mcp", "test-cards", "test-shared", "release", "check-debug", "debug",
                   "orbit-build", "orbit-test", "orbit-test-web", "orbit-test-media", "orbit-release",
                   "linux-build", "linux-test", "linux-test-online", "test-drag", "test-dock"):
        sub = commands.add_parser(action)
        arches = vm.ARCHES if action == "debug" else (*vm.ARCHES, "all")
        sub.add_argument("arch", choices=arches, nargs="?", default="x86_64")
        if action in ("test", "debug"):
            vm.add_resolution_option(sub)
        if action == "test-drag":
            sub.add_argument("--online", action="store_true",
                             help="Allow WeChat network access on disposable disks, without credentials")
        if action == "debug":
            sub.add_argument("program", choices=PROGRAMS, nargs="?", default="aios-core")
    for action, desc in (("test-objects", "Check Core data, archived cards and restart"),
                         ("test-services", "Check local services, MCP, WebViews and offline restart")):
        objects = commands.add_parser(action, help=desc+" on temporary base and Orbit images")
        objects.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="x86_64")
        objects.add_argument("--mode", choices=("WA", "WB", "all"), default="all",
                             help="Orbit profile for the interactive checks (default: both)")
    linux = commands.add_parser("run-linux", help="Open Linux apps with a separate AIOS state disk (offline by default)")
    linux.add_argument("arch", choices=vm.ARCHES, nargs="?", default="x86_64")
    vm.add_resolution_option(linux)
    if sys.argv[1] == "run-linux":
        import linux_guest
        linux_guest.add_options(linux)
    demo = commands.add_parser("run-cards", help="Open an offline, disposable ten-card VM")
    demo.add_argument("arch", choices=vm.ARCHES, nargs="?", default="x86_64")
    commands.add_parser("run", help="Launch the guest, see AIOS.cmd run -h")
    commands.add_parser("resolution", help="Show or set the default, e.g. AIOS.cmd resolution 1920x1080")
    commands.add_parser("deepseek", help="Manage Windows DeepSeek enrollment (status, set, forget)")
    commands.add_parser("setup", help="Install tools in the project cache")
    args = parser.parse_args()
    if args.action in ("test-capabilities", "build", "orbit-build", "release", "orbit-release",
                       "test-mcp", "test-services", "test-objects", "linux-build"):
        check = subprocess.call([sys.executable, "-B", "-X", "utf8", "tools/check-capabilities.py", "--check"])
        if check:
            return check
        if args.action == "test-capabilities":
            return subprocess.call([sys.executable, "-B", "-X", "utf8", "tools/test-capability-guide.py"])
    if args.action == "run-linux":
        return linux_guest.run(args.arch, args.resolution or vm.saved_resolution(), online=args.online,
                               no_deepseek=args.no_deepseek, tcg=args.tcg)
    if args.action == "run-cards":
        import cards_test
        import tempfile
        with tempfile.TemporaryDirectory(dir="build") as folder:
            tmp = Path(folder)
            root = vm.verify(args.arch, orbit=True)
            initrd = cards_test.build(args.arch, tmp)
            disk = tmp / "objects.img"
            vm.provision(args.arch, disk, root=root)
            launch = vm.command(args.arch, disk, orbit="A", root=root, accelerate=True,
                                resolution=cards_test.RESOLUTION, cpus=6, memory_mib=8192)
            launch[launch.index("-initrd")+1] = initrd
            launch[launch.index("-name")+1] = f"AIOS {args.arch} WebView cards (offline test)"
            print("Offline demo, temporary disk. F1/F2 show/hide Orbit, F3 reopens a closed card.",
                  flush=True)
            return subprocess.call(launch)
    if args.action in ("test-mcp", "test-objects", "test-services"):
        if args.action == "test-objects":
            cases = [("personal_test.py", []), ("legacy_objects_test.py", [])]
            profile = args.mode
        elif args.action == "test-services":
            cases = [("local_services_test.py", []), ("service_power_test.py", []),
                     ("service_cards_test.py", ["--mode", args.mode, "--reboot"]),
                     ("service_ports_test.py", ["--mode", args.mode, "--reboot"]),
                     ("keypad_test.py", ["--mode", args.mode, "--reboot"]),
                     ("settings_test.py", ["--mode", args.mode, "--reboot"])]
        else:
            cases = [("capability_probe.py", []), ("desktop_test.py", [])]
            cases += [(suite, ["--mode", "all"]) for suite in (
                "mcp_test.py", "dismiss_ui_test.py", "web_cards_test.py", "html_cards_test.py")]
            profile = "all"
        if args.action != "test-services":
            cases.append(("system_objects_test.py", ["--mode", profile, "--reboot"]))
        for suite, options in cases:
            result = subprocess.call([sys.executable, "-B", "-X", "utf8",
                                      "tools/cross/" + suite, args.arch, *options])
            if result:
                return result
        return 0
    targets = vm.ARCHES if args.arch == "all" else [args.arch]
    if args.action == "test-drag":
        import drag_test
        for arch in targets:
            drag_test.test(arch, online=args.online)
        return 0
    if args.action == "linux-test-online":
        import linux_online_test
        for arch in targets:
            linux_online_test.test(arch)
        return 0
    if args.action in ("linux-test", "test-dock"):
        import dock_test
        for arch in targets:
            if args.action == "test-dock":
                dock_test.dock(arch)
            else:
                dock_test.linux(arch)
        return 0
    if args.action == "test-shared":
        import guest_checks
        for arch in targets:
            guest_checks.shared(arch)
        return 0
    if args.action == "test-cards":
        import surface_test
        import cards_test
        for arch in targets:
            surface_test.test(arch)
            cards_test.test(arch)
        return 0
    linux_lab = args.action == "linux-build"
    orbit = args.action.startswith("orbit-") or linux_lab
    action = "build" if linux_lab else args.action.removeprefix("orbit-")
    if action in ("build", "release"):
        import assets
        assets.BUILD.mkdir(parents=True, exist_ok=True)
        assets.atlas()
        assets.media()
        if orbit:
            import orbit_deps
            orbit_deps.download(targets)
    for arch in targets:
        if action in ("build", "release"):
            import image
            compile_guest(arch)
            if orbit:
                import orbit_compile, orbit_disk, orbit_root, orbit_web
                orbit_root.sysroot(arch)
                orbit_compile.compile_orbit(arch)
                orbit_web.compile_web(arch)
                orbit_disk.build_volume(arch)
            image.pack(arch, orbit=orbit)
            if linux_lab:
                import linux_guest
                linux_guest.build(arch)
        if action in ("test", "release"):
            if orbit:
                import orbit_test
                orbit_test.test(arch)
            else:
                import smoke
                # Release validation must be independent of the developer's display.
                smoke.test(arch, getattr(args, "resolution", None) or vm.DEFAULT_RESOLUTION)
        if orbit and action in ("test-media", "release"):
            import orbit_media_test
            orbit_media_test.test(arch, audio=True)
        if action == "test-web":
            import orbit_public_test
            for mode in ("W", "WA", "WB"):
                orbit_public_test.test(arch, mode)
        if action == "release":
            release(arch, orbit=orbit)
        if args.action in ("debug", "check-debug"):
            import debug_vm
            if args.action == "check-debug":
                debug_vm.debug(arch, check=True)
            else:
                debug_vm.debug(arch, args.program, resolution=args.resolution or vm.saved_resolution())
    return 0


if __name__ == "__main__":
    sys.exit(main())
