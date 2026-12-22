"""Drive the native Canvas through QEMU's USB devices and retain the actual frames."""

import json
from contextlib import suppress
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from data_disk import provision


QEMU = Path(".cache/qemu/bin/qemu-system-aarch64")
KERNEL = Path("out/images/Image")
ROOTFS = Path("out/images/rootfs.cpio.gz")
LOGS = Path("build/logs")
SERIAL = LOGS / "canvas-serial.log"
WIDTH, HEIGHT = 1280, 800


def launch(directory, log, mode="1", rtc=None):
    disk = directory / "objects.img"
    provision(disk)
    return subprocess.Popen([
        QEMU, "-nodefaults", "-nic", "none", "-display", "none", "-monitor", "none",
        "-machine", "virt,accel=hvf", "-cpu", "host", "-smp", "2", "-m", "512",
        *(["-rtc", "base=" + rtc] if rtc else []),
        "-serial", "stdio", "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
        "-kernel", KERNEL, "-initrd", ROOTFS,
        "-append", "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init "
                   f"aios.canvas={mode} video=1280x800-32 loglevel=7",
        "-drive", f"if=none,id=objects,format=raw,file={disk}",
        "-device", "virtio-blk-pci,drive=objects",
        "-device", "virtio-gpu-pci,xres=1280,yres=800",
        "-device", "qemu-xhci,id=xhci",
        "-device", "usb-tablet,bus=xhci.0",
        "-device", "usb-kbd,bus=xhci.0",
    ], stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0)


def expect(vm, token, start=0, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        data = SERIAL.read_bytes()
        if b"Kernel panic" in data or b"Oops:" in data:
            raise RuntimeError(f"Kernel failure. See {SERIAL}")
        if token in data[start:]:
            print("PASS", token.decode(), flush=True)
            return
        if vm.poll() is not None:
            break
        time.sleep(0.05)
    raise RuntimeError(f"Missing {token!r}. See {SERIAL}. Last output: {data[-500:]!r}")


def connect(vm, sock, path):
    sock.settimeout(5)
    for _ in range(100):
        try:
            sock.connect(str(path))
            return
        except (FileNotFoundError, ConnectionRefusedError):
            if vm.poll() is not None:
                break
            time.sleep(0.05)
    raise RuntimeError(f"QMP unavailable. See {SERIAL}")


class Monitor:
    def __init__(self, pipe, *, resolution=(WIDTH, HEIGHT)):
        self.pipe = pipe
        self.width, self.height = resolution
        if "QMP" not in json.loads(pipe.readline()):
            raise RuntimeError("Expected QMP greeting")
        self.execute("qmp_capabilities")

    def execute(self, command, **arguments):
        request = {"execute": command, "arguments": arguments}
        self.pipe.write(json.dumps(request).encode() + b"\n")
        self.pipe.flush()
        while True:
            result = json.loads(self.pipe.readline())
            if "event" in result:
                continue
            if "error" in result:
                raise RuntimeError(f"{command}: {result['error']}")
            return result["return"]

    def input(self, *events):
        self.execute("input-send-event", events=list(events))
        time.sleep(0.05)

    def move(self, x, y):
        self.input(*(
            {"type": "abs", "data": {"axis": axis, "value": round(32767 * pos / (span - 1))}}
            for axis, pos, span in (("x", x, self.width), ("y", y, self.height))
        ))

    def button(self, down):
        self.input({"type": "btn", "data": {"button": "left", "down": down}})

    def click(self, x, y):
        self.move(x, y)
        self.button(True)
        self.button(False)

    def key(self, code):
        for down in (True, False):
            self.input({"type": "key", "data": {
                "key": {"type": "qcode", "data": code}, "down": down,
            }})

    def pixels(self, ppm):
        magic, size, depth, data = ppm.split(b"\n", 3)
        expected = f"{self.width} {self.height}".encode()
        # Some QEMU builds dump the last up-to-three alignment bytes of
        # each RGB scanline (for example, 1366 * 3 stored at pitch 4100).
        row = self.width * 3
        pitch, tail = divmod(len(data), self.height)
        if ((magic, size, depth) != (b"P6", expected, b"255") or tail or
                pitch not in (row, (row + 3) & ~3)):
            raise RuntimeError(f"Unexpected framebuffer {size!r}, expected {expected!r}")
        if row == pitch:
            return data
        return b"".join(data[start:start+row] for start in range(0, len(data), pitch))

    def snapshot(self, name, delay=0.4):
        time.sleep(delay)
        path = LOGS / f"canvas-{name}.ppm"
        self.execute("screendump", filename=str(path))
        if Path("/usr/bin/sips").is_file():
            subprocess.run(["/usr/bin/sips", "-s", "format", "png", path,
                            "--out", path.with_suffix(".png")],
                           stdout=subprocess.DEVNULL, check=True, timeout=10)
        data = self.pixels(path.read_bytes())
        print("Captured", path, flush=True)
        return data


def compare(before, after, x, y, width, height, label, *, frame_width=WIDTH):
    changed = 0
    for row in range(y, y + height):
        i = (row * frame_width + x) * 3
        j = i + 3 * width
        changed += sum(a != b for a, b in zip(before[i:j], after[i:j]))
    if changed < 1000:
        raise RuntimeError(f"Not enough pixel changes: {label}")
    print("PASS", label, flush=True)


def exercise(vm, monitor):
    expect(vm, b"Canvas ready", timeout=30)
    home = monitor.snapshot("home", 1.4)
    if home.count(home[:3]) == WIDTH * HEIGHT:
        raise RuntimeError("Blank framebuffer")
    expect(vm, b"AIOS > ")
    expect(vm, b"QEMU USB Tablet")
    expect(vm, b"QEMU USB Keyboard")
    expect(vm, b"setting system clock to")
    vm.stdin.write(b"status\n")
    expect(vm, b"storage=ready")

    start = SERIAL.stat().st_size
    monitor.click(827, 248)
    expect(vm, b"Canvas check=3 saved=1", start)
    vm.stdin.write(b"get canvas_checks\n")
    expect(vm, b"canvas_checks 1 3", start)
    checked = monitor.snapshot("checked")

    # Drag the photo, then compare a patch away from the pointer and video.
    monitor.move(380, 350)
    monitor.button(True)
    for step in range(1, 9):
        monitor.move(380 + 10 * step, 350 + 6 * step)
    monitor.button(False)
    moved = monitor.snapshot("dragged")
    compare(checked, moved, 180, 310, 150, 200, "photo drag")

    start = SERIAL.stat().st_size
    monitor.key("r")
    expect(vm, b"Canvas layout=", start)
    monitor.snapshot("layout", 1.4)

    start = SERIAL.stat().st_size
    monitor.key("spc")
    expect(vm, b"Canvas play=1", start)
    playing = monitor.snapshot("video")
    later = monitor.snapshot("video-next")
    compare(playing, later, 175, 166, 265, 120, "video playback")
    start = SERIAL.stat().st_size
    monitor.key("spc")
    expect(vm, b"Canvas play=0", start)

    # The same object data survives a change of view and a complete guest reboot.
    monitor.key("0")
    monitor.move(700, 700)
    base = monitor.snapshot("restored")
    monitor.click(1122, 46)
    monitor.click(1143, 174)
    monitor.snapshot("settings")
    monitor.key("esc")
    monitor.move(700, 700)
    coarse = monitor.snapshot("coarse")
    compare(base, coarse, 75, 174, 285, 88, "grain control")
    for y in range(322, 520):
        offset = (y * WIDTH + 195) * 3
        if base[offset:offset + 1200] != coarse[offset:offset + 1200]:
            raise RuntimeError("Changing grain resampled the image")
    print("PASS grain preserves photo detail", flush=True)
    monitor.click(653, 278)
    focused = monitor.snapshot("focused")
    compare(coarse, focused, 250, 325, 300, 180, "photo focus")
    monitor.key("esc")
    monitor.key("right")
    monitor.move(670, 701)
    monitor.snapshot("sunrise")
    monitor.key("c")
    cleared = monitor.snapshot("clear")
    compare(base, cleared, 200, 300, 300, 180, "clear board")
    monitor.key("c")
    start = SERIAL.stat().st_size
    vm.stdin.write(b"reboot\n")
    expect(vm, b"Rebooting...", start)
    expect(vm, b"Canvas ready 1280x800 uid=1000 checks=3 core=1", start, timeout=35)
    monitor.move(671, 702)
    monitor.snapshot("reboot", 1.35)


def shutdown(vm):
    start = SERIAL.stat().st_size
    vm.stdin.write(b"poweroff\n")
    expect(vm, b"Powering off...", start)
    expect(vm, b"EXT4-fs (vda): re-mounted", start)
    expect(vm, b" ro.", start)
    expect(vm, b"Power down", start)
    if vm.wait(timeout=10) != 0:
        raise RuntimeError(f"QEMU exited with an error. See {SERIAL}")


def main(scenario=exercise, mode="1", rtc=None):
    LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp, SERIAL.open("wb", buffering=0) as log:
        directory = Path(tmp)
        with launch(directory, log, mode, rtc) as vm:
            try:
                with socket.socket(socket.AF_UNIX) as sock:
                    connect(vm, sock, directory / "qmp")
                    with sock.makefile("rwb") as pipe:
                        monitor = Monitor(pipe)
                        try:
                            scenario(vm, monitor)
                        except Exception:
                            # Retain diagnostics even when the guest never reaches Canvas.
                            with suppress(Exception):
                                monitor.snapshot("failure" if mode == "1" else f"{mode}-failure", 0)
                            if vm.poll() is None and b"AIOS > " in SERIAL.read_bytes():
                                with suppress(Exception):
                                    shutdown(vm)
                            raise
                        shutdown(vm)
            finally:
                if vm.poll() is None:
                    vm.kill()
    print("PASS native Canvas. Serial log:", SERIAL)


if __name__ == "__main__":
    main()
