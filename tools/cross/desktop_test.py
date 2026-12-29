"""Reboot the same disposable volume. Only the first Orbit boot gets a loopback model."""
import argparse
import os
from pathlib import Path
import re
import time
import tempfile
from types import SimpleNamespace

from cards_test import drag
from cloud_fixture import require
from html_cards_test import make, write
from legacy_objects_test import console
from mcp_test import selective_cards, transaction
from smoke import inspect_canvas
from system_objects_test import wait
import vm
import web_cards_test as wc


def snapshot(monitor, name):
    if os.environ.get("AIOS_CARD_EVIDENCE"):
        path = (Path("build") / ("desktop-" + name + ".png")).resolve()
        monitor.execute("screendump", filename=str(path), format="png")


def settled(run, monitor, count):
    return wait(run, monitor, lambda d: len(d["cards"]) == count and all(c[4] for c in d["cards"]),
                "Restored set did not settle", timeout=120)["cards"]


def base(arch):
    """Exercise a manual canvas with neither a model nor an Orbit volume."""
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        def open_guest(tag):
            return wc.guest(arch, None, scratch=scratch, accelerate=True, logs=Path(tmp) / tag)

        def bounds(run):
            data = inspect_canvas(run, settle=4)
            return {tuple(view["bounds"][key] for key in ("x", "y", "w", "h"))
                    for view in data["occupied"]}

        with open_guest("before") as (_, monitor, serial):
            run = console(serial)
            clock, recipe = selective_cards()
            clock.update(x=8, y=12)
            wc.ctx.install_windows(SimpleNamespace(command=run), monitor, [clock, recipe], [])
            inspect_canvas(run, settle=4)
            drag(monitor, 12*8, 15*8, 6*8, 12*8)
            monitor.move(16, 16)
            time.sleep(.4)
            expected = bounds(run)
            require((15, 24, 30, 15) in expected, "Manual card not moved " + str(expected))
            box = (124, 29, 28, 49)
            steady = wc.ctx.window_pixels(monitor, wc.frame(monitor), box)
        with open_guest("after") as (_, monitor, serial):
            run = console(serial)
            require(bounds(run) == expected, "Lost manual placement")
            require(wc.ctx.window_pixels(monitor, wc.frame(monitor), box) == steady,
                    "Native recipe did not repaint")
            monitor.move(43*8+4, 26*8+4)
            time.sleep(.3)
            monitor.click(43*8+4, 26*8+4)
            monitor.move(16, 16)
            time.sleep(.6)
            require(bounds(run) == expected - {(15, 24, 30, 15)}, "Restored close button did not work")
        print("PASS", arch, "offline base, manual drag, restart, pixels and close", flush=True)


def folder_projection(ask, run, monitor, serial):
    # The local model fixture never attaches a file volume. A typed filter on
    # an offline view is still private. CardsHandler checks the entire request
    # for the sentinel, including messages and tool descriptions.
    from folder_test import Board
    desk = Board(monitor, serial, serial.path.parent)
    desk.keys("f5", wait=.57)
    desk.click(51, 16, .75)
    desk.rows("")
    blank = desk.ink(7, 30, 24, 3.5)
    desk.keys("ctrl+f")
    desk.write("privatedraft")
    require(desk.ink(7, 30, 24, 3.5) != blank, "Missing private folder filter")

    def frame_only(cards, board, names, replies):
        views = [w for w in board["windows"] if w["role"] == "folder"]
        require(len(views)==1 and views[0].get("arrange_ref") and views == [
                    dict(role="folder", title="文件夹", state="visible", bounds=[0,15,75,66],
                         maximized=False, arrange_ref=views[0]["arrange_ref"], arrange_min_vu=[60,48])],
                "Unexpected public folder projection")
        require(not any(n.startswith(("files_", "system_files")) for n in names), "File tool exposed")
    ask("which windows are on this whiteboard", frame_only)
    desk.click(71.4, 19, .7)
    require(not desk.window() and b"privatedraft" not in desk.log(), "Folder close or privacy failed")


def exercise(ask, run, monitor, serial):
    run("ai orbit status", "window=collapsed", "bounds=0,6,42,6", "actions=0", "document=0")
    require(not wc.state(run)["cards"] and not inspect_canvas(run)["ai_nodes"], "Nonempty new volume")
    snapshot(monitor, "empty")
    folder_projection(ask, run, monitor, serial)

    def draw(cards, board, names, replies):
        if not replies:
            require("orbit_open" in names and "canvas_layout" in names, "Startup disabled Orbit tools " + str(sorted(names)))
            return "canvas_inspect", {"plan": {"sizing": "exact"}}
        if len(replies) == 1:
            return "canvas_apply", transaction(replies[0], dict(kind="create", node=selective_cards()[0]))
        require(replies[-1].get("status") == "committed", "Clock not committed " + str(replies[-1]))
    ask("show a clock", draw, "slash")
    require(wc.ctx.scene_summary(inspect_canvas(run))[1] == {(126, 9, 30, 15)}, "Missing native clock")

    def create(cards, board, names, replies):
        if not replies:
            tokyo = make("Tokyo", '<section><b>TOKYO</b><time data-bind="clock" data-zone="Asia/Tokyo"></time></section>',
                         "section{background:#172f56;color:#fff;padding:24px;min-height:100vh}"
                         "b{letter-spacing:2px;color:#ace6f4}time{display:block;font:bold 36px sans-serif}", 18)
            tokyo["at"] = [5, 21]
            labels = ("First light", "Morning walk", "Breakfast", "Garden path", "Market", "Lunch",
                      "The canal", "Bookshop", "Museum", "Studio", "Evening walk", "Dinner")
            article = make("Field guide", "<section><h1>Kyoto</h1>" +
                           "".join(f"<p>{i+1:02}  {label}</p>" for i, label in enumerate(labels)) + "</section>",
                           "section{background:#faf1dd;color:#58391b;padding:16px}"
                           "p{border-bottom:1px solid #d4bc9c;line-height:28px}", 37)
            article["at"] = [53, 18]
            timer = wc.sample()[1]
            timer["at"] = [95, 45]
            note = dict(op="create", title="Desk note", at=[8, 57], viewportVU=dict(w=35, h=18),
                        style=dict(background="#dcf2e7", color="#194737", padding=18),
                        elements=[dict(id="a", kind="heading", text="散步计划"),
                                  dict(id="b", kind="text", text="下午四点 · 鸭川河畔")])
            return write(tokyo, article, timer, note)
        require(replies[-1].get("verified") and len(cards) == 4,
                "Mixed batch failed " + str(replies[-1]))
    ask("Add two clocks, my walking guide and a note", create)
    settled(run, monitor, 4)

    def update(cards, board, names, replies):
        if not replies:
            note = cards["Desk note"]
            return write(dict(op="patch", target=note["ref"], revision=note["revision"],
                              changes=[dict(id="a", text="京都散步")]))
        require(replies[-1].get("verified"), "Edit failed " + str(replies[-1]))
    ask("Rename the heading in the desk note", update)

    g = wc.Grid.of(monitor)
    anchor = g.point(6+36//2, 21+1)
    monitor.move(*anchor)
    time.sleep(.24)
    drag(monitor, *anchor, 3*g.unit, 3*g.unit)
    wait(run, monitor, lambda d: any(c[3][:2] == [9, 24] for c in d["cards"]),
         "Drag not presented")
    monitor.move(64*8, 35*8)
    time.sleep(.2)
    for down in (True, False):
        monitor.input({"type":"btn", "data":{"button":"wheel-down", "down":down}})
    monitor.move(16, 16)
    # The scroll animation can span several WPE pushes, especially under TCG.
    previous = 0

    def scrolled(data):
        nonlocal previous
        offset = next(c for c in data["cards"] if c[3][0] == 54)[6]
        stable = offset > 0 and offset == previous
        previous = offset
        return stable and all(c[4] for c in data["cards"])

    before = wait(run, monitor, scrolled, "Scroll not presented", timeout=12)["cards"]
    timer = next(c for c in before if c[12])
    require(timer[12][0][1] and timer[11] == 1, "Timer not running")
    require(len(re.findall(rb"\b[0-9a-f]{24}\b", run("objects list"))) == 1,
            "Passive views created business objects")
    snapshot(monitor, "before")
    # Compare each static region with the same pixels on the next boot.
    def stable(guest):
        rgb = wc.frame(guest)
        return tuple(wc.ctx.window_pixels(guest, rgb, box) for box in ((127,11,25,5), (9,58,33,15)))
    expected = stable(monitor)
    def settings(cards, board, names, replies):
        if not replies:
            return "system_settings_show", dict(items=["dark_mode"])
        require(replies[-1].get("verified"), "Settings not shown")
    ask("Show dark mode", settings)
    # Move the strip away and leave it there. A reboot must reset it.
    drag(monitor, 8, 72, 48, 24)
    monitor.move(16, 16)
    time.sleep(.4)
    run("ai orbit status", "window=collapsed", "bounds=6,9,42,6", "actions=0", "document=0")
    snapshot(monitor, "shutdown")

    def restart(run, guest, serial, rows):
        require(wc.ctx.scene_summary(inspect_canvas(run))[1] == {(126, 9, 30, 15)}, "Missing native clock after restart")
        require([c[3] for c in before] == [c[3] for c in rows], "Order or placement changed")
        require([c[6] for c in before] == [c[6] for c in rows], "Scroll changed")
        require(stable(guest) == expected, "Restored heading or edited note pixels differ")
        now = next(c for c in rows if c[12])
        require(now[11]==timer[11] and now[12][0][1] and 0 < now[12][0][0] < timer[12][0][0],
                "Replayed a write or reset a running timer")
        require(b"Orbit submit" not in serial.path.read_bytes(), "Restoration navigated")
        require(wc.ctx.window_pixels(guest,wc.frame(guest),(47,6,30,9)).count(bytes.fromhex("ffffff"))<1000,
                "Settings view survived cold boot")
        snapshot(guest, "restored")
        def ticks():
            rgb = wc.frame(guest)
            return [wc.ctx.window_pixels(guest, rgb, box) for box in ((127,17,26,5), (9,25,32,15))]
        first = ticks()
        changes = [0, 0]
        end = time.monotonic()+10
        # A compositor tick and a WebKit frame arrive on separate queues.
        while min(changes) < 2:
            time.sleep(.35)
            current = ticks()
            changes = [total+int(a!=b) for total,a,b in zip(changes,first,current)]
            first = current
            require(time.monotonic()<end, "Clock updates [native, web] " + str(changes))
        print("PASS native and WebView tick counts", changes, flush=True)
        # Close a native clock and a pure card, then maximize the other.
        for x, y in [(154.5,11), (43.5,58.5), (85.5,19.5)]:
            guest.move(*wc.Grid.of(guest).point(x,y))
            time.sleep(.22)
            guest.click(*wc.Grid.of(guest).point(x,y))
            time.sleep(.65)
        guest.move(16,16)
        snapshot(guest, "after-closure")
        remaining = settled(run, guest, 3)
        require(not wc.ctx.scene_summary(inspect_canvas(run))[1] and
                any(c[7] and c[3]==wc.Grid.of(guest).usable() for c in remaining), "Close or maximize failed")
        print("PASS mixed restore, title, order, scroll, clock ticks and timer revision", flush=True)
    return restart


def third(run, monitor, serial):
    rows = settled(run, monitor, 3)
    require(not wc.ctx.scene_summary(inspect_canvas(run))[1], "Closed native clock reappeared")
    require([r[3] for r in rows if r[7]] == [wc.Grid.of(monitor).usable()], "Fullscreen did not adapt to resolution")
    require(all(c[3][:2]!=[9,57] for c in rows), "Closed passive card reappeared")
    run("ai orbit status", "window=collapsed", "bounds=0,6,42,6", "actions=0", "document=0")
    snapshot(monitor, "maximized")
    monitor.move(1561, 67)
    time.sleep(.3)
    monitor.click(1561, 67)
    monitor.move(16,16)
    rows = wait(run, monitor, lambda d: all(not c[7] for c in d["cards"]), "Restore window size")["cards"]
    require(any(c[3]==[54,18,36,39] for c in rows), "Lost normal size")
    require(b"Orbit submit" not in serial.path.read_bytes(), "Unexpected navigation")
    snapshot(monitor, "resized")
    print("PASS second reboot, closures, maximized area and normal rectangle at 1600x900", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    parser.add_argument("--mode", choices=("WA", "WB", "base", "all"), default="all")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        if args.mode in ("base", "all"):
            base(arch)
        for mode in ("WA", "WB"):
            if args.mode in (mode, "all"):
                wc.check(arch, mode, True, scenario=exercise, expand=False, third_boot=third)
