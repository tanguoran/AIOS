"""Exercise Orbit C and its local test site on disposable Windows QEMU guests."""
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
from orbit_test_vm import guest
import vm


# Reuse the original Mac pixel, navigation, and lifecycle checks. Its launch
# function never runs here. The QMP socket and serial console belong to guest().
spec = importlib.util.spec_from_file_location("extra", "tools/test-orbit-extra.py")
extra = importlib.util.module_from_spec(spec)
spec.loader.exec_module(extra)
orbit = extra.orbit

# Read /proc only, in the disposable guest. Unlike the fault-injection test
# we leave the WebKit process alive and exercise a normal, confirmed close.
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
            frame = self.monitor.snapshot(name or "confirm", .4)
            if predicate(frame):
                return frame, time.monotonic_ns()
        raise RuntimeError(f"Frame timeout: {name or 'close confirmation'}")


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
    reply = serial.command("ai canvas inspect", "AIOS > ")
    expected = {"state": state, "protected": True}
    if bounds:
        expected["bounds"] = bounds
    offset = reply.index(b"CP {") + len(b"CP ")
    data, _ = json.JSONDecoder().raw_decode(reply[offset:].decode())
    if data.get("browser") != expected:
        raise RuntimeError(f"Expected {expected}, got {data.get('browser')}")


def check_drag(monitor, serial):
    # Keep the fixture's original position for the remaining pixel checks.
    origin, moved = [2, 12, 117, 72], [29, 18, 117, 72]
    start = serial.offset()
    check_window(serial, "visible", origin)
    for src, dst in ((origin, moved), (moved, origin)):
        monitor.move(8 * (src[0] + 55), 8 * src[1] + 20)
        monitor.button(True)
        monitor.move(8 * (dst[0] + 55), 8 * dst[1] + 20)
        monitor.button(False)
        check_window(serial, "visible", dst)
        if dst == moved:
            monitor.key("f2")
            check_window(serial, "hidden")
            monitor.key("f1")
            check_window(serial, "visible", moved)
    if b"Orbit submit" in serial.path.read_bytes()[start:]:
        raise RuntimeError("Moving the window replayed a navigation")


def test(arch):
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        with guest(arch, "C", initrd=with_probe(arch, Path(tmp))) as (process, monitor, serial):
            extra.canvas.SERIAL = serial.path
            extra.canvas.LOGS = serial.path.parent
            serial.wait("Orbit WPE started mode=C", timeout=150)
            serial.command("ai orbit status", "Orbit mode=C private=1")
            orbit.exercise(console(serial), monitor)
            serial.wait("Orbit probe: private network and devices, isolated PID, "
                        "uid=1002 seccomp=2 no_new_privs=1", timeout=30)
            trial = Lifecycle(1)
            trial.vm, trial.monitor = process, monitor
            check_drag(monitor, serial)
            trial.close()
            check_window(serial, "closed")
            start = serial.offset()
            monitor.key("f1")
            serial.wait("Orbit WPE started mode=C", start, timeout=90)
            trial.wait(extra.blank, "reopened")
            check_window(serial, "visible", [2, 12, 117, 72])
            if b"Orbit submit" in serial.path.read_bytes()[start:]:
                raise RuntimeError("Reopening Orbit replayed a navigation")
            monitor.click(484, 492)
            trial.wait(orbit.page_visible, "new-session", timeout=90)
            trial.close(cancel=True)
            serial.command("ai status", "cloud=off key=missing")
    print("PASS", arch, "offline Orbit C, sandbox and fresh session", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    args = parser.parse_args()
    for target in vm.ARCHES if args.arch == "all" else [args.arch]:
        test(target)
