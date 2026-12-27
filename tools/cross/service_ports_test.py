"""Exercise the system-record port contract through a real guest WebView."""
import time

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, patch, write
from system_objects_test import wait


# State the public contract independently of the two implementations. Both
# the untrusted markup parser and the trusted route compiler must accept it.
EDIT = (
    "event.label", "reminder.label", "alarm.label", "contact.name",
    "contact.phone", "contact.email", "contact.organization", "contact.address",
    "journal.body", "document.body", "calculator.expression",
    "reminder.done", "alarm.enabled",
)
TOGGLES = {"reminder.done", "alarm.enabled"}
READ = (
    "event.start", "event.end", "event.zone", "event.repeat", "event.until",
    "event.all_day", "event.lead_minutes", "reminder.at", "reminder.zone",
    "reminder.repeat", "reminder.until", "reminder.all_day", "reminder.overdue",
    "reminder.completed_through", "alarm.at", "alarm.zone", "alarm.repeat", "alarm.until",
    "stopwatch.elapsed_ms", "stopwatch.running", "stopwatch.state", "stopwatch.lap_count",
    "stopwatch.laps_ms", "stopwatch.lap_durations_ms", "contact.birthday",
    "journal.date", "calculator.result", "calculator.error",
)
DEVICE = ("architecture", "cpus", "cpu_percent", "ram_mib", "available_mib", "data_mib",
          "data_free_mib", "uptime", "load_1m")
CSS = """section,footer{display:grid;grid-template-columns:128px 128px;padding:0 8px;background:white}
section{padding-top:24px;grid-auto-rows:32px}footer{grid-template-columns:repeat(3,1fr);grid-auto-rows:16px}
input{background:#eff4ff;width:112px;margin:2px 0;height:28px;border:0;font:16px sans-serif}
input[type=checkbox]{width:24px;margin-left:48px}
output{color:#512782;font:bold 16px/32px sans-serif;overflow:hidden;white-space:nowrap}
footer output{color:#125047;font:12px/16px sans-serif;background:#d1efd9}
footer output:empty{background:#ffe2bd}"""


def binding(prop):
    return f'data-bind="{prop}" data-target="{prop.split(".")[0]}"'


def markup():
    # 13 editors and their 13 readbacks share one record, followed by 28
    # read-only and nine device bindings. No script or prefilled HTML.
    parts = ["<section>"]
    for i, prop in enumerate(EDIT):
        toggle = ' type="checkbox"' if prop in TOGGLES else ''
        parts.append(f'<input id="i{i}"{toggle} {binding(prop)}><output {binding(prop)}></output>')
    parts.append("</section><footer>")
    parts.extend(f'<output {binding(prop)}></output>' for prop in READ)
    parts.extend(f'<output data-bind="device.{name}"></output>' for name in DEVICE)
    return "".join(parts) + "</footer>"


def exercise(ask, run, monitor, serial):
    """Check 41 system properties, 13 editor routes, and read-only boundaries."""
    html = markup()

    def create(cards, board, names, replies):
        if not replies:
            values = dict(
                event=dict(start="2030-01-16T10:00", end="2030-01-16T11:00", label="E"),
                reminder=dict(at="2030-01-16T09:00", label="R"),
                alarm=dict(at="2030-01-16T08:00", label="A"),
                stopwatch=False,
                contact=dict(name="N", phone="P", organization="O", address="B", birthday="1999-12-30"),
                journal=dict(date="2030-01-16", body="J"), document="D", calculator="7",
            )
            return write(dict(make("Ports", html, CSS, 85),
                              data=[dict(id=k, kind=k, value=v) for k, v in values.items()]))
        require(replies[-1].get("verified") and len(cards) == 1,
                "Port discovery failed " + str(replies[-1].get("error")))

    ask("Build a record editor for the test data", create)
    data = wait(run, monitor, lambda d: len(d["cards"]) == 1 and d["cards"][0][4])
    row, = data["cards"]
    require(row[11] == 1, "Creation was replayed")
    box = row[3]
    # The test document itself leaves the floating system controls clear.
    x, y = box[0], box[1]+3

    def readings(guest):
        frame = wc.frame(guest)
        return tuple(wc.ctx.window_pixels(guest, frame, (x+17, y+4*i, 15, 4))
                     for i in range(len(EDIT)))

    def projections(guest, error=False):
        # Empty fields are meaningful. A new stopwatch has no splits and
        # a one-off schedule has no last recurrence date. Verify every slot
        # against one composite, without reading the guest DOM or private text.
        empty = {"event.until", "reminder.until", "alarm.until",
                 "reminder.completed_through", "stopwatch.laps_ms",
                 "stopwatch.lap_durations_ms", "calculator.result" if error else "calculator.error"}
        end = time.monotonic()+8
        while True:
            frame = wc.frame(guest)
            missing = []
            for i, key in enumerate(READ+DEVICE):
                rect = (x+2+11*(i%3), y+4*len(EDIT)+2*(i//3), 8, 2)
                area = wc.ctx.window_pixels(guest, frame, rect)
                color = "ffe2bd" if key in empty else "d1efd9"
                if area.count(bytes.fromhex(color)) < 250:
                    missing.append(key)
            if not missing:
                return
            if time.monotonic() >= end:
                wc.capture(guest, "service-ports-failed")
                raise RuntimeError("Unexpected output states: " + ", ".join(missing))
            time.sleep(.12)

    def after_frame(guest, check, reason):
        end = time.monotonic()+10
        while True:
            actual = readings(guest)
            if check(actual):
                return actual
            if time.monotonic() >= end:
                wc.capture(guest, "service-ports-failed")
                raise RuntimeError(reason)
            time.sleep(.12)

    # Read only the separate output column. Selection, caret, focus highlight
    # and input value changes cannot satisfy any of these checks on their own.
    def has_ink(r):
        return bytes.fromhex("512782") in r
    before = after_frame(monitor, lambda rows: all(has_ink(r) for i, r in enumerate(rows)
                                                   if EDIT[i] != "contact.email"),
                         "Missing initial record projections")
    require(not has_ink(before[EDIT.index("contact.email")]), "Unexpected email")
    projections(monitor)
    for i, prop in enumerate(EDIT):
        monitor.click(x*8+68, y*8+32*i+16)
        if prop not in TOGGLES:
            monitor.key("9")
        monitor.move(16, 16)
        wait(run, monitor, lambda d: d["cards"][0][11] == i+2, "Wrong revision for "+prop, 12)
        after = after_frame(monitor, lambda rows: has_ink(rows[i]) and rows[i] != before[i],
                            "Unchanged output for "+prop)
        require([j for j in range(len(EDIT)) if before[j] != after[j]] == [i],
                "Wrong field also changed with "+prop)
        before = after
    wc.capture(monitor, "service-ports")
    print("PASS 41 record properties, nine device projections and 13 single-field input routes", flush=True)

    # A temporary invalid expression is a legitimate edit. Its independent
    # error and result bindings must switch and recover without a model call.
    revision = 1+len(EDIT)
    monitor.click(x*8+68, y*8+32*EDIT.index("calculator.expression")+16)
    monitor.move(16, 16)
    for key, error in (("x", True), ("backspace", False)):
        monitor.key(key)
        revision += 1
        wait(run, monitor, lambda d: d["cards"][0][11] == revision, "Calculator edit", 12)
        projections(monitor, error)
    after_frame(monitor, lambda rows: rows == before, "Correction did not restore the expression")
    print("PASS every read-only output slot, including calculator error and recovery", flush=True)

    def reject(cards, board, names, replies):
        card = cards["Ports"]
        # Try to upgrade three read-only outputs to editable inputs. Return
        # one legal styling-only patch after three failed trials.
        attempts = ("event.start", "contact.birthday", "journal.date")
        if replies and len(replies) <= len(attempts):
            last = replies[-1]
            require(last.get("error") == "invalid_html_binding" and last.get("committed") is False
                    and card["revision"] == 1, "Read-only upgrade was not rejected")
        if len(replies) < len(attempts):
            prop = attempts[len(replies)]
            return write(patch(card, html=html+f'<input id="bad" {binding(prop)}>'))
        if len(replies) == len(attempts):
            return write(patch(card, append_css="footer{background:#f0f6ff}"))
        require(replies[-1].get("verified"), "Valid style patch rejected")

    ask("Restyle the record without changing stored values", reject)
    require(wc.state(run)["cards"][0][11] == revision, "Trial changed the record")
    after_frame(monitor, lambda rows: rows == before, "Trial changed a field")
    print("PASS three read-only editor attempts rejected, legal restyle preserved all values", flush=True)

    def rebooted(run, guest, serial, rows):
        require(rows[0][11] == revision and rows[0][3] == box, "Reboot replayed writes")
        after_frame(guest, lambda values: values == before, "Changed field values after reboot")
        projections(guest)
        run("ai status", "cloud=off key=missing")
        print("PASS 13 property readbacks identical after offline reboot, no replay", flush=True)

    return rebooted


if __name__ == "__main__":
    wc.main(exercise)
