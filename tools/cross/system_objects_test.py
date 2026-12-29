"""Core personal data, actual UI input, disposable reboot and destructive-action boundary."""
import re
import time

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, patch, write
from input_latency import press

NOTE = """<section><strong>FIELD NOTES</strong><textarea id="m" data-bind="memo.body"></textarea>
<div><input type="checkbox" id="a"><input id="item" data-bind="check.label" data-target="a"
placeholder="Review today" spellcheck="false" autocomplete="off"></div>"""
SECOND = '<div><input type="checkbox" id="Extra"><span data-bind="check.label" data-target="Extra"></span></div>'
NOTE += SECOND + "</section>"
# Deliberately opposite to JSON's sorted object keys. The second item will
# disappear from the view during an edit, but still belongs to the object.
ORDER = ["a", "Extra"]
CSS = """body{background:#e7f4eb;color:#204738}section{padding:16px}
strong{display:block;letter-spacing:2px;font-size:12px;height:24px}
textarea{display:block;width:100%;height:100px;background:#fff;border:0;border-radius:12px;
font:bold 20px/28px sans-serif;color:#671499;padding:10px}
div{display:flex;align-items:center;gap:10px;padding-top:8px}input{height:18px;width:18px;margin:0 8px}
#item{background:#fff;color:#173caa;font:bold 17px/26px sans-serif;padding:4px 8px;width:180px;height:36px;
margin:0;border:0;border-radius:10px}"""
CLOCK = """<section><b>DEEP WORK</b><div id="t" data-bind="timer.remaining"></div>
<button data-action="timer.toggle" data-target="t">Pause or resume</button></section>"""
DARK = """section{background:#173646;text-align:center;padding:16px;min-height:100vh;color:#fff}
b{letter-spacing:2px;color:#adecde;font-size:12px}
div{font:bold 36px/60px sans-serif}button{background:#b4eedc;color:#162a40;border:0;border-radius:20px;padding:7px 16px}"""


def wait(run, monitor, ready, label="view", timeout=35):
    end = time.monotonic()+timeout
    while True:
        data = wc.state(run)
        if not data["pending"] and ready(data):
            return data
        if time.monotonic() >= end:
            wc.capture(monitor, "objects-failed")
            raise RuntimeError(label + " " + str(data))
        time.sleep(.12)


def box_pixels(monitor, box, top=6, height=8):
    x, y, w, _ = box
    # Stay inside the editor's rounded corners. The surrounding paper
    # changes color on a CSS patch, while every glyph must remain identical.
    return wc.ctx.window_pixels(monitor, wc.frame(monitor), (x+3, y+top, w-6, height))


def wait_text(monitor, box, predicate):
    # A Core write acknowledgement can precede WPE's next composite.
    end = time.monotonic()+7
    while True:
        pixels = box_pixels(monitor,box)
        if predicate(pixels):
            return pixels
        if time.monotonic()>=end:
            wc.capture(monitor,"objects-text-failed")
            raise RuntimeError("Expected memo glyphs not presented")
        time.sleep(.13)


def item_pixels(monitor, box):
    x,y,_,_=box
    return wc.ctx.window_pixels(monitor, wc.frame(monitor), (x+9, y+19, 19, 4))


def dialog(monitor, visible):
    # Modal input also blocks the debug console. Inspect the actual
    # system-owned destructive button, never weaken modal exclusion.
    end = time.monotonic()+8
    while True:
        area = wc.ctx.window_pixels(monitor,wc.frame(monitor),(81,61,24,6))
        if (area.count(bytes.fromhex("c02736"))>1000)==visible:
            return
        if time.monotonic()>=end:
            wc.capture(monitor,"objects-dialog-failed")
            raise RuntimeError("Wrong delete dialog visibility")
        time.sleep(.15)


def exercise(ask, run, monitor, serial):
    """Drive the same service from the model and user and restart without AI."""
    def create(cards, board, names, replies):
        if not replies:
            require({"system_objects_list", "system_object_apply"} <= names, "Missing system service")
            return write(dict(make("Notebook", NOTE, CSS, 30), data=[
                             dict(kind="memo", id="m", value=""),
                             dict(kind="check", id="a", value="Review"),
                             dict(kind="check", id="Extra", value="Follow up")]),
                         dict(make("Focus", CLOCK, DARK, 20), data=[dict(kind="timer", id="t", value=900)]))
        require(replies[-1].get("verified") and all(w.get("system_object") for w in cards.values()),
                "Missing persisted views")
    ask("create a blank memo and a 15 minute work timer", create)
    views = wait(run, monitor, lambda d:len(d["cards"])==2 and all(c[4] and c[11]==1 for c in d["cards"]))["cards"]
    note, timer = views[0][3], views[1][3]
    require(views[1][12][0][1], "Missing stored deadline")
    def rename(cards,board,names,replies):
        if not replies:
            return "system_objects_list", {"target":cards["Notebook"]["ref"]}
        if len(replies)==1:
            r = replies[0]["items"][0]
            require("labels" not in r["state"], "Private item labels shared")
            require(r["state"]["check_order"]==ORDER and "view_check_order" not in r,
                    "Missing saved order or spurious view override")
            return "system_object_apply",dict(action="check.rename",object_ref=r["object_ref"],
                                               field="a",value="Task ")
        require(replies[-1].get("verified") and replies[-1].get("projection_sent"),"Rename failed")
    ask("rename the checklist item to Task",rename)
    x, y = wc.Grid.of(monitor).point(*note[:2])
    monitor.click(x+68, y+72)
    for k in "secretmemo":
        monitor.key(k)
    wait(run, monitor, lambda d:any(r[0]==0 and r[11]==12 for r in d["cards"]), "Every manual edit should commit")
    monitor.click(x+34, y+163)
    wait(run, monitor, lambda d:any(r[0]==0 and r[5]==1 and r[11]==13 for r in d["cards"]), "Checkbox autosave")
    monitor.click(x+170, y+163)
    for k in "secretlist":
        monitor.key(k)
    wait(run, monitor, lambda d:any(r[0]==0 and r[5]==1 and r[11]==23 for r in d["cards"]), "List text autosave")
    monitor.click(x+100,y+24)
    monitor.move(16, 16)
    time.sleep(.5)
    item = item_pixels(monitor,note)
    require(item.count(bytes.fromhex("173caa"))>30, "Item name did not paint")
    typed = box_pixels(monitor, note)
    require(typed.count(bytes.fromhex("671499"))>50, "Memo text did not paint")
    wc.capture(monitor, "objects-typed")

    def style(cards, board, names, replies):
        w = cards["Notebook"]
        if not replies:
            return "canvas_web_inspect", {"target":w["ref"]}
        if len(replies)==1:
            require(replies[0]["checked"]==["a"] and replies[0]["document"]["html"]==NOTE, "Bad inspect")
            require("data" not in replies[0]["document"], "System data leaked into view source")
            return write(patch(w, edits=[dict(find='id="m"',replace='id="unexpected"')]))
        if len(replies)==2:
            refusal = replies[-1]
            require(names=={"canvas_web_apply"} and refusal.get("error")=="invalid_binding_field" and
                    ["memo","m"] in refusal.get("stored_ids",[]) and not refusal.get("committed"),
                    "A view rewrite created or replaced a business field " + str(refusal))
            return write(patch(w, edits=[dict(find='id="item"',replace='id="item" aria-label="Task"'),
                                         dict(find=SECOND,replace="")],
                               append_css="body{background:#e6e2f9}"))
        require(replies[-1].get("verified"), "Restyle failed")
    ask("make the note lavender and show only the first check", style)
    run("ai status", "feedback_rounds=1", "last_commits=1")
    wc.capture(monitor, "objects-restyled")
    require(box_pixels(monitor,note)==typed, "Restyle changed the note body")
    require(item_pixels(monitor,note)==item, "Restyle changed the item text")

    stale = []
    def append(cards, board, names, replies):
        if not replies:
            return "system_objects_list", {"target":cards["Notebook"]["ref"]}
        if len(replies)==1:
            row = replies[0]["items"][0]
            require(row["state"]["memos"]==["m"] and row["state"]["checks"]=={"a":True,"Extra":False}
                    and row["state"]["check_order"]==ORDER and row.get("view_check_order")==["a"]
                    and "labels" not in row["state"],
                    "Unexpected metadata")
            stale.append(row["object_ref"])
            return "system_object_apply", dict(action="memo.append", object_ref=stale[0], field="m", value=" + AI")
        require(replies[-1].get("verified") and replies[-1].get("projection_sent"), "Append failed")
    ask("append + AI to this note", append)
    after = wait_text(monitor, note, lambda px:px.count(bytes.fromhex("671499"))>typed.count(bytes.fromhex("671499")))

    def denied(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="memo.set", field="m", object_ref=stale[0], value="bad")
        require(replies[-1].get("error")=="stale_object", "Turn capability replay")
    ask("try an expired reference", denied)
    require(box_pixels(monitor,note)==after, "Old alias changed text")

    def close(name, repair=False):
        def action(cards, board, names, replies):
            if repair:
                if not replies:
                    return write(dict(op="close",target=cards[name]["ref"],revision="1"))
                if len(replies)==1:
                    require(replies[0]["error"]=="invalid_close_revision" and
                            names=={"canvas_web_apply"} and not replies[0]["committed"] and name in cards,
                            "Malformed close was not repairable")
                    # Pin the revision from this turn's verified frame.
                    return write(dict(op="close",target=cards[name]["ref"]))
            if not replies:
                return "canvas_dismiss", {"targets":[cards[name]["ref"]]}
            require(name not in cards and replies[-1].get("verified"), "View did not close")
        ask("close "+name.lower(),action)
    close("Notebook")

    def while_hidden(cards, board, names, replies):
        require("Notebook" not in cards, "Data change opened a hidden card")
        if not replies:
            return "system_objects_list", {"kind":"check"}
        if len(replies)==1:
            rec, = replies[0]["items"]
            require(not rec["open"] and rec["state"]["check_order"]==ORDER and "view_check_order" not in rec,
                    "Lost saved order with no active view")
            return "system_object_apply", dict(action="check.set", object_ref=rec["object_ref"],
                                               field=rec["state"]["check_order"][1], value=True)
        result = replies[-1]
        require(result.get("verified") and not result["view_open"] and not result["projection_sent"],
                "Saving a hidden field depended on rendering")
    ask("check the second saved item without opening the notebook",while_hidden)

    def edit(title, op, **kwargs):
        def action(cards, board, names, replies):
            if not replies:
                return "system_objects_list", {}
            if len(replies)==1:
                record = next(o for o in replies[0]["items"] if o["title"]==title)
                require(record["open"]==(title in cards), "Incorrect hidden state")
                if title=="Notebook":
                    require(record["state"]["check_order"]==ORDER and "labels" not in record["state"]
                            and record["state"]["checks"]=={"a":True,"Extra":True},
                            "Saved order or privacy lost after view change")
                return "system_object_apply", dict(action=op, object_ref=record["object_ref"], **kwargs)
            result = replies[-1]
            if op=="request_delete":
                require(result.get("status")=="awaiting_confirmation" and result.get("deleted")==False,
                        "Deletion skipped consent")
            else:
                require(result.get("verified"), "Service operation failed " + str(result))
        ask({"open":"reopen ", "timer.pause":"pause the timer in ",
             "request_delete":"delete the stored data for "}[op]+title, action)
    edit("Notebook", "open")
    wait_text(monitor,note,lambda px:px==after)
    require(item_pixels(monitor,note)==item, "Reopen lost private checklist label")
    edit("Focus","timer.pause",field="t")
    paused = next(c[12][0] for c in wc.state(run)["cards"] if c[12])
    require(not paused[1] and 0<paused[0]<900, "Pause did not freeze remaining time")
    edit("Notebook", "request_delete")
    dialog(monitor,True)
    wc.capture(monitor, "objects-confirm")
    monitor.key("ret")
    time.sleep(.3)
    dialog(monitor,True)
    run("ai canvas cards", "Busy.")
    monitor.key("esc")
    dialog(monitor,False)
    wait(run, monitor, lambda d:not d["deleting"] and len(d["cards"])==2, "Cancel removed data")

    def background(cards, board, names, replies):
        create=dict(action="create",kind="timer",field="t",title="Offscreen",value=600)
        if not replies:
            return "system_object_apply",dict(create,value="600")
        if len(replies)==1:
            require(replies[0].get("error")=="invalid_seconds" and names=={"system_object_apply"} and
                    not replies[0]["feedback"]["committed"],"Missing typed feedback "+str(replies[0]))
            return "system_object_apply",create
        require(replies[-1].get("verified") and not replies[-1]["view_open"] and len(cards)==2,
                "Background service required a frontend")
    ask("start a ten minute timer in the background", background)
    run("ai status", "feedback_rounds=1", "last_commits=1")
    def wrong_target(cards,board,names,replies):
        if not replies:
            return "system_objects_list", {"kind":"timer"}
        if len(replies)<3:
            r=next(r for r in replies[0]["items"] if r["title"]==("Offscreen" if len(replies)==1 else "Focus"))
            return "system_object_apply",dict(action="timer.set", object_ref=r["object_ref"],field="t",
                                               value="600" if len(replies)==1 else 600)
        require(replies[-1].get("error")=="scope_changed" and not names,"Changed retry target")
    ask("check a cross-target retry",wrong_target)
    run("ai status","last_commits=0")
    def extend(cards, board, names, replies):
        if not replies:
            return "system_objects_list", {"kind":"timer"}
        if len(replies)==1:
            r = next(r for r in replies[0]["items"] if r["title"]=="Offscreen")
            return "system_object_apply", dict(action="add",object_ref=r["object_ref"],data=[
                dict(kind="memo",id="detail",value="private description"),
                dict(kind="counter",id="sessions",value=2)])
        require(replies[-1].get("verified") and not replies[-1].get("view_open"),
                "Adding fields opened a window")
    ask("add a note and a count of two to my background timer",extend)

    def attach(cards, board, names, replies):
        if not replies:
            return "system_objects_list", {"kind":"timer"}
        if len(replies)==1:
            r = next(r for r in replies[0]["items"] if r["title"]=="Offscreen")
            require(not r["view"] and r["state"]["timers"]["t"]["state"]=="running","No headless timer")
            require(r["state"]["memos"]==["detail"] and r["state"]["counters"]=={"sessions":2} and
                    "private description" not in str(r), "Lost or leaked unbound fields")
            # The compatibility hint proposes 900. The existing 600-second service must win.
            markup = CLOCK.replace('id="t"', 'id="t" data-seconds="900"')
            return write(dict(make("Offscreen", markup, DARK, 20), object_ref=r["object_ref"]))
        require(replies[-1].get("verified") and len(cards)==3, "Binding failed")
    ask("show my background timer", attach)
    started = next(c[12][0][0] for c in wc.state(run)["cards"] if c[12] and c[12][0][1])
    require(0<started<=600, "Binding reset the original deadline")
    close("Offscreen",repair=True)
    run("ai status","last_commits=1","feedback_rounds=1")
    require(len(wc.state(run)["cards"])==2, "Failed to hide timer")
    require(all(s not in serial.path.read_bytes() for s in (b"secretmemo", b"secretlist")), "Private text in logs")
    wc.capture(monitor,"objects-before-reboot")
    hidden_at = time.monotonic()

    def after_restart(run, monitor, serial, rows):
        require(len(rows)==2 and next(r[12][0] for r in rows if r[12])==paused, "Pause crossed reboot incorrectly")
        wait_text(monitor,note,lambda px:px==after)
        require(item_pixels(monitor,note)==item, "Reboot lost private checklist label")
        monitor.key("f3")
        data = wait(run, monitor, lambda d:len(d["cards"])==3 and all(c[4] for c in d["cards"]), "Hidden timer")
        left = next(c[12][0][0] for c in data["cards"] if c[12] and c[12][0][1])
        require(0<left<started and started-left>=int(time.monotonic()-hidden_at)-4, "Timer lost elapsed wall time")
        wc.capture(monitor, "objects-after-reboot")
        print("PASS persisted timers", started, "->", left, "paused", paused[0], flush=True)
        # Move the pointer first. Send a real four-character burst and press
        # the system close control while WPE is still handling the last keys.
        rev = next(r[11] for r in data["cards"] if r[3]==note)
        monitor.click(x+60,y+72)
        monitor.move(x+note[2]*8-12,y+12)
        time.sleep(.2)
        for letter in "abcd":
            monitor.execute("input-send-event",events=press(letter))
        time.sleep(.012)
        for down in (True,False):
            monitor.execute("input-send-event",events=[dict(type="btn",data=dict(button="left",down=down))])
        monitor.move(16,16)
        wait(run,monitor,lambda d:len(d["cards"])==2,"Fast close did not complete")
        monitor.key("f3")
        reopened=wait(run,monitor,lambda d:len(d["cards"])==3 and all(c[4] for c in d["cards"]))
        restored = next(r for r in reopened["cards"] if r[3]==note)
        require(restored[11]==rev+4 and restored[5]==1 and item_pixels(monitor,note)==item,
                "Closing lost pending input")
        print("PASS rapid edit then close and F3, all 4 characters persisted",flush=True)
        before = re.findall(rb"\b[0-9a-f]{24}\b",run("ai canvas cards list"))
        require(len(before)==3, "Unexpected persistent record count")
        # Only a real hit on the system-owned button may confirm this request.
        run("ai canvas cards delete "+before[0].decode(),"CP awaiting_confirmation")
        dialog(monitor,True)
        monitor.click(93*8,64*8)
        monitor.move(16,16)
        dialog(monitor,False)
        wait(run, monitor, lambda d:not d["deleting"] and len(d["cards"])==2, "Delete did not commit")
        saved = re.findall(rb"\b[0-9a-f]{24}\b",run("ai canvas cards list"))
        require(set(saved)==set(before[1:]), "Wrong object deleted")
        run("ai canvas cards open "+before[0].decode(),"CP unavailable")
        require(all(s not in serial.path.read_bytes() for s in (b"secretmemo", b"secretlist")), "Private restart logs")
        print("PASS independent confirmation, exact delete and no resurrection",flush=True)
    return after_restart


if __name__ == "__main__":
    wc.main(exercise)
