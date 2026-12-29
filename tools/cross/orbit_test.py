"""Exercise the built-in Orbit controls on disposable Windows QEMU guests."""
import argparse
import gzip
import importlib.util
import json
from pathlib import Path
import shutil
import tempfile
import time
from types import SimpleNamespace

from image import Archive
from orbit_test_vm import frame, guest
from smoke import check_unavailable, inspect_canvas
import vm


# Reuse the original Mac pixel, navigation, and lifecycle checks. Its launch
# function never runs here. The QMP socket and serial console belong to guest().
spec = importlib.util.spec_from_file_location("extra", "tools/test-orbit-extra.py")
extra = importlib.util.module_from_spec(spec)
spec.loader.exec_module(extra)
orbit = extra.orbit

# Read /proc only, in the disposable guest. Unlike the fault-injection test
# we leave the WebKit process alive and exercise a normal, single-click close.
PROBE = b"""#!/bin/sh
(
    set -e
    bb=/bin/busybox
    for i in $($bb seq 1 120); do
        sleep 1
        test -s /run/orbit-pids/1002 || continue
        test -s /run/orbit-pids/1000 || continue
        read web </run/orbit-pids/1002
        read host </run/orbit-pids/1000
        for task in /proc/[0-9]*; do
            read comm <"$task/comm" || continue
            test "$comm" = WPEWebProcess || continue
            $bb grep -q '^Uid:[[:space:]]*1002[[:space:]]' "$task/status" || continue
            $bb grep -q '^Seccomp:[[:space:]]*2' "$task/status" || continue
            $bb grep -q '^NoNewPrivs:[[:space:]]*1' "$task/status" || continue
            host_pid=$($bb readlink /proc/$host/ns/pid)
            host_net=$($bb readlink /proc/$host/ns/net)
            content_pid=$($bb readlink "$task/ns/pid")
            web_net=$($bb readlink /proc/$web/ns/net)
            test "$content_pid" != "$host_pid"
            test "$web_net" != "$host_net"
            test -d /proc/$web/root/usr
            for dev in fb0 vda vdb input; do
                test ! -e /proc/$web/root/dev/$dev
            done
            echo 'Orbit probe: private network and devices, isolated PID, uid=1002 seccomp=2 no_new_privs=1'
            exit 0
        done
    done
    echo 'Orbit probe: no sandboxed renderer'
) &
exec /usr/bin/orbit-launch
"""


def with_probe(arch, directory):
    overlay = Archive()
    overlay.add("etc/aios-display", PROBE, 0o100755)
    overlay.add("TRAILER!!!", mode=0)
    source = vm.folder(arch, orbit=True) / "rootfs.cpio.gz"
    target = directory / "orbit-test.cpio.gz"
    with source.open("rb") as src, target.open("xb") as dst:
        shutil.copyfileobj(src, dst)
        dst.write(b"\0" * (-dst.tell() % 4))
        dst.write(gzip.compress(overlay.data, mtime=0))
    return target


class Lifecycle(extra.Trial):
    # TCG compositing is slower than HVF. Avoid continuous screen dumps.
    def wait(self, predicate, name=None, timeout=45):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            frame = self.monitor.snapshot(name or "frame", .4)
            if predicate(frame):
                return frame, time.monotonic_ns()
        raise RuntimeError(f"Frame timeout: {name or 'Orbit'}")


def console(serial):
    # The Mac exercise writes its two status checks directly to stdin. Route
    # those writes through the paced UART path and verify the offline state.
    def write(line):
        if line != b"ai status\n":
            raise ValueError("Unexpected Orbit test command")
        serial.command(line, "net=offline ip=- cloud=off key=missing")
        return len(line)

    return SimpleNamespace(stdin=SimpleNamespace(write=write), poll=serial.process.poll)


def check_window(serial, state, bounds=None):
    data = inspect_canvas(serial.command)
    expected = {"state": state}
    if bounds:
        expected["bounds"] = bounds
    if data.get("browser") != expected:
        raise RuntimeError(f"Expected {expected}, got {data.get('browser')}")
    return data


def check_drag(monitor, serial):
    # Keep the fixture's original position for the remaining pixel checks.
    origin, moved, corner = [3, 12, 117, 72], [30, 18, 117, 72], [0, 6, 117, 72]
    start = serial.offset()
    check_window(serial, "visible", origin)
    check_unavailable(serial.command, "what is on whiteboard")
    for src, dst in ((origin, moved), (moved, corner), (corner, origin)):
        monitor.move(8 * (src[0] + 55), 8 * src[1] + 20)
        monitor.button(True)
        monitor.move(8 * (dst[0] + 55), 8 * dst[1] + 20)
        monitor.button(False)
        check_window(serial, "visible", dst)
        if dst == moved:
            check_unavailable(serial.command, "what is on whiteboard")
            monitor.key("f2")
            check_window(serial, "hidden")
            check_unavailable(serial.command, "what is on whiteboard")
            monitor.key("f1")
            check_window(serial, "visible", moved)
            check_unavailable(serial.command, "whats on my canvas")
    if b"Orbit submit" in serial.path.read_bytes()[start:]:
        raise RuntimeError("Moving the window replayed a navigation")


def check_named_widgets(monitor, serial):
    # Only the trusted fixture and pointer events may change this offline scene.
    serial.command("ai status", "net=offline ip=- cloud=off key=missing")
    cards = [
        dict(type="text", x=123, y=9, w=27, h=12, text="Clock"),
        dict(type="window", x=126, y=48, w=27, h=24, children=[
            dict(type="title", x=2, y=2, w=23, h=5, text="MEMO"),
            dict(type="text", x=2, y=9, w=23, h=5, text="Sample body"),
            dict(type="text", x=2, y=16, w=23, h=5, bindings={"text": "timeA.hms"})]),
    ]
    data = json.dumps(dict(base_rev=0, viewport_rev=1, catalog_rev=1,
                          ops=[dict(kind="create", node=node) for node in cards]),
                      separators=(",", ":")).encode()
    serial.command(f"ai canvas begin {len(data)}", "CP ready")
    for offset in range(0, len(data), 96):
        serial.command("ai canvas chunk " + data[offset:offset+96].hex(), "CP chunk")
    serial.command("ai canvas apply", '"status":"committed"')
    check_unavailable(serial.command, "Where is Memo?")
    start = serial.offset()
    reserved = []
    for node in reversed(cards):
        x, y = (node["x"]+4)*8, (node["y"]+3)*8
        offset = serial.offset()
        monitor.move(x, y)
        monitor.button(True)
        monitor.move(x+48, y+96)
        monitor.button(False)
        serial.wait("CP move view-", offset, timeout=10)
        bounds = dict(x=node["x"]+6, y=node["y"]+12, w=node["w"], h=node["h"])
        reserved.append(dict(kind="reserved", bounds=bounds, pinned=False))
        scene = check_window(serial, "visible", [3, 12, 117, 72])
        if len(scene["occupied"]) != len(reserved) or any(r not in scene["occupied"] for r in reserved):
            raise RuntimeError("Manual placement missing from the displayed workspace")
    if scene["ai_nodes"]:
        raise RuntimeError("Manually placed widgets still listed as editable")
    for question in ("what is on whiteboard", "Where is Clock?", "remove memo", "remove memo", "白板上有什么？"):
        check_unavailable(serial.command, question)
        if inspect_canvas(serial.command) != scene:
            raise RuntimeError(f"Offline question changed the displayed scene: {question!r}")
    serial.command("ai context status", "requests=0")
    if b"Orbit submit" in serial.path.read_bytes()[start:]:
        raise RuntimeError("Offline widget checks triggered navigation")
    print("PASS manual placement preserved, offline queries and removal blocked", flush=True)


def first_visit(arch, mode):
    """A and B must be usable on the very first frame without AI setup."""
    def status(serial, *fields):
        until = time.monotonic() + 65
        while True:
            reply = serial.command("ai orbit status", "AIOS > ")
            if all(field.encode() in reply.split() for field in fields):
                return
            if time.monotonic() >= until:
                raise RuntimeError(f"{mode} expected {fields}. Last status {reply[-490:]!r}")

    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        options = dict(scratch=scratch, accelerate=True, resources=(4, 4096))
        with guest(arch, mode, logs=tmp, **options) as (_, monitor, serial):
            serial.command("ai status", "cloud=off key=missing")
            status(serial, "layout=daily", "bound=1", "displayed=0", "service=1", "actions=0", "document=0",
                   "window=collapsed", "bounds=0,6,42,6")
            strip = (6, 52, 326, 40)
            empty = orbit.crop(frame(monitor), strip)
            monitor.click(138, 72)
            orbit.type_address(monitor, "127.0.0.1:8777/")
            status(serial, "actions=0", "document=0")
            if b"Orbit submit" in serial.path.read_bytes():
                raise RuntimeError("Startup or typing triggered navigation")
            if mode == "A":
                monitor.key("ret")
            else:
                monitor.click(312, 72)
            status(serial, "actions=1", "document=1", "content=1", "busy=0", "error=none",
                   "displayed=1", "window=visible")
            deadline = time.monotonic() + 20
            while not orbit.page_visible(frame(monitor)):
                if time.monotonic() >= deadline:
                    raise RuntimeError("The local site did not reach the display")
                time.sleep(.25)
            monitor.click(148, 164)
            status(serial, "actions=2", "document=2", "content=1", "busy=0", "error=none")
            # Power down with a live page and an unsubmitted draft.
            monitor.click(274, 164)
            orbit.chord(monitor, "ctrl", "l")
            orbit.type_address(monitor, "draft")
            status(serial, "actions=2", "document=2")
        with guest(arch, mode, logs=Path(tmp)/"restart", **options) as (_, monitor, serial):
            status(serial, "layout=daily", "bound=1", "displayed=0", "service=1", "actions=0", "document=0",
                   "window=collapsed", "bounds=0,6,42,6")
            rgb = frame(monitor)
            if orbit.crop(rgb, strip) != empty or orbit.page_visible(rgb) or b"Orbit submit" in serial.path.read_bytes():
                raise RuntimeError("Restart restored the page, replayed a navigation or kept an address draft")
    print("PASS", arch, mode, "daily controls, manual navigation, reload, empty launcher on reboot", flush=True)


def test(arch):
    for mode in ("A", "B"):
        first_visit(arch, mode)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        with guest(arch, "C", initrd=with_probe(arch, Path(tmp))) as (process, monitor, serial):
            extra.canvas.SERIAL = serial.path
            extra.canvas.LOGS = serial.path.parent
            serial.wait("Orbit WPE started mode=C", timeout=150)
            serial.command("ai orbit status", "Orbit mode=C private=1")
            orbit.exercise(console(serial), monitor, first_page_timeout=90)
            serial.wait("Orbit probe: private network and devices, isolated PID, "
                        "uid=1002 seccomp=2 no_new_privs=1", timeout=30)
            trial = Lifecycle(1)
            trial.vm, trial.monitor = process, monitor
            check_drag(monitor, serial)
            trial.close()
            check_window(serial, "collapsed", [3, 12, 42, 6])
            start = serial.offset()
            orbit.submit_launcher(monitor, serial.path, start, "127.0.0.1:8777/")
            serial.wait("Orbit WPE started mode=C", start, timeout=90)
            serial.wait("Orbit submit id=1 op=navigate", start)
            trial.wait(orbit.page_visible, "new-session", timeout=90)
            orbit.check_fresh_visit(serial.path.read_bytes()[start:], "C")
            check_window(serial, "visible", [3, 12, 117, 72])
            check_named_widgets(monitor, serial)
            trial.close()
            check_window(serial, "collapsed", [3, 12, 42, 6])
            serial.command("ai status", "cloud=off key=missing")
    print("PASS", arch, "offline Orbit C, sandbox and fresh session", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    args = parser.parse_args()
    for target in vm.ARCHES if args.arch == "all" else [args.arch]:
        test(target)
