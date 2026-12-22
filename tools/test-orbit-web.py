"""Opt-in live HTTPS check for Orbit Web on one disposable ARM64 QEMU guest.

Run python3 -B tools/test-orbit-web.py from the repository root. Only the
guest visits the two public sites. There is no key channel, model call, UTM
connection, page script injection or replay of drawing commands.
"""

import argparse
import importlib.util
from pathlib import Path
import re
import subprocess
import time

from data_disk import provision


def module(name):
    spec = importlib.util.spec_from_file_location(name.replace("-", "_"), Path(__file__).with_name(name+".py"))
    result = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(result)
    return result


orbit = module("test-orbit")
images = module("utm-orbit")
canvas = orbit.canvas
canvas.LOGS = Path("build/logs/orbit-web")
canvas.SERIAL = canvas.LOGS / "orbit-web-serial.log"
STATE = re.compile(rb"Orbit state seq=\d+ action=(\d+) busy=([01]) back=([01]) "
                   rb"forward=[01] result=(\w+) document=(\d+) after=\d+")


def launch(directory, log, mode, rtc):
    for name, checksum in images.manifest().items():
        if images.digest(images.BUILD / name) != checksum:
            raise RuntimeError(f"Orbit Web image checksum mismatch: {name}")
    disk = directory / "objects.img"
    provision(disk)
    # One console only. User networking allows outbound HTTPS with no host
    # port forwarding. Both boot images and the web volume are read-only.
    return subprocess.Popen([
        canvas.QEMU, "-nodefaults", "-display", "none", "-monitor", "none",
        "-machine", "virt,accel=hvf", "-cpu", "host", "-smp", "2", "-m", "2048",
        "-serial", "stdio", "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
        "-kernel", images.BUILD / "Image", "-initrd", images.BUILD / "rootfs.cpio.gz",
        # The shutdown check needs KERN_INFO for the read-only remount.
        "-append", images.utm.args.replace("loglevel=6", "loglevel=7") + " aios.net=1 aios.orbit=W",
        "-drive", f"if=none,id=objects,format=raw,file={disk}",
        "-device", "virtio-blk-pci,drive=objects",
        "-drive", f"if=none,id=web,format=raw,readonly=on,file={images.BUILD / 'web.img'}",
        "-device", "virtio-blk-pci,drive=web",
        "-netdev", "user,id=nat,ipv6=off", "-device", "virtio-net-pci,netdev=nat,romfile=",
        "-device", "virtio-rng-pci", "-device", "virtio-gpu-pci,xres=1280,yres=800",
        "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0",
        "-device", "usb-kbd,bus=xhci.0",
    ], stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0)


def verify_private(vm):
    for command, expected in ((b"ai status", b"cloud=off key=missing"),
                              (b"ai orbit status", b"Orbit mode=W private=1")):
        start = canvas.SERIAL.stat().st_size
        vm.stdin.write(command+b"\n")
        canvas.expect(vm, expected, start)
        canvas.expect(vm, b"AIOS > ", start)
    if any(token in canvas.SERIAL.read_bytes() for token in (b"key=loaded", b"cloud=on")):
        raise RuntimeError("Inference must remain disabled throughout the Web run")


def wait_commit(vm, start, action, previous):
    deadline = time.monotonic() + 55
    while time.monotonic() < deadline and vm.poll() is None:
        records = canvas.SERIAL.read_bytes()[start:]
        if b"Kernel panic" in records or b"Oops:" in records:
            raise RuntimeError("Kernel failure during public browsing")
        for match in STATE.finditer(records):
            if int(match[1]) != action:
                continue
            if match[4] != b"ok":
                raise RuntimeError("Orbit Web load failed: "+match[4].decode("ascii"))
            if match[2] == b"0" and int(match[5]) > previous:
                if previous and match[3] != b"1":
                    raise RuntimeError("The first page was not retained in history")
                return int(match[5])
        time.sleep(.1)
    raise RuntimeError(f"No completed document for action {action}. See {canvas.SERIAL}")


def has_content(before, frame):
    # Inspect only the web viewport. A toolbar, a spinner, a flat fill or a
    # changed address is insufficient evidence of a rendered document.
    page = orbit.crop(frame)
    if orbit.page_visible(frame):
        return False
    if sum(a != b for a, b in zip(orbit.crop(before), page)) < 5000:
        return False
    rows = outer = 0
    stride = orbit.PAGE[2]*3
    for start in range(0, len(page), stride):
        red = page[start:start+stride:3]
        if sum(value < 135 for value in red) >= 12 and max(red) > 185:
            rows += 1
            # The native loading and error messages are centered. Require
            # independent text or page decoration outside that narrow area.
            edge = len(red)*3//10
            if sum(value < 135 for value in red[:edge]+red[-edge:]) >= 6:
                outer += 1
    return rows >= 22 and outer >= 10


def visit(vm, monitor, host, action, previous, before, *, launcher_start=None):
    if launcher_start is None:
        orbit.chord(monitor, "ctrl", "l")
        orbit.type_address(monitor, f"https://{host}/")
        start = canvas.SERIAL.stat().st_size
        monitor.key("ret")
        name = f"{action:02}-{host}"
    else:
        start = launcher_start
        orbit.submit_launcher(monitor, canvas.SERIAL, start, f"https://{host}/")
        canvas.expect(vm, b"Orbit WPE started mode=W", start, timeout=30)
        name = "05-reopened"
    canvas.expect(vm, f"Orbit submit id={action} op=navigate".encode(), start)
    document = wait_commit(vm, start, action, previous)
    deadline = time.monotonic()+12
    while True:
        frame = monitor.snapshot(name, .5)
        if has_content(before, frame):
            break
        if time.monotonic() >= deadline:
            raise RuntimeError(f"No new document pixels for {host}")
    if canvas.SERIAL.read_bytes()[start:].count(b"Orbit submit") != 1:
        raise RuntimeError("One keyboard submission must produce one navigation")
    print(f"PASS HTTPS {host} document={document} with new viewport pixels", flush=True)
    return document, frame


def exercise(vm, monitor):
    for token in (b"Protocol ready 1280x800 uid=1000", b"AIOS > ", b"AIOS: eth0 ready ip=",
                  b"Orbit WPE started mode=W"):
        canvas.expect(vm, token, timeout=60)
    verify_private(vm)
    monitor.move(1080, 520)
    monitor.key("f1")
    blank = frame = monitor.snapshot("00-start")
    if b"Orbit submit" in canvas.SERIAL.read_bytes():
        raise RuntimeError("Unexpected automatic navigation")
    document = 0
    for action, host in enumerate(("example.org", "www.kernel.org"), start=1):
        document, frame = visit(vm, monitor, host, action, document, frame)
    verify_private(vm)

    # Submit a forbidden destination. The displayed document and its history
    # must survive. Neither the network service nor search should see a request.
    start = canvas.SERIAL.stat().st_size
    orbit.chord(monitor, "ctrl", "l")
    for char in "127.0.0.1":
        monitor.key("dot" if char == "." else char)
    monitor.key("ret")
    blocked = monitor.snapshot("03-refused", .6)
    if b"Orbit submit" in canvas.SERIAL.read_bytes()[start:]:
        raise RuntimeError("Loopback was navigated or disclosed as a search")
    if sum(a != b for a, b in zip(orbit.crop(frame), orbit.crop(blocked))) > 15000:
        raise RuntimeError("Refusing the destination replaced the active document")
    print("PASS loopback refused without navigation or search", flush=True)

    start = canvas.SERIAL.stat().st_size
    monitor.click(924, 116)
    time.sleep(.45)
    monitor.click(744, 512)
    canvas.expect(vm, b"remaining=0 rss_kib=0 fds=0", start, timeout=25)
    if not orbit.collapsed(monitor.snapshot("04-collapsed", .6)):
        raise RuntimeError("Missing empty address field after closing Orbit")
    visit(vm, monitor, "example.org", 1, 0, blank, launcher_start=start)
    orbit.check_fresh_visit(canvas.SERIAL.read_bytes()[start:], "W")
    verify_private(vm)
    if any(token in canvas.SERIAL.read_bytes() for token in (b"example.org", b"kernel.org")):
        raise RuntimeError("Website identity appeared on the guest console")
    print("PASS fresh HTTPS session, no navigation replay or URL diagnostics", flush=True)


if __name__ == "__main__":
    argparse.ArgumentParser(description=__doc__).parse_args()
    canvas.launch = launch
    canvas.main(exercise, mode="orbit-web")
