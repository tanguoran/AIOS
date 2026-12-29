"""Disposable WPE guest. Exercise the model contract and real pointer, pixel and SQLite paths."""
import argparse
import json
import math
import time
import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import patch, write
from input_test import Seat
from system_objects_test import wait

PROMPT = "给我一个可以自己画的白板，可以擦写。"
TOOLS = [("pen", "画笔"), ("eraser", "橡皮"), ("undo", "撤销"), ("redo", "重做"),
         ("color", ""), ("width", "粗笔"), ("clear", "清空")]
EXTRA = {"color": ' data-value="#e64254" aria-label="朱红"', "width": ' data-value="10"'}
HTML = "<section><nav>" + "".join(
    f'<button data-action="drawing.{tool}" data-target="paper"{EXTRA.get(tool,"")}>{label}</button>'
    for tool, label in TOOLS) + """</nav><canvas id="paper" data-bind="drawing.surface" aria-label="手绘区"></canvas></section>"""
CSS = """section{height:100vh;background:#edf1f8;color:#203454;padding:0 14px 14px}
nav{height:70px;padding-top:18px;display:flex;gap:6px}
button{border:none;background:#fff;color:#1d3451;font-size:15px;border-radius:12px;height:38px;width:64px}
button[aria-pressed=true]{background:#2155d9;color:white;outline:0}
button[data-action="drawing.color"]{color:#e64254;background:#fff}
canvas{width:100%;height:calc(100vh - 84px);background:#fff9e9;border:2px solid #d4dce7;border-radius:10px;outline:0}"""
BLUE = bytes.fromhex("2155D9")
PAPER = bytes.fromhex("FFF9E9")
RED = bytes.fromhex("E64254")


def op(html=HTML):
    return dict(op="create", title="手绘白板", viewportVU=dict(w=86,h=57), resizable=True,
                html=html, css=CSS, data=[dict(kind="drawing",id="paper",value="")])


def revision(run, monitor, n):
    return wait(run, monitor, lambda d:len(d["cards"])==1 and d["cards"][0][4] and d["cards"][0][11]==n,
                "Wrong drawing revision "+str(n), 15)["cards"][0][3]


def point_in_card(guest, box, x, y):
    left, top = wc.Grid.of(guest).point(*box[:2])
    return left + x, top + y


def tool(guest, box, name):
    index = next(i for i, (t, _) in enumerate(TOOLS) if t==name)
    guest.click(*point_in_card(guest, box, 46 + 70 * index, 37))
    time.sleep(.14)


def drag(guest, start, end, steps=10, delay=.025):
    x,y=start
    guest.move(x,y)
    guest.button(True)
    for i in range(1,steps+1):
        guest.move(x+(end[0]-x)*i//steps,y+(end[1]-y)*i//steps)
        time.sleep(delay)
    guest.button(False)


def stroke(guest, box, start, end, **opts):
    drag(guest, point_in_card(guest, box, *start), point_in_card(guest, box, *end), **opts)


def pixels(guest,box,checks,label):
    guest.move(17,17)
    left, top = point_in_card(guest, box, 0, 0)
    until=time.monotonic()+9
    while True:
        rgb=wc.frame(guest)
        def sample(x,y):
            at=((top+y)*guest.width+left+x)*3
            return rgb[at:at+3]
        if all(any(sample(x+dx,y+dy)==color for dx in (-1,0,1) for dy in (-1,0,1))
               for x,y,color in checks):
            return
        if time.monotonic()>until:
            wc.capture(guest,"drawing-failed")
            raise RuntimeError(label+" "+str([(x,y,sample(x,y).hex()) for x,y,color in checks]))
        time.sleep(.1)


def manipulate(run,guest,box,n,saved):
    # The content must never grab the host's move, resize or maximize grips.
    def frame_when(predicate,label):
        row=wait(run,guest,lambda d:len(d["cards"])==1 and d["cards"][0][4] and
                 predicate(d["cards"][0][3]),label,15)["cards"][0]
        require(row[11]==n,"A frame operation mutated the drawing")
        return row[3]
    def scaled(b):
        # 2 px paper border with 14 px side insets and a 70 px toolbar.
        scale=min((8*b[2]-32)/(8*box[2]-32),(8*b[3]-88)/(8*box[3]-88))
        return [(16+round((px-16)*scale),72+round((py-72)*scale),color) for px,py,color in saved]
    x,y,w,h=wc.Grid.of(guest).rect(*box)
    drag(guest,(x+w//2,y+6),(x+w//2-72,y+78),6)
    moved=frame_when(lambda b:b[:2]!=box[:2] and b[2:]==box[2:],"Moving pad")
    pixels(guest,moved,saved,"Moving changed ink")
    x,y,w,h=wc.Grid.of(guest).rect(*moved)
    drag(guest,(x+w-10,y+h-10),(x+w+111,y+h+53),6)
    bigger=frame_when(lambda b:b[2]>box[2] and b[3]>box[3],"Resizing pad")
    pixels(guest,bigger,scaled(bigger),"Resize stretched ink")
    def fit(b):
        x,y,w,_=wc.Grid.of(guest).rect(*b)
        guest.move(x+w-36,y+12)
        time.sleep(.2)
        guest.click(x+w-36,y+12)
    fit(bigger)
    large=frame_when(lambda b:b[0:2]==[0,6] and b[2]>=159,"Maximize pad")
    pixels(guest,large,scaled(large),"Maximize lost ink")
    fit(large)
    frame_when(lambda b:b==bigger,"Restore pad")
    x,y,w,h=wc.Grid.of(guest).rect(*bigger)
    drag(guest,(x+w-10,y+h-10),(x+box[2]*8-10,y+box[3]*8-10),6)
    normal=frame_when(lambda b:b[2] < bigger[2] and b[3]<bigger[3],"Shrink pad")
    pixels(guest,normal,scaled(normal),"Shrink lost ink")
    print("PASS independent move, resize, maximize and restore, no data writes",flush=True)
    return normal,scaled(normal)


def offline_gestures(run,guest,b):
    x,y,w,h=wc.Grid.of(guest).rect(*b)
    # Inspect every arc without triggering focus, undo or any second edit.
    def point(i):
        angle=math.pi*i/36
        return 455+round(104*math.cos(angle)),292+round(104*math.sin(angle))
    cx,cy=point(0)
    guest.move(x+cx,y+cy)
    guest.button(True)
    try:
        for i in range(1,73):
            px,py=point(i)
            guest.move(x+px,y+py)
            if i==40:
                frame=wc.frame(guest)
                at=((y+292+104)*guest.width+x+455)*3
                require(frame[at:at+3]==BLUE, "No live preview before release")
    finally:
        guest.button(False)
    revision(run,guest,11)
    pixels(guest,b,[(*point(i/2),BLUE) for i in range(144)],"Broken freehand curve")
    # Crossing a frame cannot begin a drag or turn into a diagonal to (0,0).
    stroke(guest,b,(85,348),(-36,348),steps=9)
    require(revision(run,guest,12)==b,"Drawing moved its parent")
    pixels(guest,b,[(25,348,BLUE),(75,348,BLUE),(45,240,PAPER)],"Lost edge stroke")
    guest.move(x+160,y+130)
    guest.button(True)
    guest.move(x+334,y+130)
    time.sleep(.25)
    guest.key("esc")
    guest.button(False)
    time.sleep(.45)
    pixels(guest,b,[(245,130,PAPER),(75,348,BLUE)],"Canceled stroke was saved")
    revision(run,guest,12)
    for i in range(5):
        stroke(guest,b,(90+36*i,380),(103+36*i,395),steps=1,delay=0)
    revision(run,guest,17)
    pixels(guest,b,[(96+36*i,387,BLUE) for i in range(5)],"Fast strokes lost input")
    print("PASS live curve, 144 arc samples, release outside, Escape and five consecutive strokes",flush=True)

    # The paper retains keyboard focus even after a drag. Toggle tools and
    # traverse history, then recover the same record from the local library.
    seat=Seat(guest)
    seat.press("e")
    stroke(guest,b,(96,365),(96,404))
    revision(run,guest,18)
    pixels(guest,b,[(96,387,PAPER),(132,387,BLUE)],"E did not erase locally")
    seat.press("ctrl+z")
    revision(run,guest,19)
    pixels(guest,b,[(96,387,BLUE)],"Keyboard undo lost dot")
    seat.press("ctrl+y")
    revision(run,guest,20)
    pixels(guest,b,[(96,387,PAPER)],"Keyboard redo failed")
    seat.press("p")
    guest.click(x+96,y+387)
    revision(run,guest,21)
    pixels(guest,b,[(96,387,BLUE)],"P did not draw")
    guest.move(x+w-12,y+12)
    guest.click(x+w-12,y+12)
    wait(run,guest,lambda d:not d["cards"],"Close before library")
    seat.press("f5")
    time.sleep(.55)
    guest.click(128*8,24*8)  # 画板
    time.sleep(.55)
    guest.click(108*8,35*8)
    restored=revision(run,guest,21)
    pixels(guest,restored,[(96,387,BLUE),(*point(24),BLUE)],"F5 reopened different ink")
    print("PASS E/P, Ctrl+Z/Y and offline F5 library re-open",flush=True)


def exercise(ask,run,monitor,serial):
    def discover(cards,board,names,replies):
        if not replies:
            return "aios_retrieve",dict(query="whiteboard draw eraser undo 手绘 画板")
        require(any(row["source"]=="widget.drawing" and "drawing.surface" in row["text"]
                    for row in replies[0]["results"]), "Missing drawing guidance")
    ask("How do I make a freehand whiteboard",discover)

    def create(cards,board,names,replies):
        invalid=[("invalid_drawing_binding","<canvas></canvas>"),
                 ("invalid_attribute",HTML.replace("<canvas ", "<canvas onclick='0' ")),
                 ("invalid_drawing_binding",HTML.replace('data-target="paper"','data-target="other"',1))]
        if replies and len(replies)<=len(invalid):
            issue=replies[-1].get("error")
            require(not cards and issue==invalid[len(replies)-1][0] and names=={"canvas_web_apply"}
                    and replies[-1].get("hint"),"Unexpected drawing refusal "+str(issue))
        if len(replies)<len(invalid):
            return write(op(invalid[len(replies)][1]))
        if len(replies)==len(invalid):
            return write(op())
        require(replies[-1].get("verified") and len(cards)==1,
                "Drawing was not committed "+str(replies[-1].get("error")))
    cards=ask(PROMPT,create)
    item=cards["手绘白板"]
    require(item["resizable"] and item["system_object"] and
            {"drawing.stroke","drawing.eraser","drawing.undo","drawing.redo"}<=set(item["user_actions"]),
            "Cannot discover hand drawing")
    box=revision(run,monitor,1)
    pixels(monitor,box,[(260,204,PAPER),(326,37,RED)],"Bad paper or invisible color swatch")
    stroke(monitor,box,(100,204),(420,204))
    revision(run,monitor,2)
    full=[(x,204,BLUE) for x in (133,260,380)]
    part=[(133,204,BLUE),(260,204,PAPER),(380,204,BLUE)]
    pixels(monitor,box,full,"No freehand line")
    wc.capture(monitor,"drawing-pen")
    tool(monitor,box,"eraser")
    stroke(monitor,box,(260,128),(260,272))
    revision(run,monitor,3)
    pixels(monitor,box,part,"Eraser removed wrong pixels")
    wc.capture(monitor,"drawing-eraser")
    tool(monitor,box,"undo")
    revision(run,monitor,4)
    pixels(monitor,box,full,"Undo lost the first stroke")
    tool(monitor,box,"redo")
    revision(run,monitor,5)
    pixels(monitor,box,part,"Redo did not erase")
    tool(monitor,box,"color")
    pixels(monitor,box,[(326,37,RED)],"Active style hides swatch")
    tool(monitor,box,"width")
    monitor.click(*point_in_card(monitor,box,180,278))
    revision(run,monitor,6)
    saved=part+[(180,278,RED),(183,278,RED)]
    pixels(monitor,box,saved,"Single tap or brush style")
    tool(monitor,box,"clear")
    revision(run,monitor,7)
    pixels(monitor,box,[(133,204,PAPER),(180,278,PAPER)],"Clear did not reset paper")
    tool(monitor,box,"undo")
    revision(run,monitor,8)
    pixels(monitor,box,saved,"Undo clear lost drawing")
    print("PASS freehand, partial erase on colored paper, undo/redo, dot, brush and reversible clear",flush=True)

    def restyle(cards,board,names,replies):
        card=cards["手绘白板"]
        public=json.dumps([board,replies])
        require(not any(key in public for key in ('"xy"', '"stroke"', '"drawing_steps"')),
                "Private drawing disclosed outside the editor")
        if not replies:
            return "system_objects_list", {"target":card["ref"]}
        if len(replies)==1:
            require(replies[0]["items"][0]["state"]["drawings"]==["paper"],"Leaked drawing state")
            return "canvas_web_inspect", {"target":card["ref"]}
        if len(replies)==2:
            doc=replies[-1]["document"]
            require(doc["html"]==HTML and "data" not in doc,"Ink leaked into view source")
            return write(patch(card,html=HTML.replace("画笔","钢笔"),append_css="section{background:#d9f0ee}"))
        require(replies[-1].get("verified"),"Drawing edit failed "+str(replies[-1].get("error")))
    ask("Make the controls teal",restyle)
    revision(run,monitor,8)
    pixels(monitor,box,saved,"Drawing lost on restyle")
    box,saved=manipulate(run,monitor,box,8,saved)
    x,y,w,h=wc.Grid.of(monitor).rect(*box)
    monitor.move(x+w-12,y+12)
    monitor.click(x+w-12,y+12)
    wait(run,monitor,lambda d:not d["cards"],"Close drawing")
    monitor.key("f3")
    box=revision(run,monitor,8)
    pixels(monitor,box,saved,"Reopened drawing lost")
    print("PASS no replay on HTML patch and F3",flush=True)

    def restart(command,guest,serial,rows):
        b=revision(command,guest,8)
        pixels(guest,b,saved,"Ink missing on offline boot")
        tool(guest,b,"redo")
        revision(command,guest,9)
        pixels(guest,b,[(133,204,PAPER),(180,278,PAPER)],"Redo lost on reboot")
        tool(guest,b,"undo")
        revision(command,guest,10)
        pixels(guest,b,saved,"Undo lost offline")
        print("PASS offline reboot and persistent drawing history",flush=True)
        offline_gestures(command,guest,b)
    return restart


def third_boot(run,guest,serial):
    # The restored desktop now uses 9 px/VU instead of 8. CSS insets
    # remain pixel-sized, and the initial sheet must keep its aspect ratio.
    require((guest.width,guest.height)==(1600,900),"Unexpected alternate resolution")
    # Like the preceding boot, wait for the restored WPE surface before
    # checking the revision. Editing has a separate 15-second deadline.
    resumed=wait(run,guest,lambda d:len(d["cards"])==1 and d["cards"][0][4],
                 "Unpublished drawing on cold boot",50)["cards"][0]
    require(resumed[11]==21 and all(edge%3==0 for edge in resumed[3]),
            "Wrong restored drawing revision or grid bounds")
    b=resumed[3]
    ratio=min((b[2]*9-32)/(87*8-32),(b[3]*9-88)/(57*8-88))
    original=[(133,204,BLUE),(260,204,PAPER),(380,204,BLUE),(180,278,RED)]
    scaled=[(16+round((x-16)*ratio),72+round((y-72)*ratio),c) for x,y,c in original]
    pixels(guest,b,scaled,"Different resolution shifted ink relative to the paper")
    print("PASS 1600x900 cold boot, paper geometry, partial erasure and original colors",flush=True)


def wide_desktop(ask, run, guest, serial):
    """Daily 2560x1440 scale, host pointer, two independent sheets and an immediate close."""
    def create(cards, board, names, replies):
        if not replies:
            first, second = op(), op()
            first["viewportVU"] = second["viewportVU"] = dict(w=72, h=51)
            first["at"], second["at"] = [5, 15], [83, 15]
            second["title"] = "手绘白板 B"
            return write(first, second)
        require(replies[-1].get("verified"), "Pair rejected " + str(replies[-1].get("error")))

    def pair(a, b):
        def ready(data):
            rows = sorted(data["cards"], key=lambda r: r[0])
            return all(r[4] for r in rows) and [r[11] for r in rows] == [a, b]
        rows = wait(run, guest, ready, "Only one drawing should change", 15)["cards"]
        return [r[3] for r in sorted(rows, key=lambda r: r[0])]

    ask("Give me two boards I can draw on independently", create)
    left, right = pair(1, 1)
    stroke(guest, left, (135, 272), (925, 272))
    pair(2, 1)
    tool(guest, right, "color")
    tool(guest, right, "width")
    stroke(guest, right, (220, 144), (220, 658))
    pair(2, 2)
    pixels(guest, left, [(220, 272, BLUE), (220, 149, PAPER)], "Left sheet")
    pixels(guest, right, [(220, 272, RED), (722, 272, PAPER)], "Right sheet")
    tool(guest, left, "eraser")
    stroke(guest, left, (220, 131), (220, 588))
    pair(3, 2)
    pixels(guest, left, [(220, 272, PAPER), (180, 272, BLUE), (802, 272, BLUE)], "Left gap")
    pixels(guest, right, [(220, 272, RED)], "Other sheet changed")
    tool(guest, left, "undo")
    pair(4, 2)
    pixels(guest, left, [(220, 272, BLUE)], "Left undo")
    print("PASS two concurrent cards with independent tools and history, identical field IDs", flush=True)

    # The last point must drain to Core before the close destroys its WebView.
    guest.click(*point_in_card(guest, right, 810, 409))
    unit = wc.Grid.of(guest).unit
    close = point_in_card(guest, right, round(right[2] * unit) - 20, 20)
    guest.move(*close)
    guest.click(*close)
    wait(run, guest, lambda d: len(d["cards"]) == 1, "Immediate close", 15)
    guest.key("f3")
    pair(4, 3)
    pixels(guest, right, [(810, 409, RED), (220, 272, RED)], "Fast close lost last point")

    fit = point_in_card(guest, left, round(left[2] * unit) - 65, 19)
    guest.move(*fit)
    time.sleep(.25)
    guest.click(*fit)
    wait(run, guest, lambda d: any(r[3][2] > 160 and r[4] for r in d["cards"]), "Maximize", 15)
    big, _ = pair(4, 3)
    tool(guest, big, "pen")
    stroke(guest, big, (150, 996), (2520, 996), steps=29)
    pair(5, 3)
    pixels(guest, big, [(180, 996, BLUE), (2150, 996, BLUE), (2490, 996, BLUE)], "Far edge")
    tool(guest, big, "eraser")
    stroke(guest, big, (2150, 883), (2150, 1127))
    pair(6, 3)
    gap = [(181, 996, BLUE), (2150, 996, PAPER), (2490, 996, BLUE)]
    pixels(guest, big, gap, "Full-screen erase")
    print("PASS 2560x1440 host pointer, immediate close, F3, maximized draw and erasure", flush=True)

    def reboot(run, guest, serial, rows):
        require(sorted(row[11] for row in rows) == [3, 6], "Lost sheet history")
        pixels(guest, big, gap, "Restored maximized sheet")
        print("PASS independent history and ink on maximized sheet after reboot", flush=True)
    return reboot


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch",choices=(*wc.vm.ARCHES,"all"),default="all",nargs="?")
    parser.add_argument("--mode",choices=("WA","WB","all"),default="WA")
    parser.add_argument("--desktop", action="store_true", help="Two cards at 2560x1440 with host cursor")
    args=parser.parse_args()
    for arch in wc.vm.ARCHES if args.arch=="all" else (args.arch,):
        for mode in ("WA","WB") if args.mode=="all" else (args.mode,):
            if args.desktop:
                wc.check(arch, mode, True, scenario=wide_desktop, expand=False,
                         resolution=(2560, 1440), host_cursor=True)
            else:
                wc.check(arch, mode, True, scenario=exercise, expand=False, third_boot=third_boot)
