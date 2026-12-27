"""System-local tools via the guest agent, with no WebView or real credentials."""
import argparse
import os
import re
import time

import vm
import web_cards_test as wc
from cloud_fixture import require

TOOLS = {"system_device", "system_clock", "system_calculate", "system_agenda",
         "system_object_apply", "system_objects_list", "system_settings_read", "system_settings_show"}


def exercise(ask, run, monitor, serial):
    def lookup(cards, board, names, replies):
        if not replies:
            require(TOOLS <= names, "Incomplete service catalog")
            return [("system_device", {}),
                    ("system_clock", dict(zone="America/New_York", at="2026-11-01T01:30", fold="later",
                                          zones=["Asia/Tokyo", "Asia/Shanghai"])),
                    ("system_calculate", dict(expression="5/2", **{"from": "km", "to": "m"}))]
        info, clock, distance = replies
        require(info["os"] == "AIOS" and info["architecture"] in vm.ARCHES and info["cpus"] >= 1
                and info["ram_bytes"] > 0 and "hostname" not in info, "Wrong guest info")
        require(0<=info["cpu_percent"]<=100 and info["sample_ms"]>=1000,"Missing measured CPU load")
        require(clock["utc"] == "2026-11-01T06:30:00Z" and
                clock["zones"]["Asia/Tokyo"]["local"] == "2026-11-01T15:30:00", "Zone conversion")
        require(distance["result"] == 2500 and distance["unit"] == "m", "Unit conversion")
    ask("Check my guest, convert New York time and calculate the distance", lookup)

    def errors(cards, board, names, replies):
        if not replies:
            return [("system_clock", dict(zone="America/New_York", at="2026-03-08T02:15")),
                    ("system_calculate", dict(expression="1/0")),
                    ("system_device", dict(path="/proc")),
                    ("system_agenda", dict(op="create", title="not an allowed read"))]
        require([r.get("error") for r in replies] ==
                ["nonexistent_time", "division_by_zero", "invalid_arguments", "unavailable"],
                "Invalid reads were accepted")
    ask("Test the offline read boundary", errors)

    def create(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="create", title="Local test", data=[
                dict(id="meeting", kind="event", value=dict(start="2030-01-16T09:30", end="2030-01-16T10:30",
                     zone="Asia/Tokyo", label="local-only event", lead_minutes=10)),
                dict(id="task", kind="reminder", value=dict(at="2030-01-16T09:00", label="local-only task")),
                dict(id="alarm", kind="alarm", value=dict(at="2030-01-16T07:00", repeat="weekdays")),
                dict(id="person", kind="contact", value=dict(name="local-only name", phone="0123456789")),
                dict(id="day", kind="journal", value=dict(date="2030-01-16", body="local-only journal")),
                dict(id="doc", kind="document", value="local-only document"),
                dict(id="lap", kind="stopwatch", value=True),
                dict(id="total", kind="calculator", value="231967+77")])
        require(replies[-1]["verified"] and not replies[-1]["view_open"], "Creation required a view")
    ask("Save a scheduled task and a collection of personal records without a UI", create)
    keys = re.findall(rb"\b[0-9a-f]{24}\b", run("objects list"))
    require(len(keys) == 1, "Wrong owner or duplicate records")
    key = keys[0].decode()
    run("objects info "+key, "rev=1", "events=1 reminders=1 alarms=1 contacts=1 journals=1",
        "documents=1 stopwatches=1 calculators=1")

    def verify_privacy(rows):
        require(all(token not in str(rows) for token in ("local-only", key, "0123456789", "231967")),
                "Unexpected private projection")

    def ambiguous(cards, board, names, replies):
        if not replies:
            return "system_agenda", dict(date="recent", mode="busy")
        require(replies[0].get("error")=="no_recent_day" and "items" not in replies[0],
                "A multi-schedule request silently selected one date")
    ask("What if that day refers to several records", ambiguous)

    def busy(cards, board, names, replies):
        if not replies:
            return "system_agenda", dict(date="2030-01-15", mode="busy", zone="America/New_York")
        require(replies[0]["items"] == [dict(start="2030-01-15T19:30:00", end="2030-01-15T20:30:00",
                                             start_utc="2030-01-16T00:30:00Z", end_utc="2030-01-16T01:30:00Z")]
                and "object_ref" not in str(replies) and "Local test" not in str(replies),
                "Busy intervals disclose private details, include alarms or use the wrong zone")
    ask("Check only my availability in New York", busy)

    def overview(cards, board, names, replies):
        if not replies:
            return [("system_agenda", dict(date="2030-01-16", mode="month", zone=zone))
                    for zone in ("Asia/Tokyo","America/New_York")]
        verify_privacy(replies)
        for result,day in zip(replies,(16,15),strict=True):
            require(result["date"]=="2030-01-01" and result["weekday"]==2 and len(result["days"])==31 and
                    result["days"][day-1]==dict(day=day,events=1,pending=1,alarms=1) and
                    not any(token in str(result) for token in ("object_ref","Local test","items","title")),
                    "Wrong monthly counts, reference or private projection")
    ask("Compare a monthly summary in Tokyo and New York", overview)
    ask("What if that day refers to a whole month", ambiguous)

    def agenda(cards, board, names, replies):
        if not replies:
            return "system_agenda", dict(date="2030-01-15", days=1, zone="America/New_York")
        if len(replies) == 1:
            verify_privacy(replies)
            alarm, task, event = replies[0]["items"]
            require(alarm["kind"] == "alarm" and task["kind"] == "reminder" and event["kind"] == "event"
                    and task["start"] == "2030-01-15T19:00:00" and task["object_ref"] == event["object_ref"],
                    "Agenda and stored records have different identities")
            return "system_object_apply", dict(action="reminder.set", value=True, kind="reminder", field=task["field"],
                                               object_ref=task["object_ref"])
        require(replies[-1]["committed"], "Completion failed")
    ask("Mark the planned task complete using the calendar", agenda)

    refs = set()
    def edit(cards, board, names, replies, email):
        refs.add(email)
        if not replies:
            return "system_objects_list", dict(kind="contact", query="LOCAL TES")
        if len(replies) == 1:
            verify_privacy(replies)
            row, = replies[0]["items"]
            values = row["state"]
            require(row.get("last_changed_by_agent") and values["reminders"]["task"]["done"] and values["contacts"] == ["person"]
                    and values["documents"] == ["doc"] and values["journals"]["day"] == {"date":"2030-01-16"}
                    and values["stopwatches"]["lap"]["running"], "Headless state mismatch")
            return "system_object_apply", dict(action="contact.update", field="person",
                    value=dict(email=email), object_ref=row["object_ref"])
        require(replies[-1]["committed"], "Patch rejected")
    ask("Update this local test contact's email to sample+new@example.test.", edit, email="sample+new@example.test")
    run("objects info "+key, "rev=3")
    def stale(cards, board, names, replies):
        if not replies:
            return "system_objects_list",dict(kind="contact")
        if len(replies)==1:
            return "system_object_apply", dict(action="contact.update",field="person",
                    value=dict(email=next(iter(refs))),object_ref=replies[0]["items"][0]["object_ref"])
        require(replies[-1].get("error")=="invalid_email_ref" and not names, "Reused an expired input")
    ask("Check that an old email reference has expired", stale)
    run("objects info "+key, "rev=3")

    def filter_titles(cards, board, names, replies):
        if not replies:
            return [("system_objects_list", dict(query="example.test")),
                    ("system_objects_list", dict(query="%")),
                    ("system_objects_list", dict(query="test", op="search"))]
        require(not replies[0]["items"] and not replies[1]["items"] and replies[2].get("error")=="invalid_filter",
                "Private search or wildcard search available to model")
    ask("Find records matching my test title", filter_titles)

    def overdue(cards, board, names, replies):
        record = ("system_object_apply", dict(action="create", title="Missed", kind="reminder",
                                               field="old", value=dict(at="2001-01-01T01:02")))
        if not replies:
            return [("system_clock",{}), record]
        if len(replies)==2:
            require(names=={"system_object_apply"} and all(r.get("error")=="mixed_read_write" and
                    r.get("committed") is False for r in replies), "Mixed operation ran a prefix")
            return record
        require(replies[-1]["committed"], "Past-due test failed")
    ask("Save an already due reminder", overdue)
    run("ai status","last_commits=1","feedback_rounds=1","mcp_calls=1")
    run("objects due", "page=1 quiet=1 more=0")

    def dismiss(cards, board, names, replies):
        if not replies:
            return "system_agenda", dict(mode="due")
        if len(replies) == 1:
            row, = replies[0]["items"]
            require(row["quiet"] and row["field"] == "old" and "key" not in row, "Bad quiet due entry")
            return "system_object_apply", dict(action="notice.dismiss", field=row["field"],
                    object_ref=row["object_ref"], value=row["fire_ms"])
        require(replies[-1]["committed"], "Dismissal failed")
    ask("Dismiss the old due notice only", dismiss)
    run("objects due", "page=0 quiet=0 more=0")
    require(len(re.findall(rb"\b[0-9a-f]{24}\b",run("objects list"))) == 2,
            "Dismissing a notice deleted a record")

    def fix_date(change_unrelated):
        def plan(cards, board, names, replies):
            if len(replies)<2:
                if replies:
                    error = replies[0]
                    require(error.get("error")=="invalid_start" and error.get("field_index")==1 and
                            error["feedback"]["committed"] is False and names=={"system_object_apply"},
                            "Missing field-level feedback "+str(error))
                start = "2030-05-10T09:00" if replies else "2030/05/10T09:00"
                return "system_object_apply", dict(action="create", title="Calendar test", data=[
                    dict(kind="memo", id="m", value="changed" if replies and change_unrelated else "unchanged"),
                    dict(kind="event", id="e", value=dict(start=start, end="2030-05-10T09:45"))])
            if change_unrelated:
                require(replies[-1].get("error")=="scope_changed" and not names, "Out-of-scope change permitted")
            else:
                require(replies[-1].get("committed") and not names, "Corrected batch failed")
        return plan
    ask("Check that a date correction cannot edit another field", fix_date(True))
    run("ai status","last_commits=0")
    ask("Make the two test entries and correct a formatting error", fix_date(False))
    run("ai status","last_commits=1","feedback_rounds=1")

    def gap(cards, board, names, replies):
        if not replies:
            return "system_object_apply", dict(action="create", title="Gap", kind="alarm",
                    field="a", value=dict(at="2026-03-08T02:30", zone="America/New_York"))
        require(not names and replies[-1].get("error")=="nonexistent_time" and
                "Ask" in replies[-1].get("next",""), "DST gap silently reassigned")
    ask("Check a missing spring daylight time", gap)
    def change(cards,board,names,replies):
        if not replies:
            return "system_objects_list", dict(query="Calendar test")
        if len(replies)<3:
            args=dict(action="event.update",field="e",object_ref=replies[0]["items"][0]["object_ref"],
                      value=dict(start="2030-05-10T10:00", end="2030-05-10T10:45"))
            if len(replies)==1:
                args.update(title="Calendar test")
            else:
                require(replies[-1].get("error")=="unexpected_edit_fields" and names=={"system_object_apply"},
                        "Missing edit correction")
            return "system_object_apply",args
        require(replies[-1].get("committed") and not names,"Correction not committed")
    ask("Move the May event to ten",change)
    def recent_day(cards,board,names,replies):
        if not replies:
            return [("system_agenda",dict(date="recent",mode="busy")),
                    ("system_agenda",dict(date="recent",mode="busy",zone="America/New_York"))]
        verify_privacy(replies)
        require([r["date"] for r in replies]==["2030-05-10","2030-05-09"] and
                replies[0]["items"][0]["start"]=="2030-05-10T10:00:00" and
                replies[1]["items"][0]["start"]=="2030-05-09T21:00:00" and
                not any(p in str(replies) for p in ("Calendar test","object_ref","unchanged")),
                "Temporal reference leaked a record or selected the wrong day")
    ask("What free time is there that day in Tokyo and New York",recent_day)
    def confirm(cards,board,names,replies):
        if not replies:
            return "system_agenda",dict(date="2030-05-10")
        # The earlier weekday alarm also occurs on Friday 10 May.
        items=replies[0]["items"]
        require([r["kind"] for r in items]==["alarm","event"] and
                items[0]["start"]=="2030-05-10T07:00:00" and items[1]["field"]=="e" and
                items[1]["start"]=="2030-05-10T10:00:00" and items[1]["end"]=="2030-05-10T10:45:00",
                "Rescheduling changed either the meeting or an unrelated recurring alarm")
    ask("Check the new event time",confirm)
    run("ai forget","History cleared.")
    ask("After forgetting, do not guess the day",ambiguous)
    require(len(re.findall(rb"\b[0-9a-f]{24}\b",run("objects list"))) == 3,
            "Refused or repaired proposals duplicated records")
    require(b"local-only" not in serial.path.read_bytes(), "Private fields in logs")

    # This image has no WPE volume. The Settings provider and hit map must
    # work here too, without offering calculator *WebView* bindings.
    position = []
    def prefs(cards, board, names, replies):
        if not replies:
            return "aios_retrieve", {"query": "settings WiFi dark mode calculator keypad"}
        if len(replies)==1:
            sources = {row["source"] for row in replies[0]["results"]}
            require("system.settings" in sources and "widget.keypad" not in sources,
                    "Retrieval offered the wrong settings or keypad capabilities")
            return "system_settings_show", {"items": ["dark_mode"]}
        row, = board["windows"]
        result = replies[-1]
        require(result["verified"] and not result["settings_changed"] and
                result["values"]=={"dark_mode":False} and row["role"]=="system_settings"
                and row["bounds"]==result["bounds"], "Wrong base settings projection")
        position.extend(row["bounds"])
    ask("Give me a dark mode switch", prefs)
    x, y, w, _ = position
    monitor.click((x+w)*8-55, y*8+36)
    monitor.move(16,16)
    time.sleep(.6)
    def confirm_theme(cards, board, names, replies):
        if not replies:
            return "system_settings_read", {"items":["dark_mode"]}
        require(replies[0]["values"]=={"dark_mode":True}, "Base switch did not commit")
    ask("Which appearance is active", confirm_theme)
    monitor.key("esc")
    time.sleep(.6)
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    monitor.key("f6")
    time.sleep(.8)
    monitor.key("spc")
    monitor.move(16,16)
    until = time.monotonic()+8
    pixel = (9*monitor.width+300)*3
    while wc.frame(monitor)[pixel:pixel+3].hex() != "fafcff":
        require(time.monotonic()<until, "Offline F6 did not restore light appearance")
        time.sleep(.2)
    print("PASS base settings discovery, trusted control and offline keyboard", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        wc.check(arch, None, scenario=exercise)
