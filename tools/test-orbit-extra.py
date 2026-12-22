"""Measure and exercise Orbit C on three fresh, disposable CLI QEMU guests.

Run python3 -B tools/test-orbit-extra.py from the repository root. No UTM or
model credentials. Timings include host-side capture overhead, not scanout.
"""

import hashlib
import importlib.util
import json
import math
from pathlib import Path
import re
import statistics
import time


spec = importlib.util.spec_from_file_location("orbit_test", Path(__file__).with_name("test-orbit.py"))
orbit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(orbit)
canvas = orbit.canvas
LOGS = Path("build/logs/orbit-extra")
HEADING = (75, 254, 704, 94)


def summarize(samples):
    return {"n": len(samples), "median": statistics.median(samples),
            "p95": sorted(samples)[math.ceil(0.95 * len(samples)) - 1], "samples": samples}


def digest(data):
    return hashlib.sha256(data).hexdigest()


def differs(before, after, rect):
    return sum(a != b for a, b in zip(orbit.crop(before, rect), orbit.crop(after, rect)))


def colored(frame, rect, color):
    return orbit.crop(frame, rect).count(bytes.fromhex(color))


def blank(frame):
    return colored(frame, (396,472,176,40), "295de6") > 3000


def offset():
    return canvas.SERIAL.stat().st_size


class Trial:
    def __init__(self, number):
        self.number = number
        self.record = {"boot": number, "click_ms": [], "buffer_digests": []}

    def launch(self, directory, log, mode, rtc):
        self.probe = directory / "poll.ppm"
        self.launch_ns = time.monotonic_ns()
        return orbit.launch(directory, log, mode, rtc)

    def wait(self, predicate, name=None, timeout=12):
        # Do not use Monitor.snapshot in the measurement loop. It sleeps
        # and invokes sips. Timestamp the completed QMP capture, then inspect.
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            self.monitor.execute("screendump", filename=str(self.probe))
            captured = time.monotonic_ns()
            ppm = self.probe.read_bytes()
            header, size, depth, frame = ppm.split(b"\n", 3)
            if (header, size, depth) != (b"P6", b"1280 800", b"255") or len(frame) != 1280*800*3:
                raise RuntimeError("Unexpected Orbit framebuffer format")
            if predicate(frame):
                if name:
                    (canvas.LOGS / (name + ".ppm")).write_bytes(ppm)
                return frame, captured
            time.sleep(.004)
        raise RuntimeError(f"Frame timeout: {name or 'JavaScript click'}")

    def release(self):
        # A move and press have already completed. Measure from the actual
        # release request instead of including QMP device setup or key dwell.
        start = time.monotonic_ns()
        self.monitor.execute("input-send-event", events=[
            {"type": "btn", "data": {"button": "left", "down": False}}])
        return start

    def benchmark(self, first):
        node = orbit.block(first,"cc532e",80)
        x,y,_,h = orbit.block(first,"d5ebe0",48)
        # The button text shrinks after the first click. Stay inside both
        # button widths, and sample the distant orange label, never the cursor.
        self.monitor.move(x+30,y+h//2)
        previous = first
        cycle = {0: digest(orbit.crop(first,node))}
        for n in range(1,11):
            self.monitor.button(True)
            start = self.release()
            current, captured = self.wait(
                lambda f: differs(previous,f,node) > 40,
                f"click-{n:02}" if n in (1,2,3,10) else None, timeout=5)
            stamp = digest(orbit.crop(current,node))
            if not orbit.page_visible(current) or cycle.setdefault(n % 3,stamp) != stamp:
                raise RuntimeError(f"Unexpected buffer label for click {n}")
            self.record["buffer_digests"].append(stamp)
            self.record["click_ms"].append(round((captured-start)/1e6,3))
            previous = current
        if len(set(cycle.values())) != 3:
            raise RuntimeError("Expected three distinct recurring JS states")
        print("PASS 10 USB releases and 10 independently observed JS label changes",flush=True)
        return previous

    def restore(self, frame):
        start = offset()
        node = orbit.block(frame, "cc532e", 80)
        self.monitor.click(884, 116)
        self.wait(lambda f: not orbit.page_visible(f)
                  and colored(f, (288, 0, 112, 48), "eaf2ff") > 1400, "toolbar-orbit")
        self.monitor.click(344, 24)
        self.wait(lambda f: orbit.page_visible(f) and differs(frame, f, node) == 0,
                  "toolbar-restored")
        if b"Orbit submit" in canvas.SERIAL.read_bytes()[start:]:
            raise RuntimeError("Restoring Orbit submitted a browser command")
        print("PASS mouse hide and toolbar restore retained the JS state", flush=True)

    def resize(self, frame):
        m = self.monitor
        start = offset()
        # Fit to [0, 160) x [6, 100) VU. The page extends behind the floating
        # input, and the CSS column re-centers without stretching its controls.
        link_x = orbit.block(frame, "17584e", 48)[0]

        def fitted(f):
            if not orbit.page_visible(f):
                return False
            if any(colored(f, (x, 748, 20, 32), "faf9f5") < 600 for x in (8, 1232)):
                return False
            if colored(f, (12, 56, 24, 24), "315eee") < 100:
                return False
            # The original center was x=484, the new one is x=640.
            return abs(orbit.block(f, "17584e", 48)[0] - link_x - 156) <= 10

        m.click(844,116)
        expanded, _ = self.wait(fitted, "fit")
        m.click(1172,68)
        self.wait(lambda f: orbit.page_visible(f) and differs(frame,f,HEADING)<500,"unfit")
        for x, end in ((940,844),(844,940)):
            m.move(x,660)
            m.button(True)
            m.move(end,660)
            m.button(False)
            if end == 844:
                self.wait(lambda f: orbit.page_visible(f)
                          and colored(f,(874,216,62,260),"faf9f5") < 100
                          and differs(frame,f,HEADING)>2200,"resize")
            else:
                self.wait(lambda f: orbit.page_visible(f)
                          and differs(frame,f,HEADING)<500,"resize-restored")
        if b"Orbit submit" in canvas.SERIAL.read_bytes()[start:]:
            raise RuntimeError("A window geometry change navigated")
        canvas.compare(frame,expanded,*HEADING,"Fit, unfit and resize without a navigation")

    def history(self, first):
        m = self.monitor
        x,y,w,h = orbit.block(first,"17584e",48)
        m.click(x+w//2,y+h//2)
        second, _ = self.wait(lambda f: orbit.page_visible(f) and differs(first,f,HEADING)>2200,"linked")
        for x,action,target in ((48,b"back",first),(96,b"forward",second)):
            start = offset()
            m.click(x,164)
            canvas.expect(self.vm,b"op="+action,start)
            self.wait(lambda f: orbit.page_visible(f) and differs(target,f,HEADING)<500,action.decode())
        # Set the counter before reloading. Its return to the initial glyphs
        # distinguishes an actual document refresh from unchanged old pixels.
        node = orbit.block(second,"cc532e",80)
        x,y,w,h = orbit.block(second,"d5ebe0",48)
        m.click(x+26,y+h//2)
        self.wait(lambda f: orbit.page_visible(f) and differs(second,f,node)>40,"before-reload")
        start = offset()
        m.click(144,164)
        canvas.expect(self.vm,b"op=reload",start)
        self.wait(lambda f: orbit.page_visible(f) and differs(second,f,node)==0,"reloaded")
        orbit.chord(m,"ctrl","l")
        m.key("end")
        for _ in "buffers":
            m.key("backspace")
        for code in "missing":
            m.key(code)
        start = offset()
        m.key("ret")
        canvas.expect(self.vm,b"result=http",start)
        self.wait(lambda f: not orbit.page_visible(f) and colored(f,orbit.PAGE,"ffffff")>300000
                  and colored(f,(20,192,320,110),"000000")>50,"http-error")
        m.click(48,164)
        self.wait(lambda f: orbit.page_visible(f) and differs(second,f,HEADING)<500,"http-back")
        print("PASS link, Back, Forward, Reload, 404 and recovery",flush=True)

    def close(self, cancel=False):
        m = self.monitor
        start = offset()
        def confirm_visible(f):
            return colored(f,(440,488,192,48),"315eee") > 3500
        if cancel:
            m.click(924,116)
            self.wait(confirm_visible,"confirm")
            m.key("ret")
            self.wait(confirm_visible)
            m.click(536,512)
            self.wait(orbit.page_visible,"cancelled")
        m.click(924,116)
        self.wait(confirm_visible)
        m.click(744,512)
        canvas.expect(self.vm,b"remaining=0 rss_kib=0 fds=0",start,timeout=25)
        record = re.search(rb"Orbit closed peak_rss_kib=(\d+) remaining=0 rss_kib=0 fds=0",
                           canvas.SERIAL.read_bytes()[start:])
        if not record:
            raise RuntimeError("No complete supervisor release record")
        self.wait(lambda f: not confirm_visible(f) and orbit.collapsed(f),"collapsed")
        records = canvas.SERIAL.read_bytes()[start:]
        if b"Orbit WPE started" in records or b"Orbit submit" in records:
            raise RuntimeError("Closing Orbit restarted WebKit or triggered navigation")
        return int(record[1])

    def exercise(self, vm, monitor):
        self.vm, self.monitor = vm, monitor
        canvas.expect(vm,b"Protocol ready 1280x800 uid=1000",timeout=60)
        canvas.expect(vm,b"Orbit WPE started mode=C",timeout=60)
        self.wait(blank,"blank")
        monitor.move(484,492)
        monitor.button(True)
        release_ns = self.release()
        first, captured = self.wait(orbit.page_visible,"first",timeout=25)
        self.record["launch_to_page_ms"] = round((captured-self.launch_ns)/1e6,3)
        self.record["open_to_page_ms"] = round((captured-release_ns)/1e6,3)
        advanced = self.benchmark(first)
        if self.number == 3:
            self.restore(advanced)
            self.resize(advanced)
            self.history(first)
        self.record["peak_rss_kib"] = self.close(cancel=self.number==3)
        if self.number == 3:
            start = offset()
            orbit.submit_launcher(monitor, canvas.SERIAL, start, "127.0.0.1:8777/", click=True)
            canvas.expect(vm,b"Orbit WPE started mode=C",start,timeout=25)
            canvas.expect(vm,b"Orbit submit id=1 op=navigate",start)
            self.wait(orbit.page_visible,"new-session",timeout=25)
            orbit.check_fresh_visit(canvas.SERIAL.read_bytes()[start:], "C")
            self.record["reopen_peak_rss_kib"] = self.close()
            print("PASS cancel, close, zero remaining descriptors and fresh session",flush=True)
        start = offset()
        vm.stdin.write(b"ai status\n")
        canvas.expect(vm,b"cloud=off key=missing",start)


def main():
    trials = []
    checksums = (orbit.IMAGES / "SHA256SUMS").read_text()
    for number in range(1,4):
        if checksums != (orbit.IMAGES / "SHA256SUMS").read_text():
            raise RuntimeError("Orbit build changed between boots")
        trial = Trial(number)
        canvas.LOGS = LOGS / f"boot-{number}"
        canvas.SERIAL = canvas.LOGS / "orbit-serial.log"
        canvas.launch = trial.launch
        canvas.main(trial.exercise,mode="orbit-extra")
        trials.append(trial.record)
        (canvas.LOGS/"samples.json").write_text(json.dumps(trial.record,indent=2)+"\n")
    summary = {
        "method": "Three fresh CLI guests, warm host caches possible. Launch includes disposable disk "
                  "provisioning, startup, readiness polling and USB setup. Open and JS times start "
                  "at QMP USB button release. End is completion of the first matching QMP screendump. "
                  "Includes polling and capture overhead. Median and nearest-rank p95.",
        "images": checksums.splitlines(),
        "launch_to_page_ms": summarize([r["launch_to_page_ms"] for r in trials]),
        "open_to_page_ms": summarize([r["open_to_page_ms"] for r in trials]),
        "click_ms": summarize([ms for r in trials for ms in r["click_ms"]]),
        "peak_rss_kib": summarize([r["peak_rss_kib"] for r in trials]),
    }
    (LOGS/"summary.json").write_text(json.dumps(summary,indent=2)+"\n")
    print(json.dumps(summary,indent=2),flush=True)


if __name__ == "__main__":
    main()
