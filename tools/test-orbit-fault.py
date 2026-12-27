"""Exercise the WebKit process boundary only inside a disposable Orbit C guest."""
import gzip
import importlib.util
from pathlib import Path
import shutil
import time

spec = importlib.util.spec_from_file_location("orbit", Path(__file__).with_name("test-orbit.py"))
orbit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(orbit)
canvas = orbit.canvas
canvas.LOGS = Path("build/logs/orbit-fault")
canvas.SERIAL = canvas.LOGS / "orbit-serial.log"

# This script is appended to a temporary copy of the initramfs. It is never
# part of a boot image, exported bundle, model tool, or host command.
PROBE = b"""#!/bin/sh
(
    sleep 6
    read web </run/orbit-pids/1002 || exit 1
    read host </run/orbit-pids/1000 || exit 1
    test "$(readlink /proc/$web/ns/net)" != "$(readlink /proc/$host/ns/net)" || exit 1
    test ! -e /proc/$web/root/dev/fb0 || exit 1
    test ! -e /proc/$web/root/dev/vda || exit 1
    echo "Orbit probe: private net and devices"
    for task in /proc/[0-9]*; do
        read comm <"$task/comm" || continue
        test "$comm" = WPEWebProcess || continue
        grep -E '^(Uid|NSpid|NoNewPrivs|Seccomp):' "$task/status"
        grep -q '^Uid:[[:space:]]*1002[[:space:]]' "$task/status" || continue
        test "$(readlink "$task/ns/pid")" != "$(readlink /proc/$host/ns/pid)" || exit 1
        grep -q '^Seccomp:[[:space:]]*2' "$task/status" || exit 1
        grep -q '^NoNewPrivs:[[:space:]]*1' "$task/status" || exit 1
        echo "Orbit probe: sandboxed content process"
        kill -KILL "$(basename "$task")" || exit 1
        exit 0
    done
    echo "Orbit probe: no renderer found"
) &
exec /usr/bin/orbit-launch
"""


def launch(directory, log, mode, rtc):
    archive = bytearray()
    for name, content, perm in (("etc/aios-display", PROBE, 0o100755), ("TRAILER!!!", b"", 0)):
        path = name.encode() + b"\0"
        fields = (1, perm, 0, 0, 1, 0, len(content), 0, 0, 0, 0, len(path), 0)
        archive.extend(b"070701" + b"".join(f"{n:08x}".encode() for n in fields) + path)
        archive.extend(b"\0" * (-len(archive) % 4))
        archive.extend(content)
        archive.extend(b"\0" * (-len(archive) % 4))
    target = directory / "fault.cpio.gz"
    with (orbit.IMAGES / "rootfs.cpio.gz").open("rb") as source, target.open("xb") as stream:
        shutil.copyfileobj(source, stream)
        stream.write(b"\0" * (-stream.tell() % 4))
        stream.write(gzip.compress(archive, mtime=0))
    return orbit.launch(directory, log, mode, rtc, initrd=target)


def exercise(vm, monitor):
    def wait_page(name, predicate=orbit.page_visible):
        deadline = time.monotonic() + 7
        while time.monotonic() < deadline:
            if predicate(monitor.snapshot(name, .22)):
                return
        raise RuntimeError(f"Missing Orbit frame: {name}")

    canvas.expect(vm, b"Protocol ready 1280x800 uid=1000", timeout=60)
    canvas.expect(vm, b"Orbit WPE started mode=C")
    monitor.key("f1")
    wait_page("blank", lambda f: orbit.crop(f, (396,472,176,40)).count(bytes.fromhex("295de6")) > 3000)
    monitor.click(484, 492)
    wait_page("first")
    canvas.expect(vm, b"Orbit probe: private net and devices")
    canvas.expect(vm, b"Orbit probe: sandboxed content process")
    canvas.expect(vm, b"result=process")
    if orbit.page_visible(monitor.snapshot("failed", .6)):
        raise RuntimeError("Stale document still visible")
    if canvas.SERIAL.read_bytes().count(b"Orbit submit") != 1:
        raise RuntimeError("Unexpected navigation replay")
    start = canvas.SERIAL.stat().st_size
    vm.stdin.write(b"ai orbit status\n")
    canvas.expect(vm, b"Orbit mode=C private=1", start)
    monitor.key("f2")
    monitor.snapshot("canvas")
    monitor.key("f1")
    monitor.snapshot("restored")
    monitor.click(924,116)
    canvas.expect(vm, b"remaining=0 rss_kib=0 fds=0", start)
    wait_page("collapsed", orbit.collapsed)
    orbit.submit_launcher(monitor, canvas.SERIAL, start, "127.0.0.1:8777/")
    canvas.expect(vm, b"Orbit WPE started mode=C", start)
    canvas.expect(vm, b"Orbit submit id=1 op=navigate", start)
    wait_page("recovered")
    orbit.check_fresh_visit(canvas.SERIAL.read_bytes()[start:], "C")
    print("PASS renderer exit, no replay, live Canvas and explicit fresh session", flush=True)


if __name__ == "__main__":
    canvas.launch = launch
    canvas.main(exercise, mode="orbit-fault")
