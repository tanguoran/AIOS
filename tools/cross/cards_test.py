"""Offline WebView + Orbit A test on a temporary Windows QEMU guest.

Requires an existing Orbit build for each target. This command overlays only
the test initramfs. It never publishes an image or opens the daily object disk.
"""
import argparse
import gzip
from pathlib import Path
import re
import shutil
import tempfile
import time

import cards_web
from grid import Grid
from image import Archive
from orbit_compile import CARD_OVERLAY, compile_orbit
from orbit_test_vm import frame, guest
from smoke import inspect_canvas
import vm

RESOLUTION = (1600, 900)
GRID = Grid.screen(*RESOLUTION)
UNIT = GRID.unit
RED, GREEN = bytes.fromhex("ff0000"), bytes.fromhex("00ff00")
LAYOUT = re.compile(rb"CARDS_LAYOUT (\d+) (\d+) (\d+) (\d+) (\d+)\r?\n")
EVENTS = re.compile(rb"CARDS_(?:POINTER|MARK) (\d+) (up|down|red|green) ms=\d+\r?\n")

# Query the private namespaces and security flags from the test initramfs.
# The probe never opens process memory, its command line or any user volume.
PROBE = b"""#!/bin/sh
(
    set -e
    bb=/bin/busybox
    for i in $($bb seq 1 240); do
        sleep 1
        test -s /run/orbit-pids/1004 || continue
        read cards </run/orbit-pids/1004
        read host </run/orbit-pids/1000
        for path in /proc/[0-9]*; do
            read comm <"$path/comm" || continue
            test "$comm" = WPEWebProcess || continue
            $bb grep -q '^Uid:[[:space:]]*1004[[:space:]]' "$path/status" || continue
            $bb grep -q '^Seccomp:[[:space:]]*2' "$path/status" || continue
            $bb grep -q '^NoNewPrivs:[[:space:]]*1' "$path/status" || continue
            test "$($bb readlink $path/ns/pid)" != "$($bb readlink /proc/$host/ns/pid)"
            test "$($bb readlink /proc/$cards/ns/net)" != "$($bb readlink /proc/$host/ns/net)"
            test -d /proc/$cards/root/run/cards
            for entry in dev/fb0 dev/vda dev/vdb dev/input dev/snd/pcmC0D0p run/orbit; do
                test ! -e /proc/$cards/root/$entry
            done
            echo 'CARDS_SANDBOX uid=1004 private_net=1 private_pid=1 seccomp=2 devices=0'
            exit 0
        done
    done
) &
exec /usr/bin/orbit-launch
"""


def build(arch, directory):
    binaries = compile_orbit(arch, cards=True)
    overlay = Archive()
    for name in CARD_OVERLAY:
        overlay.add("usr/bin/" + name, (binaries / (name + ".stripped")).read_bytes(), 0o100755)
    overlay.add("usr/bin/cards-runtime", cards_web.build(arch), 0o100755)
    overlay.add("etc/aios-display", PROBE, 0o100755)
    overlay.add("etc/cards-passwd", b"root:x:0:0:root:/:/bin/false\n"
                                   b"cards:x:1004:1000:Cards:/tmp/home:/bin/false\n")
    overlay.add("TRAILER!!!", mode=0)
    source = vm.folder(arch, orbit=True) / "rootfs.cpio.gz"
    target = directory / "cards.cpio.gz"
    with source.open("rb") as src, target.open("xb") as dst:
        shutil.copyfileobj(src, dst)
        dst.write(b"\0" * (-dst.tell() % 4))
        dst.write(gzip.compress(overlay.data, mtime=0))
    return target


def wait_until(condition, description, timeout=20, interval=.05):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = condition()
        if result:
            return result
        time.sleep(interval)
    raise RuntimeError("Timed out waiting for " + description)


def layouts(serial, start=0):
    data = serial.path.read_bytes()[start:]
    return {int(i): tuple(map(int, box)) for i, *box in LAYOUT.findall(data)}


def drag(monitor, x, y, dx, dy):
    monitor.move(x, y)
    monitor.button(True)
    monitor.move(x + dx, y + dy)
    monitor.button(False)


def marker(rgb, box):
    x, y, _, _ = box
    index = 3 * ((y + 8) * RESOLUTION[0] + x + 8)
    return rgb[index:index+3]


def check_pixels(monitor, boxes, expected):
    actual = {}

    def matches():
        rgb = frame(monitor)
        actual.clear()
        for box in boxes:
            sample = marker(rgb, box)
            if sample != expected:
                actual[box] = sample.hex()
        return not actual

    try:
        wait_until(matches, f"{len(boxes)} card markers {expected.hex()}")
    except RuntimeError:
        monitor.snapshot("failed")
        print("Mismatched markers:", actual, flush=True)
        raise


def click_rounds(monitor, serial, boxes, first):
    for i, expected in enumerate((GREEN, RED, GREEN, RED), 1):
        for index in range(first, len(boxes)):
            x, y, w, h = boxes[index]
            start = serial.offset()
            # Pace the next focus switch by real guest work, especially in
            # ARM TCG. Emit each physical edge once, never re-click a timeout.
            monitor.move(x + w//2, y + h - 24)
            monitor.button(True)
            if index == 0 and i == 1:
                # Hold across a real clock tick. Its once-a-second render
                # must not replace a pressed DOM target before mouse-up.
                serial.wait("CARDS_POINTER 0 down", start, timeout=5)
                time.sleep(1.25)
            monitor.button(False)
            try:
                wait_until(lambda: len(EVENTS.findall(serial.path.read_bytes()[start:])) >= 3,
                           f"card {index} down, up and marker transition", timeout=5, interval=.01)
            except RuntimeError:
                monitor.snapshot("input-failed")
                print("Received:", EVENTS.findall(serial.path.read_bytes()[start:]), flush=True)
                raise
            events = EVENTS.findall(serial.path.read_bytes()[start:])
            color = b"green" if expected == GREEN else b"red"
            if events != [(str(index).encode(), t) for t in (b"down", b"up", color)]:
                raise RuntimeError(f"Card {index} received unexpected events {events}")
        # Independently verify the actual display. Producer logs alone could
        # miss a compositor that presents a stale or misdirected frame.
        check_pixels(monitor, boxes[first:], expected)
        print(f"PASS round {i}, {len(boxes)-first} markers changed", flush=True)


def overview_page(monitor, serial):
    # The first row in the overview is the maximized browser. With ten
    # cards present, Page Down must reach another page and select a card.
    from dock_test import key
    boxes = list(layouts(serial).values())
    def visible_markers():
        pixels = frame(monitor)
        return sum(marker(pixels, box) == RED for box in boxes)
    wait_until(lambda: visible_markers() == 0, "maximized Orbit to cover the ten cards")
    begin = serial.offset()
    key(monitor, "f7", "right", "ret", "pgdn", "ret")
    serial.wait("DOCK action=0 app= kind=2 accepted=1", begin, timeout=10)
    wait_until(lambda: visible_markers() == 1, "a single card above Orbit from page two")
    if EVENTS.search(serial.path.read_bytes()[begin:]):
        raise RuntimeError("Switching windows sent a click to a card")
    monitor.click(*GRID.point(65, 8.5))
    wait_until(lambda: visible_markers() == 0, "Orbit to regain focus over the selected card")
    print("PASS Dock overview paged through 11 windows, raised one WebView, returned to Orbit", flush=True)


def orbit_resizes(monitor, serial):
    def expect(state, bounds=None):
        def check():
            browser = inspect_canvas(serial.command)["browser"]
            return browser["state"] == state and browser.get("bounds") == bounds
        wait_until(check, f"Orbit {state} {bounds}")

    expect("hidden")
    monitor.key("f1")
    original = [3, 12, 117, 72]
    expect("visible", original)
    for cycle in range(2):
        monitor.click(*GRID.point(original[0]+original[2]-13.5, original[1]+2.5))
        expect("visible", GRID.usable())
        if not cycle:
            overview_page(monitor, serial)
        monitor.click(*GRID.point(GRID.width-13.5, 8.5))
        expect("visible", original)
    monitor.key("f2")
    expect("hidden")
    print("PASS Orbit visible, maximize/restore twice, minimize", flush=True)


def card_actions(monitor, serial, boxes):
    def update(index, action):
        offset = serial.offset()
        action()
        return wait_until(lambda: layouts(serial, offset).get(index), f"card {index} layout")

    x, y, w, h = boxes[0]
    moved = update(0, lambda: drag(monitor, x+w//2, y+7, 0, 3*UNIT))
    if moved != (x, y+3*UNIT, w, h):
        raise RuntimeError(f"Moving a fixed card changed its size or grid position: {moved}")
    check_pixels(monitor, [moved], RED)
    x, y, w, h = boxes[2]
    # Preserve a non-default value. A recreated document would be red.
    monitor.click(x+w//2, y+h-24)
    check_pixels(monitor, [boxes[2]], GREEN)
    resized = update(2, lambda: drag(monitor, x+w-8, y+h-8, -3*UNIT, -3*UNIT))
    if resized[:2] != (x, y) or resized[2] >= w or resized[3] >= h:
        raise RuntimeError(f"Unexpected resized card {resized}")
    check_pixels(monitor, [resized], GREEN)

    def toggle(box):
        x, y, w, _ = box
        return update(2, lambda: monitor.click(x+w-round(4.5*UNIT), y+13))
    full = toggle(resized)
    if full != GRID.rect(*GRID.usable()):
        raise RuntimeError(f"Maximized card did not fill the workspace: {full}")
    check_pixels(monitor, [full], GREEN)
    if toggle(full) != resized:
        raise RuntimeError("Restore lost the resized bounds")
    check_pixels(monitor, [resized], GREEN)

    x, y, w, h = boxes[1]
    monitor.click(x+w//2, y+h-24)
    check_pixels(monitor, [boxes[1]], GREEN)
    offset = serial.offset()
    monitor.click(x+w-13, y+13)
    serial.wait("CARDS_CLOSED 1", offset)
    serial.wait("CARDS_RELEASED 1", offset)
    wait_until(lambda: marker(frame(monitor), boxes[1]) not in (GREEN, RED), "closed card")
    reopened = update(1, lambda: monitor.key("f3"))
    check_pixels(monitor, [reopened], RED)
    monitor.click(reopened[0]+reopened[2]//2, reopened[1]+reopened[3]-24)
    check_pixels(monitor, [reopened], GREEN)
    print("PASS fixed drag, resize, maximize/restore, close, fresh reopen", flush=True)

    # Keyboard activation follows the actual focused DOM button. Crossing
    # from one pressed button into a sibling must not activate either one.
    monitor.key("ret")
    check_pixels(monitor, [reopened, moved], RED)
    x, y = moved[0]+moved[2]//2, moved[1]+moved[3]-24
    target = reopened[0]+reopened[2]//2, reopened[1]+reopened[3]-24
    offset = serial.offset()
    drag(monitor, x, y, target[0]-x, target[1]-y)
    serial.wait("CARDS_POINTER 0 down", offset)
    monitor.click(*target)
    check_pixels(monitor, [reopened], GREEN)
    check_pixels(monitor, [moved], RED)
    events = EVENTS.findall(serial.path.read_bytes()[offset:])
    if [idx for idx, action in events if action == b"green"] != [b"1"]:
        raise RuntimeError(f"Unexpected activation during cross-card drag: {events}")
    print("PASS keyboard focus and cross-card pointer capture", flush=True)


def test(arch):
    logs = Path("build/logs") / f"cards-{arch}"
    with tempfile.TemporaryDirectory(dir="build") as directory:
        initrd = build(arch, Path(directory))
        with guest(arch, "A", initrd=initrd, resolution=RESOLUTION, accelerate=True,
                   resources=(6, 8192), logs=logs, host_cursor=True) as (_, monitor, serial):
            serial.wait("CARDS_SANDBOX uid=1004", timeout=240)
            serial.command("ai status", "net=offline ip=- cloud=off key=missing")
            wait_until(lambda: len(layouts(serial)) == 10, "all card layouts", timeout=240)
            wait_until(lambda: len(set(re.findall(rb"CARDS_READY (\d+) size=",
                                                  serial.path.read_bytes()))) == 10,
                       "all WebViews presented", timeout=240)
            shown = layouts(serial)
            boxes = [shown[index] for index in range(10)]
            if any(v % (3*UNIT) for x, y, w, h in boxes
                   for v in (x-GRID.left, y-GRID.top, w, h)):
                raise RuntimeError(f"Fixture not on workspace grid: {boxes}")
            if {(w > h) - (w < h) for _, _, w, h in boxes} != {-1, 0, 1}:
                raise RuntimeError(f"Missing portrait, square or landscape viewport: {boxes}")
            check_pixels(monitor, boxes, RED)
            monitor.execute("screendump", filename=str((logs / "cards.png").resolve()), format="png")
            orbit_resizes(monitor, serial)
            check_pixels(monitor, boxes, RED)
            click_rounds(monitor, serial, boxes, 0)
            print("PASS 40/40 marker changes on ten independent surfaces", flush=True)
            offset = serial.offset()
            monitor.click(boxes[0][0]+10, boxes[0][1]+10)
            serial.wait("CARDS_STALL start", offset)
            click_rounds(monitor, serial, boxes, 1)
            if b"CARDS_STALL end" in serial.path.read_bytes()[offset:]:
                raise RuntimeError("Click test outlasted the blocked script")
            serial.wait("CARDS_STALL end", offset, timeout=60)
            duration = wait_until(
                lambda: re.search(rb"CARDS_STALL end ms=\d+ script_ms=(\d+)\r?\n",
                                  serial.path.read_bytes()[offset:]), "script duration")
            if int(duration[1]) < 12000:
                raise RuntimeError("Clock simulation did not block for 12 seconds")
            print("PASS 36/36 marker changes during the 12s JS stall", flush=True)
            card_actions(monitor, serial, boxes)
    print("PASS", arch, logs, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"))
    target = parser.parse_args().arch
    for machine in vm.ARCHES if target == "all" else (target,):
        test(machine)
