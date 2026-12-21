"""Check real Orbit C playback in an isolated Windows QEMU guest.

Run tools/cross/orbit_media_test.py ARCH [--audio] [--webm] with the project Python.
The WAV backend records only the guest's output, never host audio.
"""
import argparse
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile

from compile_guest import CACHE, ZIG, verify_elf
from orbit_test_vm import guest
import vm


# Reuse the Mac fixture, pixel checks and tone detector without invoking Lima.
spec = importlib.util.spec_from_file_location("orbit_media", "tools/test-orbit-media.py")
media = importlib.util.module_from_spec(spec)
spec.loader.exec_module(media)


def fixture(arch, directory, initrd, *, webm=False):
    site = directory / "orbit-site"
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    flags = ["-DORBIT_TEST_WEBM"] if webm else []
    subprocess.run([ZIG, "cc", "-target", f"{arch}-linux-musl", "-std=c11", "-static", *flags,
                    "-Os", "-Wall", "-Wextra", "-Werror", "tools/orbit-media-site.c",
                    "-o", site], check=True, env=env, timeout=120)
    program = site.read_bytes()
    verify_elf(arch, program)
    encoder = CACHE / "ffmpeg-win-x86_64-v7.1.exe"
    media.media.verify(encoder, "2ce797a0f88d7f067180338fb227f7b1928ea727bd9a4d7a1d022f7c52af71a3")
    return media.pack_fixture(directory, program, encoder, initrd, webm=webm)


def test(arch, audio=False, webm=False):
    tag = f"orbit-media-{arch}" + ("-webm" if webm else "")
    logs = Path("build/logs") / (tag + ("-audio" if audio else ""))
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        root = Path(tmp)
        initrd = fixture(arch, root, vm.folder(arch, orbit=True) / "rootfs.cpio.gz", webm=webm)
        wav = root / "guest-output.wav" if audio else None
        with guest(arch, "C", initrd=initrd, audio_file=wav, logs=logs) as (process, monitor, serial):
            media.exercise(process, monitor, serial=serial, timeout_scale=4,
                           codec="VP9" if webm else "H.264")
        if audio:
            # QEMU finalizes the WAV header on exit. Use only this run's file.
            output = logs / wav.name
            wav.replace(output)
            media.verify_audio(output, device="VirtIO Sound", codec="Opus" if webm else "AAC")
    print("PASS", logs, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"))
    parser.add_argument("--audio", action="store_true", help="Check guest PCM output via QEMU WAV")
    parser.add_argument("--webm", action="store_true", help="Use VP9/Opus instead of H.264/AAC")
    options = parser.parse_args()
    for target in vm.ARCHES if options.arch == "all" else [options.arch]:
        test(target, options.audio, options.webm)
