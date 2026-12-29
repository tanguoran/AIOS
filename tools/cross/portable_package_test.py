"""Exercise the Windows entry inside the final ZIP, on a disposable copy.

Keep the boot, disk, hardware and adapter parameters intact. Substitute
headless display and sound, and attach a private stdio serial console to
check startup and request a normal guest shutdown. Never use an installed VM.
"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from orbit_test_vm import Serial, canvas
from portable_test import QEMU, check_cloud, shutdown
import portable_release as dist
import vm


def test(arch):
    package = dist.OUT / f"{dist.BASE}-{dist.ARCHES[arch]}.zip"
    dist.verify_image(package, arch)
    safe = Path("build/logs/preview-zip")
    safe.mkdir(parents=True, exist_ok=True)
    log = (safe / (arch + ".log")).resolve()
    with tempfile.TemporaryDirectory(dir="build", prefix="Preview 1 ") as temp:
        root = Path(temp).resolve()
        with zipfile.ZipFile(package) as z:
            z.extractall(root)
        for line in (root/"SHA256SUMS").read_text(encoding="ascii").splitlines():
            sha, name = line.split("  ",1)
            f = (root/name).resolve(strict=True)
            if not f.is_relative_to(root) or dist.digest(f) != sha:
                raise ValueError("Bad release contents")
        cmd = (root/"Start-AIOS.cmd").read_text(encoding="ascii")
        cmd = cmd.replace("-serial null -display gtk,zoom-to-fit=on", "-serial stdio -display none")
        # Accept the previous release and the current playback-only launcher.
        for backend in ("dsound", vm.WINDOWS_AUDIO, vm.VOICE_AUDIO):
            cmd = cmd.replace(f'"{backend},id=sound"', '"none,id=sound"')
        if cmd.count('-audiodev "none,id=sound"') != 1:
            raise ValueError("Expected one muted test audio device")
        cmd = cmd.replace("pause\n","")
        (root/"test.cmd").write_text(cmd, encoding="ascii")
        env = dict(os.environ, AIOS_QEMU_DIR=str(QEMU.resolve()))
        with log.open("wb") as f, subprocess.Popen(
                [os.environ["ComSpec"], "/d", "/c", "test.cmd"], cwd=root, env=env,
                stdin=subprocess.PIPE, stdout=f, stderr=subprocess.STDOUT, bufsize=0) as proc:
            saved = canvas.SERIAL
            canvas.SERIAL = log
            s = Serial(proc,log)
            try:
                s.wait("AIOS > ",timeout=100)
                s.wait("Welcome to AIOS v0.0.7-preview.1")
                s.wait("AIOS: file volume paired (rw)")
                s.wait("AIOS: portable desktop apps_net=dedicated")
                s.wait("AIOS: eth0 ready")
                s.wait("Protocol ready 1440x900 uid=1000",timeout=120)
                s.wait("CARDS_RUNTIME started",timeout=70)
                s.wait("Orbit WPE started mode=WA",timeout=70)
                s.wait("LINUX ready app=terminal",timeout=70)
                s.command("files status", "Files state=ready")
                check_cloud(s)
                shutdown(s)
            finally:
                canvas.SERIAL = saved
                if proc.poll() is None:
                    # This process tree was created only for this test.
                    subprocess.run(["taskkill.exe","/pid",str(proc.pid),"/t","/f"],capture_output=True)
        print("PASS extracted Start-AIOS.cmd", arch, flush=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("arch",choices=(*dist.ARCHES,"all"))
    args = cli.parse_args()
    for arch in dist.ARCHES if args.arch=="all" else [args.arch]:
        test(arch)
