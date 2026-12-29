"""AI-authored HTML, CSS and SVG inside isolated guest WebViews, using a loopback model."""
import time

import web_cards_test as wc
from cloud_fixture import require

# Deliberately reuse IDs and style selectors in both cards. Only the local
# document may supply a binding target. No fixture is installed on the guest.
HTML = """<section>
<header>WEEK 01</header>
<h1>Weekly plan</h1>
<div class="steps">
  <label><input type="checkbox" id="a"> Outline</label>
  <label><input type="checkbox" id="b"> Prototype</label>
  <label><input type="checkbox" id="c"> Test</label>
</div>
<progress data-bind="checks.percent"></progress><b data-bind="checks.percent"></b>
<input id="note" placeholder="Private draft">
<button id="s" data-action="progress.save"></button>
</section>"""
CSS = """:root{--accent:#146b52;--paper:#f8f6ec}
html body{background:var(--paper);color:#1c4239}
section{padding:16px;min-height:100vh}
header{letter-spacing:2px;font-size:12px;color:var(--accent);height:20px}
h1{font: bold 23px/36px sans-serif;height:40px;margin:0}
.steps{display:grid;grid-template-columns:1fr;gap:4px}
label{display:flex;align-items:center;gap:10px;height:36px;background:white;border-radius:10px;padding:6px 10px}
label:has(:checked){background:#cde9bd}
label input{width:18px;height:18px;margin:0}
progress{width:65%;margin:14px 8px 14px 0}
#note{width:100%;border:1px solid #98a5a2;border-radius:8px;padding:6px;color:#252299;background:white}
@media(min-width:500px){.steps{grid-template-columns:repeat(3,1fr)}html body{background:#97ddeb}}"""
DIAL = """<section>
<svg viewBox="0 0 132 132" width="132" height="132">
  <defs><linearGradient id="mint"><stop stop-color="#78fce4"/><stop offset="1" stop-color="#46ed97"/></linearGradient></defs>
  <circle cx="66" cy="66" r="56" stroke="#204650" fill="none" stroke-width="8"/>
  <circle cx="66" cy="66" r="56" stroke="url(#mint)" fill="none" stroke-width="8"
          data-bind="timer.progress" data-target="a" transform="rotate(-90 66 66)"/>
</svg>
<b id="a" data-bind="timer.remaining"></b>
<button data-action="timer.toggle" data-target="a">Pause / Resume</button>
<i></i>
</section>"""
DIAL_CSS = """section{background:#103544;color:#fff;text-align:center;position:relative;min-height:100vh}
svg{display:block;margin:auto}
b{position:absolute;top:46px;font: bold 26px/40px sans-serif;left:0;right:0}
button{border:0;border-radius:14px;background:#b2eee2;color:#103544;padding:6px 16px}
i{display:block;position:absolute;top:9px;left:9px;width:6px;height:6px;border-radius:50%;
  background:#fdf9be;animation: pulse 1s ease-in-out infinite alternate}
@keyframes pulse{to{opacity:.2}}"""


def make(title, html, css, h):
    return dict(op="create", title=title, html=html, css=css,
                resizable=True, viewportVU=dict(w=34, h=h))


def patch(w, **payload):
    return dict(op="patch", target=w["ref"], revision=w["revision"], **payload)


def write(*ops):
    return "canvas_web_apply", dict(ops=ops)


def exercise(ask, run, monitor, serial):
    """HTML and CSS in actual offline WPE. No real key or persistent user disks."""
    def wait(predicate, label="state", timeout=20):
        end = time.monotonic()+timeout
        while True:
            data = wc.state(run)
            rows = {v[0]:v for v in data["cards"]}
            if not data["pending"] and predicate(rows):
                return rows
            if time.monotonic()>end:
                wc.capture(monitor, "failed-html")
                raise RuntimeError(label + " " + str(data))
            time.sleep(.08)

    def pixels(box, ox=1, oy=0, width=None, height=None):
        x,y,w,h = box
        return wc.ctx.window_pixels(monitor, wc.frame(monitor),
                                    (x+ox,y+oy,width or w-2,height or h-1))

    def ink(box, color):
        return pixels(box).count(bytes.fromhex(color))

    def create(cards, board, names, replies):
        weekly = dict(make("Weekly", HTML, CSS, 44), data=[
            dict(id=i, kind="check", value=v) for i, v in zip("abc", ("Outline","Prototype","Test"))])
        timer = [dict(id="a", kind="timer", value=900)]
        if not replies:
            return write(weekly, dict(make("Focus", "<script>0</script>", "", 24), data=timer))
        if len(replies)==1:
            require(not cards and replies[0].get("error")=="invalid_html" and replies[0].get("op_index")==1
                    and replies[0].get("element_index")==0 and "attribute_index" not in replies[0]
                    and names=={"canvas_web_apply"}, "Invalid initial document was not isolated")
            return write(weekly, dict(make("Focus", DIAL, DIAL_CSS+"svg{height:600px;width:180px}", 24), data=timer))
        if len(replies)==2:
            r=replies[-1]
            require(not cards and r.get("error")=="invalid_graphic_bounds" and r.get("op_index")==1 and
                    r.get("viewport_px")==[288,192] and r.get("graphic_px")==[180,600] and
                    names=={"canvas_web_apply"}, "Incorrect SVG repair feedback "+str(r))
            return write(weekly, dict(make("Focus", DIAL, DIAL_CSS, 24), data=timer))
        require(replies[-1].get("verified") and set(cards)=={"Weekly", "Focus"},
                f"Missing pair {replies[-1].get('error')} index {replies[-1].get('op_index')}")
        require(all(w.get("format")=="html" for w in cards.values()), "Not HTML")
        require(set(cards["Weekly"]["user_actions"])=={"input","check","progress.save"} and
                cards["Focus"]["user_actions"]==["timer.toggle"], "Incorrect bound actions")
    ask("show a weekly plan and a focus timer", create, "slash")
    views = wait(lambda v:len(v)==2 and v[0][9] and v[1][4])
    plan, dial = views[0][3], views[1][3]
    wc.capture(monitor,"html")
    require(wc.state(run)["html_count"] == 2 and ink(plan,"f8f6ec")>500 and ink(dial,"103544")>500,
            "Card-local html, body or :root styles missing")
    require(b"WIDGET_SAVE" not in serial.path.read_bytes(), "Implicit save")
    grid = wc.Grid.of(monitor)
    x, y = grid.point(*plan[:2])
    monitor.click(x+48,y+94)
    monitor.click(x+48,y+134)
    monitor.move(16,16)
    wait(lambda v:v[0][5]==2, "Check events")
    require(ink(plan,"cde9bd")>1000,"Grid or :has missing")
    monitor.click(x+70,y+257)
    for k in "privatedraft":
        monitor.key(k)
    monitor.move(16,16)
    time.sleep(.3)
    wc.capture(monitor,"html-checks")
    require(ink(plan,"252299")>12, "Draft not typed")

    def digits():
        # Exclude the SVG ring. Vector antialiasing on its inner edge can
        # differ by one subpixel after a WebKit repaint of the same value.
        return pixels(dial,dial[2]//2-5,6,10,4)

    live = digits()
    time.sleep(1.5)
    require(digits()!=live, "Timer did not advance")
    tx, ty = grid.point(dial[0]+dial[2]//2, dial[1])
    require(views[1][12][0][1], "Timer has no live deadline")
    monitor.click(tx, ty+150)
    monitor.move(16,16)
    # Wait for the user action to reach Core before comparing the two
    # visible frames. The previous value may still be in WPE's frame queue.
    stopped = wait(lambda v: v[1][4] and v[1][12] and not v[1][12][0][1], "Pause did not reach Core")
    remaining = stopped[1][12][0][0]
    require(0 < remaining < 900, "Invalid paused time")
    time.sleep(.4)
    paused=digits()
    wc.capture(monitor,"html-paused")
    time.sleep(1.5)
    require(digits()==paused and wc.state(run)["cards"][1][12][0]==stopped[1][12][0],
            "Paused frame or saved time changed")
    print("PASS pointer, keyboard, countdown and stylesheet isolation",flush=True)

    def revise(cards, board, names, replies):
        w, t = cards["Weekly"], cards["Focus"]
        if not replies:
            return "canvas_web_inspect", dict(target=w["ref"])
        source=replies[0]
        require(source["document"]["html"]==HTML and source["document"]["css"]==CSS and
                source["checked"]==["a","b"], "Source differs from authored document")
        failures=[
            ("invalid_attribute",dict(html="<section><p title='X' onclick='0'>Disallowed</p></section>")),
            ("invalid_svg",dict(html="<svg><foreignObject>bad</foreignObject></svg>")),
            ("invalid_css",dict(append_css="b{background:url(https://example.invalid/x)}")),
        ]
        attempt=len(replies)-1
        if 0<attempt<=len(failures):
            r=replies[-1]
            require(r.get("error")==failures[attempt-1][0] and r.get("op_index")==1 and r.get("hint") and
                    r.get("committed") is False and names=={"canvas_web_apply"} and
                    w["revision"]==t["revision"]==1 and w["checked_count"]==2,
                    f"After trial {attempt}: {r.get('error')}, {sorted(names)}, {w.get('revision')}")
            expected = [(1,1),(1,None),(None,None)][attempt-1]
            require((r.get("element_index"),r.get("attribute_index"))==expected,
                    "Incorrect location in the rejected markup")
        if attempt<len(failures):
            # The first proposed card drops every editor. The second is
            # rejected by WPE. Neither document may advance, even transiently.
            return write(patch(w,html="<p>Drop all edits</p>",css="p{background:#ff0088}"),
                         patch(t,**failures[attempt][1]))
        if attempt==len(failures):
            return write(patch(w,append_css="label:has(:checked){background:#ffd293}"),
                         patch(t,edits=[dict(find="Pause / Resume",replace="Continue")]))
        require(replies[-1].get("verified") and w["revision"]==t["revision"]==2 and
                w["checked_count"]==2, "Batch repair did not preserve checks")
    ask("change the design of both cards",revise,"orb")
    run("ai status","last_commits=1","web_display=verified","feedback_rounds=3")
    updated=wait(lambda v:v[0][4] and v[1][4] and v[0][9],"Missing restored cards")
    require(updated[0][1]==views[0][1] and updated[1][1]==views[1][1] and
            ink(plan,"ffd293")>1000 and ink(plan,"252299")>12 and digits()==paused,
            "Lost input or paused state after repair")
    wc.capture(monitor,"html-repaired")

    # Each turn can issue four proposals including the corrected one.
    # Keep the binding probes separate from the ambiguous document edit.
    def labels(cards,board,names,replies):
        w=cards["Weekly"]
        invalid=[
            "<span data-bind='stopwatch.running' data-target='w' data-true='Started'></span>",
            "<input type='checkbox' id='r' data-bind='reminder.done' data-true='Yes' data-false='No'>",
            "<span data-bind='contact.name' data-target='c' data-format='zh'></span>",
        ]
        if 0<len(replies)<=len(invalid):
            require(replies[-1].get("error")=="invalid_html_binding" and w["revision"]==2 and
                    replies[-1].get("committed") is False and names=={"canvas_web_apply"},
                    "Unexpected capability or invalid display label accepted")
        if len(replies)<len(invalid):
            return write(patch(w,html=invalid[len(replies)]))
        if len(replies)==len(invalid):
            return write(patch(w,append_css="header{font-weight:bold}"))
        require(replies[-1].get("verified") and w["revision"]==3 and w["checked_count"]==2,
                "Binding repair lost state")
    ask("make the week label bold",labels)
    run("ai status","last_commits=1","web_display=verified","feedback_rounds=3")

    def change(cards,board,names,replies):
        w=cards["Weekly"]
        if not replies:
            return write(patch(w,html="<button data-action='network.open'>Bad</button>"))
        if len(replies)==1:
            require(replies[-1].get("error")=="invalid_html_binding" and w["revision"]==3,
                    "Unregistered capability accepted")
            return write(patch(w,edits=[dict(find="label",replace="section")]))
        if len(replies)==2:
            require(replies[-1].get("error")=="invalid_match" and w["revision"]==3,"Ambiguous edit")
            return write(patch(w,edits=[dict(find="Weekly plan",replace="Design review"),
                                        dict(find="</section>",replace="<p>Friday</p></section>")]))
        require(replies[-1].get("verified") and w["revision"]==4 and w["checked_count"]==2,
                "Structural edit failed")
    ask("add review details",change)
    draft, selected, timer = ink(plan,"252299"), ink(plan,"ffd293"), digits()
    wc.capture(monitor,"html-structural")
    changes = sum(a != b for a, b in zip(paused, timer))
    require(draft>12 and selected>1000 and timer==paused,
            f"Structural edit: draft ink={draft}, checked ink={selected}, timer channels changed={changes}")

    def expand(cards,board,names,replies):
        w=cards["Weekly"]
        if not replies:
            return write(dict(op="layout", target=w["ref"], revision=w["revision"], mode="window"))
        require(replies[-1].get("verified") and w["mode"]=="window", "Failed to expand")
    ask("expand my plan",expand)
    big=wait(lambda v:v[0][7] and v[0][4])
    require(ink(big[0][3],"97ddeb")>10000 and ink(big[0][3],"252299")>12, "Missing responsive edit")
    wc.capture(monitor,"html-full")
    monitor.click(1244,60)
    wait(lambda v:v[0][3]==plan and v[0][4] and v[0][9],"Restore size")
    require(ink(plan,"f8f6ec")>500 and digits()==paused, "Restore size or timer failed")
    require(b"WIDGET_SAVE" not in serial.path.read_bytes(), "Trial, edit or reflow caused a write")
    monitor.click(x+plan[2]*8-60, y+plan[3]*8-20)
    wait(lambda v:v[0][8] and b"WIDGET_SAVE slot=0 verified=1" in serial.path.read_bytes(), "Verify save")
    run("ai canvas cards revoke","CP revoked")
    wait(lambda v:v[0][4] and not v[0][9] and v[1][4],"Revoke")
    require(digits()!=paused, "Stale time projection")

    def revoked(cards,board,names,replies):
        if not replies:
            require(not board["web_cards"]["time_and_save"] and
                    not names.intersection({"system_objects_list","system_object_apply"}) and
                    "progress.save" not in cards["Weekly"]["user_actions"] and
                    "timer.toggle" not in cards["Focus"].get("user_actions",[]),"Stale actions")
            return write(patch(cards["Focus"],html="<time data-bind='clock'></time>"))
        require(replies[-1].get("error")=="revoked" and cards["Focus"]["revision"]==2, "Revoked write")
    ask("change to a running clock",revoked)
    run("ai canvas cards enable","CP enabled")
    wait(lambda v:v[0][9] and v[1][4],"Rebind")
    time.sleep(.4)
    wc.capture(monitor,"html-rebound")
    require(digits()==paused, "Resume reset timer")

    def close(cards,board,names,replies):
        if not replies:
            return "canvas_dismiss",dict(targets=[cards["Weekly"]["ref"]])
        require(replies[-1].get("verified") and set(cards)=={"Focus"}, "Close failed")
    ask("close my plan",close)
    monitor.key("f3")
    restored=wait(lambda v:0 in v and v[0][4] and v[0][8] and v[0][9],"Reopen")
    require(restored[0][5]==2 and restored[0][1]>views[0][1] and
            ink(restored[0][3],"ffd293")>1000 and ink(restored[0][3],"252299")==0,
            "Lost saved checks/style or leaked a private draft")
    require(serial.path.read_bytes().count(b"WIDGET_SAVE ")==1,"Progress was replayed")
    def expired_lookup(cards,board,names,replies):
        n=len(replies)
        queries = ["widget", "timer", "canvas controls", "clock"]
        if n<len(queries):
            require("aios_retrieve" in names,"Lost retrieval")
            return "aios_retrieve",dict(query=queries[n])
        if n==len(queries):
            require("aios_retrieve" not in names and replies[-1].get("remaining_lookups")==0,
                    "Expired lookup still offered")
            return "aios_retrieve",dict(query="stale lookup")
        if n==len(queries)+1:
            require(replies[-1].get("error")=="lookup_limit" and not replies[-1].get("committed") and
                    "aios_retrieve" not in names, "Stale catalog call was not rejected")
            return write(patch(cards["Focus"],append_css="button{background:#fce144}"))
        require(replies[-1].get("verified") and cards["Focus"]["revision"]==3,"Replanning failed")
    ask("make my focus controls yellow",expired_lookup)
    run("ai status","retrievals=4","catalog_issue=lookup_limit","last_commits=1","mcp_calls=5")
    require(ink(dial,"fce144")>100,"Missing new button")
    run("ai orbit status","actions=0","document=0")
    print("PASS rollback, repair, CSS, HTML, resize, revoke and save/reopen",flush=True)


if __name__ == "__main__":
    wc.main(exercise)
