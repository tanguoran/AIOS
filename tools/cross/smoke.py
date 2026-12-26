"""Exercise real QEMU guests via serial and QMP on disposable object disks."""
import importlib.util
import json
from pathlib import Path
import re
import socket
import subprocess
import sys
import tempfile
import time

import vm

sys.path.insert(0, str(vm.PROJECT / "tools"))
spec = importlib.util.spec_from_file_location("canvas", "tools/test-canvas.py")
canvas = importlib.util.module_from_spec(spec)
spec.loader.exec_module(canvas)
LOGS = Path("build/logs")


def check_unavailable(send, question):
    reply = send("ask " + question, "AIOS > ")
    if b"Inference unavailable. Connect a model." not in reply.splitlines():
        raise RuntimeError(f"Expected the model connection status for {question!r}")


def inspect_canvas(send, *, settle=0):
    # Most callers intentionally require an already published frame. A
    # pointer test following creation/removal can opt into waiting while
    # the compositor presents the transition without publishing hit areas.
    end=time.monotonic()+settle
    while True:
        reply = send("ai canvas inspect", "AIOS > ")
        if b"Busy. Finish the current interaction first." not in reply:
            offset = reply.index(b"CP {") + len(b"CP ")
            data, _ = json.JSONDecoder().raw_decode(reply[offset:].decode())
            if data["display_ready"] and data["display_revision"] == data["scene_rev"]:
                return data
        if time.monotonic()>=end:
            raise RuntimeError("Canvas revision has not been displayed")
        time.sleep(.075)


def prompt_geometry(resolution):
    # Mirror UI::UI and UI::px with the full desktop and bottom-anchored orb.
    width, height = resolution
    unit = min(width / 160, height / 100)

    def px(vu):
        return int(vu * unit + 0.5)

    cx, cy = int(width / unit + .5) // 2, int(height / unit + .5) - 5
    orb = px(cx), px(cy)
    # Sample the expanded entry to the left of the orb, away from the cursor.
    entry = px(cx-14), px(cy-3), px(9), px(6)
    return orb, entry


def check_pointer(monitor, tag, home, resolution):
    width, height = resolution
    orb, entry = prompt_geometry(resolution)
    # The host cursor must not leave a second arrow in the guest framebuffer.
    x, y = width // 3, height // 3
    monitor.move(x, y)
    blank = monitor.snapshot(tag + "-move")
    for row in range(y, y + 16):
        start = (row * width + x) * 3
        if blank[start:start+48] != home[start:start+48]:
            raise RuntimeError("Unexpected software cursor in host cursor mode")
    monitor.move(*orb)
    hover = monitor.snapshot(tag + "-hover")
    unit = min(width / 160, height / 100)
    hint = orb[0] - round(5*unit), orb[1] - round(8*unit), round(10*unit), round(3*unit)
    canvas.compare(home, hover, *hint, "pointer enters prompt", frame_width=width)
    # Drive a burst without the usual 50 ms pause between tablet reports.
    # The last position and both button edges must survive motion coalescing.
    for i in range(41):
        monitor.execute("input-send-event", events=[
            {"type": "abs", "data": {"axis": axis, "value": round(
                32767 * (start + (end - start) * i / 40) / (span - 1))}}
            for axis, start, end, span in (("x", x, orb[0], width), ("y", y, orb[1], height))
        ])
        time.sleep(0.006)
    monitor.button(True)
    monitor.button(False)
    edit = monitor.snapshot(tag + "-input", delay=0.8)
    canvas.compare(home, edit, *entry, "pointer opens prompt", frame_width=width)
    monitor.key("esc")
    closed = monitor.snapshot(tag + "-escape", delay=0.8)
    canvas.compare(edit, closed, *entry, "keyboard closes prompt", frame_width=width)


def check_objects(send, resumed):
    """The base image has no WebView, model key, or personal record fixture."""
    def command(line):
        return send("objects " + line, "AIOS > ")

    if not resumed:
        if b"Objects empty" not in command("list") or b"Objects invalid_seconds" not in command("create timer 0"):
            raise RuntimeError("Unexpected state before timer creation")
        if b"Objects created " not in command("create timer 600"):
            raise RuntimeError("Core could not create a timer without a view")
    keys = [k.decode("ascii") for k in re.findall(rb"\b[0-9a-f]{24}\b",command("list"))]
    if len(keys)!=(2 if resumed else 1):
        raise RuntimeError("Unexpected number of persistent timer records")
    rows = {k: command("info "+k) for k in keys}
    running = [k for k in keys if b"state=running" in rows[k]]
    if len(running)!=1:
        raise RuntimeError("The long timer should be the only running timer")
    key = running[0]
    timer = re.search(rb"rev=1 memos=0 checks=0 timers=1 counters=0 state=running remaining=(\d+)",
                      rows[key])
    if not timer or not 0 < int(timer[1]) <= (598 if resumed else 600):
        raise RuntimeError("Timer did not advance independently across shutdown")
    if not resumed:
        if b"Objects no_renderer" not in command("open " + key):
            raise RuntimeError("Unexpected view in a base image")
        if b"Objects created " not in command("create timer 4"):
            raise RuntimeError("Could not arm the shutdown deadline")
        if b"page=0 quiet=0 more=0" not in command("due"):
            raise RuntimeError("Shutdown deadline passed before shutdown")
        return
    if not any(b"state=elapsed remaining=0" in r for r in rows.values()):
        raise RuntimeError("Short timer did not expire")
    for _ in range(2):
        if b"page=1 quiet=1 more=0" not in command("due"):
            raise RuntimeError("The expired timer should appear once and quietly after reboot")
    print("PASS one quiet missed deadline across poweroff, repeat reads and another boot", flush=True)
    if b"Objects committed rev=2" not in command("timer.pause " + key):
        raise RuntimeError("Core failed to pause the timer")
    first = command("info " + key)
    time.sleep(1.1)
    second = command("info " + key)
    def paused(reply):
        return re.search(rb"state=paused remaining=(\d+)", reply)
    if not paused(first) or not paused(second) or paused(first)[1] != paused(second)[1]:
        raise RuntimeError("Paused timer drifted")
    for kind in ("memo", "check", "counter"):
        if b"Objects created " not in command("create " + kind):
            raise RuntimeError("Could not create standalone " + kind)
    print("PASS base Core, no model or WebKit, four object types, timer survived shutdown and paused", flush=True)


def exercise(arch, disk, mode, resolution=vm.DEFAULT_RESOLUTION):
    width, height = resolution
    tag = f"{arch}-{mode}"
    if resolution != vm.DEFAULT_RESOLUTION:
        tag += f"-{width}x{height}"
    canvas.SERIAL = LOGS / f"{tag}.log"
    with socket.socket() as listener, canvas.SERIAL.open("wb") as log:
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(20)
        net = mode == "dhcp"
        args = vm.command(arch, disk, mode="canvas02" if net else mode, network=net,
                          resolution=resolution, test_port=listener.getsockname()[1])
        if mode == "canvas02":
            # Emulate the native pointer without requiring a desktop for CI.
            args[args.index("-append") + 1] += " aios.host_cursor=1"
        with subprocess.Popen(args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT,
                              bufsize=0) as guest:
            try:
                def wait(message, start=0):
                    canvas.expect(guest, message.encode(), start, timeout=45)

                def send(line, expected):
                    pos = canvas.SERIAL.stat().st_size
                    # The emulated 16550 can lose bursts from Windows pipes.
                    for byte in (line + "\n").encode():
                        guest.stdin.write(bytes([byte]))
                        time.sleep(0.025)
                    wait(expected, pos)
                    return canvas.SERIAL.read_bytes()[pos:].replace(b"\r", b"")

                def ready():
                    wait("Welcome to AIOS v0.0.6")
                    wait(f"Protocol ready {width}x{height} uid=1000")
                    wait("rev=0 core=1")
                    wait("CP frame written")
                    reply = send("status", "storage=ready")
                    if f"Architecture: {arch}\n".encode() not in reply:
                        raise RuntimeError("Wrong architecture")
                    ids = re.search(rb"Shell PID: (\d+)\nOK \d+ pid=(\d+) uid=1000", reply)
                    if not ids or ids[1] == ids[2]:
                        raise RuntimeError("Core and Shell process check failed")

                conn, _ = listener.accept()
                with conn, conn.makefile("rwb") as pipe:
                    conn.settimeout(10)
                    monitor = canvas.Monitor(pipe, resolution=resolution)
                    ready()
                    if net:
                        wait("AIOS: eth0 ready ip=")
                        status = send("ai status", "cloud=off key=missing")
                        if b"net=ready" not in status:
                            raise RuntimeError("Missing DHCP lease")
                        check_objects(send, resumed=True)
                        send("ai context status", "requests=0")
                    elif mode == "canvas02":
                        wait("CP discover version=0.2")
                        send("ai status", "net=offline ip=- cloud=off key=missing")
                        send("admin", "denied")
                        send("put demo AIOS-cross", "demo 1")
                        home = monitor.snapshot(tag, delay=0.6)
                        if home.count(home[:3]) == width * height:
                            raise RuntimeError("Blank framebuffer")
                        monitor.execute("screendump", filename=str(LOGS / f"{tag}.png"), format="png")
                        check_pointer(monitor, tag, home, resolution)
                        monitor.key("h")
                        time.sleep(0.8)
                        monitor.execute("screendump", filename=str(LOGS / f"{tag}-help.png"), format="png")
                        monitor.key("esc")
                        time.sleep(0.6)
                        before = inspect_canvas(send)
                        check_unavailable(send, "show me the time")
                        check_unavailable(send, "what is on whiteboard")
                        if before["ai_nodes"] or before["occupied"] or inspect_canvas(send) != before:
                            raise RuntimeError("Offline questions changed the empty workspace")
                        send("ai context status", "requests=0")
                        monitor.execute("screendump", filename=str(LOGS / f"{tag}-offline.png"), format="png")
                        check_objects(send, resumed=False)
                    else:
                        send("get demo", "demo 1 AIOS-cross")
                        wait("CP discover version=0.1")
                        monitor.snapshot(tag, delay=0.7)
                        monitor.execute("screendump", filename=str(LOGS / f"{tag}.png"), format="png")
                        # Only the direct D key should open the detail view.
                        check_unavailable(send, "detail")
                        pos = canvas.SERIAL.stat().st_size
                        monitor.key("d")
                        wait("CP detail=1", pos)
                    send("poweroff", "Powering off...")
                    if guest.wait(timeout=25):
                        raise RuntimeError("Shutdown failed")
                    if b"Power down" not in canvas.SERIAL.read_bytes():
                        raise RuntimeError("Missing kernel shutdown marker")
                    if b"AIOS: object volume read-only" not in canvas.SERIAL.read_bytes():
                        raise RuntimeError("Object volume still writable on shutdown")
            finally:
                if guest.poll() is None:
                    guest.kill()
    # Saving diagnostic output must not publish even temporary object keys.
    canvas.SERIAL.write_bytes(re.sub(rb"\b[0-9a-f]{24}\b", b"<test-object>", canvas.SERIAL.read_bytes()))
    print("PASS", tag, flush=True)


def test(arch, resolution=vm.DEFAULT_RESOLUTION):
    LOGS.mkdir(parents=True, exist_ok=True)
    vm.verify(arch)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        disk = Path(tmp) / "test.img"
        for mode in ("canvas02", "protocol", "dhcp"):
            vm.provision(arch, disk)
            exercise(arch, disk, mode, resolution)


if __name__ == "__main__":
    for a in sys.argv[1:] or vm.ARCHES:
        test(a)
