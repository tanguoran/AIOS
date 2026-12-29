"""Trusted settings cards, shell appearance and theme-aware WebViews in a disposable AIOS guest."""
import time

from cards_test import drag
from cloud_fixture import require
from html_cards_test import make, write
import web_cards_test as wc

READ, SHOW = "system_settings_read", "system_settings_show"
ALL = ["dark_mode", "show_grid", "reduce_motion", "wifi", "network", "web_search", "read_aloud"]


def exercise(ask, run, monitor, serial):
    """Verify frame, input, service ownership and reboot separately."""
    def pixels(guest, predicate, name):
        until = time.monotonic()+8
        while True:
            image = wc.frame(guest)
            if predicate(image):
                return
            if time.monotonic() >= until:
                wc.capture(guest, "failed-"+name)
                raise RuntimeError("Missing visual state "+name)
            time.sleep(.12)

    def pick(rgb, x, y):
        k = (y*monitor.width+x)*3
        return rgb[k:k+3].hex()

    def look(dark, grid=True, reduced=False):
        def check(cards, board, names, replies):
            if not replies:
                require({READ, SHOW} <= names, "Settings catalog is missing")
                return READ, {}
            r, = replies
            require(r["status"]=="ok" and r["values"]==dict(dark_mode=dark, show_grid=grid,
                    reduce_motion=reduced, wifi=False, network=True, web_search=True, read_aloud=True), "Unexpected guest settings or leaked hardware identity")
        ask("Read local settings", check)

    def display(question, args, expected, full=False):
        response = {}
        def show(cards, board, names, replies):
            if not replies:
                return SHOW, args
            reply, = replies
            rows = [w for w in board["windows"] if w["role"]=="system_settings"]
            require(reply["verified"] and reply["status"]=="committed" and
                    not reply["settings_changed"] and not names, "Invalid settings receipt")
            if not expected:
                require(not rows, "Settings survived closure")
                return
            require(len(rows)==1 and rows[0]["bounds"]==reply["bounds"] and rows[0]["items"]==expected
                    and rows[0]["full"]==full and set(reply["values"])==set(expected)
                    and rows[0]["tool"]==SHOW and "ref" not in rows[0], "Wrong settings or confused app identity")
            response.update(reply)
        ask(question, show)
        return response.get("bounds")

    look(False)
    def create(cards, board, names, replies):
        if not replies:
            require(board["web_cards"]["bar_vu"]==0 and board["web_cards"]["corner_radius_vu"]>0,
                    "Content viewport still reserves a title bar")
            base = "section{padding:30px;min-height:100vh;"
            # Both cards also exercise binding to existing records on boot.
            def card(title, style):
                doc = f'<section>{title} <span id="n" data-bind="counter.value"></span></section>'
                return dict(make(title, doc, base+style, 14), data=[dict(id="n", kind="counter", value=4)])
            return write(card("Follow", "color:var(--aios-fg);background:var(--aios-bg)}"),
                         card("Fixed", "color:#ffffff;background:#db652f}"))
        require(replies[0]["verified"], "Test views not displayed")
        for card in cards.values():
            require(card["bounds"][2:]==[36,15] and card["viewportVU"]==dict(w=36,h=15), "Unexpected inset")
    pair = ask("Show two test views", create)
    fixed, themed = (pair[name]["bounds"] for name in ("Fixed", "Follow"))
    def sample(guest, dark):
        def check(rgb):
            def center(box):
                return pick(rgb, (box[0]+24)*8, (box[1]+9)*8)
            return (pick(rgb, 300, 9)==("151f30" if dark else "fafcff") and
                    center(fixed)=="db652f" and center(themed)==("202d40" if dark else "ffffff"))
        pixels(guest, check, "dark" if dark else "light")
    sample(monitor, False)
    x, y, w, h = wc.Grid.of(monitor).rect(*fixed)
    image = wc.frame(monitor)
    for u in (x, x+w-1):
        for v in (y, y+h-1):
            require(pick(image,u,v)!="db652f", "A square corner was painted")
    require(pick(image,x+w//2,y+1)=="db652f" and pick(image,x+w//2,y+h-2)=="db652f",
            "Top title bar or bottom inset")
    print("PASS full card content height, four corner masks and independent theme styles", flush=True)

    def correction(cards, board, names, replies):
        if not replies:
            return SHOW, dict(items=["dark_mode"], value=True)
        if len(replies)==1:
            require(replies[0].get("status")=="rejected" and set(names)=={SHOW}
                    and not any(w["role"]=="system_settings" for w in board["windows"]),
                    "Unsafe write or unrelated correction authority")
            return SHOW, dict(items=["dark_mode"])
        require(replies[-1]["verified"] and replies[-1]["values"]=={"dark_mode":False}, "Write via display")
    ask("Ask before changing appearance", correction)
    box = display("Open dark mode", dict(items=["dark_mode"]), ["dark_mode"])
    require(box[2:]==[30,9], "Dark mode should occupy one line")
    sample(monitor, False)
    x, y, w, _ = box
    sx, sy = (x+w)*8-55, y*8+36
    monitor.move(sx,sy)
    monitor.button(True)
    monitor.move(16,16)
    monitor.button(False)
    time.sleep(.45)
    look(False)
    monitor.click(sx,sy)
    monitor.move(16,16)
    sample(monitor, True)
    look(True)
    wc.capture(monitor,"settings-one")
    require(display("Move the settings", dict(action="move",at=[2,15]), ["dark_mode"])[:2]==[3,15],
            "Model could not move the settings")
    drag(monitor, 64, 146, 48, 48)
    time.sleep(.45)
    def moved(cards, board, names, replies):
        row, = [w for w in board["windows"] if w["role"]=="system_settings"]
        require(row["bounds"][:2]==[9,21], "Settings did not snap on top of Orbit")
    ask("Where is the setting", moved)
    run("ai orbit status", "actions=0", "document=0")
    x, y, w, _ = display("Open wifi", dict(items=["wifi"]), ["wifi","network"])
    # The guest must reflect carrier changes without needing another model
    # round-trip. Only the disposable VM's NAT device is disconnected.
    def detail(rgb, row):
        end, top = wc.Grid.of(monitor).point(x+w-4, y+7*row+2.5)
        return b"".join(rgb[(j*monitor.width+end-144)*3:(j*monitor.width+end)*3]
                        for j in range(top, top+32))
    up_ink = bytes.fromhex("59d5ae")
    inactive_ink = bytes.fromhex("a4b7d0")
    pixels(monitor, lambda rgb: detail(rgb,1).count(up_ink)>4, "connected")
    live = wc.frame(monitor)
    adapter = detail(live,0)
    connected = detail(live,1)
    wc.capture(monitor,"settings-wireless")
    try:
        monitor.execute("set_link", name="nat", up=False)
        pixels(monitor, lambda rgb: detail(rgb,0)==adapter and up_ink not in detail(rgb,1)
               and detail(rgb,1).count(inactive_ink)>4, "link-down")
        wc.capture(monitor,"settings-link-down")
    finally:
        monitor.execute("set_link", name="nat", up=True)
    pixels(monitor, lambda rgb: detail(rgb,0)==adapter and detail(rgb,1)==connected, "link-up")
    print("PASS guest link loss and recovery while wireless hardware status stays unchanged", flush=True)
    display("Close settings", dict(action="close"), [])
    order = ["reduce_motion", "show_grid"]
    x, y, w, h = display("Show the animation and grid switches", dict(items=order), order)
    require(h == 18, "Two-item settings height")
    for row in range(len(order)):
        monitor.click((x+w)*8-55, (y+7*row)*8+36)
        monitor.move(16,16)
        time.sleep(.4)
        look(True, grid=not row, reduced=True)
    print("PASS reordered atomic switches commit independently without resetting appearance", flush=True)
    display("Close compact settings", dict(action="close"), [])
    box = display("System preferences", {}, ALL, True)
    wc.capture(monitor,"settings-full")
    x, y, w, _ = box
    monitor.move((x+w)*8-14,y*8+14)
    time.sleep(.35)
    monitor.click((x+w)*8-14,y*8+14)
    monitor.move(16,16)
    time.sleep(.7)
    def gone(cards, board, names, replies):
        require(len(cards)==2 and not any(w["role"]=="system_settings" for w in board["windows"]),
                "Closing settings affected other cards or missed the close control")
    ask("Check the remaining cards", gone)
    # Same panel through the permanent local entry, not a model request.
    monitor.click(640,24)
    time.sleep(.75)
    def read_full(cards, board, names, replies):
        row, = [w for w in board["windows"] if w["role"]=="system_settings"]
        require(row["full"] and row["items"]==ALL, "Regular entry is not the shared settings view")
    ask("Check the complete settings", read_full)
    monitor.key("f6")
    time.sleep(.75)
    ask("Check F6 close", gone)
    sample(monitor,True)
    # Leave the full settings panel open. The next F6 must open the
    # panel on a clean desktop, not close an accidentally restored one.
    monitor.key("f6")
    time.sleep(.75)
    ask("Is the full settings panel still open?", read_full)
    print("PASS typed reads, rejected model write, toggle release, Wi-Fi and connection, drag, F6 and close",flush=True)

    def restart(run, guest, serial, rows):
        sample(guest, True)
        guest.key("f6")
        time.sleep(.8)
        guest.key("spc")
        guest.move(16,16)
        sample(guest, False)
        guest.key("f6")
        print("PASS persisted shell and live theme, fixed colors, keyboard changes with no model",flush=True)
    return restart


if __name__=="__main__":
    wc.main(exercise)
