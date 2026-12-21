"""Exercise the 0.2 tool boundary and native drawing on a disposable ARM64 VM."""
from datetime import datetime, timedelta, timezone
import importlib.util
import json
import math
from pathlib import Path
import re
import socket
import tempfile

from cloud_fixture import Fixture, Handler, require


spec = importlib.util.spec_from_file_location("cloud_test", Path(__file__).with_name("test-cloud.py"))
cloud = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cloud)
canvas = cloud.canvas
QUESTION = "Show Tokyo time on an analog clock. Let me hide the second hand."
PLAN = json.loads(Path(__file__).with_name("analog.json").read_text())
TRACE = ["canvas_discover", "canvas_inspect", "canvas_apply", "canvas_inspect", "done"]


class AnalogHandler(Handler):
    """Scripted SSE responses. The clock geometry is supplied exclusively by this test."""
    def respond(self, prompt, tools, request):
        require(prompt == QUESTION and len(tools) < len(TRACE), "Unexpected turn")
        stage = len(tools)
        events = self.server.fixture.events
        require(events == TRACE[:stage], "Unexpected tool sequence")
        args = {}
        if stage:
            require(tools[-1]["tool_call_id"] == "call_" + TRACE[stage - 1], "Wrong tool result")
            result = json.loads(tools[-1]["content"])
            require(result["status"] == ("committed" if stage == 3 else "ok"), "Tool failed")
        if stage == 1:
            features = {"graphics", "controls", "bindings", "local_events", "prefab", "transient_defs"}
            require(result["version"] == "0.2" and features.issubset(result["features"]),
                    "Missing 0.2 features")
            require(result["workspace"] == {"x": 0, "y": 6, "w": 160, "h": 94},
                    "Only the top toolbar should reserve workspace")
        elif stage == 2:
            require(result["ai_nodes"] == [] and result["occupied"] == []
                    and result["drawing"] == "available", "Expected an empty canvas")
            require((result["scene_rev"], result["viewport_rev"], result["catalog_rev"]) ==
                    (PLAN["base_rev"], PLAN["viewport_rev"], PLAN["catalog_rev"]),
                    "Initial revisions do not match test input")
            args = PLAN
        elif stage == 4:
            require(result["scene_rev"] == 1 and result["catalog_rev"] == 2
                    and result["occupied"] == [] and len(result["ai_nodes"]) == 1,
                    "Unexpected scene or leaked internal nodes")
            node = result["ai_nodes"][0]
            require(node["type"] == "prefab" and node["ref"] == "local/Dial"
                    and node["bounds"] == {"x": 8, "y": 15, "w": 48, "h": 64},
                    "Expected the submitted instance, not a preset")
        events.append(TRACE[stage])
        self.headers_for(200, "text/event-stream")
        if stage == 4:
            self.event({"content": "The clock is ready."})
            self.event({}, "stop")
        else:
            self.call(TRACE[stage], args)
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")


def pixel(frame, x, y):
    i = (y * canvas.WIDTH + x) * 3
    return frame[i:i+3]


def read_dial(frame, visible=True, origin=(8, 15)):
    # Observe actual raster output. An annulus avoids the pivot, digits and ticks.
    cx, cy = (origin[0]+24)*8, (origin[1]+23)*8
    points = {"hour": [], "minute": [], "second": []}
    for y in range(cy-64, cy+64):
        for x in range(cx-64, cx+64):
            dx, dy = x+.5-cx, y+.5-cy
            if not 12**2 < dx*dx+dy*dy < 64**2:
                continue
            r, g, b = pixel(frame, x, y)
            if r > 180 and g < 130 and b < 140:
                points["second"].append((dx, dy))
            elif r < 100 and g < 150 and b > 190:
                points["minute"].append((dx, dy))
            elif r < 60 and g < 70 and b < 90:
                points["hour"].append((dx, dy))

    def angle(name):
        if len(points[name]) < 25:
            raise RuntimeError("Missing hand: " + name)
        xs, ys = zip(*points[name])
        return math.degrees(math.atan2(sum(xs), -sum(ys))) % 360

    # 10:08 JST. Allow a little boot and capture time.
    hour, minute = angle("hour"), angle("minute")
    if not 302 < hour < 307 or not 46 < minute < 57:
        raise RuntimeError(f"Implausible hour/minute angles: {hour:.2f}, {minute:.2f}")
    if not visible and points["second"]:
        raise RuntimeError("Red second hand still present")
    second = angle("second") if visible else None
    # The left end of the switch track is blue when on and white when off.
    track = pixel(frame, cx-18*8, cy+int(31.5*8))
    if (track == bytes.fromhex("315eee")) != visible:
        raise RuntimeError("Switch track and hand visibility disagree")
    # Check the circumference in all four quadrants, independently of hands.
    for dx, dy in ((0, -144), (144, 0), (0, 144), (-144, 0)):
        if max(pixel(frame, cx+dx, cy+dy)) > 150:
            raise RuntimeError("Missing dial edge")
    print(f"Hands (degrees): {hour:.2f}, {minute:.2f}, " +
          ("hidden" if second is None else f"{second:.2f}"), flush=True)
    return minute, second


def exercise(serial, monitor, fixture):
    serial.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=", cloud.PROMPT,
                timeout=40)
    # Change only the test VM's endpoint. The server accepts a disposable key.
    run = serial.command
    endpoint = f"https://10.0.2.2:{fixture.port}"
    run("ai endpoint " + endpoint, "Endpoint changed. Key and history cleared.")
    serial.wait(serial.send("ai key"), b"API key (hidden, session only): ")
    serial.hidden = True
    serial.wait(serial.send(fixture.key), b"Key loaded for " + endpoint.encode(), cloud.PROMPT)
    serial.hidden = False
    run("ai on", "Cloud on:", endpoint)
    run("ask " + QUESTION, "[canvas_discover ok]", "[canvas_inspect ok]",
        "[canvas_apply committed]", "The clock is ready.", "AI done. tools=4")
    run("ai off", "Cloud off. Key and history cleared.")
    start = len(serial.data)
    monitor.move(800, 350)
    frame = monitor.snapshot("02-dial")
    _, second = read_dial(frame)
    for i in range(3):
        _, new = read_dial(monitor.snapshot(f"02-tick-{i+1}", 1.15))
        if not 4 < (new-second) % 360 < 20:
            raise RuntimeError("Expected clockwise motion after ai off")
        second = new
    print("PASS three offline updates without a card preset", flush=True)

    def click(x):
        monitor.click(x*8, 69*8)
        monitor.move(800, 350)

    # Release off-target. The subsequent complete click must be the only change.
    monitor.move(15*8, 69*8)
    monitor.button(True)
    monitor.move(800, 350)
    monitor.button(False)
    click(15)
    off = monitor.snapshot("02-hidden")
    minute, _ = read_dial(off, False)
    next_frame = monitor.snapshot("02-hidden-tick", 2.2)
    later, _ = read_dial(next_frame, False)
    if not 0.04 < later-minute < 0.7:
        raise RuntimeError("Minute hand failed to advance with seconds hidden")
    if not any(off[i:i+3*320] != next_frame[i:i+3*320]
               for i in (3*(canvas.WIDTH*y+12*8) for y in range(59*8, 64*8))):
        raise RuntimeError("Digital time did not refresh")
    canvas.compare(frame, off, 12*8, 66*8, 24*8, 7*8, "Switch reflects the local boolean")
    click(45)
    _, reset = read_dial(monitor.snapshot("02-reset"))
    if not 10 < (reset-second) % 360 < 60:
        raise RuntimeError("Reset did not restore the current second")

    # (18.25, 22.75) snaps to (17, 24). The 64-VU window now extends
    # past the old y=86 boundary because the input orb floats over the scene.
    moved = (17, 24)
    monitor.move(30*8, 17*8)
    monitor.button(True)
    monitor.move(30*8+82, 17*8+62)
    read_dial(monitor.snapshot("02-preview"), origin=moved)
    monitor.button(False)
    monitor.move(800, 350)
    read_dial(monitor.snapshot("02-moved"), origin=moved)
    monitor.click((moved[0]+7)*8, (moved[1]+54)*8)
    monitor.move(800, 350)
    read_dial(monitor.snapshot("02-moved-hidden"), False, moved)
    monitor.key("tab")
    monitor.key("spc")
    read_dial(monitor.snapshot("02-keyboard"), origin=moved)
    run("ai status", "cloud=off key=missing")
    log = serial.data[start:]
    events = re.findall(rb"CP local event=\d+ type=(\w+) node=\d+ rev=(\d+)", log)
    if events != [(b"switch", b"1"), (b"button", b"1"), (b"switch", b"2"), (b"switch", b"2")]:
        raise RuntimeError(f"Unexpected local event sequence: {events!r}")
    if (fixture.events != TRACE or fixture.errors or b"CP alarm=" in log
            or re.findall(rb"CP move \S+ (\d+,\d+)", log) != [b"17,24"]):
        raise RuntimeError("Unexpected service, drag or network activity")
    print("PASS switch, reset, 3-VU drag, moved hit and keyboard. No further inference.", flush=True)


def main():
    marks = PLAN["definitions"][0]["tree"]["children"][0]["marks"]
    body = json.dumps(PLAN, separators=(",", ":")).encode()
    if len(body) > 8192 or len(marks) != 70 or b'"preset"' in body:
        raise RuntimeError("Expected 70 explicit marks in budget and no preset")
    # Tomorrow keeps the test certificate valid. Only this VM sees the chosen time.
    tomorrow = datetime.now(timezone.utc).date() + timedelta(days=1)
    rtc = tomorrow.isoformat() + "T01:08:17"
    canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with Fixture(directory) as fixture:
            fixture.http.RequestHandlerClass = AnalogHandler
            with cloud.launch(directory, fixture, rtc=rtc, compat=True) as vm:
                serial = cloud.Serial(vm, fixture)
                try:
                    with socket.socket(socket.AF_UNIX) as sock:
                        canvas.connect(vm, sock, directory / "qmp")
                        with sock.makefile("rwb") as pipe:
                            exercise(serial, canvas.Monitor(pipe), fixture)
                    serial.wait(serial.send("poweroff"), b" ro.", b"Power down")
                    if vm.wait(timeout=10) != 0:
                        raise RuntimeError("QEMU exited with an error")
                finally:
                    if vm.poll() is None:
                        vm.kill()
                    serial.save("canvas02")
                    if fixture.errors:
                        print("Fixture errors:", fixture.errors, flush=True)


if __name__ == "__main__":
    main()
