"""Verify interrupted desktop recovery, the first model turn and edits across reboots."""
import argparse
import json
import os
from pathlib import Path
import sqlite3
import tempfile
import time

from image import Archive
from orbit_test_vm import guest
from legacy_objects_test import console, seed_overlay, seed_volume
from cloud_fixture import require
from system_objects_test import wait
import vm
import web_cards_test as wc


def desktop(folder, *, broken):
    items = []
    for i in range(9 if broken else 5):
        source = dict(title=f"Card {i+1}", elements=[
            dict(id=f"line{j}", kind="text", text="本机恢复" * 32) for j in range(8)])
        items.append(dict(geometry=[5+48*(i%3), 15+24*(i//3), 32, 18, False],
                          manual=True, scroll=0, source=source))
    expected = [row["geometry"][:4] for row in items]
    # An incompatible record between healthy neighbours. A passive view
    # cannot request a new system object on boot, even with a valid field.
    if broken:
        items.insert(5, dict(geometry=[118, 12, 28, 12, False], manual=False, scroll=0,
                             source=dict(title="Unsupported", elements=[dict(id="x", kind="counter")],
                                         data=[dict(id="x", kind="counter", value=1)])))
    body = json.dumps(dict(v=1, items=items), separators=(",", ":"))
    if broken:
        require(len(body) > 40*1024, "Must cross a Core IPC boundary")
    path = folder / "desktop.db"
    db = sqlite3.connect(path)
    try:
        db.execute("CREATE TABLE desktop(owner INTEGER, scope TEXT, content TEXT, PRIMARY KEY(owner,scope))")
        db.execute("INSERT INTO desktop VALUES(1000,'web',?)", (body,))
        db.execute("PRAGMA user_version=4")
        db.commit()
    finally:
        db.close()
    archive = Archive()
    archive.add("desktop.db", path.read_bytes(), 0o100600)
    return archive, ["cat /desktop.db > /data/objects/personal.sqlite3"], expected


def check(arch):
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        folder = Path(tmp)
        archive, commands, expected = desktop(folder, broken=True)
        overlay = seed_volume(arch, folder, archive, commands)
        opts = dict(scratch=scratch, accelerate=True, resources=(6, 8192))
        with guest(arch, "A", logs=folder, initrd=overlay, **opts) as (_, monitor, serial):
            run = console(serial)
            require(wc.state(run)["pending"], "Did not interrupt a pending boot")
        # No test archive or credential for either subsequent boot.
        with guest(arch, "A", logs=folder/"second", **opts) as (_, monitor, serial):
            run = console(serial)
            deadline = time.monotonic()+105
            while True:
                state = wc.state(run)
                if len(state["cards"]) >= 4 and all(c[4] for c in state["cards"][:4]):
                    break
                require(time.monotonic() < deadline, "First batch timeout")
            require(state["pending"], "Did not catch an unfinished restore")
            require([c[3] for c in state["cards"][:4]] == expected[:4], "Lost order on interruption")
            monitor.move(35*8, 17*8)
            time.sleep(.3)
            monitor.click(35*8, 17*8)
            monitor.move(16, 16)
            serial.wait("CARDS_CLOSED 0", timeout=10)
            expected.pop(0)
            data = wait(run, monitor, lambda d: all(c[4] for c in d["cards"]),
                        "Partial desktop did not settle", timeout=180)
            require([c[3] for c in data["cards"]] == expected, "Corrupt view affected healthy neighbours")
            require(serial.path.read_bytes().count(b"DESKTOP web deferred=1")==1, "Missing isolated rejection")
            run("objects list", "Objects empty")
        with guest(arch, "A", logs=folder/"third", **opts) as (_, monitor, serial):
            run = console(serial)
            data = wait(run, monitor, lambda d: all(c[4] for c in d["cards"]),
                        "Second recovery did not settle", timeout=160)
            require([c[3] for c in data["cards"]] == expected, "Reopened a closed card or lost a neighbour")
            run("ai orbit status", "window=collapsed", "actions=0", "document=0")
            run("objects list", "Objects empty")
        print("PASS", arch, "multi-packet, interrupted restore, early close, isolated invalid entry", flush=True)


def first_question(arch):
    # Model calls stay on the local fixture. Submit before the second batch
    # starts. Unready frames must not leave the model with an empty tool set.
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        archive, commands, expected = desktop(Path(tmp), broken=False)
        overlay = seed_overlay(archive, commands)

    def exercise(ask, run, monitor, serial):
        def edit(cards, board, names, replies):
            require(len(cards) == len(expected) and all(c["state"]=="visible" for c in cards.values()),
                    "First request saw an incomplete desktop")
            if not replies:
                card = cards["Card 5"]
                require(card["manual"] and card["editable"] and card["bounds"]==expected[-1],
                        "Last card missing restored geometry or edit authority")
                return "canvas_web_apply", dict(ops=[dict(op="patch", target=card["ref"],
                    revision=card["revision"], title="Walking guide",
                    changes=[dict(id="line0", text="Kyoto station")])])
            require(replies[-1].get("verified") and "Walking guide" in cards,
                    "First edit of a restored card did not display")

        pending = wc.state(run)["pending"]
        ask("Rename Card 5 to Walking guide and start it at Kyoto station", edit)
        run("ai orbit status", "window=collapsed", "actions=0", "document=0")
        run("objects list", "Objects empty")
        print("PASS", arch, "first edit after restore, submitted while loading =", pending, flush=True)

    wc.check(arch, "WA", scenario=exercise, test_overlay=overlay, expand=False)


def saved_input(arch):
    """Check the same business view on three boots without reissuing any click."""
    import html_cards_test as html

    def checklist(run, monitor, revision, checked):
        def ready(data):
            if len(data["cards"]) != 1:
                return False
            row = data["cards"][0]
            return row[4] and row[5] == checked and row[9] and row[11] == revision
        return wait(run, monitor, ready, f"Expected {checked} checked at revision {revision}")["cards"][0]

    def pairs(run, monitor, serial, row, count):
        # At 1280x800 the CSS-pixel offsets below are the centres of the
        # first two labels. No pause, polling or retry between the clicks.
        x, y = row[3][0]*8, row[3][1]*8
        for _ in range(count):
            monitor.click(x+48, y+94)
            monitor.click(x+48, y+134)
            monitor.move(16, 16)
            updated = checklist(run, monitor, row[11]+2, 2-row[5])
            require(updated[1] == row[1], "Renderer restarted during an edit")
            row = updated
        require(b"WIDGET_ACTION failed" not in serial.path.read_bytes(), "Input failed")

    def first(ask, run, monitor, serial):
        def create(cards, board, names, replies):
            if not replies:
                values = [dict(id=k, kind="check", value=v)
                          for k, v in zip("abc", ("Outline", "Prototype", "Test"))]
                return html.write(dict(html.make("Weekly", html.HTML, html.CSS, 44),
                                       at=[54,20], data=values))
            require(replies[-1].get("verified") and len(cards) == 1, "Missing weekly plan")
        ask("Show a weekly plan", create)
        pairs(run, monitor, serial, checklist(run, monitor, 1, 0), 3)

        def second(run, monitor, serial, rows):
            pairs(run, monitor, serial, checklist(run, monitor, 7, 2), 5)
        return second

    def third(run, monitor, serial):
        checklist(run, monitor, 17, 0)
        run("ai orbit status", "window=collapsed", "actions=0", "document=0")
        print("PASS", arch, "16 checklist clicks, two reboots, revisions 1 -> 7 -> 17", flush=True)

    wc.check(arch, "WB", True, scenario=first, expand=False, third_boot=third)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    parser.add_argument("--case", choices=("failure", "question", "input", "all"), default="all")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        if args.case in ("failure", "all"):
            check(arch)
        if args.case in ("question", "all"):
            first_question(arch)
        if args.case in ("input", "all"):
            saved_input(arch)
