"""Explicit whole-desktop arrangement in two disposable AIOS guests.

Use the normal Linux-enabled WA image with no daily disks. Only synthetic
cards are sent to a loopback TLS model. Observe both tool replies and the
next independently queried display, client identity and pixels.
"""
import argparse
import os
from pathlib import Path
import re
import tempfile
import time

import web_cards_test as wc
from cards_test import drag
from cloud_fixture import require
from grid import Grid
from html_cards_test import make, write
from input_test import Seat
from mcp_test import selective_cards, transaction
from smoke import inspect_canvas
from system_objects_test import wait
import vm


def snapshot(m, label):
    if os.environ.get("AIOS_ARRANGE_EVIDENCE"):
        target = Path("build") / ("arrange-" + label + ".png")
        m.execute("screendump", filename=str(target.resolve()), format="png")


def spaced(boxes, area):
    for i, (x, y, w, h) in enumerate(boxes):
        require(all(v % 3 == 0 for v in (x, y, w, h)) and w > 0 and h > 0 and
                x >= area[0] and y >= area[1] and x+w <= area[0]+area[2] and y+h <= area[1]+area[3],
                "Off-grid window or system bar intrusion " + str(boxes))
        for l, t, width, height in boxes[:i]:
            require(x+w+3 <= l or y+h+3 <= t or l+width+3 <= x or t+height+3 <= y,
                    "Less than one grid cell between frames " + str(boxes))


def panel(board, role):
    return next(w for w in board["windows"] if w["role"] == role)


def windows(board):
    return {w.get("title", w["role"]): w["bounds"] for w in board["windows"]
            if w.get("state") != "minimized" and w["role"] != "dock_card"}


def observe(ask, question, *, gap=True):
    out = {}

    def read(cards, board, names, replies):
        require(not replies and "canvas_arrange" in names, "Missing desktop tool " + str(sorted(names)))
        offer = board["arrangement"]
        refs = [w["arrange_ref"] for w in board["windows"] if "arrange_ref" in w]
        require(offer["gap_vu"] == 3 and len(set(refs)) == len(refs) == offer["movable"],
                "Missing or aliased layout reference")
        if gap:
            spaced(list(windows(board).values()), board["area_vu"])
        out.update(board)

    ask(question, read)
    return out


def arrange(ask, question, options, *, expect="committed", issue=None, before=None):
    out = {}

    def plan(cards, board, names, replies):
        if not replies:
            if before:
                before(board)
            args = options(board) if callable(options) else options
            return "canvas_arrange", args
        r = replies[-1]
        require(not names and len(replies) == 1 and r["status"] == expect, "Unexpected receipt " + str(r))
        if issue:
            require(r.get("error") == issue and not r.get("verified"), "Wrong rejection " + str(r))
        else:
            require(r.get("verified") and r["changed"] == (expect == "committed"), "No proof " + str(r))
            if r["action"] != "undo":
                require(r["gap_vu"] == 3, "Missing hard gap")
                spaced(list(windows(board).values()), board["area_vu"])
        out.update(board)

    ask(question, plan)
    return out


def content(arch):
    def exercise(ask, run, monitor, serial):
        g = Grid.of(monitor)
        seat = Seat(monitor)
        require((g.width, g.height) == (159, 99), "Unexpected desktop extent")

        def click(x, y):
            monitor.click(*g.point(x, y))
            monitor.move(16, 16)
            time.sleep(.5)

        def native(cards, board, names, replies):
            if not replies:
                return "canvas_inspect", {"plan": {"sizing": "exact"}}
            if len(replies) == 1:
                return "canvas_apply", transaction(replies[0], dict(kind="create", node=selective_cards()[0]))
            require(replies[-1]["status"] == "committed", "Missing native clock")

        ask("show me a JST clock", native)
        clock = re.search(rb" (\d+)@126,9\b", run("ai layout list", "Local root IDs:"))
        require(clock, "Native view not found")
        run("ai layout pin " + clock[1].decode(), "View pinned.")

        def create(cards, board, names, replies):
            if replies:
                require(len(cards) == 3 and replies[-1].get("verified"), "Cannot show three cards " + str(replies[-1]))
                return
            a = make("Focus", "<section><small>STUDIO  /  01</small><h1>Focus</h1>"
                     "<p>Review sketches</p><p>Set priorities</p><p>Write notes</p></section>",
                     "html body,section{background:#163d49;color:#ffffff}section{padding:20px;min-height:100vh}small{color:#b0dbc8}"
                     "h1{font-size:36px}p{border-top:1px solid #527983;padding-top:10px}", 36)
            a.update(at=[9, 21], viewportVU=dict(w=42, h=36))
            b = make("Route", "<section><small>KYOTO  /  02</small><h1>Weekend</h1>"
                     "<p>08:30  Kamo River</p><p>10:15  Garden walk</p><p>12:00  Lunch</p></section>",
                     "html body,section{background:#fff4db;color:#53321b}section{padding:20px;min-height:100vh}"
                     "h1{font-size:28px}p{border-bottom:1px solid #e3c998;padding-bottom:9px}", 39)
            b.update(at=[60, 24], viewportVU=dict(w=39, h=39))
            c = make("Fixed", "<section><b>NOTES  /  03</b><p>Pack a camera.</p></section>",
                     "html body,section{background:#f0ddea;color:#52265e}section{padding:18px;min-height:100vh}", 18)
            c.update(at=[111, 45], resizable=False, viewportVU=dict(w=36, h=18))
            return write(a, b, c)

        ask("Make two flexible cards and a small fixed note", create)
        before = observe(ask, "Where are my cards now?")
        strip = panel(before, "address_launcher")
        pinned = panel(before, "clock")
        require("arrange_ref" not in strip and pinned.get("pinned") and "arrange_ref" not in pinned,
                "Stationary window was granted")
        require(all("position_locked" not in w and "protected" not in w for w in before["windows"])
                and "move" in strip["actions"] and pinned.get("dismissible"),
                "Tiling exclusions affected normal window actions")
        origin = windows(before)
        require(before["arrangement"]["movable"] == 3, "Wrong pinned count")
        deadline = lambda: wait(run, monitor, lambda d: len(d["cards"]) == 3 and
                                all(r[4] for r in d["cards"]) and not d["pending"],
                                "WebViews did not settle", timeout=35)["cards"]
        identities = lambda: sorted((r[0], r[1], r[11]) for r in deadline())
        versions = identities()
        snapshot(monitor, arch+"-before")
        click(86, 3)  # real one-click toolbar
        deadline()
        organized = observe(ask, "Check the new positions")
        after = windows(organized)
        require(organized["arrangement"]["can_undo"] and after != origin and
                after["Orbit"] == origin["Orbit"] and after["JST"] == origin["JST"] and
                after["Fixed"][2:] == origin["Fixed"][2:] and identities() == versions,
                "Incorrect rearrangement " + str(after))
        coverage = sum(w*h for x, y, w, h in after.values()) * 100 // (g.width*(g.height-6))
        require(coverage >= 84 and after["Fixed"][1] == 6 and after["Focus"][1] == after["Route"][1],
                "Wasted the clear row or the full-width reading area " + str(after))
        print("PASS", arch, coverage, "percent coverage with two stationary frames", flush=True)
        snapshot(monitor, arch+"-balanced")
        # Interior samples after an actual resize, not just declared geometry.
        image = wc.frame(monitor)
        for name, color in [("Fixed", "f0ddea"), ("Focus", "163d49"), ("Route", "fff4db")]:
            x, y, w, h = g.rect(*after[name])
            pixels = b"".join(image[3*(i*monitor.width+x):3*(i*monitor.width+x+w)] for i in range(y,y+h))
            require(pixels.count(bytes.fromhex(color)) > w*h//3, "Stale client pixels " + name)
        seat.press("f8")
        time.sleep(.5)
        same = arrange(ask, "Tidy it once more", {}, expect="ok")
        require(windows(same) == after, "Repeated arrangement drifted")
        seat.press("shift+f8")
        time.sleep(.65)
        deadline()
        require(windows(observe(ask, "Check undo")) == origin, "One-step undo did not restore original frames")
        click(90.5, 3)
        snapshot(monitor, arch+"-choices")
        click(120, 68)  # this invocation only, move without resizing
        snapshot(monitor, arch+"-preserve")
        click(69, 46)
        deadline()
        changed = observe(ask, "Which windows are in columns?")
        require(windows(changed) != origin and
                all(b[2:] == origin[k][2:] for k, b in windows(changed).items()),
                "One-time size lock changed a card or failed to tile")
        undone = arrange(ask, "Undo arranging the board", {"action":"undo"})
        require(windows(undone) == origin, "AI could not undo a local edit")
        seat.press("f8")
        time.sleep(.55)
        deadline()
        require(windows(observe(ask, "Check the original default resizing policy")) == after,
                "One-time size lock leaked to the default action")
        seat.press("shift+f8")
        time.sleep(.6)
        deadline()
        run("ai layout unpin " + clock[1].decode(), "View unpinned.")
        arranged = arrange(ask, "Group the whole desktop without changing sizes", {"resize":False})
        boxes = windows(arranged)
        require(boxes["JST"] != origin["JST"] and boxes["Orbit"] == origin["Orbit"] and
                all(b[2:] == origin[k][2:] for k,b in boxes.items()) and identities() == versions,
                "Unpinned clock or fixed-size constraint failed")
        rejected = arrange(ask, "Do not tile with a fabricated target",
                           {"style":"focus", "focus":"a0_999"}, expect="rejected", issue="stale_target")
        require(windows(rejected) == boxes, "Invalid reference changed layout")
        rejected = arrange(ask, "Check an illegal override", {"gap_vu":0},
                           expect="rejected", issue="invalid_arguments")
        require(windows(rejected) == boxes, "Gap override changed layout")
        x, y, w, h = g.rect(*boxes["Route"])
        monitor.move(x+w//2, y+g.unit)
        time.sleep(.35)
        drag(monitor, x+w//2, y+g.unit, 3*g.unit if x < 85*g.unit else -3*g.unit, 0)
        time.sleep(.55)
        moved = observe(ask, "Where did I move the route?", gap=False)
        require(not moved["arrangement"]["can_undo"] and windows(moved)["Route"] != boxes["Route"],
                "Drag not honored after arrangement")
        undo = arrange(ask, "Undo a stale desktop arrangement", {"action":"undo"},
                       expect="rejected", issue="nothing_to_undo")
        require(windows(undo) == windows(moved), "Lost a manual placement")
        seat.press("f8")
        time.sleep(.5)
        deadline()
        final = observe(ask, "Check the finished desk")
        fixed = panel(final, "clock")["bounds"]
        run("ai orbit status", "window=collapsed", "bounds=0,6,42,6", "actions=0", "document=0")
        require(identities() == versions, "A card was recreated")
        snapshot(monitor, arch+"-final")

        # A launcher that the user moved is a real obstacle, not an instruction
        # to create a fresh strip in the default corner. A one-row Settings
        # card participates in placement without changing the setting itself.
        drag(monitor, *g.point(1, 9), 6*g.unit, 3*g.unit)
        monitor.move(16, 16)
        time.sleep(.55)
        run("ai orbit status", "window=collapsed", "bounds=6,9,42,6", "actions=0", "document=0")

        def settings(cards, board, names, replies):
            if not replies:
                return "system_settings_show", {"items":["dark_mode"]}
            require(replies[-1].get("verified"), "No real settings card")

        ask("Show the dark mode switch", settings)
        with_switch = observe(ask, "Where are the switch and the moved launcher?", gap=False)
        old = windows(with_switch)
        require(old["Orbit"] == [6,9,42,6] and
                all(old[k] == b for k,b in windows(final).items() if k != "Orbit"),
                "Launcher or Settings triggered an unsolicited arrangement")
        chosen = arrange(ask, "Organize the full board in two directions", {"style":"columns"})
        result = windows(chosen)
        require(result["Orbit"] == old["Orbit"] and result["Settings"][2:] == old["Settings"][2:] and
                panel(chosen, "system_settings")["items"] == ["dark_mode"],
                "Reset the launcher, resized Settings or changed its contents")
        undo = arrange(ask, "Undo once more", {"action":"undo"})
        require(windows(undo) == old, "Settings or a content card moved during undo")
        print("PASS", arch, "manual and MCP arrangement, keyboard, pins, settings, launcher, client identity and stale undo", flush=True)

        def restored(run, monitor, serial, rows):
            require(wc.ctx.scene_summary(inspect_canvas(run))[1] == {tuple(fixed)}, "Clock geometry lost after reboot")
            spaced([r[3] for r in rows]+[fixed, origin["Orbit"]], g.usable())
            snapshot(monitor, arch+"-restored")
            # No model, test CA or undo history on the second boot. Exercise
            # the real chooser and undo button against the restored clients.
            offline = Seat(monitor)
            signature = lambda v: sorted((r[0], r[3], r[11]) for r in v)
            initial = signature(rows)

            def settled(undo):
                ready = wait(run, monitor, lambda d: len(d["cards"]) == len(rows) and
                             all(r[4] for r in d["cards"]) and not d["pending"] and
                             (signature(d["cards"]) == initial) == undo,
                             "Offline arrangement did not settle", timeout=30)
                return ready["cards"]

            offline.press("ctrl+f8")
            time.sleep(.55)
            monitor.click(*g.point(91, 46))  # rows
            time.sleep(.55)
            new_rows = settled(False)
            current = wc.ctx.scene_summary(inspect_canvas(run))[1]
            require(len(current) == 1, "Lost the native clock when arranging offline")
            spaced([r[3] for r in new_rows]+[list(next(iter(current))), origin["Orbit"]], g.usable())
            offline.press("ctrl+f8")
            time.sleep(.55)
            snapshot(monitor, arch+"-offline-choices")
            monitor.click(*g.point(50, 68))
            monitor.move(16, 16)
            time.sleep(.6)
            settled(True)
            require(wc.ctx.scene_summary(inspect_canvas(run))[1] == {tuple(fixed)}, "Offline undo lost clock")
            run("ai status", "cloud=off key=missing")
            print("PASS", arch, "offline Ctrl+F8 layout chooser, one-click undo and surviving views", flush=True)
        return restored
    return exercise


def applications(arch):
    def exercise(ask, run, monitor, serial):
        g = Grid.of(monitor)
        seat = Seat(monitor)
        serial.wait("LINUX ready app=terminal")
        run("files status", "Files state=ready")
        seat.press("f5")
        time.sleep(.6)
        monitor.click(*g.point(51+(g.width-160)//2, 16+(g.height-100)//2))
        time.sleep(.95)
        monitor.move(16, 16)
        start = observe(ask, "List my folders and browser", gap=False)
        original = windows(start)
        require(len(original) == 2 and panel(start, "folder")["arrange_min_vu"] == [60,48],
                "Missing folder card " + str(original))
        # Two rectangles fit iff there is room along at least one axis for
        # their combined size and the gutter. Read actual startup dimensions:
        # these differ at high DPI, including on the daily QHD desktop.
        a, b = original.values()
        fits = a[2]+b[2]+3 <= g.width or a[3]+b[3]+3 <= g.height-6
        request = "Keep all sizes when tiling these two"
        if fits:
            placed = arrange(ask, request, {"resize":False})
            require(all(b[2:] == original[k][2:] for k,b in windows(placed).items()),
                    "Move-only changed a starting size")
            reset = arrange(ask, "Undo that first arrangement", {"action":"undo"})
            require(windows(reset) == original, "Move-only undo did not restore both windows")
        else:
            refused = arrange(ask, request, {"resize":False}, expect="rejected", issue="no_space")
            require(windows(refused) == original, "A partial pack leaked")
        print("PASS", arch, "initial frame dimensions", a[2:], b[2:], "preserve sizes feasible", fits,
              flush=True)

        def terminal(cards, board, names, replies):
            if not replies:
                return "linux_app", {"action":"open","app":"terminal"}
            require(replies[0].get("verified") and replies[0]["state"] == "opened", "No Wayland terminal")
        ask("open terminal", terminal)
        serial.wait("LINUX presented app=terminal", timeout=90)
        seat.type("echo privatedraft")
        seat.press("ret", "ctrl+l")
        time.sleep(.5)
        scene = observe(ask, "Which apps are visible?", gap=False)
        token = panel(scene, "linux_app")["window"]
        require(scene["arrangement"]["movable"] == 3, "Incomplete application set")
        snapshot(monitor, arch+"-app-before")
        args = {}

        def fix_option(cards, board, names, replies):
            if not replies:
                args.update(style="focus", focus=panel(board, "browser")["arrange_ref"], share=60)
                return "canvas_arrange", {**args, "side":"east"}
            if len(replies) == 1:
                require(names == {"canvas_arrange"} and replies[-1].get("error") == "invalid_side" and
                        windows(board) == windows(scene), "Unexpected option repair scope")
                return "canvas_arrange", {**args, "side":"right", "share":55}
            require(not names and replies[-1].get("error") == "scope_changed" and
                    windows(board) == windows(scene), "Retry changed unrelated settings")

        ask("Keep my exact requested layout while correcting the direction", fix_option)
        layout = {}

        def main_window(cards, board, names, replies):
            if not replies:
                args.update(style="focus", focus=panel(board, "browser")["arrange_ref"], side="right")
                return "canvas_arrange", {**args, "share":0.6}
            if len(replies) == 1:
                require(names == {"canvas_arrange"} and replies[-1].get("error") == "invalid_share" and
                        windows(board) == windows(scene), "Invalid ratio reached the compositor")
                return "canvas_arrange", {**args, "share":60}
            require(not names and replies[-1].get("verified") and replies[-1]["status"] == "committed",
                    "Corrected layout unverified " + str(replies[-1]))
            spaced(list(windows(board).values()), board["area_vu"])
            layout.update(board)

        ask("Put Orbit on the right at about 60 percent and tile the others", main_window)
        browser = panel(layout, "browser")["bounds"]
        require(browser[0]+browser[2] == g.width and browser[2] >= g.width//2 and
                panel(layout, "linux_app")["window"] == token, "Wrong primary or restarted app")
        run("ai orbit status", "window=visible", "actions=0", "document=0", "layout=daily")
        run("ai status", "last_commits=1", "desktop_verified=1")
        time.sleep(.7)
        snapshot(monitor, arch+"-app-after")
        # Check the live client in its new VU bounds. Use a command in this
        # disposable terminal only after all layout operations have finished.
        tx, ty, tw, th = g.rect(*panel(layout, "linux_app")["bounds"])
        image = wc.frame(monitor)
        sample = b"".join(image[3*(i*monitor.width+tx):3*(i*monitor.width+tx+tw)] for i in range(ty,ty+th))
        require(sample.count(bytes.fromhex("101928")) > tw*th//3, "No terminal body at target")
        # Round-trip both the maximized rectangle and its restore geometry,
        # even when Orbit completely obscures the live folder and terminal.
        def toggle_maximum(b):
            x, y, w, h = b
            monitor.click(*g.point(x+w-13.5, y+2.5))
            monitor.move(16, 16)
            time.sleep(.75)

        toggle_maximum(browser)
        full = observe(ask, "Is the browser maximized?", gap=False)
        require(panel(full, "browser")["maximized"] and
                panel(full, "browser")["bounds"] == g.usable(), "Maximize fixture missed its control")
        tiled = arrange(ask, "Tile the windows including the maximized browser", {})
        require(not panel(tiled, "browser")["maximized"], "Browser still covers the other views")
        restored = arrange(ask, "Undo that tile operation", {"action":"undo"})
        require(panel(restored, "browser")["maximized"] and windows(restored) == windows(full),
                "Lost maximized window or another client during undo")
        toggle_maximum(g.usable())
        stable = observe(ask, "Check the restored position")
        require(windows(stable) == windows(layout), "Lost the pre-maximize geometry")
        x, y, w, h = panel(layout, "folder")["bounds"]
        monitor.click(*g.point(x+w-8, y+4))
        time.sleep(.75)
        alone = observe(ask, "Which views are now minimized?")
        hidden = panel(alone, "folder")
        require(hidden["state"] == "minimized" and "arrange_ref" not in hidden and
                alone["arrangement"]["movable"] == 2, "Minimized view remained eligible")
        pair = arrange(ask, "Organize the two visible windows side by side", {"style":"columns"})
        require(panel(pair, "folder")["state"] == "minimized" and
                panel(pair, "folder")["bounds"] == hidden["bounds"] and
                panel(pair, "linux_app")["window"] == token, "Hidden geometry changed")
        x, y, w, h = panel(pair, "linux_app")["bounds"]
        monitor.click(*g.point(x+w/2, y+h/2))
        seat.type("exit")
        seat.press("ret")
        serial.wait("LINUX exit app=terminal code=0", timeout=45)
        run("ai orbit status", "actions=0", "document=0", "layout=daily")
        require(serial.path.read_bytes().count(b"LINUX process app=terminal ") == 1,
                "A layout relaunched the application")
        print("PASS", arch, "expanded Orbit, live folder and actual Wayland client, focus, maximize, restore and minimize", flush=True)
    return exercise


def live_page(arch):
    """Use the guest's isolated WebKit site. Verify state and hit testing, not just the frame."""
    from dock_test import until
    from orbit_test import orbit

    with tempfile.TemporaryDirectory(dir="build") as tmp, wc.guest(
            arch, "A", logs=tmp, accelerate=True, resources=(4, 4096)) as (_, monitor, serial):
        seat = Seat(monitor)
        g = Grid.of(monitor)
        serial.command("ai status", "cloud=off key=missing")
        serial.command("ai orbit status", "window=collapsed")
        monitor.click(*g.point(12, 9))
        orbit.type_address(monitor, "127.0.0.1:8777/")
        seat.press("ret")

        def loaded(bounds=None, document=1):
            required = {"window=visible", "layout=daily",
                        "busy=0", "content=1", "error=none", "actions=1", f"document={document}",
                        "back=1" if document > 1 else "back=0"}

            def matches():
                data = serial.command("ai orbit status", "AIOS > ")
                box = re.search(rb"bounds=(\d+),(\d+),(\d+),(\d+)", data)
                if not box or not required.issubset(data.decode(errors="replace").split()):
                    return None
                live = list(map(int, box.groups()))
                return live if bounds is None or bounds == live else None
            return until(matches, "Wrong Orbit bounds or state " + str((bounds, required)), 60)

        def control(color):
            def visible():
                rgb = wc.frame(monitor)
                # Client resizes can briefly present the new frame before
                # the site has painted into its new viewport.
                if orbit.page_visible(rgb):
                    return orbit.block(rgb, color, 18)
            return until(visible, "Missing page control after resize " + color)

        def click(b):
            x, y, w, h = b
            monitor.click(x+w//2, y+h//2)
            monitor.move(16, 16)

        original = loaded()
        require(original != g.usable(), "Expected the initial window to have room to grow")
        until(lambda: orbit.page_visible(wc.frame(monitor)), "Test page not displayed", 30)
        # The site's Advance frame button becomes shorter when its JS counter
        # increments. A fresh document would reset this local page state.
        initial = control("d5ebe0")
        click(initial)
        until(lambda: control("d5ebe0")[2] < initial[2]-15, "The live page did not advance")
        advanced = control("d5ebe0")
        snapshot(monitor, arch+"-page-original")
        seat.press("f8")
        loaded(g.usable())
        until(lambda: control("d5ebe0")[0] > advanced[0]+50, "Page did not reflow into the new bounds")
        require(control("d5ebe0")[2] == advanced[2], "The counter reset on resize")
        snapshot(monitor, arch+"-page-expanded")
        seat.press("shift+f8")
        loaded(original)
        until(lambda: control("d5ebe0") == advanced, "Page controls or state lost on undo")
        seat.press("f8")
        loaded(g.usable())
        until(lambda: control("d5ebe0")[0] > advanced[0]+50, "Second reflow did not settle")
        # Activate a real link at its new location. Only that click may navigate.
        click(control("17584e"))
        # A same-view link changes the document and enables Back. The
        # address bar remains the only submitter to orbit::Session.
        loaded(g.usable(), document=2)
        require(serial.path.read_bytes().count(b"Orbit submit") == 1, "Unexpected Orbit resubmission")
        until(lambda: control("d5ebe0")[2] == initial[2],
              "The second document was not presented after clicking its link")
        snapshot(monitor, arch+"-page-navigation")
        print("PASS", arch, "local WPE page state, undo and real link hit after arrangement", flush=True)


def fixed_linux(arch):
    """A fixed Wayland toplevel and a flexible browser. No network, login or saved images."""
    import linux_guest
    from dock_test import Lab, sample, tab_x, until

    _, initrd, disk = linux_guest.artifacts(arch)
    with tempfile.TemporaryDirectory(dir="build") as tmp, wc.guest(
            arch, "A", initrd=initrd, linux_image=disk, logs=tmp, accelerate=True,
            resources=(4, 6144), host_cursor=True) as (_, m, serial):
        lab = Lab(m, serial)
        g = lab.lattice
        seat = Seat(m)
        seat.press("f1")

        def browser():
            data = serial.command("ai orbit status", "AIOS > ")
            match = re.search(rb"window=visible bounds=([\d,]+)", data)
            return tuple(map(int, match[1].split(b","))) if match else None

        before = until(browser, "Orbit could not expand")
        view, initial = lab.wechat()
        w, h = initial[2:]
        m.move(16, 16)

        def locate(except_box=None):
            # Match the system tab and three remote edges of the exact same
            # frame. Never write screenshots or inspect the login code.
            rgb = wc.frame(m)
            for y in range(6, g.height-h+1, 3):
                for x in range(0, g.width-w+1, 3):
                    if (x, y, w, h) == except_box:
                        continue
                    dot = g.point(tab_x(x, w, "close", fixed=True), y+1.5)
                    if sample(rgb, m.width, *dot) != (241, 108, 104):
                        continue
                    l, t, width, height = g.rect(x, y, w, h)
                    points = [(l, t+height//2), (l+width-1, t+height//2), (l+width//3, t+height-1)]
                    if all(sample(rgb, m.width, *p) == (157, 186, 249) for p in points):
                        return (x, y, w, h)

        until(lambda: locate() == initial, "Missing initial fixed-size window")
        seat.press("f8")
        current = until(lambda: locate(initial),
                        "Fixed-size app was left covered or resized")
        spaced([until(browser, "Lost Orbit during arrangement"), current], g.usable())
        lab.proxy(current)  # real click at the moved location, no settings are saved
        seat.press("shift+f8")
        until(lambda: locate() == initial and lab.proxy_shown(initial), "Lost app state or bounds on undo")
        require(browser() == before and lab.log().count(b"LINUX process app=wechat ") == 1,
                "Orbit bounds changed or the fixed-size app relaunched")
        lab.close(initial, view)
        lab.quiet()
        print("PASS", arch, "fixed Wayland window, exact size, restored state and no relaunch", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    parser.add_argument("--case", choices=("all", "content", "apps", "qhd", "page", "fixed"), default="all")
    args = parser.parse_args()
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        if args.case in ("all", "content"):
            wc.check(arch, "WA", scenario=content(arch), expand=False, reboot=True)
        if args.case in ("all", "apps"):
            wc.check(arch, "WA", scenario=applications(arch), terminal=True, file_volume=True)
        if args.case in ("all", "qhd"):
            wc.check(arch, "WA", scenario=applications(arch+"-qhd"), terminal=True,
                     file_volume=True, resolution=(2560, 1440))
        if args.case in ("all", "page"):
            live_page(arch)
        if args.case in ("all", "fixed"):
            fixed_linux(arch)


if __name__ == "__main__":
    main()
