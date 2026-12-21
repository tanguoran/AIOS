"""Opt-in Windows Orbit Web test on a temporary disk, without model credentials.

Only W navigates to public HTTPS sites. WA/WB check the unbound startup state.
Run tools/cross/orbit_public_test.py ARCH --mode all from the repository root.
"""
import argparse
import importlib.util
from pathlib import Path
import re
import secrets
import time

from orbit_test_vm import guest
import vm


spec = importlib.util.spec_from_file_location("orbit", "tools/test-orbit.py")
orbit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(orbit)
MODES = ("W", "WA", "WB")
STATE = re.compile(rb"Orbit state seq=\d+ action=(\d+) busy=([01]) back=([01]) "
                   rb"forward=[01] result=(\w+) document=(\d+) after=\d+")


def frame(monitor):
    """Receive one QMP PPM through a local byte pipe. No public page files."""
    import _winapi as win
    name = r"\\.\pipe\aios-orbit-" + secrets.token_hex(16)
    # Reserve the entire 1280x800 RGB frame so QEMU can close before we read.
    capacity = 1280 * 800 * 3 + 128
    flags = win.PIPE_ACCESS_INBOUND | win.FILE_FLAG_FIRST_PIPE_INSTANCE
    pipe = win.CreateNamedPipe(name, flags, 8, 1, 0, capacity, 0, 0)  # PIPE_REJECT_REMOTE_CLIENTS
    try:
        monitor.execute("screendump", filename=name)
        raw, _ = win.ReadFile(pipe, capacity)
    finally:
        win.CloseHandle(pipe)
    magic, dimensions, depth, rgb = raw.split(b"\n", 3)
    if (magic, dimensions, depth) != (b"P6", b"1280 800", b"255") or len(rgb) != 1280*800*3:
        raise RuntimeError("Invalid public browsing framebuffer")
    return rgb


def has_content(before, after):
    # Match tools/test-orbit-web.py. Exclude the toolbar, the local test site,
    # placeholder, spinner and centered error messages from rendering evidence.
    pixels = orbit.crop(after)
    if orbit.page_visible(after) or sum(a != b for a, b in zip(orbit.crop(before), pixels)) < 5000:
        return False
    rows = edges = 0
    stride = orbit.PAGE[2] * 3
    for start in range(0, len(pixels), stride):
        red = pixels[start:start+stride:3]
        if sum(v < 135 for v in red) >= 12 and max(red) > 185:
            rows += 1
            outer = len(red) * 3 // 10
            if sum(v < 135 for v in red[:outer] + red[-outer:]) >= 6:
                edges += 1
    return rows >= 22 and edges >= 10


def difference(a, b):
    return sum(x != y for x, y in zip(orbit.crop(a), orbit.crop(b)))


def check_off(serial):
    reply = serial.command("ai status", "AIOS > ")
    if b"net=ready" not in reply or b"cloud=off key=missing" not in reply:
        raise RuntimeError("Expected a network lease with inference disabled")
    log = serial.path.read_bytes()
    if any(item in log for item in (b"key=loaded", b"cloud=on", b"example.org", b"kernel.org")):
        raise RuntimeError("Unexpected inference state or site identity in console diagnostics")


def submit(monitor, text):
    orbit.chord(monitor, "ctrl", "l")
    for char in text:
        if char == ":":
            orbit.chord(monitor, "shift", "semicolon")
        else:
            monitor.key({"/": "slash", ".": "dot"}.get(char, char))
    monitor.key("ret")


def visit(serial, monitor, action, site, previous, before):
    start = serial.offset()
    submit(monitor, f"https://{site}/")
    serial.wait(f"Orbit submit id={action} op=navigate", start)
    deadline = time.monotonic() + 100
    while time.monotonic() < deadline and serial.process.poll() is None:
        records = serial.path.read_bytes()[start:]
        for match in STATE.finditer(records):
            if int(match[1]) != action:
                continue
            if match[4] != b"ok":
                raise RuntimeError("Public HTTPS load failed: " + match[4].decode("ascii"))
            if match[2] == b"0" and int(match[5]) > previous:
                if previous and match[3] != b"1":
                    raise RuntimeError("Missing browser history after second document")
                # Under TCG the final WebKit paint may trail the idle message.
                # Use a stable pair of nonblank frames as the rejection baseline.
                pixels = frame(monitor)
                time.sleep(1)
                settled = frame(monitor)
                if difference(pixels, settled) < 15000 and has_content(before, settled):
                    if serial.path.read_bytes()[start:].count(b"Orbit submit") != 1:
                        raise RuntimeError("Expected exactly one navigation per Enter")
                    print(f"PASS public HTTPS action={action} document={int(match[5])} pixels", flush=True)
                    return int(match[5]), settled
        time.sleep(.4)
    raise RuntimeError(f"Missing completed public document or new pixels for action {action}")


def manual(serial, monitor):
    serial.wait("Orbit WPE started mode=W")
    serial.command("ai orbit status", "Orbit mode=W private=1")
    monitor.move(1080, 520)
    monitor.key("f1")
    time.sleep(.8)
    before = frame(monitor)
    if b"Orbit submit" in serial.path.read_bytes():
        raise RuntimeError("Unexpected navigation before keyboard input")
    document = 0
    for action, site in enumerate(("example.org", "www.kernel.org"), 1):
        document, before = visit(serial, monitor, action, site, document, before)
    check_off(serial)

    # A typed loopback literal must not navigate or fall through to search.
    start = serial.offset()
    submit(monitor, "127.0.0.1")
    time.sleep(1)
    refused = frame(monitor)
    records = serial.path.read_bytes()[start:]
    if b"Orbit submit" in records or STATE.search(records):
        raise RuntimeError("The refused address triggered a browser action")
    changed = difference(before, refused)
    if changed > 15000:
        raise RuntimeError(f"Public viewport changed after refusal ({changed} color samples)")
    print("PASS loopback refused, active page retained", flush=True)

    start = serial.offset()
    monitor.click(924, 116)
    time.sleep(.9)
    monitor.click(744, 512)
    serial.wait("remaining=0 rss_kib=0 fds=0", start)
    monitor.key("f1")
    serial.wait("Orbit WPE started mode=W", start)
    serial.wait("action=0 busy=0 back=0 forward=0 result=ok document=0", start)
    if b"Orbit submit" in serial.path.read_bytes()[start:]:
        raise RuntimeError("Reopening replayed a navigation")
    print("PASS process cleanup and fresh blank session", flush=True)


def unbound(serial, mode):
    deadline = time.monotonic() + 50
    while time.monotonic() < deadline:
        status = serial.command("ai orbit status", "AIOS > ")
        if b"service=1" in status:
            break
        time.sleep(.25)
    required = (f"mode={mode[-1]} layout=none".encode(), b"public=1", b"service=1", b"bound=0",
                b"actions=0", b"document=0", b"shown_document=0", b"content=0", b"error=none")
    if not all(token in status for token in required):
        raise RuntimeError(f"Expected unbound public Orbit {mode} session")
    serial.command("ask go back in Orbit", "AIOS cannot click inside the browser for you.")
    status = serial.command("ai orbit status", "AIOS > ")
    if not all(token in status for token in required) or b"Orbit submit" in serial.path.read_bytes():
        raise RuntimeError("The denied browser action changed the session")
    print(f"PASS {mode} unbound service, no automatic navigation, browser action denied", flush=True)


def test(arch, mode="W"):
    if mode not in MODES:
        raise ValueError(f"Unknown public Orbit mode {mode}")
    logs = Path("build/logs") / f"orbit-public-{arch}-{mode}"
    with guest(arch, mode, logs=logs) as (_, monitor, serial):
        serial.wait(f"Orbit boot mode={mode}\r")
        serial.wait("AIOS: eth0 ready ip=")
        check_off(serial)
        if mode == "W":
            manual(serial, monitor)
        else:
            unbound(serial, mode)
        check_off(serial)
    print("PASS", logs, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"))
    parser.add_argument("--mode", choices=(*MODES, "all"), default="W")
    options = parser.parse_args()
    for target in vm.ARCHES if options.arch == "all" else [options.arch]:
        for selected in MODES if options.mode == "all" else [options.mode]:
            test(target, selected)
