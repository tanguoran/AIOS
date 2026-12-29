"""Four snapped edges in real WPE, model-visible geometry, input and restore."""
import argparse
import time
from cards_test import drag
from cloud_fixture import require
from grid import Grid
from html_cards_test import make, write
from system_objects_test import wait
import vm
import web_cards_test as wc


def exercise(ask, run, monitor, serial):
    g = Grid.of(monitor)
    init = [9, 21, 36, 21]
    color = bytes.fromhex("214B65")

    def aligned(row):
        require(len(row) == 4 and all(x % 3 == 0 for x in row), "Fractional cell " + str(row))

    def scene(cards, board, names, replies):
        require(board["area_vu"] == g.usable(), "Grid mismatch " + str(board["area_vu"]))
        for view in board["windows"]:
            aligned(view["bounds"])
        if not replies:
            offer = board["web_cards"]
            aligned(offer["free_frame_vu"])
            require(offer["px_per_vu"] == g.unit and offer["grid_vu"] == 3, "Wrong model scale")
            first = make("Grid", "<section>Paper</section>", "html body,section{background:#214b65;color:white}section{height:100vh}", 20)
            first.update(at=[8, 20])
            other = make("Second", "<section>Test</section>", "body{background:#d9edf2;color:#142035}", 17)
            return write(first, other)
        require(replies[-1].get("verified") and cards["Grid"]["bounds"] == init and
                cards["Second"]["bounds"][2:] == [36, 18], "Wrong model bounds " + str(replies[-1]))

    def check(current, display, wanted):
        wait(current, display, lambda d: not d["pending"] and len(d["cards"]) == 2 and
             all(c[4] for c in d["cards"]) and any(c[3] == wanted for c in d["cards"]),
             "Unpublished frame " + str(wanted), timeout=35)
        display.move(15, 15)
        time.sleep(.55)
        wc.capture(display, "first-grid")
        rgb = wc.frame(display)
        grid = Grid.of(display)
        x, y, width, height = grid.rect(*wanted)
        midx, midy = x+width//3, y+height//2

        def sample(i, j):
            k = 3*(j*display.width+i)
            return rgb[k:k+3]

        def painted(i, j):
            return sample(i, j) == color

        # Check the actual wallpaper in the open lower-right patch. A
        # geometry report alone cannot detect a wallpaper origin mismatch.
        pitch = 3*grid.unit
        gx, gy = grid.point(grid.width-12, grid.height-18)
        for a, b in [(gx, gy), (gx+pitch, gy), (gx, gy+pitch)]:
            nearby = min(sample(a+pitch//2, b)[0], sample(a, b+pitch//2)[0])
            require(sample(a, b)[0]+12 < nearby, "Missing grid point " + str((a, b, grid)))

        # Check the last painted pixel and the first outside pixel. Stay
        # clear of the corners and center drag grip, including at 800x600.
        for i, j, dx, dy in [(x,midy,1,0), (x+width-1,midy,-1,0),
                             (midx,y,0,1), (midx,y+height-1,0,-1)]:
            require(painted(i,j) and painted(i+2*dx,j+2*dy) and not painted(i-dx,j-dy),
                    "Guest pixels disagree at " + str((i, j, wanted, [sample(i+dx*n, j+dy*n).hex() for n in range(-3,12)], sample(midx,midy).hex())))

    ask("Add a pair of color cards", scene)
    check(run, monitor, init)
    x, y, w, h = g.rect(*init)
    monitor.move(x+w//2,y+g.unit)
    time.sleep(.25)
    drag(monitor, x+w//2, y+g.unit, g.unit*5, g.unit*8)
    moved = [15, 30, 36, 21]
    check(run, monitor, moved)
    x, y, w, h = g.rect(*moved)
    monitor.move(x+w-g.unit,y+h-g.unit)
    time.sleep(.25)
    drag(monitor, x+w-g.unit, y+h-g.unit, g.unit*7, g.unit*5)
    resized = [15, 30, 42, 27]
    check(run, monitor, resized)

    def layout(view, expected):
        def change(cards, board, names, replies):
            c = cards["Grid"]
            if not replies:
                return write(dict(op="layout", target=c["ref"], revision=c["revision"], mode=view))
            require(c["bounds"] == expected and replies[-1].get("verified"), "Wrong " + view)
        ask("Switch the first card to " + view, change)

    layout("window", g.usable())
    layout("widget", resized)
    check(run, monitor, resized)
    wc.capture(monitor, f"grid-{monitor.width}")
    print("PASS four boundaries", monitor.width, monitor.height, g, flush=True)

    def restored(run, monitor, serial, rows):
        for row in rows:
            aligned(row[3])
        check(run, monitor, resized)
    return restored


def bound_pairs(ask, run, monitor, serial):
    """Keep paired cards on-grid through the same feedback loop as real inference."""
    def pair(first, second, cause):
        def plan(cards, board, names, replies):
            count = len(replies)
            if count == 2:
                if cause == "redirect":
                    require(not names and replies[-1].get("error") == "scope_changed" and not cards,
                            "A repair changed a valid sibling")
                else:
                    require(replies[-1].get("verified") and all(
                        cards[t]["bounds"][2:] == [36, 21] and all(x % 3 == 0 for x in cards[t]["bounds"])
                        for t in (first, second)), "Repaired cards did not reach the grid " + str(replies[-1]))
                return
            if count:
                r = replies[-1]
                require(r.get("error") == "invalid_data" and names == {"canvas_web_apply"} and
                        r.get("data_detail") == ("missing" if cause == "missing" else "field"),
                        "Unexpected refusal " + str(r))
                if cause == "missing":
                    require(r.get("data_required") == [
                        dict(op_index=0, binding_ids=[["timer", "t"]]),
                        dict(op_index=1, binding_ids=[["check", "a"]])], "Missing multi-card feedback")
                else:
                    require(r.get("op_index") == r.get("field_index") == 0, "Wrong failed field")
            timer = make(first, "<span id='t' data-bind='timer.remaining'></span>", "", 20)
            tasks = make(second, "<label><input id='a' type='checkbox'>"
                         "<span data-bind='check.label' data-target='a'></span></label>", "", 19)
            if count or cause != "missing":
                timer["data"] = [dict(id="t", kind="timer", value=1500)]
                tasks["data"] = [dict(id="a", kind="check", value="New" if count and cause == "redirect" else "Read")]
                if not count:
                    timer["data"][0]["checked"] = False
            return write(timer, tasks)
        return plan

    ask("Reject an unrelated edit during timer repair", pair("Blocked", "Other", "redirect"))
    run("ai status", "last_commits=0", "feedback_rounds=1", "web_issues=invalid_data_field_scope_changed")
    ask("Create a timer and checklist in two separate views", pair("Focus", "Read", "field"))
    run("ai status", "last_commits=1", "web_display=verified", "feedback_rounds=1")
    ask("Add another pair of persistent study cards", pair("Focus2", "Read2", "missing"))
    run("ai status", "last_commits=1", "web_display=verified", "feedback_rounds=1")

    def verify(rows):
        times = [t for row in rows for t in row[12]]
        require(len(rows) == 4 and len(times) == 2 and all(0 < t[0] <= 1500 and t[1] for t in times)
                and all(all(x % 3 == 0 for x in row[3]) for row in rows),
                "Wrong restored records, clocks or geometry")
    verify(wc.state(run)["cards"])
    return lambda run, monitor, serial, rows: verify(rows)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    p.add_argument("--sizes", nargs="+", default=["1280x800", "1366x768", "2560x1440"])
    args = p.parse_args()
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        wc.check(arch, "WA", reboot=True, scenario=bound_pairs, expand=False)
        for i, size in enumerate(args.sizes):
            wc.check(arch, "WA", reboot=i == 0, scenario=exercise, expand=False,
                     resolution=vm.parse_resolution(size))
