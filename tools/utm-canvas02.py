"""Manage the independent Canvas 0.2 VM and its first UTM serial port."""
import argparse
from contextlib import contextmanager
import importlib.util
import json
import os
from pathlib import Path
import plistlib
import re
import select
import stat
import subprocess
import tempfile
import termios
import time
import tty
import uuid

from data_disk import check_disk, provision, verified


spec = importlib.util.spec_from_file_location("package_utm", Path(__file__).with_name("package-utm.py"))
utm = importlib.util.module_from_spec(spec)
spec.loader.exec_module(utm)
TITLE = "AIOS Canvas 0.2"
BUNDLE = Path("out/AIOS-Canvas02.utm")
CONFIG = BUNDLE / "config.plist"
DATA = BUNDLE / "Data"
PROMPT = b"AIOS > "
MAX_TOOL_ARGUMENTS = 32 * 1024  # UTF-8 bytes, as in src/ai_limits.hpp.
LOOKUP = """
on run argv
    set wantedUUID to item 1 of argv
    set wantedName to item 2 of argv
    set updating to (item 3 of argv is "update")
    if application "UTM" is not running then
        if updating then return "inactive"
        return ""
    end if
    tell application "UTM"
        set guestVM to virtual machine id wantedUUID
        if (id of guestVM) is not wantedUUID then return ""
        if (name of guestVM) is not wantedName then return ""
        set vmFile to get file of guestVM
        if updating then
            if (status of guestVM) is not stopped then return ""
            set locationString to "inactive"
        else
            if (status of guestVM) is not started then return ""
            set consolePort to first serial port of guestVM
            if (interface of consolePort) is not ptty then return ""
            set locationString to get address of consolePort
        end if
    end tell
    return locationString & linefeed & (POSIX path of vmFile)
end run
"""


def checked_bundle(check_boot):
    disk = DATA / "objects.img"
    if any(path.is_symlink() for path in (BUNDLE.parent, BUNDLE, CONFIG, DATA, disk)):
        raise SystemExit("Refusing a linked Canvas 0.2 bundle.")
    vm = plistlib.loads(CONFIG.read_bytes())
    info = vm["Information"]
    identifier = uuid.UUID(info["UUID"])
    if (info["Name"] != TITLE or not identifier.int or str(identifier).upper() != info["UUID"].upper()
            or vm["Backend"] != "QEMU" or vm["System"]["Architecture"] != "aarch64"):
        raise SystemExit("Unexpected Canvas 0.2 VM identity.")
    if [port["Mode"] for port in vm["Serial"]] != ["Ptty", "Ptty"]:
        raise SystemExit("Expected two dedicated serial ports.")
    expected = {**utm.drives, "objects.img": "Disk"}
    if (len(vm["Drive"]) != len(expected) or
            {d.get("ImageName"): d["ImageType"] for d in vm["Drive"]} != expected):
        raise SystemExit("Unexpected VM drive configuration.")
    check_disk(disk)
    if disk.stat().st_nlink != 1:
        raise SystemExit("Refusing a shared object disk.")
    for name in utm.drives:
        path = DATA / name
        if path.is_symlink() or not path.is_file() or (check_boot and path.read_bytes() != verified(name)):
            raise SystemExit("Boot files missing, linked or inconsistent with the verified build.")
    return str(identifier).upper()


def lookup(identifier, update=False):
    result = subprocess.run(["/usr/bin/osascript", "-", identifier, TITLE, "update" if update else "console"],
                            input=LOOKUP.encode(), capture_output=True, timeout=12)
    value, sep, path = result.stdout.decode().rstrip("\r\n").partition("\n")
    if not result.returncode and update and value == "inactive" and (not sep or BUNDLE.samefile(path)):
        return
    if (not result.returncode and not update and sep and re.fullmatch(r"/dev/ttys[0-9]{3,}", value)
            and BUNDLE.samefile(path)):
        return value
    if update:
        raise SystemExit("Could not verify that this project's Canvas 0.2 VM is stopped. Boot files untouched.")
    raise SystemExit("Start this project's AIOS Canvas 0.2 VM and wait for its serial console.")


def package():
    if BUNDLE.parent.is_symlink() or BUNDLE.is_symlink():
        raise SystemExit("Refusing a linked UTM destination.")
    contents = {name: verified(name) for name in utm.drives}
    with tempfile.TemporaryDirectory(dir=BUNDLE.parent) as tmp:
        staged = Path(tmp) / BUNDLE.name
        data = staged / "Data"
        data.mkdir(parents=True)
        for name, content in contents.items():
            (data / name).write_bytes(content)
        if BUNDLE.exists():
            # Keep the original configuration, identity, private disk and any user settings.
            identifier = checked_bundle(check_boot=False)
            changed = [name for name, content in contents.items() if (DATA / name).read_bytes() != content]
            if changed:
                lookup(identifier, update=True)
                for name in changed:
                    os.replace(data / name, DATA / name)
        else:
            vm = utm.configuration(TITLE, True)
            vm["Serial"][0] = {"Mode": "Ptty", "Target": "Auto"}
            provision(data / "objects.img")
            (staged / "config.plist").write_bytes(plistlib.dumps(vm))
            staged.rename(BUNDLE)
    print(BUNDLE.resolve())


@contextmanager
def console():
    device = lookup(checked_bundle(check_boot=True))
    before = os.lstat(device)
    if not stat.S_ISCHR(before.st_mode) or before.st_uid != os.getuid():
        raise SystemExit("Refusing an untrusted console.")
    fd = os.open(device, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK | os.O_NOFOLLOW)
    try:
        if not os.path.samestat(before, os.fstat(fd)) or not os.isatty(fd):
            raise SystemExit("Console identity changed.")
        saved = termios.tcgetattr(fd)
        try:
            tty.setraw(fd, termios.TCSAFLUSH)
            yield fd
        finally:
            termios.tcsetattr(fd, termios.TCSANOW, saved)
    finally:
        os.close(fd)


def exchange(fd, command, expected=b"CP {"):
    # Commands contain only fixed words, lengths and hex. Never log serial traffic
    # or repeat an apply whose outcome is unknown.
    message = ("ai canvas " + command + "\n").encode("ascii")
    if not select.select([], [fd], [], 3)[1] or os.write(fd, message) != len(message):
        raise SystemExit("Incomplete command write. Check the guest before retrying.")
    deadline = time.monotonic() + 8
    received = bytearray()
    while len(received) < 65536:
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            break
        chunk = os.read(fd, 4096)
        if not chunk:
            break
        received.extend(chunk)
        begin = received.find(expected)
        if begin >= 0 and received.find(PROMPT, begin) >= 0:
            return bytes(received[begin:]).splitlines()[0]
    raise SystemExit("Missing Canvas reply or shell prompt. Use inspect to check the current scene.")


def unique_fields(pairs):
    value = dict(pairs)
    if len(value) != len(pairs):
        raise SystemExit("Duplicate JSON field.")
    return value


def encode_arguments(arguments):
    # The relay hex-encodes bytes after serialization, so Unicode does not
    # need ASCII escapes. Measure the JSON as the guest will receive it.
    payload = json.dumps(arguments, ensure_ascii=False, allow_nan=False, separators=(",", ":")).encode("utf-8")
    if len(payload) > MAX_TOOL_ARGUMENTS:
        raise SystemExit(f"Encoded Canvas request exceeds {MAX_TOOL_ARGUMENTS} bytes.")
    return payload


def encode(path):
    if path.is_symlink() or not path.is_file() or path.stat().st_size > 65536:
        raise SystemExit("Expected a regular JSON file up to 64 KiB.")
    plan = json.loads(path.read_text(encoding="utf-8"), object_pairs_hook=unique_fields)
    if not isinstance(plan, dict) or "ops" not in plan or "catalog_rev" not in plan or "preset" in plan:
        raise SystemExit("Expected a 0.2 canvas_apply request without a legacy preset.")
    return encode_arguments(plan)


def submit(fd, payload):
    if payload is not None:
        exchange(fd, "begin " + str(len(payload)), b"CP ready")
        for i in range(0, len(payload), 96):
            exchange(fd, "chunk " + payload[i:i+96].hex(), b"CP chunk")
    raw = exchange(fd, "apply" if payload is not None else "inspect")
    reply = json.loads(raw[3:])
    print(json.dumps(reply, ensure_ascii=True, separators=(",", ":")))
    if reply.get("status") not in ("ok", "committed", "unchanged"):
        raise SystemExit(1)


SHELL_COMMANDS = {"status": "ai status", "forget": "ai forget", "off": "ai off",
                  "context": "ai context explain", "share-once": "ai context share once",
                  "share-task": "ai context share session", "revoke": "ai context revoke",
                  "unselect": "ai context select 0", "resume-task": "ai context resume",
                  "context-default": "ai context default", "roots": "ai layout list",
                  "layout-preview": "ai layout preview", "layout-accept": "ai layout accept",
                  "layout-decline": "ai layout reject", "layout-undo": "ai layout undo",
                  "visuals-on": "ai visuals on"}


RECOVERY_PREFIX = "ai verify-recovery "


def question_line(text, *, verify_recovery=False):
    # The shell checks the payload after 'ask ' or 'ai ' against maxQuestion.
    prefix = RECOVERY_PREFIX if verify_recovery else "ask "
    limit = 256 - (len(RECOVERY_PREFIX) - len("ai ")) if verify_recovery else 256
    if not text.strip() or not text.isprintable() or len(text.encode("utf-8")) > limit:
        raise SystemExit(f"Expected a single printable question of 1..{limit} UTF-8 bytes.")
    return prefix + text


def timeout_line(milliseconds):
    if not 500 <= milliseconds <= 120000:
        raise SystemExit("Use 500..120000 ms.")
    return "ai timeout " + str(milliseconds)


def shell_reply(fd, line):
    # Relay a single line as typed. Only the guest talks to the inference service.
    # Do not replay on error, even when the final answer did not arrive.
    message = (line + "\n").encode("utf-8")
    if not select.select([], [fd], [], 3)[1] or os.write(fd, message) != len(message):
        raise SystemExit("Incomplete serial write. Check the VM before retrying.")
    deadline = time.monotonic() + (135 if line.startswith(("ask ", RECOVERY_PREFIX)) else 8)
    received = bytearray()
    while len(received) < 65536:
        left = deadline - time.monotonic()
        if left <= 0 or not select.select([fd], [], [], left)[0]:
            break
        chunk = os.read(fd, 4096)
        if not chunk:
            break
        received.extend(chunk)
        if received.endswith(b"\n" + PROMPT):
            return bytes(received[:-len(PROMPT)])
    raise SystemExit("No final shell prompt. Inspect the VM before another request.")


def shell_line(fd, line):
    for part in shell_reply(fd, line).decode("utf-8", errors="replace").splitlines():
        if part != line:
            print("".join(c for c in part if c.isprintable()))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("package", help="create a separate VM or update its stopped boot files")
    commands.add_parser("poweroff", help="request a normal shutdown of the verified Canvas 0.2 guest")
    commands.add_parser("inspect", help="read the guest's public scene snapshot")
    commands.add_parser("ask", help="relay one natural-language question to the guest (may incur API fees)").add_argument("text")
    commands.add_parser("verify-recovery", help="test one post-commit failure with a real question (may incur API fees)").add_argument("text")
    commands.add_parser("timeout", help="set the guest's per-request timeout in ms").add_argument("ms", type=int)
    commands.add_parser("select", help="select a local AI root for the next question").add_argument("root", type=int)
    for command, line in SHELL_COMMANDS.items():
        commands.add_parser(command, help="run " + line + " in the guest")
    commands.add_parser("send", help="submit one 0.2 canvas_apply JSON file").add_argument("file", type=Path)
    args = parser.parse_args()
    payload = encode(args.file) if args.command == "send" else None
    os.chdir(Path(__file__).resolve().parents[1])
    if args.command == "package":
        package()
    elif args.command == "poweroff":
        with console() as fd:
            message = b"poweroff\n"
            if not select.select([], [fd], [], 3)[1] or os.write(fd, message) != len(message):
                raise SystemExit("Incomplete shutdown request. Check the guest before retrying.")
            deadline = time.monotonic() + 6
            reply = bytearray()
            while time.monotonic() < deadline and len(reply) < 4096:
                if not select.select([fd], [], [], 0.25)[0]:
                    continue
                chunk = os.read(fd, 1024)
                if not chunk:
                    break
                reply.extend(chunk)
                if b"Powering off..." in reply:
                    print("Shutdown accepted. Verify stopped state in UTM before updating.")
                    return
            raise SystemExit("Shutdown unconfirmed. Verify the guest in UTM.")
    elif args.command in ("ask", "verify-recovery", "timeout", "select") or args.command in SHELL_COMMANDS:
        if args.command in ("ask", "verify-recovery"):
            line = question_line(args.text, verify_recovery=args.command == "verify-recovery")
        elif args.command == "timeout":
            line = timeout_line(args.ms)
        elif args.command == "select":
            if not 1 <= args.root < (1 << 53):
                raise SystemExit("Expected a valid root number.")
            line = "ai context select " + str(args.root)
        else:
            line = SHELL_COMMANDS[args.command]
        with console() as fd:
            shell_line(fd, line)
    else:
        with console() as fd:
            submit(fd, payload)


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, TypeError, KeyError, RecursionError, subprocess.TimeoutExpired, termios.error):
        raise SystemExit("Canvas 0.2 package, command or response verification failed.") from None
