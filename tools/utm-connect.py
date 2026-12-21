"""Connect to the running AIOS Cloud VM through its dedicated second PTTY."""
import argparse
import os
from pathlib import Path
import plistlib
import re
import select
import stat
import subprocess
import termios
import time
import tty
import uuid

from data_disk import verified


BUNDLE = Path("out/AIOS-Cloud.utm")
TITLE = "AIOS Cloud"
LOOKUP = """
on run argv
    if application "UTM" is not running then return ""
    set wantedUUID to item 1 of argv
    set wantedTitle to item 2 of argv
    tell application "UTM"
        set guestVM to virtual machine id wantedUUID
        if (id of guestVM) is not wantedUUID then return ""
        if (name of guestVM) is not wantedTitle then return ""
        if (status of guestVM) is not started then return ""
        set keyPort to second serial port of guestVM
        if (interface of keyPort) is not ptty then return ""
        set vmFile to get file of guestVM
        set devicePath to get address of keyPort
    end tell
    return devicePath & linefeed & (POSIX path of vmFile)
end run
"""


def check_bundle():
    config = BUNDLE / "config.plist"
    data = BUNDLE / "Data"
    if any(path.is_symlink() for path in (BUNDLE, config, data)):
        raise SystemExit("Refusing a linked UTM bundle.")
    vm = plistlib.loads(config.read_bytes())
    info = vm["Information"]
    if info["Name"] != TITLE or vm["Backend"] != "QEMU":
        raise SystemExit("Unexpected VM identity.")
    identifier = uuid.UUID(info["UUID"])
    if not identifier.int or str(identifier).upper() != info["UUID"].upper():
        raise SystemExit("Invalid VM UUID.")
    ports = vm["Serial"]
    first = "Terminal" if TITLE == "AIOS Cloud" else "Ptty"
    if len(ports) != 2 or ports[0]["Mode"] != first or ports[1]["Mode"] != "Ptty":
        raise SystemExit("Expected the configured console and a dedicated second PTTY.")
    for name, kind in (("Image", "LinuxKernel"), ("rootfs.cpio.gz", "LinuxInitrd")):
        path = data / name
        boot = [d.get("ImageName") for d in vm["Drive"] if d["ImageType"] == kind]
        if boot != [name] or path.is_symlink() or path.read_bytes() != verified(name):
            raise SystemExit("Cloud VM boot files do not match the verified build.")
    return str(identifier).upper()


def lookup(identifier):
    result = subprocess.run(["/usr/bin/osascript", "-", identifier, TITLE], input=LOOKUP.encode(),
                            capture_output=True, timeout=12)
    device, sep, location = result.stdout.decode().rstrip("\r\n").partition("\n")
    if (result.returncode or not sep or not re.fullmatch(r"/dev/ttys[0-9]{3,}", device)
            or not BUNDLE.samefile(location)):
        raise SystemExit(f"Start this project's {TITLE} VM and wait for the second PTTY.")
    return device


def exchange(fd, message, expected):
    if not select.select([], [fd], [], 3)[1] or os.write(fd, message) != len(message):
        raise SystemExit("Serial write failed. Check the VM before retrying.")
    deadline = time.monotonic() + 5
    received = b""
    while received != expected:
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            raise SystemExit("Timed out waiting for the Cloud VM.")
        part = os.read(fd, 128)
        received += part
        if not part or not expected.startswith(received):
            raise SystemExit("Unexpected response from the Cloud VM.")


def main():
    global BUNDLE, TITLE
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify handshake without reading a key")
    parser.add_argument("--canvas02", action="store_true", help="target the independent Canvas 0.2 VM")
    args = parser.parse_args()
    check = args.check
    if args.canvas02:
        TITLE, BUNDLE = "AIOS Canvas 0.2", Path("out/AIOS-Canvas02.utm")
    os.chdir(Path(__file__).resolve().parents[1])
    device = lookup(check_bundle())
    before = os.lstat(device)
    if not stat.S_ISCHR(before.st_mode) or before.st_uid != os.getuid():
        raise SystemExit("Refusing an untrusted serial device.")
    fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_NOFOLLOW)
    try:
        opened = os.fstat(fd)
        if (not os.path.samestat(before, opened) or not stat.S_ISCHR(opened.st_mode)
                or opened.st_uid != os.getuid() or not os.isatty(fd)):
            raise SystemExit("Serial device identity changed.")
        saved = termios.tcgetattr(fd)
        try:
            tty.setraw(fd, termios.TCSAFLUSH)
            exchange(fd, b"AIOS-HELLO\n", b"AIOS-READY\n")
            if check:
                print(f"{TITLE} handshake verified. No credentials read.")
                return
            try:
                from credentials import read_key
                key = read_key()
            except (Exception, SystemExit):
                raise SystemExit("Unable to load the runtime credential.") from None
            if not isinstance(key, bytes) or not re.fullmatch(rb"[!-~]{1,256}", key):
                raise SystemExit("Invalid runtime credential.")
            exchange(fd, b"AIOS-KEY " + key + b"\n", b"AIOS-OK\n")
            print(f"{TITLE} inference enabled for this session.")
        finally:
            termios.tcsetattr(fd, termios.TCSANOW, saved)
    finally:
        os.close(fd)


if __name__ == "__main__":
    try:
        main()
    except Exception:
        raise SystemExit("Could not verify or connect to AIOS Cloud.") from None
