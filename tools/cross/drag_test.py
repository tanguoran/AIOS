"""Realistic high-rate tablet drags in the Linux apps guest, always on throwaway disks."""
from pathlib import Path
import re
import tempfile
import time

from dock_test import Lab, key, region, tab_x, until
from cloud_fixture import require
from context_test import install_windows
import legacy_objects_test as legacy
import linux_guest
from orbit_test_vm import frame, guest
from smoke import inspect_canvas
from system_objects_test import wait


def sweep(desk, x, y, dx, dy, count=400):
    # The regular Monitor has an intentional 50 ms sleep per command. At 20
    # Hz it cannot exercise SYN_DROPPED during a slow compositor repaint.
    m = desk.m
    m.move(*desk.lattice.point(x,y))
    time.sleep(.25)
    m.button(True)
    start = time.monotonic()
    try:
        for i in range(1, count+1):
            time.sleep(max(0, start+i*.8/count-time.monotonic()))
            mx, my = desk.lattice.point(x+dx*i/count,y+dy*i/count)
            events = [dict(type="abs", data=dict(axis=axis, value=round(32767*pos/(span-1))))
                      for axis, pos, span in (("x", mx, m.width), ("y", my, m.height))]
            m.execute("input-send-event", events=events)
    finally:
        m.button(False)
    elapsed = time.monotonic()-start
    require(elapsed < 2.5, "QMP too slow to exercise high-rate movement")
    time.sleep(.6)
    require(b"evdev overrun" not in desk.log(), "Tablet events lost during redraw")


def check_orbit(desk, expected, strip=False):
    state = "collapsed" if strip else "visible"

    def committed():
        status = desk.serial.command("ai orbit status", "AIOS > ")
        return f"window={state} bounds={expected}".encode() in status and b"actions=0" in status

    until(committed, f"Orbit did not settle at {expected}", timeout=6)


def settings_icon(m):
    # Identify the moon tile without requiring a debug UI or an AI turn.
    rgb = frame(m)
    first = rgb.find(bytes.fromhex("5e60ce") * 12)
    if first >= 0:
        pos = first//3
        return pos % m.width, pos // m.width


def exercise(arch, boot, disk, accelerated, online=False):
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        folder = Path(tmp)
        image = legacy.seed(arch, folder, base=boot)
        opts = dict(linux_image=disk, linux_online=online, host_cursor=True,
                    resolution=(2560, 1440), resources=(6, 8192), accelerate=accelerated)
        with guest(arch, "WA" if online else "A", initrd=image, logs=folder, **opts) as (_, m, serial):
            desk = Lab(m, serial)
            run = legacy.console(serial)
            time.sleep(1)
            # The launcher card uses the same captured tablet stream as
            # other windows. Track the folder tile and the moved close button.
            def folder(x, y):
                u = desk.u
                rgb = region(frame(m), m.width, *desk.lattice.point(x-4,y-4), round(8*u), round(8*u))
                return rgb.count(bytes.fromhex("268bef")) > 10*u*u
            require(desk.lattice.usable() == [0,6,180,96], "Unexpected 2560×1440 grid")
            desk.grid()
            until(lambda: folder(desk.x-32, 69), "Missing launcher tile at full resolution")
            sweep(desk, desk.x, 40, -24, -15)
            until(lambda: folder(desk.x-56, 54), "Launcher lost its pointer capture")
            desk.click(desk.x+14, 23.5)
            until(lambda: not desk.dock_visible() and not folder(desk.x-56, 54),
                  "Moved launcher did not withdraw after closing")
            print("PASS fast drag Dock, relocated hit and dismissal", flush=True)
            # The compact Orbit launcher has a fixed-pixel grip on the left.
            initial = run("ai orbit status", "window=collapsed bounds=0,6,")
            size = re.search(rb"bounds=0,6,(\d+,\d+)", initial)[1].decode()
            sweep(desk, 16/desk.u, 9, 20, 6, 100)
            check_orbit(desk, "21,12," + size, strip=True)
            print("PASS fast drag Orbit address strip", flush=True)
            # One real Wayland client remains running throughout the other gestures.
            view, (x, y, w, h) = desk.wechat()
            start = serial.offset()
            sweep(desk, tab_x(x, w, "drag", fixed=True), y+1.5, 122-x, 36-y)
            serial.wait(f"LINUX geometry app=wechat view={view} box=123,36,{w},{h}", start, timeout=12)
            print("PASS fast drag WeChat", flush=True)
            key(m, "f1")
            status = run("ai orbit status", "window=visible")
            x, y, w, h = map(int, re.search(rb"bounds=([0-9,]+)", status)[1].split(b","))
            for a, b, count in ((39, 24, 100), (21, 18, 200), (3, 12, 400)):
                sweep(desk, x+32, y+2.5, a-x, b-y, count)
                check_orbit(desk, f"{a},{b},{w},{h}")
                x, y = a, b
            print("PASS Orbit 100, 200, 400 moves per 800 ms", flush=True)
            key(m, "f2")
            run("ai orbit status", "window=hidden")
            install_windows(serial, m, [dict(type="text", x=122, y=9, w=27, h=12, text="Card")], [])
            time.sleep(.8)
            start = serial.offset()
            sweep(desk, 126, 12, 12, 12)
            serial.wait("CP move view-", start, timeout=8)
            scene = inspect_canvas(serial.command, settle=4)
            require(any(t["bounds"] == dict(x=135, y=21, w=27, h=12) for t in scene["occupied"]),
                    "Native card landed at the wrong point")
            print("PASS fast drag native Canvas", flush=True)

            run("ai canvas cards open " + legacy.HTML, "CP pending")
            card = wait(run, m, lambda d: len(d["cards"]) == 1 and d["cards"][0][4],
                        "No WebView")["cards"][0][3]
            x, y, w, h = card
            time.sleep(.8)
            # The flush left edge has x=0. Interior grid points have the same phase.
            sweep(desk, x+w/2, y+.8, 38-x, 24-y)
            wait(run, m, lambda d: any(c[3] == [39, 24, w, h] and c[4] for c in d["cards"]),
                 "WebView grip did not move the card", timeout=7)
            print("PASS fast drag WebView", flush=True)
            key(m, "f6")
            a, b = until(lambda: settings_icon(m), "Missing settings card")
            delta = -27 if a > m.width/2 else 27
            sweep(desk, (a-desk.lattice.left)/desk.u+5, (b-desk.lattice.top)/desk.u-9, delta, 0)
            def moved():
                now = settings_icon(m)
                return now and abs(now[0]-a-delta*desk.u) < 2 and now[1] == b
            until(moved, "Settings card pixels did not follow the mouse", timeout=8)
            key(m, "f6")
            until(lambda: not settings_icon(m), "Settings shortcut failed after drag")
            require(b"LINUX unmapped app=wechat" not in desk.log(), "Unrelated window closed during drag")
            desk.quiet()
            print("PASS fast drag settings and keyboard after release", flush=True)
    print("PASS high-rate input", arch, "accelerate", accelerated, "online", online, flush=True)


def test(arch, *, online=False):
    _, boot, disk = linux_guest.artifacts(arch)
    exercise(arch, boot, disk, arch == "x86_64", online=online)
    if arch == "x86_64" and not online:
        exercise(arch, boot, disk, False)
