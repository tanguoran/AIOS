"""Windows entry for the two Linux virtual hardware targets."""
import argparse
import hashlib
from pathlib import Path
import sys
import zipfile

from compile_guest import CACHE, PROGRAMS, compile_guest
import vm


def release(arch):
    # Include only verified system images and the empty template, never a live disk.
    vm.verify(arch)
    directory = Path("out/releases")
    directory.mkdir(parents=True, exist_ok=True)
    dest = directory / f"AIOS-v0.0.6-{arch}-qemu.zip"
    stage = dest.with_suffix(".tmp")
    with zipfile.ZipFile(stage, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=3) as z:
        for name in ("Image", "rootfs.cpio.gz", "rootfs.list", "data-empty.img.gz", "SHA256SUMS"):
            z.write(vm.folder(arch) / name, name)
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
    sha = hashlib.sha256(dest.read_bytes()).hexdigest()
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
    for action in ("build", "test", "release", "check-debug", "debug"):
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
    if args.action in ("build", "release"):
        import assets
        assets.BUILD.mkdir(parents=True, exist_ok=True)
        assets.atlas()
        assets.media()
    for arch in vm.ARCHES if args.arch == "all" else [args.arch]:
        if args.action in ("build", "release"):
            import image
            compile_guest(arch)
            image.pack(arch)
        if args.action in ("test", "release"):
            import smoke
            # Release validation must be independent of the developer's display.
            smoke.test(arch, getattr(args, "resolution", None) or vm.DEFAULT_RESOLUTION)
        if args.action == "release":
            release(arch)
        if args.action in ("debug", "check-debug"):
            import debug_vm
            if args.action == "check-debug":
                debug_vm.debug(arch, check=True)
            else:
                debug_vm.debug(arch, args.program, resolution=args.resolution or vm.saved_resolution())
    return 0


if __name__ == "__main__":
    sys.exit(main())
