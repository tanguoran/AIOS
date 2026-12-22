"""Check actual WA HTTPS requests against a disposable loopback provider."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import threading
import time

import vm
from orbit_test_vm import guest
from cloud_fixture import Fixture, require

spec = importlib.util.spec_from_file_location("context_guest", "tools/test-context-guest.py")
checks = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checks)
QUESTION = "Describe the placement of Memo."


class BoardHandler(checks.ContextHandler):
    def respond(self, prompt, tools, request):
        if prompt != QUESTION:
            return super().respond(prompt, tools, request)
        test = self.server.fixture
        messages = request["messages"]
        system = messages[0]["content"]
        tag = "[AIOS context] "
        require(system.count(tag) == 1, "Expected a single projection")
        block = system.split(tag)[1]
        ctx = json.loads(block)
        require(len(block.encode()) <= 1200 and ctx["snapshot"] not in test.snapshots,
                "Stale or oversized projection")
        test.snapshots.add(ctx["snapshot"])
        require(all(word not in block for word in ("MEMO", "private-body", "timeA.", "Clock")),
                "Raw board content leaked")
        require(ctx["phase"] == ("tool" if tools else "initial"), "Incorrect request phase")
        if test.shared:
            layout = ctx["layout"]
            require(layout["scope"] == "related" and layout["frame_ready"] and
                    layout["display_revision"] == layout["scene_rev"], "Frame mismatch")
            views = layout["views"]
            require(len(views) == 1 and views[0]["bounds"] == [131, 60, 27, 24],
                    "Wrong or stale target")
            view = views[0]
            require(view["mention"] == 1 and view["role"] == "content" and view["manual"]
                    and not view["editable"] and not view.get("selected"), "Wrong visibility or rights")
        else:
            require(ctx["coverage"] == "unavailable" and "layout" not in ctx, "Grant carried over")
        test.events.append("board")
        self.headers_for(200, "text/event-stream")
        if test.shared and not tools:
            self.call("canvas_inspect", {})
            self.event({}, "tool_calls")
        else:
            if tools:
                receipt = json.loads(tools[-1]["content"])
                require(receipt["ai_nodes"] == [] and "occupied" not in receipt, "Unexpected edit access")
            self.event({"content": "OK."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


class Console:
    """Adapt the local HTTPS checks to the Windows QEMU serial transport."""
    def __init__(self, serial, fixture):
        self.serial, self.fixture = serial, fixture
        self.hidden = False

    def send(self, line):
        offset = self.serial.offset()
        for byte in (line + "\n").encode():
            self.serial.process.stdin.write(bytes([byte]))
            time.sleep(.025)
        return offset

    def wait(self, start, *tokens, timeout=45):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            data = self.serial.path.read_bytes()
            require(self.fixture.key.encode() not in data, "Unexpected serial echo")
            if all(t in data[start:] for t in tokens):
                return data[start:]
            if self.serial.process.poll() is not None:
                break
            time.sleep(.05)
        raise RuntimeError("Missing serial response " + repr(tokens) + repr(self.fixture.errors))

    def command(self, line, *tokens):
        data = self.wait(self.send(line), b"AIOS > ")
        for token in tokens:
            require(token.encode() in data, "Missing " + token + " " + repr(self.fixture.errors))
        return data


def board(console, monitor, fixture):
    # The trusted test console creates two synthetic windows. The provider
    # only performs a read-only inspect, never a scene mutation.
    cards = [
        dict(type="window", x=125, y=48, w=27, h=24, children=[
            dict(type="title", x=2, y=2, w=23, h=5, text="MEMO"),
            dict(type="text", x=2, y=9, w=23, h=5, text="private-body"),
            dict(type="text", x=2, y=16, w=23, h=5, bindings={"text": "timeA.hms"})]),
        dict(type="text", x=122, y=9, w=27, h=12, text="Clock"),
    ]
    data = json.dumps(dict(base_rev=0, viewport_rev=1, catalog_rev=1,
                           ops=[dict(kind="create", node=c) for c in cards]),
                      separators=(",", ":")).encode()
    run = console.command
    run(f"ai canvas begin {len(data)}", "CP ready")
    for pos in range(0, len(data), 96):
        run("ai canvas chunk " + data[pos:pos+96].hex(), "CP chunk")
    run("ai canvas apply", '"status":"committed"')
    for card in cards:
        x, y = (card["x"]+4)*8, (card["y"]+3)*8
        offset = console.serial.offset()
        monitor.move(x, y)
        monitor.button(True)
        monitor.move(x+48, y+96)
        monitor.button(False)
        console.wait(offset, b"CP move view-")
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    fixture.shared = True
    run("ai context share once", "next question")
    run("ask " + QUESTION, "[canvas_inspect ok]", "AI done. tools=1")
    fixture.shared = False
    run("ask " + QUESTION, "OK.")
    run("ai context share once", "next question")
    run("ask remove memo", "Removed MEMO from the whiteboard.")
    run("ai context status", "share=default")
    run("ask remove memo", "Nothing removed.")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    require(not fixture.errors and fixture.events.count("board") == 3, "Unexpected provider traffic")


def test(arch):
    with tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = BoardHandler
        fixture.snapshots = set()
        fixture.release = threading.Event()
        checks.cloud.canvas.ROOTFS = vm.verify(arch, orbit=True) / "rootfs.cpio.gz"
        initrd = checks.cloud.test_initrd(Path(tmp), fixture.ca)
        with guest(arch, "WA", initrd=initrd, logs=tmp, accelerate=True) as (_, monitor, serial):
            console = Console(serial, fixture)
            checks.exercise(console, fixture)
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", b"AIOS > ")
            board(console, monitor, fixture)
    print("PASS", arch, "WA loopback HTTPS, moved views, filtered tools, grant expiry, local dismissal")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for target in vm.ARCHES if args.arch == "all" else (args.arch,):
        test(target)
