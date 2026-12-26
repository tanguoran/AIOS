"""Exercise the v3 service bindings through real WPE events in a disposable guest."""
from datetime import date, timedelta
import re
import time

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, patch, write
from system_objects_test import wait

# Controlled inputs only. No production UI templates or application scripts.
AGENDA = """<section><header>AGENDA <time data-bind="date" data-zone="Asia/Tokyo"></time></header>
<div><b data-target="event" data-bind="event.label"></b>
<time data-target="event" data-bind="event.start" data-format="date"></time>
<time data-target="event" data-bind="event.start" data-format="hm"></time></div>
<label><input type="checkbox" id="r" data-bind="reminder.done">
<span data-target="r" data-bind="reminder.label"></span></label>
<label><input type="checkbox" id="alarm" data-bind="alarm.enabled">
<time data-target="alarm" data-bind="alarm.at" data-format="hm"></time>
<span data-target="alarm" data-bind="alarm.repeat" data-format="zh"></span>
<small data-target="alarm" data-bind="alarm.enabled" data-true="已开启" data-false="已关闭"></small></label>
<footer>Focus <b id="timer" data-bind="timer.remaining"></b></footer></section>"""
PAPER = """section{background:#f1f5fc;color:#182f54;padding:12px 16px;min-height:100vh}
header,footer,label{display:flex;align-items:center}header,footer{justify-content:space-between}
header{height:24px;font:bold 12px sans-serif;color:#3956b4;letter-spacing:1px}
div{margin:6px 0;background:#fff;border-left:4px solid #447cf4;border-radius:6px;padding:6px 10px;height:60px}
div b{display:block}div time{font-size:13px;color:#42638b}label{height:34px;gap:10px}
input{width:19px;height:19px;margin:0;accent-color:#2d58be}label:has(:checked) span{color:#245abb}
footer{height:36px;font-size:14px;color:#47618f}footer b{color:#123380}"""
CLOCK = """<section><header><div>Tokyo<time data-zone="Asia/Tokyo" data-bind="clock"></time></div>
<div>New York<time data-zone="America/New_York" data-bind="clock"></time></div></header>
<b data-bind="stopwatch.elapsed_ms" data-target="w"></b>
<nav><button data-action="stopwatch.start" data-target="w">Start</button>
<button data-action="stopwatch.lap" data-target="w">Lap</button>
<button data-action="stopwatch.pause" data-target="w">Pause</button></nav>
<footer><span data-bind="stopwatch.state" data-target="w" data-format="zh"></span>
<span>共 <output data-bind="stopwatch.lap_count" data-target="w"></output> 圈</span>
<span><span data-bind="device.architecture"></span> · <span data-bind="device.cpus"></span> CPUs</span></footer>
<div class="laps"><div>单圈<output data-bind="stopwatch.lap_durations_ms" data-target="w"></output></div>
<div>累计<output data-bind="stopwatch.laps_ms" data-target="w"></output></div></div></section>"""
NIGHT = """section{background:#112d35;color:#fff;padding:15px 16px 2px;min-height:100vh}
header{display:flex;justify-content:space-between;height:46px;color:#b1e4dd;font-size:12px}
time{display:block;font:bold 17px/26px sans-serif;color:white}b{display:block;text-align:center;
font:bold 31px/48px sans-serif;color:#94ffdf}nav{display:flex;gap:8px;height:34px}
button{flex:1;color:#c6f2e9;background:#204852;border-radius:20px;border:none;font-size:14px}
button:first-child{background:#8ef1cd;color:#153946}
footer{display:flex;justify-content:space-between;color:#bed3e0;font:12px/14px sans-serif;margin-top:7px}
.laps{display:flex;justify-content:space-between;color:#8ef1cd;font:11px/12px sans-serif;margin-top:2px}
.laps output{display:block;white-space:pre;color:white;font:11px/13px monospace}"""
DESK = """<section><header>FIELD NOTES</header>
<input id="name" data-target="c" data-bind="contact.name" placeholder="Contact">
<textarea id="day" data-target="j" data-bind="journal.body" placeholder="Log"></textarea>
<input id="doc" data-target="d" data-bind="document.body" placeholder="Draft">
<div><input id="work" data-target="q" data-bind="calculator.expression">
<output data-bind="calculator.result" data-target="q"></output></div></section>"""
WARM = """section{padding:10px 16px;min-height:100vh;background:#ffefdd;color:#603517}
header{font:bold 12px/22px sans-serif;letter-spacing:2px}
input,textarea{display:block;border:0;background:white;color:#762487;border-radius:7px;margin:4px 0;
width:100%;height:29px;font:bold 15px/19px sans-serif;padding:5px 8px}div{display:flex;align-items:center;gap:10px}
#work{width:55%}output{font:bold 20px sans-serif;color:#b04117}"""


def exercise(ask, run, monitor, serial):
    """Local calendar, tasks, alarms, timers, stopwatch, contacts, journal, document and calculator."""
    def save(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="create", title="Schedule", background_only=True, data=[
                dict(kind="event", id="event", value=dict(label="Project review", start="2030-01-16T10:00",
                                                          end="2030-01-16T11:00")),
                dict(kind="reminder", id="r", value=dict(label="Prepare notes", at="2030-01-16T09:00")),
                dict(kind="alarm", id="alarm", value=dict(label="Wake up", at="2030-01-16T07:00",repeat="weekdays")),
                dict(kind="timer", id="timer", value=4)])
        require(replies[-1].get("verified") and not cards, "Background calendar not saved")
    ask("Save my schedule in the background",save)

    def create(cards, board, names, replies, email):
        if not replies:
            return "system_objects_list",dict(kind="event")
        if len(replies)<3:
            schedule=make("Schedule", "<p>10:00</p>", "", 28)
            if len(replies)==2:
                require(names=={"canvas_web_apply"} and not cards and
                        replies[-1].get("error")=="invalid_record_source" and len(replies[0]["items"])==1,
                        "Static copy of an existing record unexpectedly committed")
                schedule=dict(make("Schedule", AGENDA, PAPER, 28),object_ref=replies[0]["items"][0]["object_ref"])
            return write(schedule,
                dict(make("World clock", CLOCK, NIGHT, 26), data=[dict(kind="stopwatch", id="w", value=False)]),
                dict(make("Notebook", DESK, WARM, 22), data=[
                    dict(kind="contact", id="c", value=dict(name="", phone="private hidden phone",email=email)),
                    dict(kind="journal", id="j", value=dict(date="2030-01-16", body="")),
                    dict(kind="document", id="d", value=""), dict(kind="calculator", id="q", value="")]))
        require(replies[-1].get("verified") and len(cards) == 3, "Binding failed: "+str(replies[-1]))
    ask("Show my calendar, clock and notebook with sample@example.test.", create, email="sample@example.test")
    def math(cards, board, names, replies):
        if not replies:
            return "system_calculate",dict(expression="(25+35)*1.08")
        require(abs(replies[-1]["result"]-64.8)<1e-8,"Incorrect decimal expression")
    ask("Calculate (25+35)*1.08",math)
    data = wait(run, monitor, lambda d: len(d["cards"]) == 3 and all(r[4] and r[11] == 1 for r in d["cards"]))
    agenda, watch, desk = [r[3] for r in data["cards"]]

    def click(box, x, y):
        monitor.click(box[0]*8+x, (box[1]+3)*8+y)

    def revision(box, n):
        wait(run, monitor, lambda d: any(r[3] == box and r[11] == n for r in d["cards"]),
             "Missing UI commit "+str(n), 12)

    def clip(box, y, h, guest=monitor):
        return wc.ctx.window_pixels(guest, wc.frame(guest), (box[0]+1, box[1]+3+y, box[2]-2, h))

    click(agenda, 26, 126)
    revision(agenda, 2)
    click(agenda, 26, 160)
    revision(agenda, 3)
    original=clip(agenda,6,5)
    def move_meeting(cards, board, names, replies):
        if not replies:
            return "system_agenda",dict(date="2030-01-16")
        if len(replies)==1:
            event=next(row for row in replies[0]["items"] if row["kind"]=="event")
            return "system_object_apply",dict(action="event.update",field=event["field"],
                object_ref=event["object_ref"],value=dict(start="2030-01-16T10:45"))
        require(replies[-1].get("committed") and replies[-1].get("projection_sent"),"No live data update")
    ask("Move the project meeting to ten forty five",move_meeting)
    revision(agenda,4)
    time.sleep(.5)
    require(original!=clip(agenda,6,5),"The saved appointment time changed but displayed time did not")
    def footer():
        return clip(watch,19,3)
    def phase():
        return wc.ctx.window_pixels(monitor,wc.frame(monitor),(watch[0]+2,watch[1]+22,6,3))
    idle=phase()
    stopped = footer()
    click(watch, 50, 125)
    revision(watch, 2)
    wait(run,monitor,lambda _:footer()!=stopped,"Running status did not change")
    running = footer()
    ticking = phase()
    require(ticking!=idle,"Idle and running share a status")
    # Measure each zone separately. A single screenshot after 1.5 seconds
    # can miss a slow guest frame and cannot prove both clocks are live.
    changes = [[],[]]
    start=time.monotonic()
    while True:
        shot=wc.frame(monitor)
        left,top,width,_=watch
        for n,x in enumerate((left+1,left+width-14)):
            digits=wc.ctx.window_pixels(monitor,shot,(x,top+7,13,3))
            if digits.count(b"\xff\xff\xff")>20 and all(p!=digits for _,p in changes[n]):
                changes[n].append((round(time.monotonic()-start,2),digits))
        if all(len(zone)>=3 for zone in changes):
            print("PASS visible Tokyo and New York clock updates (s)",
                  [[t for t,_ in zone[:3]] for zone in changes],flush=True)
            break
        require(time.monotonic()-start<9,"World clock distinct readings "+str(list(map(len,changes))))
        time.sleep(.12)
    click(watch, 136, 125)
    revision(watch, 3)
    wait(run,monitor,lambda _:footer()!=running,"Lap count did not change")
    first_lap=footer()
    time.sleep(.4)
    click(watch, 136, 125)
    revision(watch, 4)
    wait(run,monitor,lambda _:footer()!=first_lap,"Second lap was not projected")
    counting = footer()
    click(watch, 219, 125)
    revision(watch, 5)
    wait(run,monitor,lambda _:footer() not in (counting,stopped,running),
         "Stopped state did not retain the lap count")
    require(phase() not in (idle,ticking),"Paused and idle states are indistinguishable")
    n = 1
    for y, keys in [(50, "lina"), (82, "secretmemo"), (114, "privatedraft"), (148, "1234")]:
        click(desk, 46, y)
        for key in keys:
            monitor.key(key)
        n += len(keys)
        revision(desk, n)
    click(desk, 110, 16)
    monitor.move(16, 16)
    time.sleep(.45)
    typed = clip(desk, 5, 15)
    require(typed.count(bytes.fromhex("762487")) > 40 and typed.count(bytes.fromhex("b04117")) > 12,
            "Input or calculated result missing")
    wc.capture(monitor, "services-edited")

    def records(cards, board, names, replies):
        if not replies:
            return "system_objects_list", {}
        if len(replies) == 1:
            states = {r["title"]: r["state"] for r in replies[0]["items"]}
            require(states["Schedule"]["reminders"]["r"]["done"] and
                    not states["Schedule"]["alarms"]["alarm"]["enabled"], "Checkbox or alarm mismatch")
            lap = states["World clock"]["stopwatches"]["w"]
            require(not lap["running"] and lap["state"]=="paused" and lap["lap_count"] == len(lap["laps_ms"]) == 2 and
                    lap["elapsed_ms"] >= lap["laps_ms"][1] > lap["laps_ms"][0] > 0 and
                    lap["lap_durations_ms"] == [lap["laps_ms"][0], lap["laps_ms"][1] - lap["laps_ms"][0]],
                    "Stopwatch controls not applied")
            require(all(s not in str(replies) for s in ["lina", "secretmemo", "privatedraft", "private hidden phone"]),
                    "Private state leaked")
            return "system_agenda", dict(date="recent")
        tasks = replies[-1]["items"]
        require(replies[-1]["date"]=="2030-01-16" and len(tasks) == 2 and tasks[0]["done"] and tasks[1]["kind"] == "event",
                "Reminder, alarm and calendar lost their shared state")
    ask("Verify the agenda and lap in the saved records", records)

    def switch(cards, board, names, replies):
        if not replies:
            return [write(patch(cards["Notebook"],append_css="input{color:#112233}")),
                    ("system_device",{})]
        if len(replies)==2:
            require(names=={"canvas_web_apply"} and all(r.get("error")=="mixed_read_write" and
                    r.get("committed") is False for r in replies), "Mixed UI update ran a prefix")
            return write(patch(cards["Schedule"],append_css="input{color:#112233}"))
        require(not names and replies[-1].get("error")=="scope_changed", "Redirected an isolated write")
    ask("Check that correction cannot retarget a restyle",switch)
    run("ai status","last_commits=0","feedback_rounds=1","mcp_calls=0")
    def style(cards, board, names, replies):
        if len(replies)>2:
            require(replies[-1].get("verified"), "Restyling failed")
            return
        restyle=write(patch(cards["Notebook"],append_css="section{background:#e0f4ef;color:#154438}"))
        if not replies:
            return [("system_calculate",dict(expression="(25+35)*1.08")),restyle]
        if len(replies)==2:
            require(names=={"canvas_web_apply"} and all(r.get("error")=="mixed_read_write"
                    for r in replies), "The write was not isolated")
            return restyle
    ask("Restyle my notebook without touching the data", style)
    run("ai status","last_commits=1","feedback_rounds=1","web_display=verified","mcp_calls=1")
    after = clip(desk, 5, 15)
    require(after.count(bytes.fromhex("762487")) == typed.count(bytes.fromhex("762487")),
            "Rebinding lost the private text")
    monitor.key("f4")
    time.sleep(.75)
    def panel():
        return wc.ctx.window_pixels(monitor, wc.frame(monitor), (112, 37, 13, 6)).count(bytes.fromhex("315eee")) > 400
    wc.capture(monitor, "services-inbox")
    require(panel(), "Due inbox not open")
    monitor.click(119*8, 50*8)
    time.sleep(.3)
    monitor.key("esc")
    time.sleep(.5)
    require(not panel(), "Failed to close inbox")

    def notices(cards, board, names, replies):
        if not replies:
            return "system_agenda", dict(mode="due")
        require(replies[0]["items"] == [], "Local dismiss did not update service")
    ask("Which notices are still due", notices)
    require(len(re.findall(rb"\b[0-9a-f]{24}\b", run("objects list"))) == 3, "Dismiss deleted data")

    def mixed_correction(cards, board, names, replies):
        if len(replies)<2:
            if replies:
                require(replies[0].get("error")=="invalid_seconds" and replies[0].get("field_index")==1 and
                        replies[0].get("op_index")==0 and names=={"canvas_web_apply"},
                        "Missing exact field in rejected card")
            return write(dict(make("Invalid","<p>Rejected</p>","",9),data=[
                dict(kind="memo",id="m",value="changed" if replies else "original"),
                dict(kind="timer",id="t",value=60 if replies else "60")]))
        require(replies[-1].get("error")=="scope_changed" and not names and len(cards)==3,
                "A date or duration repair changed a different data field")
    ask("Check a rejected time and preserve the other fields",mixed_correction)
    run("ai status","last_commits=0","last_apply=rejected")

    def attach(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="create", title="Prepare", kind="reminder",
                                               field="prep", value=dict(at="2003-01-16T08:00"))
        if len(replies)<3:
            require(names=={"canvas_web_apply"} and "web_cards" in board and replies[0]["committed"],
                    "Record creation must leave only the same-record view attachment")
            if len(replies)==2:
                require(replies[1].get("error")=="invalid_viewport" and replies[1].get("record_committed"),
                        "Unclear whether the business record survived a rejected view")
            html=('<label><input id="done" type="checkbox" data-target="prep" data-bind="reminder.done">'
                  '<span data-target="prep" data-bind="reminder.label"></span></label>')
            css=("label{display:flex;padding:16px;gap:8px;font:bold 18px sans-serif}"
                 "input:checked + span{color:#2c7851;text-decoration:line-through}")
            return write(dict(make("Prepare",html,css,9 if len(replies)==2 else 1),
                              object_ref=replies[0]["object_ref"]))
        require(replies[-1].get("verified") and replies[-1].get("record_committed") and
                len(cards)==4 and cards["Prepare"]["system_object"],"Post-save view not attached")
    prepared=ask("Save a reminder and give it a checkbox",attach)["Prepare"]["bounds"]
    run("ai status","last_commits=2","feedback_rounds=1","object_result=committed","web_display=verified")
    run("objects due","page=1 quiet=1 more=0")
    done_color=bytes.fromhex("2c7851")
    require(done_color not in clip(prepared,0,8),"Reminder appeared completed before the inbox action")
    monitor.move(12,12)
    monitor.key("f4")
    time.sleep(.7)
    require(panel(),"Reminder did not reach the local inbox")
    wc.capture(monitor,"services-complete")
    monitor.click(85*8,50*8)
    time.sleep(.45)
    monitor.key("esc")
    revision(prepared,2)
    run("objects due","page=0 quiet=0 more=0")
    wait(run,monitor,lambda _: clip(prepared,0,8).count(done_color)>12,
         "Inbox completed the task without updating its live checkbox",8)
    wc.capture(monitor,"services-finished")
    def finished(cards, board, names, replies):
        if not replies:
            return [("system_objects_list",dict(target=cards["Prepare"]["ref"])),
                    ("system_agenda",dict(date="recent",mode="busy"))]
        require(replies[0]["items"][0]["state"]["reminders"]["prep"]["done"],
                "The inbox did not complete the same persistent reminder")
        require(replies[1].get("error")=="stale_recent_day" and "items" not in replies[1],
                "An inbox edit did not invalidate the earlier date reference")
    ask("Is the saved reminder complete now",finished)

    def close(cards, board, names, replies):
        if not replies:
            return "canvas_dismiss", dict(targets=[cards["Prepare"]["ref"]])
        require(len(cards)==3 and replies[-1]["verified"],"Could not dismiss the view")
    ask("Close the Prepare card",close)

    def invalid_second_write(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="create", title="Task",kind="reminder",
                                               field="a",value=dict(label="Task"))
        if len(replies)==1:
            require(names=={"canvas_web_apply"},"Unexpected follow-up tool")
            return write(dict(make("Another","<p>Test</p>","",9),object_ref=replies[0]["object_ref"],
                              data=[dict(id="t",kind="counter",value=3)]))
        require(replies[-1].get("error")=="scope_changed" and replies[-1].get("record_committed") and
                not names and len(cards)==3,"Mutating post-commit request was not terminal")
    ask("Save another task without replacing any data",invalid_second_write)
    require(len(re.findall(rb"\b[0-9a-f]{24}\b",run("objects list")))==5,"Unexpected record count after saving")
    run("ai status","last_commits=1","object_result=committed","web_display=unverified")
    # A new card and new data may be created by a single canvas transaction.
    # Follow-ups get the same date semantics as a headless object mutation.
    def overnight(cards, board, names, replies):
        # A bound-only card must pass preflight before the data is supplied.
        # The same binding hidden behind CSS must still fail without a write.
        if 0<len(replies)<=2:
            require(replies[-1].get("error")=="invalid_empty_view" and
                    not replies[-1].get("committed") and "Late call" not in cards,
                    "Hidden appointment passed the visibility check")
        if len(replies)<=2:
            html='<time data-target="call" data-bind="event.start"></time>'
            css="time{display:block;padding:12px;color:#3745ad;font:bold 18px sans-serif}"
            css+=["time{display:none}","time{opacity:0}",""][len(replies)]
            return write(dict(make("Late call",html,css,10),data=[
                dict(id="call",kind="event",value=dict(start="2030-06-12T23:00",end="2030-06-12T23:30",
                     zone="America/New_York",label="private overnight"))]))
        require(replies[-1].get("record_committed") and replies[-1].get("verified"),
                "Expected one saved calendar record and a visible view: "+str({
                    k:replies[-1].get(k) for k in ("error","status","record_committed","verified","op_index")}))
    late=ask("Add my late New York appointment and display it",overnight)["Late call"]["bounds"]
    run("ai status","last_commits=1","feedback_rounds=2","web_display=verified")
    wait(run,monitor,lambda _:clip(late,0,8).count(bytes.fromhex("3745ad"))>60,
         "The output-only view never received its start time")
    wc.capture(monitor,"services-overnight")
    def reference(cards, board, names, replies):
        if not replies:
            return "system_agenda",dict(date="recent",zone="Asia/Tokyo",mode="busy")
        require(replies[0]["date"]=="2030-06-13" and len(replies[0]["items"])==1 and
                replies[0]["items"][0]["start"]=="2030-06-13T12:00:00" and
                "private overnight" not in str(replies) and "object_ref" not in str(replies),
                "Card-created event selected the wrong local day or exposed its data")
    ask("What is my availability on that day in Tokyo",reference)
    def close_call(cards, board, names, replies):
        if not replies:
            return "canvas_dismiss",dict(targets=[cards["Late call"]["ref"]])
        require(replies[0]["verified"] and len(cards)==3,"Wrong card dismissed")
    ask("Close the late call card",close_call)
    def keys_on_disk(shell):
        return set(re.findall(rb"\b[0-9a-f]{24}\b",shell("objects list")))
    before=keys_on_disk(run)
    require(len(before)==6,"A temporal lookup or dismissal changed the stored records")
    # A private, headless calendar is usable after reboot, including when
    # the provider has been disconnected and no WebView shows this object.
    chosen = None
    def tomorrow(cards, board, names, replies):
        nonlocal chosen
        if not replies:
            return "system_clock",{}
        if len(replies)==1:
            chosen=date.fromisoformat(replies[0]["origin"]["local"][:10])+timedelta(days=1)
            day=chosen.isoformat()
            def item(kind,field,title,at,end=None):
                value=dict(label=title)
                if end:
                    value.update(start=day+"T"+at,end=day+"T"+end)
                else:
                    value["at"]=day+"T"+at
                return dict(kind=kind,id=field,value=value)
            return "system_object_apply",dict(action="create",title="Tomorrow",background_only=True,data=[
                item("alarm","wake","起床","07:45"),
                item("event","sync","团队晨会","09:30","10:00"),
                item("reminder","draft","整理设计草稿","11:45"),
                item("event","review","评审材料","13:00","14:00"),
                item("reminder","book","归还图书","15:30"),
                item("event","run","公园慢跑","18:00","18:40")])
        require(replies[-1].get("verified") and len(cards)==3 and "整理设计草稿" not in str(replies),
                "Private calendar data leaked or created a view")
    ask("Save my plans for tomorrow without a card",tomorrow)
    new=keys_on_disk(run)-before
    require(len(new)==1,"Expected one background-only record")
    lookup="objects info "+new.pop().decode()
    run(lookup,"Objects rev=1","events=3 reminders=2 alarms=1")
    run("ai orbit status", "actions=0", "document=0")

    def restarted(run, monitor, serial, rows):
        time.sleep(1.1)
        require(any(r[3] == desk and r[11] == n for r in rows), "Saved revision not restored")
        require(clip(desk, 5, 15, monitor).count(bytes.fromhex("762487")) == typed.count(bytes.fromhex("762487")),
                "Private values lost after reboot")
        wc.capture(monitor, "services-restored")
        print("PASS offline reboot, clocks, private text and surviving service records", flush=True)
        x, y, w, _ = desk
        monitor.move((x+w)*8-12, y*8+12)
        time.sleep(.3)
        monitor.click((x+w)*8-12, y*8+12)
        wait(run, monitor, lambda d: len(d["cards"])==2, "Close after reboot")
        time.sleep(.65)
        def color(bounds, shade="315eee", minimum=500):
            end = time.monotonic()+8
            while time.monotonic()<end:
                pixels = wc.ctx.window_pixels(monitor, wc.frame(monitor), bounds)
                if pixels.count(bytes.fromhex(shade))>minimum:
                    return
                time.sleep(.15)
            raise RuntimeError("Missing system control "+str(bounds))
        monitor.key("f4")
        color((112,37,13,6))
        monitor.click(89*8,40*8)
        color((64,37,10,6),"eff4ff")
        monitor.key("right")
        color((109,47,16,6))
        monitor.move(16,16)
        time.sleep(.3)
        wc.capture(monitor,"services-day")
        # Jump from the day sheet to its month. All three count tags must
        # appear inside the day cell, including when tomorrow is a new month.
        monitor.click(58*8,20*8)
        color((66,17,9,6),"eff4ff")
        index=chosen.replace(day=1).weekday()+chosen.day-1
        cell=(35+13*(index%7),29+8*(index//7),12,7)
        for tone in ("dce6ff","d6f4ec","ffe8d4"):
            color(cell,tone,100)
        monitor.move(16,16)
        # Wait for the composited cursor to leave the year button before
        # taking an optional evidence image.
        time.sleep(.35)
        wc.capture(monitor,"services-month")
        def heading():
            return wc.ctx.window_pixels(monitor,wc.frame(monitor),(35,17,17,6))
        first=heading()
        for key,expect_same in (("right",False),("left",True),("pgup",False),("pgdn",True)):
            monitor.key(key)
            until=time.monotonic()+5
            while (heading()==first)!=expect_same:
                require(time.monotonic()<until,"Calendar header did not follow "+key)
                time.sleep(.1)
        monitor.click((cell[0]+6)*8,(cell[1]+3)*8)
        color((109,47,16,6))
        print("PASS monthly screen, count tags, year/month navigation and exact day hit",flush=True)
        monitor.click(117*8,50*8)
        color((109,47,16,6),"eff4ff")
        wc.capture(monitor,"services-day-done")
        monitor.click(117*8,50*8)
        color((109,47,16,6))
        monitor.click(118*8,80*8)
        color((35,57,13,6),"eff4ff")
        monitor.click(41*8,60*8)
        color((109,47,16,6))
        monitor.key("left")
        color((64,37,10,6),"eff4ff")
        monitor.click(92*8,40*8)
        color((109,47,16,6))
        monitor.key("home")
        color((64,37,10,6),"eff4ff")
        monitor.click(104*8,40*8)
        color((82,37,14,6),"eff4ff")
        monitor.key("esc")
        time.sleep(.4)
        run(lookup,"Objects rev=3","events=3 reminders=2 alarms=1")
        run("ai status","cloud=off key=missing")
        require("整理设计草稿".encode() not in serial.path.read_bytes(),"Private day sheet leaked into logs")
        print("PASS offline day sheet, dates, paging, same-task completion and undo",flush=True)
        monitor.key("f5")
        color((120,13,12,6))
        wc.capture(monitor, "services-library")
        for key in "secretmemo":
            monitor.key(key)
        color((101,32,15,6))
        time.sleep(.75)
        wc.capture(monitor, "services-search")
        monitor.click(125*8, 35*8)
        color((113,13,19,6), "ffeef0")
        wc.capture(monitor, "services-inspect")
        monitor.click(121*8, 16*8)
        color((81,61,24,6), "c02736")
        monitor.key("esc")
        time.sleep(.45)
        require(len(keys_on_disk(run)) == 7,
                "Canceling deletion lost the hidden record")
        monitor.click(68*8, 3*8)
        color((120,13,12,6))
        monitor.click(96*8, 24*8)  # contacts
        color((101,32,15,6))
        monitor.click(108*8, 35*8)
        wait(run, monitor, lambda d: any(r[3]==desk and r[4] and r[11]==n for r in d["cards"]),
             "Local library did not restore a saved view")
        time.sleep(.4)
        require(clip(desk, 5, 15, monitor).count(bytes.fromhex("762487"))==typed.count(bytes.fromhex("762487")),
                "Library reopened different data")
        require(b"secretmemo" not in serial.path.read_bytes(), "Local search text in log")
        print("PASS offline library, private search, inspection, canceled deletion and reopen", flush=True)
    return restarted


if __name__ == "__main__":
    wc.main(exercise)
