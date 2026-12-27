"""Real shutdown between scheduling and expiration. No clock injection, daily disk or user key."""
import argparse
from datetime import datetime, timedelta
import os
from pathlib import Path
import re
import time

import vm
import web_cards_test as wc
from cloud_fixture import require


def exercise(ask, run, monitor, serial):
    # Derive the dates from the guest so that the test doesn't depend on a
    # host time zone or the date of the checkout. Keep a margin for shutdown.
    delay = 35
    started = time.monotonic()

    def schedule(cards, board, names, replies):
        if not replies:
            return "system_clock", dict(zone="UTC")
        if len(replies) == 1:
            now = datetime.fromisoformat(replies[0]["origin"]["local"])

            def at(seconds):
                return (now + timedelta(seconds=delay+seconds)).isoformat(timespec="seconds")

            return "system_object_apply", dict(action="create", title="关机测试", data=[
                dict(kind="reminder", id="todo", value=dict(at=at(0), label="带上资料", zone="UTC")),
                dict(kind="alarm", id="alarm", value=dict(at=at(1), label="出发闹钟", zone="UTC")),
                dict(kind="event", id="event", value=dict(start=at(62), end=at(120),
                     label="会议前一分钟", zone="UTC", lead_minutes=1)),
                dict(kind="timer", id="tea", value=delay)])
        require(replies[-1].get("verified") and not cards, "Schedule was not saved")
    ask("Set up four time signals for the shutdown test", schedule)
    saved = time.monotonic()
    run("objects due", "page=0 quiet=0 more=0")
    key, = re.findall(rb"\b[0-9a-f]{24}\b", run("objects list"))
    info = "objects info " + key.decode()
    run(info, "Objects rev=1", "timers=1", "events=1 reminders=1 alarms=1")

    def offline(arch, scratch, fixture):
        # The guest context manager already checked Power down, the read-only
        # remount, and the QEMU exit code. Cross the deadlines with no VM.
        elapsed = time.monotonic()-started
        require(elapsed < delay-2, "Slow shutdown did not precede all scheduled signals")
        print(f"PASS {arch} shut down after {elapsed:.1f}s with no due notices", flush=True)
        time.sleep(max(0, saved+delay+5-time.monotonic()))
        # No test CA, no network, no key, no WebKit and no emulator RTC changes.
        with wc.guest(arch, None, scratch=scratch, accelerate=True,
                      logs=Path(scratch.name)/"offline") as (_, screen, shell):
            check = wc.ctx.Console(shell, fixture).command
            check("ai status", "cloud=off key=missing")
            check(info, "Objects rev=1", "timers=1", "events=1 reminders=1 alarms=1")
            blue = bytes.fromhex("315eee")

            def pixels(bounds):
                return wc.ctx.window_pixels(screen, wc.frame(screen), bounds).count(blue)

            def flash():
                # At 160 VU the live notice replaces the Living Canvas
                # subtitle. The F4/F5/F6 tiles have their own accent colors.
                return pixels((15, 0, 20, 6)) > 8

            for _ in range(2):
                check("objects due", "page=4 quiet=4 more=0")
                require(not flash(), "Missed reminders flashed a new-notice signal")
                time.sleep(.45)
            wc.capture(screen, "services-quiet")
            screen.key("f4")
            end = time.monotonic()+8
            while pixels((112, 22, 13, 6)) < 500:
                require(time.monotonic()<end, "Four-row inbox did not open")
                time.sleep(.1)
            wc.capture(screen, "services-missed")
            screen.key("esc")
            time.sleep(.5)
            check("objects due", "page=4 quiet=4 more=0")
            print("PASS four distinct missed signals stayed quiet and appeared only once", flush=True)
            # Positive control for the same screen region: a new live timer
            # should signal exactly as usual, without a model or a card.
            check("objects create timer 3", "Objects created ")
            end = time.monotonic()+10
            while not flash():
                require(time.monotonic()<end, "A new, live timer never signaled")
                time.sleep(.15)
            wc.capture(screen, "services-awake")
            check("objects due", "page=5 quiet=4 more=0")
            check(info, "Objects rev=1")
            check("ai status", "cloud=off key=missing")
            require(not fixture.errors, "Unexpected service request")
            print("PASS live timer alone emitted a visible signal after restart", flush=True)
    return offline


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        wc.check(arch, None, reboot=True, scenario=exercise)
