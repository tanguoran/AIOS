"""Boot the shipping UEFI disk via firmware and a disposable writable overlay."""
import argparse
from contextlib import contextmanager
from pathlib import Path
import secrets
import socket
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
import portable
import portable_profile
from orbit_test_vm import Serial, canvas, frame
from dock_test import until
from apps_test import Session
import vm

SIZE = (1440,900)
QEMU = portable.image.QEMU


def args(arch, overlay, port, apps=False, accel="tcg", usb=False):
    fw = QEMU / "share" / f"edk2-{arch}-code.fd"
    store = overlay.parent / "vars.fd"
    if (arch=="x86_64" or usb) and not store.exists():
        store.write_bytes(portable.x86_vars() if arch=="x86_64" else portable.arm_vars())
    cmd = [QEMU / f"qemu-system-{arch}.exe", "-L", QEMU / "share",
           "-nodefaults", "-display", "none", "-serial", "stdio", "-monitor", "none", "-no-reboot",
           "-qmp", f"tcp:127.0.0.1:{port},server=off"]
    for pair in portable_profile.qemu(arch, accel, overlay.resolve(), fw, store,
                                      apps=apps, test=True, usb=usb):
        cmd.extend(pair)
    if any(flag in cmd for flag in ("-kernel", "-initrd", "-append", "-chardev")) or sum(str(part).startswith("if=none,id=system,") for part in cmd) != 1:
        raise ValueError("Expected a single boot disk, no host bootstrap")
    return cmd


@contextmanager
def guest(arch, tmp, tag, *, apps=False, accel="tcg", usb=False):
    root = Path("build/logs") / (f"portable-{arch}-{accel.split(':')[0]}-{int(apps)}" + ("-usb" if usb else ""))
    root.mkdir(exist_ok=True, parents=True)
    path = root / f"{tag}.log"
    disk = Path(tmp) / "overlay.qcow2"
    with socket.socket() as listener, path.open("wb") as log:
        listener.bind(("127.0.0.1",0))
        listener.listen(1)
        listener.settimeout(25)
        cmd = args(arch, disk, listener.getsockname()[1], apps, accel, usb)
        with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0) as proc:
            old = canvas.LOGS, canvas.SERIAL
            canvas.LOGS, canvas.SERIAL = root, path
            try:
                conn, _ = listener.accept()
                with conn, conn.makefile("rwb") as pipe:
                    conn.settimeout(20)
                    monitor = canvas.Monitor(pipe, resolution=SIZE)
                    serial = Serial(proc, path)
                    try:
                        serial.wait("AIOS > ",timeout=100)
                        serial.wait("Protocol ready 1440x900 uid=1000",timeout=120)
                        serial.wait("AIOS: file volume paired (rw)")
                        serial.wait("AIOS: portable desktop apps_net=" + ("dedicated" if apps else "offline"))
                        serial.wait("AIOS: eth0 ready")
                        yield serial, monitor
                    except Exception:
                        if proc.poll() is None:
                            monitor.execute("screendump", filename=str((root/f"{tag}-failure.ppm").resolve()))
                        raise
            finally:
                canvas.LOGS, canvas.SERIAL = old
                if proc.poll() is None:
                    proc.kill()


def modal(d):
    # A point in the shaded wallpaper outside the dialog and all controls.
    return max(d.crop(148, 82, 1, 1)[:3]) < 205


def dialog(d, *, main=True):
    if main:
        d.keys("f6", wait=.85)
        d.snap("settings")
    # This test uses the factory desktop containing only the compact Orbit.
    d.click(69, 67.5, .6)
    d.m.move(8, 8)
    until(lambda: modal(d), "Credential sheet did not open", 5)


def form(d, key, password):
    d.key_text(key)
    d.keys("tab")
    d.key_text(password)
    d.keys("tab")
    d.key_text(password)
    d.keys("ret", wait=.55)
    until(lambda: not modal(d), "Save or unlock did not complete", 120)


def check_cloud(s, enabled=False):
    expected = b"cloud=on key=loaded" if enabled else b"cloud=off key=missing"
    status=s.command("ai status", "AIOS > ")
    if expected not in status or b"turns=0" not in status:
        raise RuntimeError("Wrong key state or unsolicited cloud request")
    print("PASS", expected.decode(), "turns=0", flush=True)


def shutdown(s):
    s.command("poweroff", "AIOS: file volume read-only")
    s.wait("AIOS: object volume read-only")
    if s.process.wait(timeout=55):
        raise RuntimeError("UEFI guest did not shut down cleanly")


def test(arch, apps=False, accel="tcg", usb=False):
    source = portable.current(arch)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        overlay = Path(tmp) / "overlay.qcow2"
        subprocess.run([portable.IMG, "create", "-q", "-f", "qcow2", "-F", "qcow2",
                        "-b", source.resolve(), overlay], check=True)
        profile = dict(apps=apps, accel=accel, usb=usb)
        with guest(arch, tmp, "first", **profile) as (s, m):
            s.wait("Welcome to AIOS v0.0.7-preview.1")
            s.wait("CARDS_RUNTIME started", timeout=80)
            s.wait("Orbit WPE started mode=WA", timeout=80)
            s.wait("LINUX ready app=terminal", timeout=60)
            s.command("files status", "Files state=ready")
            check_cloud(s)
            d=Session(m,s,s.path.parent)
            api="sk-"+secrets.token_hex(12)
            password=secrets.token_hex(8)+"!"
            state=s.command("ai orbit status", "AIOS > ")
            if not all(k in state for k in (b"layout=daily", b"window=collapsed", b"actions=0", b"document=0")):
                raise RuntimeError("Expected the empty Orbit address bar")
            d.snap("desktop")
            d.click(115, 3, .45)
            until(lambda: modal(d), "Top bar did not open API key settings", 6)
            d.keys("esc", wait=.4)
            check_cloud(s)
            dialog(d)
            d.snap("new-key")
            d.key_text("sk-fake")
            d.keys("esc")
            check_cloud(s)
            dialog(d,main=False)
            form(d,api,password)
            check_cloud(s,True)
            shutdown(s)
        # A scan of the disposable uncompressed overlay covers file contents
        # as well as the filesystem journal. Never inspect a user's disk.
        data=overlay.read_bytes()
        if b"AIOSK001" not in data or any(x.encode() in data for x in (api,password)):
            raise RuntimeError("Saved credential is missing or unencrypted")
        del data
        with guest(arch, tmp, "reboot", **profile) as (s,m):
            d=Session(m,s,s.path.parent)
            until(lambda: modal(d),"Expected locked reboot")
            d.snap("unlock")
            d.key_text("incorrectpass987")
            d.keys("ret")
            until(lambda: d.crop(50, 55, 55, 6).count(bytes.fromhex("bb263c")) > 8,
                  "Invalid passphrase did not show local failure",120)
            print("PASS invalid passphrase kept the key locked",flush=True)
            d.key_text(password)
            d.keys("ret")
            until(lambda: not modal(d), "Unlock did not complete",120)
            check_cloud(s,True)
            dialog(d)
            d.keys("ret")
            check_cloud(s)
            dialog(d,main=False)
            d.click(58,65.5,.45)
            d.keys("ret")  # never confirm removal from the keyboard
            if not modal(d):
                raise RuntimeError("Removal required an explicit confirmation")
            d.click(98,61,.45)
            until(lambda: not modal(d), "Could not remove synthetic credential")
            check_cloud(s)
            shutdown(s)
        with guest(arch, tmp, "removed", **profile) as (s,m):
            d=Session(m,s,s.path.parent)
            check_cloud(s)
            d.keys("f1",wait=.75)
            state=s.command("ai orbit status", "window=visible")
            if b"actions=0" not in state or b"layout=daily" not in state:
                raise RuntimeError("Orbit controls did not appear cleanly")
            d.snap("orbit")
            d.keys("f2",wait=.75)
            d.keys("ctrl+alt+t")
            d.presented("terminal", timeout=65)
            time.sleep(.9)
            d.key_text("echo ready > welcome.txt")
            d.keys("ret")
            d.snap("terminal")
            d.key_text("exit")
            d.keys("ret")
            s.wait("LINUX exit app=terminal code=0",timeout=50)
            d.keys("f5",wait=.75)
            d.click(51,16,.65)
            d.rows("FDDDD", timeout=18)
            d.snap("files")
            shutdown(s)
        with guest(arch, tmp, "restored", **profile) as (s,m):
            d=Session(m,s,s.path.parent)
            check_cloud(s)
            d.rows("FDDDD", timeout=30)
            d.snap("restored")
            s.command("ai orbit status", "window=collapsed")
            print("PASS restored home folder and terminal-created file after shutdown", flush=True)
            shutdown(s)
        for tag in ("first","reboot","removed","restored"):
            log=(s.path.parent/(tag+".log")).read_bytes()
            if usb and (b"USB Keyboard" not in log or b"USB Tablet (absolute)" not in log):
                raise RuntimeError("USB input drivers missed before privilege drop")
            if any(x.encode() in log for x in (api,password,"welcome.txt")):
                raise RuntimeError("Sensitive contents in guest log")
        if portable.current(arch)!=source:
            raise RuntimeError("The shipping disk changed during verification")
    print("PASS UEFI",arch,flush=True)


if __name__ == "__main__":
    cli = argparse.ArgumentParser()
    cli.add_argument("arch", choices=(*vm.ARCHES, "all"))
    cli.add_argument("--apps", action="store_true")
    cli.add_argument("--accelerate", action="store_true")
    cli.add_argument("--usb", action="store_true", help="Exercise UTM-style USB input and default display EDID")
    opts = cli.parse_args()
    for a in vm.ARCHES if opts.arch=="all" else [opts.arch]:
        test(a, opts.apps, "whpx:tcg" if opts.accelerate and a=="x86_64" else "tcg", opts.usb)
