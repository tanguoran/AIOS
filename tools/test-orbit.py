"""Exercise isolated Orbit C through QEMU USB input. No provider or UTM access.

Run from the repository root with python3 -B tools/test-orbit.py. The serial
transcript and actual QMP PPMs (plus PNGs on macOS) go to build/logs/orbit-test.
"""

import importlib.util
from pathlib import Path
import subprocess
import time

from data_disk import provision


spec = importlib.util.spec_from_file_location("canvas_test", Path(__file__).with_name("test-canvas.py"))
canvas = importlib.util.module_from_spec(spec)
spec.loader.exec_module(canvas)
canvas.LOGS = Path("build/logs/orbit-test")
canvas.SERIAL = canvas.LOGS / "orbit-serial.log"
IMAGES = Path("out/orbit")
# 117 x 72 VU window, 8 pixels/VU. Exclude the host origin strip,
# the 56-pixel C toolbar and every pixel of the surrounding canvas.
PAGE = (20, 192, 928, 472)


def launch(directory, log, mode, rtc, *, initrd=None, extra=()):
    disk = directory / "objects.img"
    provision(disk)
    return subprocess.Popen([
        canvas.QEMU, "-nodefaults", "-display", "none", "-monitor", "none",
        "-machine", "virt,accel=hvf", "-cpu", "host", "-smp", "2", "-m", "2048",
        "-serial", "stdio", "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
        "-kernel", IMAGES / "Image", "-initrd", initrd or IMAGES / "rootfs.cpio.gz",
        "-append", "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init "
                   "aios.orbit=C aios.canvas=protocol aios.net=1 video=1280x800-32 loglevel=7",
        "-drive", f"if=none,id=objects,format=raw,file={disk}",
        "-device", "virtio-blk-pci,drive=objects",
        "-drive", f"if=none,id=web,format=raw,readonly=on,file={IMAGES / 'web.img'}",
        "-device", "virtio-blk-pci,drive=web",
        "-netdev", "user,id=nat,ipv6=off,restrict=on", "-device", "virtio-net-pci,netdev=nat,romfile=",
        "-device", "virtio-rng-pci", "-device", "virtio-gpu-pci,xres=1280,yres=800",
        "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0",
        "-device", "usb-mouse,bus=xhci.0", "-device", "usb-kbd,bus=xhci.0",
        *extra,
    ], stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0)


def crop(frame, rect=PAGE):
    x, y, w, h = rect
    return b"".join(frame[3*i:3*(i+w)] for i in
                    (canvas.WIDTH*row + x for row in range(y, y+h)))


def page_visible(frame):
    # Distinctive independent CSS fills in orbit/site.cpp. Both the site
    # navigation link and pipeline node must be present in the web viewport.
    page = crop(frame)
    return (page.count(bytes.fromhex("faf9f5")) > 60000 and
            page.count(bytes.fromhex("17584e")) > 1800 and
            page.count(bytes.fromhex("cc532e")) > 3000)


def block(frame, color, minimum, top=0):
    """Find the visible CSS control by runs of its solid fill, not DOM data."""
    x, y, width, height = PAGE
    pattern = bytes.fromhex(color) * minimum
    rows = []
    for row in range(y+top, y+height):
        start = 3 * (row * canvas.WIDTH + x)
        band = frame[start:start + 3*width]
        left = band.find(pattern)
        if left >= 0:
            right = band.rfind(pattern) + len(pattern)
            rows.append((x+left//3, row, x+right//3))
    if not rows:
        raise RuntimeError(f"Missing page control fill #{color}")
    left, right = min(r[0] for r in rows), max(r[2] for r in rows)
    return left, rows[0][1], right-left, rows[-1][1]-rows[0][1]+1


def chord(monitor, modifier, key):
    for down in (True, False):
        monitor.input({"type": "key", "data": {
            "key": {"type": "qcode", "data": modifier}, "down": down,
        }})
        if down:
            monitor.key(key)


def type_address(monitor, text):
    for char in text:
        if char == ":":
            chord(monitor, "shift", "semicolon")
        else:
            monitor.key({"/": "slash", ".": "dot"}.get(char, char))


def collapsed(frame):
    # At the initial 1280x800 position the compact strip is [2,12,42,6] VU.
    # Check both the empty field and disabled submit control after teardown.
    return (crop(frame, (64, 110, 224, 20)).count(bytes.fromhex("ffffff")) > 2800 and
            crop(frame, (310, 102, 36, 36)).count(bytes.fromhex("c8d6f5")) > 500 and
            not page_visible(frame))


def submit_launcher(monitor, transcript, start, address, *, click=False):
    # Restoring the strip and typing are local. Neither may start a WebView.
    monitor.key("f2")
    monitor.key("f1")
    monitor.click(130, 120)
    type_address(monitor, address)
    records = transcript.read_bytes()[start:]
    if b"Orbit WPE started" in records or b"Orbit submit" in records:
        raise RuntimeError("Closing, restoring or typing started a browser session")
    if click:
        monitor.click(328, 120)
    else:
        monitor.key("ret")


def check_fresh_visit(records, mode):
    boot = f"Orbit WPE started mode={mode}".encode()
    blank = b"action=0 busy=0 back=0 forward=0 result=ok document=0"
    visit = b"Orbit submit id=1 op=navigate"
    # The old renderer may report its final history while closing.
    fresh = records.partition(boot)[2]
    if (records.count(boot) != 1 or records.count(b"Orbit submit") != 1 or
            blank not in fresh or visit not in fresh or b" back=1 " in fresh):
        raise RuntimeError("Expected one fresh WebKit session and exactly one explicit visit")


def exercise(vm, monitor, *, first_page_timeout=25):
    def offset():
        return canvas.SERIAL.stat().st_size

    def capture(name, condition, timeout=12):
        deadline = time.monotonic() + timeout
        monitor.move(1080, 520)
        while True:
            frame = monitor.snapshot(name, 0.35)
            if condition(frame):
                return frame
            if time.monotonic() > deadline:
                raise RuntimeError("Framebuffer did not reach " + name)

    def click_block(frame, color):
        x, y, w, h = block(frame, color, 48)
        monitor.click(x + w//2, y + h//2)

    def changed(a, b, rect):
        return sum(i != j for i, j in zip(crop(a, rect),crop(b, rect)))

    canvas.expect(vm, b"Protocol ready 1280x800 uid=1000", timeout=60)
    canvas.expect(vm, b"AIOS > ")
    canvas.expect(vm, b"Orbit WPE started mode=C", timeout=60)
    monitor.key("f1")
    vm.stdin.write(b"ai status\n")
    canvas.expect(vm, b"cloud=off key=missing")
    capture("01-blank", lambda data: crop(data,(396,472,176,40)).count(bytes.fromhex("295de6")) > 3000)
    if b"Orbit submit" in canvas.SERIAL.read_bytes():
        raise RuntimeError("Orbit navigated before user input")
    start = offset()
    monitor.click(484, 492)
    canvas.expect(vm,b"op=navigate",start)
    first = capture("02-overview",page_visible,first_page_timeout)
    canvas.expect(vm,b"Orbit C frame=",start)
    print("PASS web service frame composited into Orbit and the canvas",flush=True)

    # JavaScript changes a separate orange pipeline node, far from the click.
    node = block(first,"cc532e",80)
    click_block(first,"d5ebe0")
    advanced = capture("03-script",lambda f: page_visible(f) and changed(first,f,node)>40)
    print("PASS page JavaScript changed the buffer label",flush=True)
    x,y,w,h = block(advanced,"ffffff",260,top=node[1]+node[3]-PAGE[1])
    monitor.click(x+35,y+h//2)
    monitor.move(1080,520)
    focused = monitor.snapshot("04-field-focus")
    for key in ("k","g","slash","c"):
        monitor.key(key)
    field = (x+8,y,140,h)
    typed = capture("05-field-input",lambda f: page_visible(f) and changed(focused,f,field)>250)
    print("PASS guest keyboard reached the web text field",flush=True)

    heading = (75,254,704,94)
    start = offset()
    click_block(typed,"17584e")
    canvas.expect(vm,b"busy=0 back=1",start)
    second = capture("06-link",lambda f: page_visible(f) and changed(first,f,heading)>2200)
    start = offset()
    monitor.click(48,164)
    canvas.expect(vm,b"op=back",start)
    canvas.expect(vm,b"forward=1",start)
    previous = capture("07-back",lambda f: page_visible(f) and changed(first,f,heading)<500)
    canvas.compare(second,previous,*heading,"Link and native Back changed the document")

    start = offset()
    monitor.key("f2")
    capture("08-hidden",lambda f: not page_visible(f))
    monitor.key("f1")
    capture("09-restored",lambda f: page_visible(f) and changed(first,f,heading)<500)
    if b"Orbit submit" in canvas.SERIAL.read_bytes()[start:]:
        raise RuntimeError("Hide/restore submitted a new navigation")
    print("PASS F2/F1 keeps the document and produces no browser command",flush=True)

    # Edit the committed root URL. A single Enter must create one navigation.
    start = offset()
    chord(monitor,"ctrl","l")
    monitor.key("end")
    for key in "buffers":
        monitor.key(key)
    monitor.key("ret")
    canvas.expect(vm,b"op=navigate",start)
    final = capture("10-keyboard",lambda f: page_visible(f) and changed(second,f,heading)<500)
    if canvas.SERIAL.read_bytes()[start:].count(b"Orbit submit") != 1:
        raise RuntimeError("Unexpected duplicate browser command")
    print("PASS Ctrl+L, End, address edit and unique submission",flush=True)
    monitor.move(662,485)
    for _ in range(4):
        for down in (True,False):
            monitor.input({"type":"btn","data":{"button":"wheel-down","down":down}})
    capture("11-scroll",lambda f: changed(final,f,heading)>2000)
    print("PASS wheel scrolling changed page pixels",flush=True)
    start = offset()
    vm.stdin.write(b"ai status\n")
    canvas.expect(vm,b"cloud=off key=missing",start)


if __name__ == "__main__":
    canvas.launch = launch
    canvas.main(exercise, mode="orbit")
