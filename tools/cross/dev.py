"""Windows entry for the two Linux virtual hardware targets."""
import argparse
import hashlib
from pathlib import Path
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
    for action in ("build", "test", "release", "check-debug", "debug",
                   "orbit-build", "orbit-test", "orbit-test-web", "orbit-test-media", "orbit-release"):
        sub = commands.add_parser(action)
        arches = vm.ARCHES if action == "debug" else (*vm.ARCHES, "all")
        sub.add_argument("arch", choices=arches, nargs="?", default="x86_64")
        if action in ("test", "debug"):
            vm.add_resolution_option(sub)
        if action == "debug":
            sub.add_argument("program", choices=PROGRAMS, nargs="?", default="aios-core")
    commands.add_parser("run", help="Launch the guest, see AIOS.cmd run -h")
    commands.add_parser("resolution", help="Show or set the default, e.g. AIOS.cmd resolution 1920x1080")
    commands.add_parser("deepseek", help="Manage Windows DeepSeek enrollment (status, set, forget)")
    commands.add_parser("setup", help="Install tools in the project cache")
    args = parser.parse_args()
    targets = vm.ARCHES if args.arch == "all" else [args.arch]
    orbit = args.action.startswith("orbit-")
    action = args.action.removeprefix("orbit-")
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
