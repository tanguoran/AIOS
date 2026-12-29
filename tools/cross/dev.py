"""Windows entry for the two Linux virtual hardware targets."""
import argparse
import hashlib
from pathlib import Path
import subprocess
import sys
import zipfile

from compile_guest import CACHE, PROGRAMS, compile_guest, compile_windows_keyboard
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
        files = ("Image", "rootfs.cpio.gz", "rootfs.list", "data-empty.img.gz", "SHA256SUMS", vm.GTK_KEYBOARD)
        if orbit:
            files += ("web.img", "packages.lock")
        for name in files:
            z.write(root / name, name)
        for launcher in ("vm.py", "deepseek.py", "win_key.py", "file_disk.py"):
            z.write("tools/cross/" + launcher, launcher)
        z.write("tools/cross/packages.json", "packages.json")
        z.write("LICENSE", "LICENSE")
        z.write("build/cross/INPUT-NOTICES.txt", "INPUT-NOTICES.txt")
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
    import file_disk
    files = commands.add_parser("files-init", help="Create a paired sparse file disk for an existing profile")
    files.add_argument("arch", choices=(*vm.ARCHES, "all"))
    files.add_argument("--profile", choices=file_disk.PROFILES, required=True)
    apps = commands.add_parser("test-apps", help="Open files, install .deb and exercise a real Linux terminal")
    apps.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    apps.add_argument("--base", action="store_true", help="File previews and disabled installer on the base system")
    apps.add_argument("--launcher", action="store_true", help="Mock MCP and an offline Wayland browser (NetSurf, or local Chrome with --chrome)")
    apps.add_argument("--online", action="store_true", help="Test public HTTPS on both keyless online profiles")
    apps.add_argument("--web", action="store_true", help="Use real Orbit HTTPS, verify every .deb byte offline, then install")
    apps.add_argument("--chrome", action="store_true", help="Additionally start a locally supplied Chrome package (no login or prompts accepted)")
    downloads = commands.add_parser("test-downloads", help="Check Orbit downloads and save locations on disposable disks")
    downloads.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    downloads.add_argument("--linux", action="store_true", help="Use the Linux compatibility image")
    downloads.add_argument("--web", action="store_true", help="Separately download the pinned SQLite archive over HTTPS in a fresh, keyless WA guest")
    home = commands.add_parser("test-home", help="Verify the Files root, home migration and real Bash on temporary Linux guests")
    home.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    home.add_argument("--profiles", action="store_true", help="Check the keyless WA and Linux Online launch profiles on disposable disks")
    cards = commands.add_parser("test-folders", help="Exercise native folder cards on paired disposable volumes")
    cards.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    profile = cards.add_mutually_exclusive_group()
    profile.add_argument("--orbit", action="store_true", help="Use the offline Orbit A image")
    profile.add_argument("--linux", action="store_true", help="Use the offline Linux compatibility image")
    tests = commands.add_parser("test-files", help="Boot file service tests on new, disposable volumes")
    tests.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    variant = tests.add_mutually_exclusive_group()
    variant.add_argument("--orbit", action="store_true", help="Use Orbit A instead of the base image")
    variant.add_argument("--linux", action="store_true", help="Use the offline Linux compatibility image")
    extra = tests.add_mutually_exclusive_group()
    extra.add_argument("--expiry-only", action="store_const", dest="extra", const=("expiry",),
                       help="Only check real-time expiry and disk reclamation")
    extra.add_argument("--transfer-only", action="store_const", dest="extra", const=("upload", "download"),
                       help="Only check an 8 MiB local file and its surviving copy across reboot")
    projection = commands.add_parser("test-projection", help="Check saved card recovery after injected failures")
    if sys.argv[1] == "test-projection":
        import projection_test
        projection_test.arguments(projection)
        args = parser.parse_args()
        return projection_test.run(args.arch, args.fault)
    for action in ("build", "test", "test-arrange", "test-grid", "test-media", "test-mcp", "test-cards", "test-input", "test-shared", "release", "check-debug", "debug",
                   "orbit-build", "orbit-test", "orbit-test-web", "orbit-test-media", "orbit-release",
                   "linux-build", "linux-test", "linux-test-online", "test-drag", "test-dock",
                   "portable-build", "portable-test", "portable-export"):
        sub = commands.add_parser(action)
        arches = vm.ARCHES if action == "debug" else (*vm.ARCHES, "all")
        sub.add_argument("arch", choices=arches, nargs="?", default="x86_64")
        if action in ("test", "debug"):
            vm.add_resolution_option(sub)
        if action == "test-input":
            sub.add_argument("--linux", action="store_true",
                             help="Also test GTK and WeChat text input on disposable offline Linux volumes")
        if action == "test-drag":
            sub.add_argument("--online", action="store_true",
                             help="Allow WeChat network access on disposable disks, without credentials")
        if action in ("debug", "check-debug"):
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
    folders = commands.add_parser("run-folders", help="Try two folder cards offline on disposable disks")
    folders.add_argument("arch", choices=vm.ARCHES, nargs="?", default="x86_64")
    folders.add_argument("--check", action="store_true", help="Check the sample in QEMU without opening a window")
    demo = commands.add_parser("run-cards", help="Open an offline, disposable ten-card VM")
    demo.add_argument("arch", choices=vm.ARCHES, nargs="?", default="x86_64")
    commands.add_parser("run", help="Launch the guest, see AIOS.cmd run -h")
    commands.add_parser("resolution", help="Show or set the default, e.g. AIOS.cmd resolution 1920x1080")
    commands.add_parser("deepseek", help="Manage Windows DeepSeek enrollment (status, set, forget)")
    commands.add_parser("setup", help="Install tools in the project cache")
    args = parser.parse_args()
    if args.action in ("test-capabilities", "build", "orbit-build", "release", "orbit-release",
                       "test-arrange", "test-grid", "test-media", "test-mcp", "test-services", "test-objects", "linux-build", "portable-build", "portable-test", "portable-export", "test-files", "test-folders", "test-home", "run-folders", "files-init", "test-downloads", "test-apps"):
        check = subprocess.call([sys.executable, "-B", "-X", "utf8", "tools/check-capabilities.py", "--check"])
        if check:
            return check
        if args.action == "test-capabilities":
            return subprocess.call([sys.executable, "-B", "-X", "utf8", "tools/test-capability-guide.py"])
    if args.action == "run-linux":
        return linux_guest.run(args.arch, args.resolution or vm.saved_resolution(), online=args.online,
                               no_deepseek=args.no_deepseek, tcg=args.tcg)
    if args.action == "run-folders":
        import folder_test
        return folder_test.demo(args.arch, verify=args.check)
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
            return subprocess.call(launch, env=vm.guest_environment(launch))
    if args.action in ("test-grid", "test-media", "test-arrange"):
        # Throwaway WA disks and the test-only HTTPS provider.
        suite = {"test-grid":"grid_test", "test-media":"media_test", "test-arrange":"arrange_test"}[args.action]
        return subprocess.call([sys.executable, "-B", "-X", "utf8",
                                "tools/cross/" + suite + ".py", args.arch])
    if args.action in ("test-mcp", "test-objects", "test-services"):
        if args.action == "test-objects":
            cases = [("personal_test.py", []), ("legacy_objects_test.py", [])]
            profile = args.mode
        elif args.action == "test-services":
            cases = [("local_services_test.py", []), ("service_power_test.py", []),
                     ("service_cards_test.py", ["--mode", args.mode, "--reboot"]),
                     ("service_ports_test.py", ["--mode", args.mode, "--reboot"]),
                     ("keypad_test.py", ["--mode", args.mode, "--reboot"]),
                     ("drawing_test.py", ["--mode", args.mode]),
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
    if args.action == "files-init":
        for arch in targets:
            disk = file_disk.state_disk(vm.state_dir(), arch, args.profile)
            if not disk.is_file():
                parser.error(f"Start the selected profile once before initialization. Missing {disk}")
            path, _ = file_disk.create(disk, arch, args.profile)
            print(f"FILES {arch} {args.profile}: {path} ready for next boot")
        return 0
    if args.action == "test-apps":
        import apps_test
        if args.launcher and (args.web or args.online or args.base):
            parser.error("--launcher uses synthetic files, a mock provider and disconnected Linux apps")
        if args.base and (args.web or args.online or args.chrome):
            parser.error("--base checks offline previews without an application runtime")
        for arch in targets:
            if args.launcher:
                apps_test.launcher(arch, chrome=args.chrome)
            elif args.base:
                apps_test.previews(arch)
            elif args.web:
                apps_test.download(arch, wx=args.online, chrome=args.chrome)
            else:
                apps_test.test(arch, args.online, args.chrome)
        return 0
    if args.action == "test-downloads":
        import download_test
        for arch in targets:
            (download_test.public if args.web else download_test.test)(arch,args.linux)
        return 0
    if args.action == "test-home":
        import home_test
        for arch in targets:
            (home_test.profiles if args.profiles else home_test.test)(arch)
        return 0
    if args.action == "test-folders":
        import folder_test
        for arch in targets:
            folder_test.test(arch, args.orbit, args.linux)
        return 0
    if args.action == "test-files":
        import files_test
        subprocess.run([sys.executable, "-B", "-X", "utf8", "tools/cross/test_file_disk.py"], check=True)
        for arch in targets:
            files_test.test(arch, args.orbit, args.linux, args.extra)
        return 0
    if args.action == "test-input":
        import input_test
        for arch in targets:
            input_test.test(arch, linux=args.linux)
        return 0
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
    if args.action == "portable-export":
        import portable_release
        for arch in targets:
            portable_release.local(arch)
        return 0
    if args.action == "portable-test":
        import portable_test
        for arch in targets:
            portable_test.test(arch, apps=True)
        return 0
    portable_build = args.action == "portable-build"
    linux_lab = args.action == "linux-build"
    orbit = args.action.startswith("orbit-") or linux_lab or portable_build
    action = "build" if linux_lab or portable_build else args.action.removeprefix("orbit-")
    if action in ("build", "release"):
        import assets
        assets.BUILD.mkdir(parents=True, exist_ok=True)
        compile_windows_keyboard()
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
            if portable_build:
                import portable
                portable.build(arch)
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
                debug_vm.debug(arch, args.program, check=True)
            else:
                debug_vm.debug(arch, args.program, resolution=args.resolution or vm.saved_resolution())
    return 0


if __name__ == "__main__":
    sys.exit(main())
