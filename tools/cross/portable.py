"""Assemble one self-contained UEFI disk. Never attach a developer state disk."""
import argparse
import bz2
import hashlib
import gzip
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from compile_guest import BUILD, CACHE, ZIG, packages
import file_disk
import image
import linux_disk
import linux_guest
from uefi_disk import MIB, esp, gpt
import vm

OUT = Path("out/portable")
IMG = image.QEMU / "qemu-img.exe"


def x86_vars():
    # The pinned Windows QEMU omits its i386 variable store. This is a
    # pristine template for 4 MiB OVMF. Never export a running VM's NVRAM.
    from orbit_deps import fetch
    name = "edk2-i386-vars.fd.bz2"
    target = CACHE / name
    fetch(target, "83470f393b9a200838b2292a65ca5708a109005d65a6422f3fa23cb21c8179b9",
          "https://raw.githubusercontent.com/qemu/qemu/v10.2.0/pc-bios/" + name)
    data = bz2.decompress(target.read_bytes())
    if len(data) != 540672 or hashlib.sha256(data).hexdigest() != (
            "5d2ac383371b408398accee7ec27c8c09ea5b74a0de0ceea6513388b15be5d1e"):
        raise RuntimeError("Not a blank OVMF variable template")
    return data


def arm_vars():
    # UTM passes a writable second pflash unit even on first boot.
    # Only ship the pristine edk2 template from the pinned QEMU package.
    data = (image.QEMU / "share/edk2-aarch64-vars.fd").read_bytes()
    if len(data) != 64*MIB or hashlib.sha256(data).hexdigest() != (
            "b3b855c5a80310168051164986855692d1bdb06e67619856177965cd87c6774f"):
        raise RuntimeError("Invalid ARM64 UEFI variable template")
    return data


def efi(arch, volume_id, stage):
    console = "ttyS0" if arch == "x86_64" else "ttyAMA0"
    line = (f"console={console},115200 rdinit=/init loglevel=5 fbcon=map:9 vt.global_cursor_default=0 "
            f"aios.orbit=WA aios.net=1 aios.canvas02=1 aios.canvas=protocol aios.apps=desktop "
            f"aios.files={volume_id} video=1440x900-32")
    (stage / "cmdline").write_text(line, encoding="ascii")
    loader = stage / "boot.efi"
    shutil.copyfile("board/virt/boot.zig", stage / "boot.zig")
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    subprocess.run([ZIG, "build-exe", stage / "boot.zig", "-target", arch + "-uefi",
                    "-O", "ReleaseSmall", f"-femit-bin={loader}"], check=True, env=env)
    # Keep Alpine's EFI stub on both targets. In particular the ARM64 zboot
    # wrapper is discarded by the direct-kernel developer launch path.
    apk = next(p for p in packages(arch) if p.name.startswith("linux-virt-"))
    with tarfile.open(apk, ignore_zeros=True) as tar:
        kernel = tar.extractfile("boot/vmlinuz-virt").read()
    boot = stage / "esp.fat"
    esp(boot, arch, loader.read_bytes(), kernel, (BUILD / arch / "portable/initrd.gz").read_bytes())
    return boot


def build(arch):
    root = vm.verify(arch, orbit=True)
    linux_disk.download([arch], portable=True)
    runtime = linux_disk.build_volume(arch, portable=True)
    linux_guest.compile_linux(arch, portable=True)
    OUT.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=OUT) as temp:
        stage = Path(temp)
        objects = stage / "objects.img"
        objects.write_bytes(gzip.decompress((root / "data-empty.img.gz").read_bytes()))
        files, volume_id = file_disk.create(objects, arch, "WA")
        linux_guest.overlay(arch, root, volume_id=volume_id)
        boot = efi(arch, volume_id, stage)
        raw = [boot, objects, root / "web.img", runtime]
        sizes = [p.stat().st_size for p in raw] + [file_disk.GIB << 30]
        first, last = gpt(sizes)
        header, tail = stage / "start", stage / "end"
        header.write_bytes(first)
        tail.write_bytes(last)
        result = stage / "system.qcow2"
        # qemu-img concatenates raw bookends, four raw partition images and
        # a freshly formatted sparse QCOW2 partition without materializing 16 GiB.
        subprocess.run([IMG, "convert", "-O", "qcow2", "-o", "compat=1.1,cluster_size=65536",
                        header, *raw, files, tail, result], check=True)
        subprocess.run([IMG, "check", "-f", "qcow2", result], check=True)
        info = json.loads(subprocess.check_output([IMG, "info", "--output=json", result]))
        if (info["virtual-size"] != sum(sizes) + 2*MIB or info["format"] != "qcow2" or
                info.get("backing-filename") or info.get("encrypted")):
            raise RuntimeError("Unexpected portable disk geometry")
        sha = image.digest_file(result)
        name = f"AIOS-{arch}-{sha[:16]}.qcow2"
        dest = OUT / name
        if dest.exists():
            if image.digest_file(dest) != sha:
                raise RuntimeError("Refusing to replace a disk that has been used")
        else:
            result.replace(dest)
        pointer = stage / "current.txt"
        pointer.write_text(sha + "\n", encoding="ascii")
        pointer.replace(OUT / f"{arch}.sha256")
        print("UEFI", arch, dest, sha, flush=True)
    return dest


def current(arch):
    sha = (OUT / f"{arch}.sha256").read_text(encoding="ascii").strip()
    if len(sha) != 64 or any(c not in "0123456789abcdef" for c in sha):
        raise ValueError("Invalid release digest")
    target = OUT / f"AIOS-{arch}-{sha[:16]}.qcow2"
    if target.is_symlink() or image.digest_file(target) != sha:
        raise RuntimeError("Portable disk changed. Rebuild before packaging.")
    return target


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"))
    options = parser.parse_args()
    for name in vm.ARCHES if options.arch == "all" else [options.arch]:
        build(name)
