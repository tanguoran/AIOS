"""Verify the native Canvas Protocol demo against a disposable ext4 disk."""

import importlib.util
from pathlib import Path


# Load a private copy so its serial log stays separate from the original test.
spec = importlib.util.spec_from_file_location("canvas_test", Path(__file__).with_name("test-canvas.py"))
canvas = importlib.util.module_from_spec(spec)
spec.loader.exec_module(canvas)
canvas.SERIAL = canvas.LOGS / "protocol-serial.log"


def exercise(vm, monitor):
    def offset():
        return canvas.SERIAL.stat().st_size

    def frame(name, delay=0.4):
        return monitor.snapshot("protocol-" + name, delay)

    def check_moves(start, expected=None):
        if expected:
            canvas.expect(vm, expected, start)
        moves = [line for line in canvas.SERIAL.read_bytes()[start:].splitlines()
                 if line.startswith(b"CP move ")]
        if moves != ([expected] if expected else []):
            raise RuntimeError(f"Unexpected drag commits: {moves!r}")

    def ready(enabled, start=0):
        message = f"Protocol ready 1280x800 uid=1000 alarm={enabled} minute=420 rev={enabled} core=1"
        canvas.expect(vm, message.encode(), start, timeout=35)
        canvas.expect(vm, b"AIOS > ", start)

    ready(0)
    home = frame("home", 1.4)
    if home.count(home[:3]) == canvas.WIDTH * canvas.HEIGHT:
        raise RuntimeError("Blank protocol framebuffer")
    vm.stdin.write(b"status\n")
    canvas.expect(vm, b"storage=ready")

    # Questions must never operate the lab's native controls without a model.
    for question in ("东京现在几点", "为何新版预览变慢", "只讲不画", "展开这里", "如果等待只有 6 ms"):
        start = offset()
        vm.stdin.write(("ask " + question + "\n").encode())
        canvas.expect(vm, b"Inference unavailable. Connect a model.", start)
        reply = canvas.SERIAL.read_bytes()[start:]
        if any(event in reply for event in (b"CP apply ", b"CP detail=", b"CP preview ")):
            raise RuntimeError("A question changed the offline protocol demo")

    def press(key, expected):
        start = offset()
        monitor.key(key)
        canvas.expect(vm, expected, start)

    press("v", b"status=committed")
    quiet = frame("quiet")
    canvas.compare(home, quiet, 120, 300, 600, 200, "suppression")
    monitor.key("v")
    start = offset()
    monitor.click(69*8, 92*8)  # Native analysis button in the 0.1 dock.
    canvas.expect(vm, b"status=committed", start)
    press("d", b"CP detail=1")
    press("right", b"CP preview wait=7 total=26 source=35")
    press("left", b"CP preview wait=6 total=25 source=35")
    press("d", b"CP detail=0")

    # The detail shortcut uses the selected segment after the pointer moves away.
    start = offset()
    monitor.click(398, 424)
    canvas.expect(vm, b"CP selected=process version=7", start)
    monitor.move(700, 700)
    press("d", b"CP detail=1")
    frame("point-and-expand")
    press("d", b"CP detail=0")

    for key, stage in (("1", "capture"), ("2", "process"), ("3", "display_wait")):
        start = offset()
        monitor.key(key)
        canvas.expect(vm, f"CP selected={stage} version=7".encode(), start)
        frame(stage)

    start = offset()
    monitor.move(1043, 436)
    monitor.button(True)
    for x in range(1050, 1111, 10):
        monitor.move(x, 436)
    monitor.button(False)
    canvas.expect(vm, b"CP preview wait=11 total=30 source=35", start)
    monitor.move(700, 700)
    preview = frame("preview")
    # Keep the pointer out of the simulation window when comparing pixels.
    canvas.compare(home, preview, 940, 380, 255, 234, "simulated result")
    # Both reference bars, labels and totals must remain byte-identical.
    for y in range(335, 456):
        left = (y * canvas.WIDTH + 90) * 3
        right = left + 740 * 3
        if home[left:right] != preview[left:right]:
            raise RuntimeError(f"Simulation changed the source rows at y={y}")
    print("PASS unchanged reference samples", flush=True)
    press("d", b"CP detail=1")
    frame("detail")

    start = offset()
    monitor.key("a")
    prompt = frame("alarm-prompt")
    monitor.key("esc")
    cancelled = frame("alarm-cancelled")
    canvas.compare(prompt, cancelled, 0, 0, 1280, 800, "dismiss alarm confirmation")
    if b"CP alarm=" in canvas.SERIAL.read_bytes()[start:]:
        raise RuntimeError("Cancelling confirmation changed the alarm")
    monitor.key("a")
    frame("alarm-confirm")
    start = offset()
    monitor.key("ret")
    canvas.expect(vm, b"CP alarm=1 minute=420 rev=1", start)
    canvas.expect(vm, b"CP reminder weekday=1 minute=420", start)
    frame("reminder")
    monitor.key("esc")
    saved = frame("alarm-saved")

    start = offset()
    monitor.move(1000, 180)
    monitor.button(True)
    for step in range(1, 11):
        monitor.move(1000 - 7 * step, 180 + 2 * step)
    snapped = frame("snap-preview")
    check_moves(start)
    monitor.button(False)
    moved = frame("moved")
    check_moves(start, b"CP move clock 107,18")
    # The static city label must shift by (-72, +24) px even before release.
    def title(pixels, x, y):
        rows = ((row * canvas.WIDTH + x) * 3 for row in range(y, y + 24))
        return b"".join(pixels[i:i + 80 * 3] for i in rows)

    if not title(saved, 964, 136) == title(snapped, 892, 160) == title(moved, 892, 160):
        raise RuntimeError("Clock preview or commit missed the snapped position")
    monitor.key("c")
    cleared = frame("clear")
    canvas.compare(moved, cleared, 100, 200, 640, 360, "clear workspace")
    monitor.key("r")
    restored = frame("restored")
    canvas.compare(cleared, restored, 100, 200, 640, 360, "restore workspace")

    def drag_analysis(cancel=False):
        monitor.move(420, 154)
        monitor.button(True)
        monitor.move(220, 48)
        if cancel:
            monitor.key("esc")
        monitor.button(False)

    start = offset()
    drag_analysis(cancel=True)
    monitor.key("p")
    drag_analysis()
    monitor.key("p")
    check_moves(start)
    # Grid origin (2, 0), step 3 VU. The first legal point is (2, 12).
    drag_analysis()
    check_moves(start, b"CP move analysis 2,12")

    start = offset()
    vm.stdin.write(b"reboot\n")
    canvas.expect(vm, b"Rebooting...", start)
    canvas.expect(vm, b"EXT4-fs (vda): re-mounted", start)
    canvas.expect(vm, b" ro.", start)
    ready(1, start)
    canvas.expect(vm, b"CP reminder weekday=1 minute=420", start)
    monitor.key("esc")
    frame("reboot", 1.4)


if __name__ == "__main__":
    # Fixed guest-only RTC: Monday at 07:00 JST. No host or UTM clock changes.
    canvas.main(exercise, mode="protocol", rtc="2026-12-20T22:00:00")
