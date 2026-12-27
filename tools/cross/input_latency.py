"""Measure QMP input to visible pixels on the offline Canvas and Orbit.

Runs only temporary guests. Never press Enter or send a prompt to a provider.
Samples include QMP capture time, not GTK, the display, or physical input.
"""
import argparse
from pathlib import Path
from statistics import median
import time

from orbit_test_vm import frame, guest
import vm


def key(code, down):
    return {"type": "key", "data": {"key": {"type": "qcode", "data": code}, "down": down}}


def press(code):
    return [key(code, True), key(code, False)]


def exercise(monitor, browser, serial):
    # At 1920x1080 these strips include the address or prompt, but no clock.
    width, height = monitor.width, monitor.height
    top, bottom = (.15, .28) if browser else (.90, 1.)
    strip = slice(int(top*height)*width*3, int(bottom*height)*width*3)

    def sample():
        return frame(monitor)[strip]

    def send(events):
        monitor.execute("input-send-event", events=events)

    def until(expected, start):
        while time.perf_counter()-start < 15:
            if sample() == expected:
                return round(1000 * (time.perf_counter()-start))
            time.sleep(.008)
        raise RuntimeError("Input did not match the reference pixels")

    def reference():
        time.sleep(.5)
        pixels = sample()
        until(pixels, time.perf_counter())
        return pixels

    focus = ([key("ctrl", True), *press("l"), key("ctrl", False)] if browser else press("slash"))
    reset = focus + press("backspace") if browser else press("esc")
    if not browser:
        monitor.move(width//2, round(height*.95))
    time.sleep(1)
    send(focus)
    blank = reference()
    send(press("a"))
    one = reference()
    tail = "bcdefghijkl"
    for char in tail:
        send(press(char))
        time.sleep(.15)
    complete = reference()
    if one == blank or complete in (one, blank):
        raise RuntimeError("Missing distinct reference frames")
    send(reset)
    cleared = reference()
    samples = []
    for _ in range(4):
        send(focus)
        time.sleep(.3)
        start = time.perf_counter()
        send(press("a"))
        single = until(one, start)
        time.sleep(.35)
        start = time.perf_counter()
        for char in tail:
            send(press(char))
            time.sleep(.012)
        burst = until(complete, start)
        # Include a correction in a single batch. Key releases must not
        # duplicate characters, and Backspace must precede the final letter.
        send(press("x") + press("backspace") + press("x"))
        time.sleep(.35)
        if sample() == complete:
            raise RuntimeError("Missing correction")
        send(press("backspace"))
        until(complete, time.perf_counter())
        send(reset)
        until(cleared, time.perf_counter())
        time.sleep(.3)
        samples.append((single, burst))
    print("PASS single / 11-key burst, ms", samples, "median", list(map(median, zip(*samples))))
    if not browser:
        start = time.perf_counter()
        for down in (True, False):
            send([{"type": "btn", "data": {"button": "left", "down": down}}])
        print("PASS click to expanded prompt, ms", until(blank, start))
        send(reset)
        until(cleared, time.perf_counter())
    # At 10.8 px/VU the same 117 x 72 VU window gains a pixel in both
    # dimensions. Check the default A toolbar and the separately rendered C UI.
    monitor.move(700, 157)
    monitor.button(True)
    monitor.move(992, 222)
    monitor.button(False)
    serial.command("ai orbit status", "window=visible bounds=29,18,117,72")
    if browser:
        monitor.click(940, 272)
        send(focus)
        empty = reference()
        send(press("a"))
        if reference() == empty:
            raise RuntimeError("Moved Orbit address field stopped receiving input")
        send(press("backspace"))
        until(empty, time.perf_counter())
    print("PASS fractional-scale window drag", flush=True)


def test(arch, tcg):
    for mode in ("A", "C"):
        resources = vm.saved_resources(orbit=True)
        tag = f"latency-{arch}-{mode}" + ("-tcg" if tcg else "")
        with guest(arch, mode, expand=True, resolution=(1920, 1080), logs=Path("build/logs") / tag,
                   resources=resources, accelerate=not tcg, host_cursor=True) as (_, monitor, serial):
            if mode == "C":
                serial.wait("Orbit WPE started mode=C")
            actual = monitor.execute("query-accelerators")["enabled"]
            print(arch, actual, mode, resources, flush=True)
            exercise(monitor, mode == "C", serial)
            if b"Orbit submit" in serial.path.read_bytes():
                raise RuntimeError("Unexpected navigation")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=vm.ARCHES, default="x86_64", nargs="?")
    parser.add_argument("--tcg", action="store_true")
    options = parser.parse_args()
    test(options.arch, options.tcg)
