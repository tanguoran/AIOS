"""Answer card regression. Exercise real input and persistence in two disposable boots."""
import json
from pathlib import Path
import tempfile
import time

import context_test as ctx
from cloud_fixture import Fixture, require
from dialogue_test import DialogueHandler, pair
from dock_test import region, until
from input_test import Seat
from orbit_test_vm import frame, guest
import vm


class AnswerHandler(DialogueHandler):
    def respond(self, prompt, tools, request):
        f = self.server.fixture
        system = request["messages"][0]["content"]
        projection = json.loads(system.split("[AIOS context] ")[1].splitlines()[0])
        board = projection["board"]
        rect = board["floating_controls_vu"].get("answer")
        require(rect == f.visible_rect, "Stale or missing conversation rectangle")
        require("The system clock is ready." not in str(request) and
                "private-reasoning-marker" not in str(request) and
                "对话记录" not in str(board["windows"]), "Private history crossed the context boundary")
        if prompt != "show a focus note":
            return super().respond(prompt, tools, request)
        f.wire_sizes.append(int(self.headers["Content-Length"]))
        require(f.note_step == len(tools) < 2, "Repeated note application")
        f.note_step += 1
        if not tools:
            require("canvas_web_apply" in [t["function"]["name"] for t in request["tools"]],
                    "Pinned conversation blocked tool discovery")
            note = dict(op="create", title="Focus", viewportVU=dict(w=32,h=18),
                        elements=[dict(kind="heading", id="title", text="Focus"),
                                  dict(kind="text", id="step", text="Take a short break.")])
            self.headers_for(200, "text/event-stream")
            self.call("canvas_web_apply", dict(ops=[note]))
            self.event({}, "tool_calls")
        else:
            receipt = json.loads(tools[0]["content"])
            require(receipt.get("verified") and not request.get("tools"), "No verified display receipt")
            notes = [w for w in board["windows"] if w["role"] == "web_card"]
            require(len(notes)==1, "Unexpected card count")
            x,y,w,h = notes[0]["bounds"]
            a,b,c,d = rect
            require(x+w<=a or y+h<=b or x>=a+c or y>=b+d, "Web card overlapped the conversation")
            self.headers_for(200, "text/event-stream")
            self.event({"content":"Your focus note is on the board."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


class Screen:
    def __init__(self, monitor):
        self.m = monitor
        self.seat = Seat(monitor)
        from grid import Grid
        self.grid = Grid.of(monitor)
        self.u = self.grid.unit
        self.x, self.y, self.w, self.h = 39, 27, 78, 60

    def px(self, *values):
        return [*self.grid.point(*values[:2]), *(round(v*self.u) for v in values[2:])]

    def click(self, x, y):
        self.m.click(*self.px(x, y))
        self.m.move(16, 16)
        time.sleep(.32)

    def drag(self, x, y, dx, dy):
        self.m.move(*self.px(x, y))
        self.m.button(True)
        for step in range(1, 6):
            self.m.move(*self.px(x + dx * step / 5, y + dy * step / 5))
        self.m.button(False)
        self.m.move(16, 16)
        time.sleep(.42)

    def crop(self, x, y, w, h, rgb=None):
        return region(rgb or frame(self.m), self.m.width, *self.px(self.x + x, self.y + y, w, h))

    def body(self):
        return self.crop(2, 8, self.w - 5, self.h - 18)

    def active(self, rgb=None):
        pixels = self.crop(self.w - 24, self.h - 8, 16, 4, rgb)
        return pixels.count(bytes.fromhex("315eee")) > self.u ** 2 * 26

    def check(self, opened, auto=True):
        def matches():
            rgb = frame(self.m)
            if self.active(rgb) != opened:
                return False
            if not opened:
                return True
            switch = self.crop(self.w - 15, 2, 7, 4, rgb)
            return (switch.count(bytes.fromhex("315eee")) > self.u ** 2 * 3) == auto
        until(matches, f"Expected open={opened}, auto={auto}, rect={self.x,self.y,self.w,self.h}")
        time.sleep(.25)

    def preview(self):
        self.click(94, 95)

    def via_context(self):
        self.click(99, 3)
        self.click(110, 75.5)


def check_answers(arch, mode):
    image = vm.verify(arch, orbit=True)
    cloud = ctx.checks.cloud
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch, tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as f:
        cloud.canvas.ROOTFS = image / "rootfs.cpio.gz"
        initrd = cloud.test_initrd(Path(tmp), f.ca)
        f.http.RequestHandlerClass = AnswerHandler
        f.visible_rect, f.note_step = None, 0
        f.pending_chat, f.wire_sizes, f.live_tool = [], [], None
        opts = dict(scratch=scratch, accelerate=True, initrd=initrd, host_cursor=True)
        history = []

        def connect(serial):
            console = ctx.Console(serial, f)
            console.wait(0, b"AIOS: eth0 ready ip=", cloud.PROMPT, timeout=45)
            run = console.command
            run(f"ai endpoint https://10.0.2.2:{f.port}", "Endpoint changed.")
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(f.key), b"Key loaded for ", cloud.PROMPT)
            run("ai on", "Cloud on:")
            run("ai context default", "Default context policy restored.")
            run("ai status", "turns=0 share=off")
            history.clear()
            return run

        def ask(question, answer, tool=False):
            if tool:
                f.pending_chat.append((question, list(history), None, 0))
            f.pending_chat.append((question, list(history), answer, int(tool)))
            run("ask " + question, answer, "AI done. tools=" + str(int(tool)))
            require(not f.errors and not f.pending_chat, "Unexpected generation or incomplete history")
            if not tool:
                history.extend(pair(question, answer))
            time.sleep(.34)

        with guest(arch, mode, logs=Path(tmp)/"before", **opts) as (_, m, serial):
            run = connect(serial)
            s = Screen(m)
            ask("give me a plan", "Start with the two most important tasks.")
            ask("what time is it", "The system clock is ready.", tool=True)
            ask("plan my afternoon", "第一步，列出今天要做的事。第二步，选一件事专注完成。")
            ask("more detail", "Focus for twenty minutes, then take a five-minute break.")
            s.preview()
            s.check(True)
            bottom = s.body()
            m.move(*s.px(80, 49))
            for down in (True, False):
                m.input({"type":"btn","data":{"button":"wheel-up","down":down}})
            m.move(16, 16)
            until(lambda: s.body() != bottom, "Wheel did not scroll")
            s.seat.press("home")
            time.sleep(.55)
            first = s.body()
            require(first != bottom, "Home did not show prior turns")
            # Captured pointer stays with the thumb even outside the track.
            # Compare the actual text with the same range reached by keyboard.
            bar = s.x + s.w - 1.3
            s.drag(bar, s.y + 9, 0, s.h)
            until(lambda: s.body() == bottom, "Scrollbar failed to reach the newest turn")
            s.drag(bar, s.y + s.h - 11, 0, -s.h)
            until(lambda: s.body() == first, "Scrollbar failed to reach the first turn")
            s.seat.press("pgdn")
            until(lambda: s.body() != first, "Page Down did not advance the conversation")
            s.seat.press("end")
            until(lambda: s.body() == bottom, "End did not return to the exact last frame")
            s.drag(70, 40, 0, 20)
            require(s.body() != bottom, "Touch drag did not scroll")
            s.click(s.x + 8, s.y + s.h - 6)
            until(lambda: s.body() == bottom, "Jump to latest did not return to the original text")
            # One outside click must both collapse the card and open the editor.
            s.click(80, 95)
            s.check(False)
            s.seat.type("ok")
            f.pending_chat.append(("ok", list(history), "Ready.", 0))
            s.seat.press("ret")
            until(lambda: not f.pending_chat and not f.errors, "Outside click did not reach the orb")
            history.extend(pair("ok", "Ready."))
            time.sleep(.75)
            run("ai status", "turns=4 share=off", "history_sent=3 ")
            print("PASS", arch, "answer history, actual tool turn, wheel, scrollbar, keyboard and click-through", flush=True)
            s.via_context()
            s.check(True)
            s.click(s.x+s.w-11, 31)
            s.check(True, False)
            s.drag(53, 31, 12, -9)
            s.x, s.y = 51, 18
            s.check(True, False)
            s.drag(s.x+s.w-3, s.y+s.h-3, 12, 6)
            s.w, s.h = 90, 66
            s.check(True, False)
            s.click(30, 80)
            s.check(True, False)
            # Copy just the last answer and submit it via the card's editor.
            s.click(s.x + s.w - 6, s.y + s.h - 17)
            f.visible_rect = [s.x, s.y, s.w, s.h]
            s.click(s.x + s.w - 15, s.y + s.h - 5)
            s.check(True, False)
            s.seat.press("ctrl+v")
            f.pending_chat.append(("Ready.", list(history), "The next item is ready.", 0))
            s.seat.press("ret")
            until(lambda: not f.pending_chat and not f.errors, "Follow-up submission failed")
            history.extend(pair("Ready.", "The next item is ready."))
            time.sleep(.65)
            s.check(True, False)
            before = s.body()
            run("ask show a focus note", "Your focus note is on the board.", "AI done. tools=1")
            run("ai status", "web_display=verified", "history_sent=5 ")
            require(f.note_step == 2 and not f.errors, "Application not verified")
            s.check(True, False)
            require(s.body() != before, "Operation result did not update visible history")
            print("PASS", arch, "copy one reply, private history, live placement and verified web-card result", flush=True)
            s.click(s.x+s.w-4.5, s.y+4)
            s.check(False)
            s.preview()
            s.check(True, False)
            s.click(99, 3)
            s.click(50, 75.5)
            s.check(False)
            run("ai status", "turns=0 share=off", "cloud=on key=loaded")
            history.clear()
            f.visible_rect = None
            s.via_context()
            s.check(True, False)
            empty = s.body()
            s.seat.press("esc")
            s.check(False)
            ask("synthetic-note-84726", "synthetic-response-41762")
            s.preview()
            s.check(True, False)
            require(s.body() != empty, "The new answer failed to appear")
            run("ai context revoke", "Context revoked")
            s.check(False)
            s.via_context()
            s.check(True, False)
            require(s.body() == empty, "Revocation left readable turns")
            run("ai off", "Key and history cleared.")
            run("ai status", "cloud=off key=missing")
            s.check(False)
            require(len(f.wire_sizes) == 10 and not f.errors, "Reading history made an extra request")
            print("PASS", arch, "move, resize, persistent focus, follow-up, close, clear and revoke", flush=True)
        disk = (Path(scratch.name) / f"{arch}-{mode}-test.img").read_bytes()
        expected = b'{"items":[{"auto":false,"h":66,"w":90,"x":51,"y":18}],"v":1}'
        require(expected in disk, "No committed answer preference in the disposable object volume")
        require(not any(marker in disk for marker in [b"synthetic-note-84726", b"synthetic-response-41762",
                    b"private-reasoning-marker", f.key.encode()]), "Private conversation reached disk")
        with guest(arch, mode, logs=Path(tmp)/"after", **opts) as (_, m, serial):
            run = connect(serial)
            s = Screen(m)
            s.x, s.y, s.w, s.h = 51, 18, 90, 66
            s.check(False)
            s.via_context()
            s.check(True, False)
            require(s.body() == empty, "Reboot restored conversation content")
            s.click(22, 72)
            s.check(True, False)
            s.click(s.x+s.w-11, s.y+4)
            s.check(True)
            s.click(22, 72)
            s.check(False)
            run("ai off", "Key and history cleared.")
            run("ai status", "cloud=off key=missing")
            require(not f.errors and len(f.wire_sizes) == 10, "Reboot or UI generated a request")
    print("PASS", arch, mode, "only geometry and switch persisted through reboot", image.name[:12], flush=True)
