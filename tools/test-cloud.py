"""Run the guest against local HTTPS, or opt in to a credential-free public probe."""
import argparse
from contextlib import nullcontext
import gzip
import importlib.util
import os
from pathlib import Path
import select
import shutil
import socket
import subprocess
import tempfile
import time

from cloud_fixture import Fixture


spec = importlib.util.spec_from_file_location("canvas_test", Path(__file__).with_name("test-canvas.py"))
canvas = importlib.util.module_from_spec(spec)
spec.loader.exec_module(canvas)
PROMPT = b"AIOS > "


def test_initrd(directory, ca):
    # Linux accepts a sequence of compressed newc archives. Replace exactly one
    # existing trust bundle in RAM, leaving the normal initramfs byte-for-byte intact.
    archive = bytearray()

    def entry(name, content, mode):
        path = name.encode() + b"\0"
        fields = (1, mode, 0, 0, 1, 0, len(content), 0, 0, 0, 0, len(path), 0)
        archive.extend(b"070701" + b"".join(f"{n:08x}".encode() for n in fields) + path)
        archive.extend(b"\0" * (-len(archive) % 4))
        archive.extend(content)
        archive.extend(b"\0" * (-len(archive) % 4))

    entry("etc/ssl/certs/ca-certificates.crt", ca.read_bytes(), 0o100644)
    entry("TRAILER!!!", b"", 0)
    target = directory / "fixture.cpio.gz"
    with target.open("xb") as out, canvas.ROOTFS.open("rb") as original:
        shutil.copyfileobj(original, out)
        out.write(b"\0" * (-out.tell() % 4))
        out.write(gzip.compress(archive, mtime=0))
    return target


def launch(directory, fixture, live=False, *, rtc=None, compat=False, staged=False):
    disk = directory / "objects.img"
    canvas.provision(disk)
    initrd = test_initrd(directory, fixture.ca) if fixture else canvas.ROOTFS
    args = [
        canvas.QEMU, "-nodefaults", "-monitor", "none", "-display", "none",
        "-machine", "virt,accel=hvf", "-cpu", "host", "-smp", "2", "-m", "768",
        *(["-rtc", "base=" + rtc] if rtc else []),
        "-serial", "stdio", "-qmp", f"unix:{directory}/qmp,server=on,wait=off",
        "-kernel", canvas.KERNEL, "-initrd", initrd,
        "-append", "console=ttyAMA0,115200 earlycon=pl011,0x09000000 rdinit=/init "
                   "aios.canvas=protocol aios.net=1 video=1280x800-32 loglevel=7"
                   + (" aios.canvas_policy=compat" if compat else " aios.canvas_policy=staged" if staged else ""),
        "-drive", f"if=none,id=objects,format=raw,file={disk}",
        "-device", "virtio-blk-pci,drive=objects",
        "-netdev", "user,id=nat,ipv6=off", "-device", "virtio-net-pci,netdev=nat,romfile=",
        "-device", "virtio-rng-pci", "-device", "virtio-gpu-pci,xres=1280,yres=800",
        "-device", "qemu-xhci,id=xhci", "-device", "usb-tablet,bus=xhci.0",
        "-device", "usb-mouse,bus=xhci.0",
        "-device", "usb-kbd,bus=xhci.0",
    ]
    if live or fixture:
        args += ["-serial", f"unix:{directory}/port,server=on,wait=off"]
    with tempfile.TemporaryFile(dir=directory) if fixture else nullcontext() as key:
        if fixture:
            key.write(fixture.key.encode() + b"\n")
            key.seek(0)
            args += ["-fw_cfg", f"name=opt/aios/key,file=/dev/fd/{key.fileno()}"]
        return subprocess.Popen(args, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=subprocess.STDOUT, bufsize=0,
                                pass_fds=(key.fileno(),) if fixture else ())


class Serial:
    def __init__(self, vm, fixture):
        self.vm = vm
        self.data = bytearray()
        self.secret = fixture.key.encode() if fixture else None
        self.hidden = False

    def send(self, line):
        start = len(self.data)
        self.vm.stdin.write(line.encode() + b"\n")
        return start

    def wait(self, start, *tokens, timeout=15):
        deadline = time.monotonic() + timeout
        while True:
            if self.secret and self.secret in self.data:
                raise RuntimeError("Credential echoed. Suppressing serial log.")
            if b"Kernel panic" in self.data or b"Oops:" in self.data:
                raise RuntimeError("Guest kernel failure")
            if all(self.data.find(token, start) >= 0 for token in tokens):
                return self.data[start:]
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.vm.stdout], [], [], left)[0]:
                break
            chunk = os.read(self.vm.stdout.fileno(), 65536)
            if not chunk:
                break
            self.data.extend(chunk)
        missing = [s for s in tokens if self.data.find(s, start) < 0]
        raise RuntimeError(f"Missing serial output {missing!r}")

    def command(self, text, *expected, timeout=15):
        reply = self.wait(self.send(text), PROMPT, timeout=timeout)
        for token in expected:
            if token.encode() not in reply:
                raise RuntimeError(f"{text}: missing {token!r}")
        print("PASS", text, *expected, flush=True)
        return reply

    def save(self, name):
        # No stdout tee, even on failure. An interrupted hidden prompt or an
        # actual echo must never produce a transcript containing a credential.
        if self.hidden or (self.secret and self.secret in self.data):
            return
        log = canvas.LOGS / f"{name}-serial.log"
        log.write_bytes(self.data)
        print("Serial log:", log, flush=True)


def inject(directory, key, expected):
    with socket.socket(socket.AF_UNIX) as port:
        port.settimeout(5)
        port.connect(str(directory / "port"))
        with port.makefile("rb") as reader:
            for request, response in ((b"AIOS-HELLO", b"AIOS-READY"), (b"AIOS-KEY "+key, expected)):
                port.sendall(request+b"\n")
                if reader.readline(320) != response+b"\n":
                    raise RuntimeError("Secondary serial handshake failed")


def live_visual(serial, question):
    import re
    start = serial.send("ask " + question)
    reply = serial.wait(start, PROMPT, timeout=135)
    inspected = reply.find(b"[canvas_inspect ok]")
    committed = reply.find(b"[canvas_apply committed]", inspected + 1)
    done = re.search(rb"\nAI done\. tools=[0-9]+\r?\nAIOS > $", reply)
    if inspected < 0 or committed < 0 or not done or committed >= done.start():
        # Only fixed markers may leave the in-memory transcript, even on failure.
        markers = (b"[system_time ok]", b"[canvas_discover ok]", b"[canvas_inspect ok]",
                   b"[canvas_apply suppressed]", b"[canvas_apply rejected]",
                   b"[canvas_apply unchanged]", b"[canvas_apply committed]",
                   b"AI done.", b"AI error:", b"AI cancelled.")
        status = " ".join(tag.decode() for tag in markers if tag in reply)
        raise RuntimeError("Incomplete live visual sequence: " + (status or "no markers"))


def check_clock(pixels):
    # Check the native clock at (116, 15, 36, 20) VU, projected at 8 px/VU.
    # Both the blue sky and the white time glyphs must appear, not just a reply.
    sky = digits = 0
    for y in range(120, 280):
        for x in range(928, 1216):
            i = (y * canvas.WIDTH + x) * 3
            r, g, b = pixels[i:i + 3]
            sky += r < 80 and g < 120 and b > g + 40
            if 944 <= x < 1080 and 168 <= y < 210:
                digits += min(r, g, b) > 235
    if sky < 30000 or digits < 300:
        raise RuntimeError("Native clock missing from the framebuffer.")


def select_second_tab(monitor, first, name):
    # The model can supply two, three or four tabs. At 47 VU the first
    # tab is still selected only in the two-tab layout.
    def selected(x, pixels):
        blue = 0
        # Sample the top and bottom padding to avoid the label glyphs.
        for y in (202, 203, 204, 243, 244, 245):
            i = 3*(canvas.WIDTH*y+x*8)
            r, g, b = pixels[i:i+3]
            blue += r < 90 and g < 130 and b > 200
        return blue >= 4

    if not selected(16, first):
        raise RuntimeError("Missing first comparison tab")
    second = 78 if selected(47, first) else 47
    monitor.click(second*8, 28*8)
    monitor.move(200, 100)
    changed = monitor.snapshot(name)
    if selected(16, changed) or not selected(second, changed):
        raise RuntimeError("Second comparison tab did not activate")
    # Compare just the detail area, excluding tab highlights and pointer movement.
    canvas.compare(first, changed, 12*8, 33*8, 88*8, 18*8, "comparison detail changes locally")
    return changed


def live_clock(serial, monitor, directory):
    from credentials import read_key
    try:
        serial.secret = read_key()
    except (Exception, SystemExit):
        raise RuntimeError("Live credential unavailable.") from None
    inject(directory, serial.secret, b"AIOS-OK")
    serial.command("ai status", "cloud=on key=loaded", "turns=0 share=off")
    # Both questions exercise natural language, without a tool recipe or coordinates.
    live_visual(serial, "show me the time")
    clock = monitor.snapshot("cloud-live-clock")
    check_clock(clock)
    print("PASS live DeepSeek inspect, commit, final answer and native clock", flush=True)
    live_visual(serial, "compare Linux pipes and shared memory for local IPC")
    comparison = monitor.snapshot("cloud-live-comparison")
    canvas.compare(clock, comparison, 64, 120, 768, 312, "live IPC comparison on the left")
    check_clock(comparison)
    check_clock(select_second_tab(monitor, comparison, "cloud-live-comparison-second"))
    print("PASS live DeepSeek interactive IPC comparison with clock preserved", flush=True)
    serial.command("ai off", "Cloud off. Key and history cleared.")
    serial.command("ai status", "cloud=off key=missing", "turns=0 share=off")


def exercise(serial, monitor, fixture, directory, live):
    serial.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=", PROMPT, timeout=40)
    if any(tag in serial.data for tag in (b"invalid option", b"evdev permission", b"input timeout")):
        raise RuntimeError("Guest device initialization failed")
    run = serial.command
    run("ai status", "net=ready ip=", "cloud=off key=" + ("loaded" if fixture else "missing"),
        "endpoint=https://api.deepseek.com")
    if live:
        live_clock(serial, monitor, directory)
        return
    if not fixture:
        run("ai probe", "TLS verified HTTP 401", timeout=55)
        return

    inject(directory, serial.secret, b"AIOS-DENIED")
    # Keep the pointer fixed across framebuffer comparisons. Only the 6-VU
    # toolbar may change independently of the scene (network, time, etc.).
    vu = canvas.WIDTH // 160
    orb_x, orb_y = 80*vu, 95*vu
    work = slice(3*canvas.WIDTH*6*vu, None)
    monitor.move(200, 100)
    home = monitor.snapshot("cloud-home", 0.8)
    # Check the old header and footer for residual labels on the pale grid.
    if min(home[:work.start]) >= 150 or min(home[work.start:3*canvas.WIDTH*11*vu]) < 180:
        raise RuntimeError("Expected a single compact toolbar at the top")
    for y in range(88*vu, canvas.HEIGHT):
        row = y*canvas.WIDTH
        if (min(home[3*row:3*(row+40*vu)]) < 180 or
                min(home[3*(row+120*vu):3*(row+canvas.WIDTH)]) < 180):
            raise RuntimeError("Unexpected controls or status labels in the lower corners")
    # Require a visible blue orb even if its hit target happens to work.
    blue = 0
    for y in range(orb_y-3*vu, orb_y+3*vu):
        for x in range(orb_x-3*vu, orb_x+3*vu):
            i = 3*(y*canvas.WIDTH+x)
            blue += home[i+2]-home[i] > 40
    if blue < 3*vu*vu:
        raise RuntimeError("Missing floating input orb")
    monitor.key("r")
    if monitor.snapshot("cloud-home-after-r")[work] != home[work]:
        raise RuntimeError("R unexpectedly populated the empty canvas")
    print("PASS blank home screen and inactive restore shortcut", flush=True)
    monitor.click(orb_x, orb_y)
    monitor.move(200, 100)
    empty = monitor.snapshot("cloud-entry")
    for key in "how do pipes work with shared memory":
        monitor.key("spc" if key == " " else key)
    draft = monitor.snapshot("cloud-draft")
    # Sample outside the resting orb and then beyond the empty field.
    canvas.compare(home, empty, orb_x-14*vu, orb_y-3*vu, 9*vu, 6*vu, "orb opens")
    canvas.compare(empty, draft, orb_x+16*vu, orb_y-3*vu, 16*vu, 6*vu, "entry grows")
    monitor.key("esc")
    collapsed = monitor.snapshot("cloud-collapsed")
    if home[work] != collapsed[work]:
        raise RuntimeError("Orb failed to retract")
    print("PASS orb retracts without changing the scene", flush=True)
    endpoint = f"https://10.0.2.2:{fixture.port}"
    run("ai endpoint " + endpoint, "Endpoint changed. Key and history cleared.")
    run("ai status", "cloud=off key=missing", "endpoint=" + endpoint)
    if b"ai local" in run("ai help", "ask TEXT", "ai json QUESTION"):
        raise RuntimeError("Help still advertises offline questions")
    before = len(fixture.events)
    reply = run("ask show me the time", "Inference unavailable. Connect a model.")
    if len(fixture.events) != before or b"CP apply " in reply:
        raise RuntimeError("A disabled question reached the provider or changed the canvas")
    run("ai status", "cloud=off key=missing", "turns=0 share=off")
    serial.wait(serial.send("ai key"), b"API key (hidden, session only): ")
    serial.hidden = True
    serial.wait(serial.send(fixture.key), b"Key loaded for " + endpoint.encode(), PROMPT)
    serial.hidden = False
    print("PASS hidden key entry", flush=True)
    run("ai on", "Cloud on:", endpoint)
    run("ai probe", "TLS verified HTTP 401")
    run("ask compare without charts", "[canvas_apply suppressed]", "Text only.", "AI done. tools=1")
    run("ask compare two queues", "First answer.", "AI error: http http=503")
    run("ai status", "turns=0 share=off")
    run("ask draw", "[canvas_inspect ok]", "[canvas_apply committed]", "Canvas ready.", "AI done. tools=2")
    card = monitor.snapshot("cloud-card")
    canvas.compare(home, card, 80, 136, 460, 100, "AI-created note")
    # A real note makes an unintended clear observable, even on a mostly empty canvas.
    for x in (80, 144, 208, 272):
        monitor.click(x, 736)
    monitor.move(200, 100)
    if monitor.snapshot("cloud-card-after-clicks")[work] != card[work]:
        raise RuntimeError("A removed button changed the canvas")
    print("PASS former control positions leave the note and canvas unchanged", flush=True)
    run("ask time", "[system_time ok]", "Clock ready.", "AI done. tools=1")
    run("ask status", "[system_status denied]", "Access denied.")
    run("ai share status", "Storage state permitted for next question only.")
    run("ask status", "[system_status ok]", "Access granted.")
    run("ask status", "[system_status denied]", "Access denied.")
    run("ask unknown", "[unknown rejected]", "Blocked.")
    run("ask remember", "Blue.", "AI done. tools=0")
    run("ask recall", "Blue.", "AI done. tools=0")
    run("ai status", "turns=2 share=off")
    run("ai forget", "History cleared.")
    run("ask fresh", "Blue.", "AI done. tools=0")
    run("ai share status", "Storage state permitted")
    run("ai local time", "Invalid AI command or cloud disabled. Type ai help.")
    run("ai status", "turns=1 share=off")
    run("ai json json", '{"ok":true}', "AI done. tools=0")
    run("ask bad", "AI error: http http=401")
    run("ask broken", "AI error: protocol")
    run("ai timeout 1200", "Timeout updated.")
    run("ask slow", "AI error: timeout", timeout=5)
    run("ai timeout 15000", "Timeout updated.")
    run("ask show me the time", "[system_time ok]", "[canvas_inspect ok]",
        "[canvas_apply committed]", "Clock displayed.", "AI done. tools=3")
    check_clock(monitor.snapshot("cloud-reviewed-clock"))
    run("ai status", "turns=1 share=off")
    monitor.key("c")
    run("ai visuals on", "Canvas assistance enabled.")
    run("ask compare pipes and shared memory", "[canvas_inspect ok]", "[canvas_apply committed]",
        "Comparison ready.", "AI done. tools=2")
    trace = fixture.events.copy()
    pipes = monitor.snapshot("cloud-explorer-pipes")
    canvas.compare(home, pipes, 8*8, 15*8, 96*8, 39*8, "comparison card appears")
    select_second_tab(monitor, pipes, "cloud-explorer-shared")
    monitor.click(34*8, 28*8)
    monitor.move(200, 100)
    restored = monitor.snapshot("cloud-explorer-restored")
    for row in range(33*8, 51*8):
        body = slice(3*(1280*row+12*8), 3*(1280*row+100*8))
        if pipes[body] != restored[body]:
            raise RuntimeError("First comparison detail was not restored")
    if fixture.events != trace or fixture.errors:
        raise RuntimeError("Unexpected HTTPS activity during local tab changes")
    print("PASS comparison tabs restore details without network requests", flush=True)
    run("ai status", "turns=1 share=off")
    serial.wait(serial.send("ask cancel"), b"Waiting")
    run("ai cancel", "AI cancelled.", timeout=3)
    serial.wait(serial.send("ask cancel"), b"Waiting")
    run("ai off", "Cloud off.", timeout=3)
    # Disabling cloud revokes permission immediately. Wipe after the worker exits.
    deadline = time.monotonic() + 5
    while True:
        reply = serial.wait(serial.send("ai status"), PROMPT, timeout=3)
        if b"cloud=off key=missing" in reply:
            break
        if b"cloud=off key=clearing" not in reply or time.monotonic() >= deadline:
            raise RuntimeError("Cloud session did not stop after cancellation")
        time.sleep(0.15)
    run("ai status", "cloud=off key=missing", "turns=0 share=off")
    expected = ["models", "private:attempt", "private:suppressed", "review:draft", "review:unavailable",
                "draw:inspect", "draw:apply", "draw:committed", "time", "time:ok",
                "status", "status:denied", "status", "status:ok", "status", "status:denied",
                "unknown", "unknown:blocked", "remember", "recall", "fresh", "json",
                "bad", "broken", "slow", "clock:time", "clock:text", "review:inspect",
                "review:apply", "review:committed", "explorer:inspect", "explorer:apply",
                "explorer:committed", "cancel", "cancel"]
    if fixture.errors or fixture.events != expected:
        raise RuntimeError(f"Unexpected HTTPS trace {fixture.events!r}, errors {fixture.errors!r}")
    print("PASS HTTPS tool sequence, timeout, cancellation and credential removal", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--online", action="store_true",
                        help="probe the public DeepSeek endpoint without credentials or mock CA")
    parser.add_argument("--live", action="store_true",
                        help="run billable DeepSeek clock and IPC comparison checks with the private local key")
    args = parser.parse_args()
    online = args.online or args.live
    canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with nullcontext() if online else Fixture(directory) as fixture:
            with launch(directory, fixture, args.live, compat=bool(fixture)) as vm:
                serial = Serial(vm, fixture)
                try:
                    with socket.socket(socket.AF_UNIX) as sock:
                        canvas.connect(vm, sock, directory / "qmp")
                        with sock.makefile("rwb") as pipe:
                            exercise(serial, canvas.Monitor(pipe), fixture, directory, args.live)
                    serial.wait(serial.send("poweroff"), b"Powering off...", b"EXT4-fs (vda): re-mounted",
                                b" ro.", b"Power down")
                    if vm.wait(timeout=10) != 0:
                        raise RuntimeError("QEMU exited with an error")
                finally:
                    if vm.poll() is None:
                        vm.kill()
                    if not args.live:
                        serial.save("cloud-online" if online else "cloud")


if __name__ == "__main__":
    main()
