"""Verify the system.personal MCP tools over mock HTTPS in a base guest with no WebKit."""
import argparse
import os
import re

import vm
import web_cards_test as wc
from cloud_fixture import require


def exercise(ask, run, monitor, serial):
    def create(cards, board, names, replies):
        if not replies:
            require({"system_objects_list","system_object_apply"} <= names, "Missing personal service")
            return "system_object_apply", dict(action="create", title="Trip", data=[
                dict(id="packing", kind="memo", value="Local-only test memo"),
                dict(id="z", kind="check", value="Label for local use", checked=True),
                dict(id="a", kind="check", value="Ticket"),
                dict(id="clock", kind="timer", value=900)])
        require(replies[-1].get("committed") and not replies[-1]["view_open"] and
                not replies[-1]["projection_sent"], "Record required a renderer")
    ask("Save my trip checklist, packing note and a fifteen minute countdown in the background", create)

    def modify(action, **args):
        def plan(cards, board, names, replies):
            if not replies:
                return "system_objects_list", dict(kind="memo")
            if len(replies)==1:
                row, = replies[0]["items"]
                state = row["state"]
                require(not row["view"] and not row["open"] and row["title"]=="Trip" and
                        state["memos"]==["packing"] and state["checks"]=={"a":False,"z":True} and
                        state["check_order"]==["z","a"] and
                        "Local-only test memo" not in str(row) and "Label for local use" not in str(row),
                        "Wrong headless object or unintended text projection")
                if action=="timer.pause":
                    require(state["counters"]=={"people":2} and state["timers"]["clock"]["state"]=="running",
                            "Adding a field changed saved data")
                return "system_object_apply", dict(action=action,object_ref=row["object_ref"],**args)
            require(replies[-1].get("verified") and not replies[-1]["projection_sent"],
                    "Core did not verify a background edit")
        return plan

    ask("Add a field to count two people for this trip",
        modify("add",kind="counter",field="people",value=2))
    ask("Pause the trip timer", modify("timer.pause",field="clock"))
    ask("Append a reminder to the packing note",
        modify("memo.append",field="packing",value="new detail"))
    keys = re.findall(rb"\b[0-9a-f]{24}\b",run("objects list"))
    require(len(keys)==1,"Duplicated data")
    run("objects info "+keys[0].decode()+" clock",
        "Objects rev=4 memos=1 checks=2 timers=1 counters=1 state=paused")
    require(b"Local-only test memo" not in serial.path.read_bytes() and
            b"Label for local use" not in serial.path.read_bytes(), "Personal content in diagnostics")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        wc.check(arch, None, scenario=exercise)
