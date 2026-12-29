"""Click the pending AI reply before dismissing a clock in a disposable Orbit guest."""
import argparse
import json
import os
from pathlib import Path
import tempfile
from threading import Event
import time

import context_test as ctx
import mcp_test as mcp
from cloud_fixture import Fixture, require
from dock_test import until
from orbit_test_vm import frame, guest
from smoke import inspect_canvas
import vm


QUESTION = "close the clock"


class PreviewHandler(mcp.MCPHandler):
    def respond(self, prompt, tools, request):
        test = self.server.fixture
        if prompt == QUESTION and test.repeating:
            system = request["messages"][0]["content"]
            data = json.loads(system.split("[AIOS context] ")[1].splitlines()[0])
            board = data["board"]
            require(not tools and not test.events and data["phase"] == "initial"
                    and "[AIOS receipt]" not in system and "dismissal" not in board
                    and "dismissed_count" not in board and board["revision"] == test.rev + 1
                    and [w["title"] for w in board["windows"] if w["role"] != "browser"] == [mcp.RECIPE],
                    "New question inherited the previous close or a stale clock")
            test.events.append("absent")
            self.headers_for(200, "text/event-stream")
            self.event({"content": "No clock on the board."}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        if prompt != QUESTION or not test.events:
            return super().respond(prompt, tools, request)
        system = request["messages"][0]["content"]
        receipt = json.loads(system.split("[AIOS receipt] ")[1].splitlines()[0])
        require(receipt == dict(action="dismiss", status="committed", commits=1,
                                dismissal="verified", dismissed_count=1)
                and not request.get("tools"), "Missing verified receipt or unexpected write access")
        if test.events == ["canvas_dismiss"]:
            return super().respond(prompt, tools, request)
        # A malformed final sentence causes a clean POST with no tool history.
        # The remaining board alone cannot tell the model what just happened.
        ctx_data = json.loads(system.split("[AIOS context] ")[1].splitlines()[0])
        board = ctx_data["board"]
        require(test.prefab and test.events == ["canvas_dismiss", "final"] and not tools
                and [m["role"] for m in request["messages"]] == ["system", "user"]
                and ctx_data["phase"] == "final" and board["dismissal"] == "verified"
                and board["dismissed_count"] == 1 and board["revision"] == test.rev + 1
                and [w["title"] for w in board["windows"] if w["role"] != "browser"] == [mcp.RECIPE],
                "Report retry lost the result or reopened a tool")
        test.events.append("report")
        self.headers_for(200, "text/event-stream")
        self.event({"content": "One clock closed."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    def event(self, delta, finish=None):
        test = self.server.fixture
        if test.prefab and test.question == QUESTION and test.events == ["canvas_dismiss", "final"]:
            delta = {"content": "<｜｜DSML｜｜function_calls>"}
        super().event(delta, finish)

    @staticmethod
    def action(prompt, names, replies, board, browser, test):
        if prompt != QUESTION:
            return mcp.MCPHandler.action(prompt, names, replies, board, browser, test)
        require(browser["controls_displayed"] and browser["toolbar"] == "daily", "Orbit layout changed")
        cards = {w["title"]: w for w in board["windows"] if w["role"] != "browser"}
        if not replies:
            require({k: w["bounds"] for k, w in cards.items()} == mcp.PAIR, "Missing clock or recipe")
            require(all(w.get("editable") and w.get("ref") for w in cards.values()), "Missing editable refs")
            test.clock_role = cards[mcp.CLOCK]["role"]
            test.rev = board["revision"]
            test.pending.set()
            require(test.clicked.wait(10), "Preview click did not arrive")
            return "canvas_dismiss", {"targets": [cards[mcp.CLOCK]["ref"]]}
        require(len(replies) == 1 and replies[0]["status"] == "committed"
                and board["revision"] == test.rev + 1 and board["dismissal"] == "verified"
                and board["dismissed_count"] == 1 and set(cards) == {mcp.RECIPE},
                "Preview click blocked selective dismissal")


def exercise(console, monitor, fixture):
    run = console.command
    run("ai orbit status", "layout=daily", "bound=1", "displayed=1", "actions=0")
    require(not fixture.events, "Startup should not need inference")
    fixture.events.clear()

    def samples():
        rgb = frame(monitor)
        return [ctx.window_pixels(monitor, rgb, area) for area in
                ((127, 11, 26, 5), (124, 29, 32, 48), (5, 18, 110, 6))]

    def expanded():
        # Only the expanded answer card paints the blue Stop or Continue button here.
        button = ctx.window_pixels(monitor, frame(monitor), (96, 79, 18, 4))
        return sum(b > r + 100 for r, b in zip(button[::3], button[2::3])) > 2000

    initial = inspect_canvas(run)
    blank = samples()
    for prompt in (mcp.SHOW_CLOCK, mcp.SHOW_RECIPE):
        fixture.question = prompt
        run("ask " + prompt, "Checked.", "AI done. tools=2")
        require(fixture.events == ["canvas_inspect", "canvas_apply", "final"], "Unexpected card setup")
        fixture.events.clear()
    # Orbit owns the keyboard on startup. Focus the whiteboard before typing '/'.
    monitor.click(125 * 8, 88 * 8)
    monitor.move(16, 16)
    before = samples()
    require(before[0] != blank[0] and before[1] != blank[1], "Missing clock or recipe pixels")
    fixture.repeating = False
    fixture.question = QUESTION
    monitor.key("slash")
    for char in QUESTION:
        monitor.key("spc" if char == " " else char)
    monitor.key("ret")
    if not fixture.pending.wait(12):
        state = run("ai status").decode().split()
        require(False, "No graphical request " + repr((fixture.errors, fixture.events,
                [v for v in state if v.startswith(("last_", "turn=", "mcp_calls="))])))
    try:
        monitor.click(94 * 8, 95 * 8)
        monitor.move(16, 16)
        run("ai status", "turn=active")
        # Keep the reply blocked longer than a full card entrance. A single
        # early frame with no button could also be an animation in progress.
        opened_early = expanded()
        observe_until = time.monotonic() + .45
        while not opened_early and time.monotonic() < observe_until:
            time.sleep(.075)
            opened_early = expanded()
    finally:
        fixture.clicked.set()
    deadline = time.monotonic() + 20
    while True:
        status = run("ai status")
        if b"turn=active" not in status:
            break
        require(time.monotonic() < deadline, "Dismissal timed out")
    diagnostic = [v for v in status.decode().split() if v.startswith(("last_", "mcp_calls="))]
    events = ["canvas_dismiss", "final"] + (["report"] if fixture.prefab else [])
    expected = ({b"last_requests=3", b"resumed=1", b"last_issue=tool_markup"} if fixture.prefab
                else {b"last_requests=2", b"resumed=0", b"last_issue=none"})
    require(fixture.events == events and not fixture.errors and expected <= set(status.split())
            and {b"agent=mcp", b"mcp_calls=1", b"last_applies=1", b"last_commits=1",
                 b"dismissed_count=1", b"dismissal=verified", b"local_receipt=0", b"last_outcome=done"}
            <= set(status.split()),
            "Dismissal failed " + repr((opened_early, fixture.clock_role, fixture.events, fixture.errors, diagnostic)))
    require(fixture.clock_role == "clock", "JST time binding was not classified as a clock")
    require(not opened_early, "Answer card obscured the board before the reply finished")
    # The turn is complete before the compositor finishes animating the card.
    # Wait for its visible button, then verify the remaining board and input.
    until(expanded, "Missing answer card after the reply finished", timeout=4)
    scene = inspect_canvas(run)
    require(scene["browser"] == initial["browser"]
            and ctx.scene_summary(scene)[1] == {tuple(mcp.PAIR[mcp.RECIPE])}
            and samples() == [blank[0], before[1], before[2]], "Unexpected effect on the recipe or Orbit")
    # Re-submit after closing the answer. The next question starts with the
    # new board and no evidence of a closure in this new turn.
    monitor.key("esc")
    fixture.repeating = True
    fixture.events.clear()
    run("ask " + QUESTION, "No clock on the board.", "AI done. tools=0")
    repeated = run("ai status", "last_commits=0", "mcp_calls=0")
    require(fixture.events == ["absent"] and b"dismissed_count=" not in repeated
            and inspect_canvas(run) == scene, "Repeated close affected the remaining board")
    run("ai orbit status", "layout=daily", "bound=1", "displayed=1", "actions=0",
        "document=0", "shown_document=0")


def check(arch, mode):
    with tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = PreviewHandler
        fixture.prefab = mode == "WB"
        fixture.snapshots = set()
        fixture.pending, fixture.clicked = Event(), Event()
        cloud = ctx.checks.cloud
        image = vm.verify(arch, orbit=True)
        cloud.canvas.ROOTFS = image / "rootfs.cpio.gz"
        initrd = cloud.test_initrd(Path(tmp), fixture.ca)
        with guest(arch, mode, expand=True, initrd=initrd, logs=tmp, accelerate=True) as (_, monitor, serial):
            console = ctx.Console(serial, fixture)
            console.wait(0, b"AIOS: eth0 ready ip=", cloud.PROMPT, timeout=40)
            run = console.command
            run(f"ai endpoint https://10.0.2.2:{fixture.port}", "Endpoint changed.")
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", cloud.PROMPT)
            run("ai on", "Cloud on:")
            run("ai context default", "Default context policy restored.")
            monitor.move(16, 16)
            exercise(console, monitor, fixture)
            run("ai off", "Key and history cleared.")
            run("ai status", "cloud=off key=missing")
    print("PASS", arch, mode, "keyboard dismissal with pending preview", image.name[:12])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    parser.add_argument("--mode", choices=("WA", "WB", "all"), default="WA")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        for mode in ("WA", "WB") if args.mode == "all" else (args.mode,):
            check(arch, mode)
