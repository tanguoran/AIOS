"""Manage isolated Orbit guests. W is manual. WA and WB have a separate key port."""
import argparse
from contextlib import contextmanager
import ctypes
import hashlib
import importlib.util
import os
from pathlib import Path
import plistlib
import re
import select
import shutil
import stat
import subprocess
import sys
import tempfile
import termios
import time
import tty
import uuid

from data_disk import check_disk, provision


def module(name):
    spec = importlib.util.spec_from_file_location(name.replace("-", "_"), Path(__file__).with_name(name+".py"))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


canvas = module("utm-canvas02")
auth = module("utm-connect")
utm = canvas.utm
BUILD = Path("out/orbit")
BOOT = ("Image", "rootfs.cpio.gz", "web.img")
WEB_SIZE = 896 * 1024 * 1024
MODES = ("A", "B", "C", "W", "WA", "WB")
WEB_LABELS = {"W": "Web", "WA": "Web A", "WB": "Web B"}


def digest(path):
    if path.is_symlink() or not path.is_file():
        raise SystemExit(f"Missing or linked image: {path.name}")
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024*1024), b""):
            result.update(block)
    return result.hexdigest()


def manifest():
    sums = BUILD / "SHA256SUMS"
    if BUILD.parent.is_symlink() or BUILD.is_symlink() or sums.is_symlink() or not sums.is_file():
        raise SystemExit("Expected a local Orbit build manifest.")
    expected = {}
    for line in sums.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"([a-f0-9]{64}) [ *](?:\./)?(.+)", line)
        if not match or match[2] not in BOOT:
            continue
        if match[2] in expected:
            raise SystemExit("Duplicate Orbit boot image in manifest.")
        expected[match[2]] = match[1]
    if set(expected) != set(BOOT):
        raise SystemExit("Incomplete Orbit boot manifest.")
    return expected


def copy_verified(name, target, expected):
    source = BUILD / name
    if source.is_symlink() or not source.is_file():
        raise SystemExit(f"Missing or linked build file: {name}")
    if name == "web.img" and source.stat().st_size != WEB_SIZE:
        raise SystemExit("Unexpected web volume size.")
    # Clone independent APFS extents where possible. Never hard-link VM images.
    cloned = False
    if sys.platform == "darwin":
        clone = ctypes.CDLL(None).clonefile
        clone.argtypes = (ctypes.c_char_p, ctypes.c_char_p, ctypes.c_uint32)
        clone.restype = ctypes.c_int
        cloned = clone(os.fsencode(source), os.fsencode(target), 0) == 0
    if not cloned:
        shutil.copyfile(source, target)
    if digest(target) != expected:
        raise SystemExit(f"Orbit build checksum mismatch: {name}")


class Guest:
    def __init__(self, mode, *, preview=False, scene=False, media=False):
        if mode not in MODES:
            raise ValueError("Unknown Orbit mode.")
        self.mode = mode
        if preview and mode != "W":
            raise ValueError("The Canvas preview uses only the manual W profile.")
        if scene and mode != "WA":
            raise ValueError("The Canvas scene uses only the WA profile.")
        label = "Canvas Preview" if preview else WEB_LABELS.get(mode, mode)
        if scene:
            label = "Canvas A"
        if media:
            if preview or (mode != "W" and not scene):
                raise ValueError("Playback profiles use W or WA with --scene.")
            label = "Media A" if scene else "Media"
        self.daily = media and scene
        self.title = "AIOS" if self.daily else f"AIOS Orbit {label}"
        self.path = Path(f"out/AIOS-Orbit{label.replace(' ', '')}.utm")
        self.ports = 1 if mode == "W" else 2
        self.data = self.path / "Data"
        self.config = self.path / "config.plist"
        extra = " aios.scene=1" if scene else ""
        self.args = [f'-append "{utm.args} aios.net=1 aios.orbit={mode}{extra}"']
        self.output_only = self.args + ["-audiodev coreaudio,id=orbitout", "-device intel-hda",
                                       "-device hda-output,audiodev=orbitout"]
        if media and not self.daily:
            self.args = self.output_only

    def lookup(self, identifier, *, key=False, update=False):
        if key and self.mode == "W":
            raise SystemExit("AIOS Orbit Web has no credential port.")
        # The existing AppleScript helpers use module-level guest identity.
        relay = auth if key else canvas
        relay.BUNDLE, relay.TITLE = self.path, self.title
        try:
            return auth.lookup(identifier) if key else canvas.lookup(identifier, update)
        except SystemExit:
            if update:
                raise SystemExit(f"Could not verify a stopped {self.title}. Boot files untouched.") from None
            raise SystemExit(f"Unable to verify the running {self.title} and its serial port. "
                             "Check its status and package path in UTM.") from None

    def template(self):
        vm = utm.configuration(self.title, True)
        vm["System"].update(CPUCount=2, MemorySize=2048)
        vm["QEMU"].update(Hypervisor=True, AdditionalArguments=self.args)
        if self.daily:
            # UTM selects hda-duplex with its normal SPICE backend.
            vm["Sound"] = [{"Hardware": "intel-hda"}]
        vm["Serial"] = [{"Mode": "Ptty", "Target": "Auto"} for _ in range(self.ports)]
        vm["Drive"].append({"ImageName": "web.img", "ImageType": "Disk",
                            "Identifier": utm.identifier(), "Interface": "VirtIO",
                            "InterfaceVersion": 1, "ReadOnly": True})
        return vm

    def checked(self, boot=True):
        disk = self.data / "objects.img"
        if any(p.is_symlink() for p in (self.path.parent, self.path, self.config, self.data, disk)):
            raise SystemExit("Refusing linked Orbit configuration, directory or disk.")
        if not self.config.is_file() or self.config.stat().st_nlink != 1:
            raise SystemExit("Expected a private Orbit configuration file.")
        vm = plistlib.loads(self.config.read_bytes())
        info = vm["Information"]
        # Older installations already own the same bundle and object disk.
        # Changing the launcher must not create a second VM or rename a live one.
        if self.daily and info["Name"] in ("AIOS", "AIOS Orbit Media A"):
            self.title = info["Name"]
        identifier = uuid.UUID(info["UUID"])
        args = vm["QEMU"]["AdditionalArguments"]
        audio = vm.get("Sound", [])
        sound_ok = args == self.args and audio == ([{"Hardware":"intel-hda"}] if self.daily else [])
        # An existing output-only UTM bundle retains its exact configuration.
        if self.daily and args == self.output_only and not audio:
            sound_ok = True
        if (not identifier.int or str(identifier).upper() != info["UUID"].upper() or
                info["Name"] != self.title or vm["Backend"] != "QEMU" or
                vm["System"]["Architecture"] != "aarch64" or
                not sound_ok or
                [p["Mode"] for p in vm["Serial"]] != ["Ptty"] * self.ports):
            raise SystemExit("Unexpected Orbit identity, boot arguments or serial configuration.")
        if self.mode in WEB_LABELS:
            networks = vm["Network"]
            if (len(networks) != 1 or networks[0]["Mode"] != "Shared" or
                    networks[0]["IsolateFromHost"] is not True or networks[0].get("PortForward") or
                    vm["Sharing"]["DirectoryShareMode"] != "None" or vm["Sharing"]["ClipboardSharing"]):
                raise SystemExit("Orbit Web requires isolated shared networking and no host sharing.")
        def layout(drives):
            return [(d.get("ImageName"), d["ImageType"], d.get("Interface"), d.get("ReadOnly", False))
                    for d in drives]
        if layout(vm["Drive"]) != layout(self.template()["Drive"]):
            raise SystemExit("Unexpected drive order or access. Expected private objects and read-only web.")
        check_disk(disk)
        if disk.stat().st_nlink != 1:
            raise SystemExit("Shared object disk rejected.")
        with disk.open("rb") as objects:
            objects.seek(1080)
            if objects.read(2) != b"\x53\xef":
                raise SystemExit("Unexpected object volume. No disks will be replaced.")
        expected = manifest() if boot else {}
        for name in BOOT:
            path = self.data / name
            if path.is_symlink() or not path.is_file() or path.stat().st_nlink != 1:
                raise SystemExit(f"Unexpected Orbit image: {name}")
            if boot and digest(path) != expected[name]:
                raise SystemExit("Orbit boot files do not match this build. Stop and package before use.")
        return str(identifier).upper()

    def package(self):
        if self.path.parent.is_symlink() or self.path.is_symlink():
            raise SystemExit("Refusing a linked Orbit destination.")
        expected = manifest()
        with tempfile.TemporaryDirectory(dir=self.path.parent) as tmp:
            staged = Path(tmp) / self.path.name
            data = staged / "Data"
            data.mkdir(parents=True)
            for name in BOOT:
                copy_verified(name, data / name, expected[name])
            if self.path.exists():
                identifier = self.checked(boot=False)
                changed = [name for name in BOOT if digest(self.data / name) != expected[name]]
                if changed:
                    # Require UTM to report the matching UUID, name, package and a stopped VM.
                    self.lookup(identifier, update=True)
                    if identifier != self.checked(boot=False):
                        raise SystemExit("Orbit identity changed during packaging.")
                    for name in changed:
                        os.replace(data / name, self.data / name)
            else:
                provision(data / "objects.img")
                (staged / "config.plist").write_bytes(plistlib.dumps(self.template()))
                staged.rename(self.path)
        print(self.path.resolve())

    @contextmanager
    def port(self, *, key=False, boot=True):
        # Use the same PTTY checks as the other AIOS guests, with this bundle's
        # verified identity. No user command ever reaches a host shell.
        identifier = self.checked(boot=boot)
        device = self.lookup(identifier, key=key)
        before = os.lstat(device)
        if not stat.S_ISCHR(before.st_mode) or before.st_uid != os.getuid():
            raise SystemExit("Untrusted Orbit serial device.")
        fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_NOFOLLOW)
        try:
            if not os.path.samestat(before, os.fstat(fd)) or not os.isatty(fd):
                raise SystemExit("Orbit serial device changed.")
            saved = termios.tcgetattr(fd)
            try:
                tty.setraw(fd, termios.TCSAFLUSH)
                yield fd
            finally:
                termios.tcsetattr(fd, termios.TCSANOW, saved)
        finally:
            os.close(fd)

    def connect(self, check_only):
        if self.mode == "W":
            raise SystemExit("AIOS Orbit Web does not accept inference credentials.")
        with self.port(key=True) as fd:
            auth.exchange(fd, b"AIOS-HELLO\n", b"AIOS-READY\n")
            if check_only:
                print(f"{self.title} handshake verified. No credentials read.")
                return
            try:
                from credentials import read_key
                key = read_key()
            except (Exception, SystemExit):
                raise SystemExit("Unable to load the runtime credential.") from None
            if not isinstance(key, bytes) or not re.fullmatch(rb"[!-~]{1,256}", key):
                raise SystemExit("Invalid runtime credential.")
            auth.exchange(fd, b"AIOS-KEY " + key + b"\n", b"AIOS-OK\n")
            print(f"{self.title} inference enabled for this session.")

    def console(self, command):
        question = command.startswith(("ask ", "ai json ", canvas.RECOVERY_PREFIX))
        limit = canvas.MAX_CONSOLE_LINE if question else 293
        if not command.strip() or not command.isprintable() or len(command.encode("utf-8")) > limit:
            raise SystemExit("Expected one printable AIOS console command.")
        if self.mode == "W" and command.split()[:2] in (["ai", "key"], ["ai", "on"]):
            raise SystemExit("Inference is disabled in AIOS Orbit Web.")
        if self.mode in ("WA", "WB") and command.split()[:2] in (["ai", "key"], ["ai", "on"]):
            raise SystemExit("Use connect on this Orbit profile's dedicated credential port.")
        if command.startswith("ask "):
            canvas.question_line(command[4:])
        # Keep shutdown and revocation available after compiling a newer build.
        with self.port(boot=command not in ("poweroff", "ai off")) as fd:
            if command != "poweroff":
                canvas.shell_line(fd, command)
                return
            if not select.select([], [fd], [], 3)[1] or os.write(fd, b"poweroff\n") != 9:
                raise SystemExit("Shutdown request incomplete. Check the VM before retrying.")
            end = time.monotonic() + 8
            reply = bytearray()
            while time.monotonic() < end and len(reply) < 65536:
                if not select.select([fd], [], [], .25)[0]:
                    continue
                chunk = os.read(fd, 1024)
                if not chunk:
                    break
                reply.extend(chunk)
                if b"Powering off..." in reply:
                    print("Shutdown accepted. Verify stopped state in UTM before updating.")
                    return
            raise SystemExit("Shutdown unconfirmed. Inspect the VM in UTM.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("mode", choices=MODES)
    profile = parser.add_mutually_exclusive_group()
    parser.add_argument("--media", action="store_true", help="Media VM with playback (W) or a voice-capable system sound device (WA --scene).")
    profile.add_argument("--preview", action="store_true",
                         help="Use a separate Canvas preview bundle and object disk (W only).")
    profile.add_argument("--scene", action="store_true",
                         help="Use a separate Canvas A scene bundle and object disk (WA only).")
    command = parser.add_subparsers(dest="command", required=True)
    command.add_parser("package")
    command.add_parser("console").add_argument("line")
    command.add_parser("connect").add_argument("--check", action="store_true")
    args = parser.parse_args()
    os.chdir(Path(__file__).resolve().parents[1])
    if args.preview and args.mode != "W":
        parser.error("--preview is only available for W")
    if args.scene and args.mode != "WA":
        parser.error("--scene is only available for WA")
    if args.media and (args.preview or (args.mode != "W" and not args.scene)):
        parser.error("--media requires W or WA with --scene")
    guest = Guest(args.mode, preview=args.preview, scene=args.scene, media=args.media)
    if args.command == "console":
        guest.console(args.line)
    elif args.command == "connect":
        guest.connect(args.check)
    else:
        guest.package()


if __name__ == "__main__":
    try:
        main()
    except (OSError, KeyError, TypeError, ValueError, subprocess.TimeoutExpired, termios.error):
        raise SystemExit("Orbit package or serial verification failed.") from None
