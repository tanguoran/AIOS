"""Exercise Canvas and Orbit tool calls in a disposable WA/WB guest with loopback HTTPS."""
import argparse
import json
import os
from pathlib import Path
import re
import tempfile
import time

import context_test as ctx
from cloud_fixture import Fixture, Handler, require
from orbit_test_vm import frame, guest
from smoke import inspect_canvas
import vm


CREATE = "Check Orbit and put a status card beside it."
LAYOUT = "Check which controls Orbit offers and switch it to the daily preset."
COMPACT = "Check which controls Orbit offers and switch it to the compact preset."
EDIT = "Change the status card body to Daily and make it bold."
CLOSE = "Remove the status card."
INVALID = "Is Orbit configured?"
PRIVATE = "Which tools can you use now?"
MIXED = "Remove the two clocks together."
UNKNOWN = "Remove both clocks."
SCOPE = "Rename the Studio card to Home."
HIDDEN = "Which of my cards can you edit now?"
UNCOVER = "Move the Home card out from behind Orbit to the top right."
PINNED = "Change the pinned Work heading to Done."
CLOSE_PAIR = "Close both the Home card behind Orbit and the pinned Done card."
NAVIGATE = "open targetA"
MALFORMED = "Check the canvas size and verify it again."
SHOW_CLOCK = "Show a JST clock."
SHOW_RECIPE = "Show me a Chinese recipe below the clock."
ADD_CLOCK = "Show the JST clock again."
REMOVE_CLOCK = "close the clock"
STOP_RETRY = "Remove this recipe only if you can identify it."
REMOVE_LAST = "Close the remaining clock."
CLOCK, RECIPE = "JST", "开水白菜做法"
STEPS = ("选白菜心", "准备鸡汤", "肉泥吸附杂质", "过滤清汤", "菜心焯水", "淋汤入味", "装盘")
PAIR = {CLOCK: [126, 9, 30, 15], RECIPE: [123, 27, 36, 54]}
BOUNDS = [3, 12, 117, 72]
TITLES = ("Clock", "JST Clock")


def card(oversized=False):
    lines = [f"draft-line {i}" for i in range(20)] if oversized else ["Controls installed."]
    return dict(type="column", children=[dict(type="title", text="Status"),
                                         *(dict(type="text", text=line) for line in lines)])


def transaction(inspection, op):
    return dict(base_rev=inspection["scene_rev"], viewport_rev=inspection["viewport_rev"],
                catalog_rev=inspection["catalog_rev"], ops=[op])


class MCPHandler(Handler):
    """Every step consumes the actual guest's previous result and current tool menu."""

    def respond(self, prompt, tools, request):
        test = self.server.fixture
        messages = request["messages"]
        system = messages[0]["content"]
        marker = "[AIOS context] "
        require(prompt == test.question and "[AIOS decision]" not in system and system.count(marker) == 1,
                "Missing direct tool request or unexpected JSON decision")
        projection = json.loads(system.split(marker)[1].splitlines()[0])
        require(projection["snapshot"] not in test.snapshots, "Stale projection")
        test.snapshots.add(projection["snapshot"])
        body = str(request)
        require(ctx.ORBIT_DRAFT not in body and "private-note" not in body
                and "example.org" not in body and "orbitfixture" not in body
                and (not test.prefab or "tabA." not in body),
                "Leaked address, card body or private WB port")
        if "response_format" in request:
            # Navigation has its own one-purpose planner. A forged replacement
            # must fail before any binding, navigation grant or network action.
            require(prompt == NAVIGATE and test.events == ["orbit_open"] and not tools
                    and not request.get("tools") and request["response_format"] == {"type": "json_object"}
                    and [m["role"] for m in messages] == ["system", "user"] and "targetA" in system
                    and projection["phase"] == "tool", "Unexpected navigation planner scope")
            test.events.append("plan")
            self.headers_for(200, "text/event-stream")
            self.event({"content": json.dumps({"ui": None, "open": "targetA" if test.visit else "targetB"})}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        names = {item["function"]["name"]: item["function"] for item in request.get("tools", [])}
        require(len(names) == len(request.get("tools", [])) and all(
            entry["description"] and entry["parameters"]["type"] == "object" for entry in names.values()),
            "Duplicate or incomplete function schema")
        step = len(tools)
        require(step == len(test.events) and all(t["tool_call_id"] == f"step_{i}" for i, t in enumerate(tools)),
                "Missing, repeated or mismatched tool result")
        replies = [json.loads(t["content"]) for t in tools]
        if prompt == MALFORMED:
            require("broken_inspect" not in body and "truncated_probe" not in body
                    and [m["role"] for m in messages] == ["system", "user"] + ["assistant", "tool"] * step
                    and projection["board"]["revision"] == 0
                    and all(r["status"] == "ok" and r["scene_rev"] == 0 for r in replies),
                    "Damaged arguments entered the transcript or changed the board")
            if step == 1 and not test.injected:
                require("canvas_inspect" in names and "canvas_apply" in names, "Initial read did not complete")
                # The enclosing SSE is complete. Only the nested JSON is broken.
                # Its call ID must never receive a synthetic tool result.
                test.injected = True
                broken = dict(index=0, id="broken_inspect", type="function",
                              function=dict(name="canvas_inspect", arguments='{"draft":{"type":"truncated_probe"'))
                self.headers_for(200, "text/event-stream")
                self.event({"role": "assistant", "tool_calls": [broken]}, "tool_calls")
                self.wfile.write(b"data: [DONE]\n\n")
                return
            if step == 1:
                require(set(names) == {"canvas_inspect"} and "[AIOS arguments]" in system,
                        "Malformed inspection did not get an isolated retry")
            if step == 2:
                require(test.injected and "canvas_apply" in names and "[AIOS arguments]" not in system,
                        "Normal discovery did not resume after inspection")
            call = ("canvas_inspect", {}) if step < 2 else None
        elif prompt == PRIVATE:
            require(projection["coverage"] == "unavailable" and "board" not in projection
                    and not any(name.startswith(("canvas_", "orbit_")) for name in names),
                    "Revocation left a board or app grant")
            call = None
        else:
            board = projection["board"]
            require(board.get("floating_controls_vu") == {"launcher": [68, 91, 6, 6], "prompt": [76, 91, 6, 6]},
                    "Missing resting Dock and prompt geometry")
            require(board["frame_ready"] and board["complete"] and board["area_vu"] == [0, 6, 159, 93],
                    "Missing displayed workspace")
            require(all("protected" not in w and "position_locked" not in w for w in board["windows"]),
                    "Direct MCP advertised a blanket protection flag")
            if getattr(test, "window", None):
                call = test.window(names, replies, board)
            else:
                browser = next((w for w in board["windows"] if w["role"] == "browser"), None)
                require(browser and browser["bounds"] == BOUNDS and browser["state"] == "visible",
                        "Orbit moved during a card or controls operation")
                if not step:
                    require(browser.get("ref") and browser.get("dismissible") and "close" in browser["actions"]
                            and "close_confirmation" not in browser
                            and "canvas_window" in names and "canvas_dismiss" in names,
                            "Orbit lacks frame management or direct close")
                call = self.action(prompt, names, replies, board, browser, test)
        if not step:
            require(projection["phase"] == "initial", "Unexpected first model phase")
        elif call:
            require(projection["phase"] == "tool", "Missing tool phase")
        if call:
            calls = []
            for i, (name, args) in enumerate(call if isinstance(call, list) else [call]):
                require(name in names or (prompt == UNKNOWN and name == "not_registered"),
                        "Undiscoverable function " + name)
                test.events.append(name)
                calls.append(dict(index=i, id=f"step_{step+i}", type="function",
                                  function=dict(name=name, arguments=json.dumps(args, separators=(",", ":")))))
            self.headers_for(200, "text/event-stream")
            self.event({"role": "assistant", "tool_calls": calls}, "tool_calls")
        else:
            if prompt not in (PRIVATE, INVALID, HIDDEN, MALFORMED, STOP_RETRY):
                require(projection["phase"] == "final" and not names, "Write replay opportunity after commit")
            test.events.append("final")
            self.headers_for(200, "text/event-stream")
            self.event({"content": "Checked."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    @staticmethod
    def action(prompt, names, replies, board, browser, test):
        step = len(replies)
        mode = "B" if test.prefab else "A"
        if prompt == NAVIGATE:
            schema = names["orbit_open"]["parameters"]
            require(not step and not schema["properties"] and schema["additionalProperties"] is False
                    and "targetA" in names["orbit_open"]["description"], "Explicit URL was not frozen")
            return "orbit_open", {}
        if prompt == CREATE:
            committed = step == 4
            require(board["revision"] == int(committed) and len(board["windows"]) == 1 + int(committed),
                    "Read, rejected draft or correction had an unexpected side effect")
            if step == 0:
                require({"system_time", "canvas_discover", "canvas_layout", "canvas_inspect", "aios_retrieve",
                         "orbit_status", "orbit_controls"} <= names.keys() and "canvas_apply" not in names,
                        "Expected joint discovery with writes gated by inspection")
                return "orbit_status", {}
            if step == 1:
                status = replies[0]
                require(status["status"] == "ok" and status["mode"] == mode and status["layout"] == "daily"
                        and status["bound"] and status["controls_displayed"]
                        and status["viewport_vu"] == {"width": 116, "height": 66}
                        and "canvas_apply" not in names, "Wrong Orbit status or early write grant")
                return "canvas_inspect", {"draft": card()}
            inspection = replies[1]
            fit = inspection["draft_fit"]
            require(inspection["status"] == "ok" and inspection["scene_rev"] == 0 and fit["fits"]
                    and fit["available_vu"] == [36, 57], f"Wrong draft measurement next to Orbit {fit}")
            if step == 3:
                ctx.ContentHandler.check_feedback(replies[2], 1, "size_limit", fit["available_vu"])
            if step in (2, 3):
                return "canvas_apply", transaction(inspection, dict(kind="create", node=card(oversized=step == 2)))
            tile = next((w for w in board["windows"] if w.get("title") == "Status"), None)
            require(committed and replies[3]["status"] == "committed" and tile and not tile.get("obscured")
                    and tile["bounds"][2:] == fit["measured_vu"], "Missing corrected card in the display")
            test.box = tile["bounds"]
        elif prompt in (COMPACT, LAYOUT):
            variant = "compact" if prompt == COMPACT else "daily"
            if not step:
                return "orbit_controls", {}
            controls = replies[0]
            if step == 1:
                require(controls["status"] == "ok" and controls["mode"] == mode
                        and controls["version"] == "0.3", "Wrong provider contract")
                require("ports" not in controls if test.prefab else "tabA.address" in controls["ports"],
                        "Unexpected binding visibility")
                preset = next((p for p in controls["prefabs"] if p["ref"] == ctx.LIGHT_PREFAB), None)
                require(preset and preset["full_view"] and "daily" in preset["variants"], "Missing daily prefab")
                ctx.check_layout_schema(names["canvas_layout"]["parameters"], test.prefab)
                return "canvas_layout", dict(version=controls["version"], ref=preset["ref"], variant=variant)
            require(step == 2 and replies[1]["status"] == "committed" and replies[1]["navigation"] is False
                    and browser["controls_displayed"] and browser["toolbar"] == variant,
                    "Layout did not reach the display or navigated")
        elif prompt in (EDIT, CLOSE):
            if not step:
                tile = next((w for w in board["windows"] if w.get("title") == "Status"), None)
                require(tile and tile.get("manual") and tile.get("editable") and tile.get("dismissible")
                        and tile["bounds"] == test.box and tile.get("ref", "").startswith("d"),
                        "Moved card lost its current target reference")
                if prompt == EDIT:
                    test.edit_ref = tile["ref"]
                    return "canvas_inspect", {"plan": dict(targets=[tile["ref"]], relation="update")}
                require(tile["ref"] != test.edit_ref, "Reused a previous edit grant for closure")
                return "canvas_dismiss", dict(targets=[tile["ref"]])
            if prompt == EDIT:
                if step == 1:
                    inspection = replies[0]
                    require(inspection["status"] == "ok", "Patch inspection rejected")
                    require("ai_nodes" in inspection and "ai_nodes_scope" in inspection,
                            "No editable nodes in patch inspection")
                    nodes = inspection["ai_nodes"]
                    require(inspection["ai_nodes_scope"] == "editable_only"
                            and len(nodes) == 3 and all("text" not in node for node in nodes),
                            "Missing alias or leaked card text")
                    body = [n for n in nodes if n["type"] == "text" and n.get("style") != "heading"]
                    require(len(body) == 1 and body[0]["text_source"] == "literal", "Missing patch target")
                    op = dict(kind="patch", target=body[0]["id"], set=dict(text="Daily", style="strong"))
                    return "canvas_apply", transaction(inspection, op)
                require(step == 2 and replies[1]["status"] == "committed" and board["revision"] == 3,
                        "Dragged card edit rejected or replayed")
                return
            require(step == 1 and replies[0]["status"] == "committed" and board["dismissal"] == "verified"
                    and board["dismissed_count"] == 1 and len(board["windows"]) == 1,
                    "Wrong dismissal proof after manual positioning")
        elif prompt == INVALID:
            if not step:
                require(names["orbit_status"]["parameters"]["additionalProperties"] is False,
                        "Orbit status accepted extra parameters")
                return "orbit_status", {"open": "targetA"}
            require(replies[0]["status"] == "rejected" and replies[0]["error"] == "invalid_arguments",
                    "Extra parameter was accepted or silently ignored")
            if step == 1:
                return "orbit_status", {}
            require(step == 2 and replies[1] == dict(status="ok", mode=mode, bound=True,
                    controls_displayed=True, layout="daily", viewport_vu=dict(width=116, height=66)),
                    "Incorrect or over-broad Orbit state after layout")
        elif prompt == SCOPE:
            return check_edit_scope(names, replies, board, test)
        elif prompt in (SHOW_CLOCK, SHOW_RECIPE, ADD_CLOCK):
            if not step:
                return "canvas_inspect", {"plan": {"sizing": "exact"}}
            if step == 1:
                clock, recipe = selective_cards()
                create = dict(kind="create", node=recipe if prompt == SHOW_RECIPE else clock)
                return "canvas_apply", transaction(replies[0], create)
            require(step == 2 and replies[1]["status"] == "committed", "Selective test setup failed")
        elif prompt in (REMOVE_CLOCK, STOP_RETRY, ctx.REMOVE_RECIPE, REMOVE_LAST):
            return check_selection(prompt, names, replies, board, test)
        elif prompt in (HIDDEN, UNCOVER, PINNED, CLOSE_PAIR):
            return check_access(prompt, names, replies, board, test)
        elif prompt == ctx.TWO_CLOCKS:
            if not step:
                return "canvas_inspect", {"plan": {"goal": "live_time"}}
            if step == 1:
                def clock(title):
                    node = dict(type="column", children=[dict(type="title", text=title),
                                                        dict(type="text", bindings={"text": "timeA.hms"})])
                    return "canvas_apply", transaction(replies[0], dict(kind="create", node=node))
                return [clock(title) for title in TITLES]
            require(step == 3 and replies[1] == replies[2] and replies[1]["status"] == "committed"
                    and replies[1]["created_roots"] == 2 and replies[1]["scene_rev"] == board["revision"],
                    "Two clock proposals did not share one commit")
        elif prompt in (MIXED, UNKNOWN, ctx.DISMISS_CLOCKS):
            if step < 2:
                clocks = [w for w in board["windows"] if w["role"] == "clock"]
                require(len(clocks) == 2 and {w["title"] for w in clocks} == set(TITLES),
                        "Wrong clock set")
                refs = [w["ref"] for w in clocks]
                schema = names["canvas_dismiss"]["parameters"]["properties"]["targets"]
                require(set(schema["items"]["enum"]) == {*refs, browser["ref"]},
                        "Dismissal schema out of sync with display")
                close = "canvas_dismiss", {"targets": refs}
                if prompt in (MIXED, UNKNOWN):
                    require(not step, "Illegal mixed batch was executed")
                    return [close, ("orbit_status" if prompt == MIXED else "not_registered", {})]
                if not step:
                    test.previous_refs = refs
                    return "aios_retrieve", {"query": "canvas dismiss"}
                require(replies[0]["status"] == "ok" and any(
                    hit["source"] == "canvas.dismiss" for hit in replies[0]["results"]),
                    "Missing authorized dismissal evidence")
                require(set(test.previous_refs) == set(refs), "Retrieval rotated references on the same board")
                return close
            require(step == 2 and replies[1]["status"] == "committed"
                    and board["dismissal"] == "verified" and board["dismissed_count"] == 2,
                    "Mixed batch ran or clock dismissal failed")
        return None


def check_selection(prompt, names, replies, board, test):
    rows = {w["title"]: w for w in board["windows"] if w["role"] != "browser"}
    before = {STOP_RETRY: {RECIPE}, REMOVE_LAST: {CLOCK}}.get(prompt, set(PAIR))
    if replies and replies[-1]["status"] == "committed":
        target = RECIPE if prompt == ctx.REMOVE_RECIPE else CLOCK
        require(prompt != STOP_RETRY and board["dismissal"] == "verified" and board["dismissed_count"] == 1
                and board["revision"] == test.select_rev+1 and set(rows) == before - {target},
                "Wrong selective dismissal")
        return
    if prompt == REMOVE_CLOCK and len(replies) > 1:
        require(test.same_refs, "Inspection rotated refs and the original clock reference was rejected")
        require(False, "Original clock reference was rejected without a board change")
    require(set(rows) == before and all(w["bounds"] == PAIR[k] and w["editable"] and "ref" in w
                                        for k, w in rows.items()), "Missing or altered clock or recipe")
    require(CLOCK not in rows or rows[CLOCK]["role"] == "clock", "JST time binding was not classified as a clock")
    refs = {k: w["ref"] for k, w in rows.items()}
    schema = names["canvas_dismiss"]["parameters"]["properties"]["targets"]
    app = next(w for w in board["windows"] if w["role"] == "browser")
    require(set(schema["items"]["enum"]) == {*refs.values(), app["ref"]}, "Wrong selective dismissal catalog")
    if not replies:
        test.select_rev = board["revision"]
        if prompt == REMOVE_CLOCK:
            test.select_refs = refs
            return "canvas_inspect", {}
        require(set(refs.values()).isdisjoint(test.select_refs.values()), "Window refs leaked across turns")
        if prompt == REMOVE_LAST:
            return "canvas_dismiss", {"targets": [refs[CLOCK]]}
        old_recipe = test.select_refs[RECIPE]
        test.select_refs = refs
        # A valid first target may not be removed if the last one is stale.
        bad = [old_recipe] if prompt == STOP_RETRY else [refs[CLOCK], old_recipe]
        return "canvas_dismiss", {"targets": bad}
    require(board["revision"] == test.select_rev and len(replies) == 1,
            "Read or rejected dismissal changed the board")
    if prompt == REMOVE_CLOCK:
        require(replies[0]["status"] == "ok", "Inspection failed")
        # Reuse the original ref, even if the model also sees a fresh snapshot.
        test.same_refs = refs == test.select_refs
        return "canvas_dismiss", {"targets": [test.select_refs[CLOCK]]}
    receipt = replies[0]
    require(receipt["status"] == "rejected" and receipt["error"] == "invalid_or_stale_target"
            and receipt["feedback"]["issue"] == "unknown_ref" and receipt["feedback"]["committed"] is False
            and set(names) == {"canvas_dismiss"}, "Stale dismissal granted an unsafe retry")
    if prompt == ctx.REMOVE_RECIPE:
        return "canvas_dismiss", {"targets": [refs[RECIPE]]}


def check_access(prompt, names, replies, board, test):
    """The user can explicitly edit a pinned card and dismiss a covered one."""
    rows = {w["title"]: w for w in board["windows"]}
    if replies and replies[-1]["status"] == "committed":
        require(board["revision"] == test.access_rev + 1, "Expected one card transaction")
        if prompt == CLOSE_PAIR:
            require(set(rows) == {"Orbit"} and board["dismissed_count"] == 2
                    and board["dismissal"] == "verified", "Incomplete dismissal of pinned and covered cards")
        elif prompt == UNCOVER:
            require(rows["Home"]["bounds"] == [126, 18, 27, 18] and not rows["Home"].get("obscured")
                    and rows["Work"].get("pinned") and rows["Work"]["bounds"] == test.pinned_box,
                    "Explicit move left the card covered or moved its neighbor")
        else:
            require(set(rows) == {"Orbit", "Home", "Done"} and rows["Done"].get("pinned")
                    and rows["Done"]["bounds"] == test.pinned_box
                    and rows["Home"]["bounds"] == test.covered_box, "Explicit edit changed unrelated state")
        return
    if not replies:
        covered = rows["Home"]
        pinned = rows["Done" if prompt == CLOSE_PAIR else "Work"]
        targets = names["canvas_dismiss"]["parameters"]["properties"]["targets"]["items"]["enum"]
        require(covered.get("manual") and covered.get("obscured") and pinned.get("pinned")
                and all(w.get("editable") and w.get("dismissible") for w in (covered, pinned))
                and set(targets) == {w["ref"] for w in rows.values()} and len(set(targets)) == 3,
                "A covered or pinned card lost its explicit grant")
        test.access_rev = board["revision"]
        if prompt == HIDDEN:
            return
        if prompt == CLOSE_PAIR:
            return "canvas_dismiss", dict(targets=[covered["ref"], pinned["ref"]])
        test.pinned_box, test.covered_box = pinned["bounds"], covered["bounds"]
        target = covered if prompt == UNCOVER else pinned
        return "canvas_inspect", {"plan": dict(targets=[target["ref"]], relation="update")}
    require(prompt in (UNCOVER, PINNED) and len(replies) == 1 and replies[0]["status"] == "ok",
            "Explicit card edit was rejected")
    if prompt == UNCOVER:
        root = root_at(replies[0], test.covered_box)
        require(root.get("geometry_editable"), "Covered card lacked an explicit move grant")
        return "canvas_apply", transaction(replies[0], dict(kind="patch", target=root["id"], set=dict(x=125, y=18)))
    return patch_heading(replies[0], test.pinned_box, "Done")


def check_edit_scope(names, replies, board, test):
    """A rejected patch cannot be used to reset the plan and change its target."""
    step = len(replies)
    rows = {w["title"]: w for w in board["windows"]}
    if not step:
        plan = names["canvas_inspect"]["parameters"]["properties"]["plan"]
        require(set(plan["properties"]["targets"]["items"]["enum"]) ==
                {rows["Studio"]["ref"], rows["Work"]["ref"]}, "Wrong initial target catalog")
        test.edit_rev = board["revision"]
        return "canvas_inspect", {"plan": dict(targets=[rows["Studio"]["ref"]], relation="update")}
    if step == 5:
        require(replies[-1]["status"] == "committed" and board["revision"] == test.edit_rev+1
                and set(rows) == {"Orbit", "Work", "Home"}, "Correction changed the wrong target")
        return
    require(board["revision"] == test.edit_rev and rows["Studio"].get("edit_target")
            and not rows["Work"].get("edit_target"), "Lost original target after rejection")
    if step >= 2:
        require(set(names) == {"canvas_apply", "canvas_inspect", "canvas_discover"}
                and "plan" not in names["canvas_inspect"]["parameters"]["properties"],
                "Unrelated authority returned during correction")
    if step == 2:
        require(replies[-1]["status"] == "rejected" and replies[-1]["error"] == "invalid_or_stale_target",
                "Unselected window accepted a patch")
        return "canvas_inspect", {"plan": {}}
    if step == 3:
        require(replies[-1]["status"] == "rejected" and replies[-1]["error"] == "plan_locked",
                "An empty plan reset the edit scope")
        return "canvas_inspect", {}
    # Both windows have valid aliases. Only the Studio alias may be patched.
    box = rows["Work" if step == 1 else "Studio"]["bounds"]
    return patch_heading(replies[-1], box, "Home")


def root_at(inspection, box):
    root = next((n for n in inspection["ai_nodes"] if not n["parent"] and
                 [n["bounds"][k] for k in ("x", "y", "w", "h")] == box), None)
    require(root, "Missing alias for scope check")
    return root


def patch_heading(inspection, box, text):
    root = root_at(inspection, box)
    title = next((n for n in inspection["ai_nodes"]
                  if n["parent"] == root["id"] and n.get("style") == "heading"), None)
    require(title, "Missing heading alias")
    return "canvas_apply", transaction(inspection, dict(kind="patch", target=title["id"], set=dict(text=text)))


def exercise(console, monitor, fixture, case):
    run = console.command

    def ask(question, *calls, writes=0, dispatches=None):
        fixture.question = question
        fixture.events.clear()
        run("ask " + question, "Checked.", f"AI done. tools={len(calls)}")
        require(fixture.events == [*calls, "final"], "Wrong MCP call sequence")
        status = run("ai status").decode().split()
        count = len(calls) if dispatches is None else dispatches
        requests = count+1+int(question == MALFORMED)
        require({"agent=mcp", f"mcp_calls={count}", f"last_commits={writes}", f"last_requests={requests}"}
                <= set(status), "Wrong MCP, model request or commit counts")

    if case in ("all", "launcher", "visit"):
        def strip(names, replies, board):
            row, = board["windows"]
            if row["role"] == "address_launcher":
                require(row["state"]=="collapsed" and row["bounds"]==[0,6,42,6] and
                        row.get("layout_provider")=="Orbit" and row.get("controls_displayed") is False and
                        {"canvas_layout", "orbit_controls", "orbit_status", "orbit_open"} <= names.keys(),
                        "Launcher did not expose the prepared provider")
            else:
                require(row["role"]=="browser" and row["bounds"]==BOUNDS and row["state"]=="visible",
                        "Successful plan did not expand the browser")
            return MCPHandler.action(fixture.question, names, replies, board, row, fixture)
        fixture.window = strip
        fixture.question = NAVIGATE
        fixture.events.clear()
        if case == "visit":
            # Separate opt-in public HTTPS exercise. Ordinary tests never
            # authorize an external destination or depend on public DNS.
            run("ask open https://example.org/", "AI done. Orbit")
            console.wait(0, b"Orbit submit id=1 op=navigate", timeout=45)
            deadline = time.monotonic() + 20
            observations = set()
            while True:
                state = run("ai orbit status", "actions=1")
                observations.update(re.findall(rb"(?:window|displayed|actions|document)=\w+", state))
                if b"window=visible" in state and b"displayed=1" in state:
                    break
                require(time.monotonic() < deadline, "Open not displayed " + str(observations))
            print("PASS one authorized open from launcher", sorted(observations), flush=True)
            require(fixture.events == ["orbit_open","plan"] and
                    console.serial.path.read_bytes().count(b"Orbit submit") == 1, "Duplicate navigation")
            return
        run("ask " + ctx.ORBIT_OPEN, "AI error: orbit_unapproved_target")
        run("ai orbit status", "window=collapsed", "displayed=0", "actions=0")
        require(fixture.events == ["orbit_open","plan"], "Unexpected launcher navigation sequence")
        ask(COMPACT, "orbit_controls", "canvas_layout", writes=1)
        fixture.window = None
        ask(LAYOUT, "orbit_controls", "canvas_layout", writes=1)
        run("ai orbit status", "layout=daily", "window=visible", "displayed=1", "actions=0")
        print("PASS launcher rejected a forged target, expanded on layout and did not navigate",flush=True)
    initial = inspect_canvas(run)
    require(initial["scene_rev"] == 0 and initial["browser"]["bounds"] == BOUNDS, "Unexpected starting scene")
    if case in ("all", "malformed"):
        fixture.injected = False
        ask(MALFORMED, "canvas_inspect", "canvas_inspect")
        run("ai status", "inspect_correction=1", "last_tools=2", "last_commits=0")
        require(inspect_canvas(run) == initial, "Malformed arguments produced a side effect")
    if case in ("all", "navigation"):
        fixture.question = NAVIGATE
        fixture.events.clear()
        run("ask " + ctx.ORBIT_OPEN, "AI error: orbit_unapproved_target")
        run("ai status", "agent=mcp", "action=orbit_open", "mcp_calls=1", "last_requests=2", "last_commits=0")
        run("ai orbit status", "layout=daily", "bound=1", "actions=0", "document=0", "shown_document=0")
        require(fixture.events == ["orbit_open", "plan"] and inspect_canvas(run) == initial,
                "Rejected navigation changed Orbit or the board")
    if case in ("all", "flow"):
        flow(console, monitor, fixture, ask, initial)
    if case in ("all", "batch"):
        before = inspect_canvas(run)
        ask(ctx.TWO_CLOCKS, "canvas_inspect", "canvas_apply", "canvas_apply", writes=1, dispatches=2)
        both = inspect_canvas(run)
        require(both["scene_rev"] == before["scene_rev"] + 1 and len(ctx.scene_summary(both)[1]) == 2,
                "Partial creation or replayed batch")
        # Even a listed read cannot share a batch with an otherwise valid write.
        for question, extra in ((UNKNOWN, "not_registered"), (MIXED, "orbit_status")):
            fixture.question = question
            fixture.events.clear()
            run("ask " + question, "AI error: unexpected_tools")
            run("ai status", "last_commits=0", "mcp_calls=0")
            require(fixture.events == ["canvas_dismiss", extra] and inspect_canvas(run) == both,
                    "An invalid batch allowed partial dismissal")
        ask(ctx.DISMISS_CLOCKS, "aios_retrieve", "canvas_dismiss", writes=1)
        closed = inspect_canvas(run)
        require(closed["scene_rev"] == both["scene_rev"] + 1 and not closed["ai_nodes"]
                and closed["browser"] == initial["browser"], "Partial or repeated batch dismissal")
    if case in ("all", "selective"):
        selective(console, monitor, fixture, ask)
    if case in ("all", "guard"):
        cards = [dict(type="window", x=125, y=y, w=27, h=18, children=[
                     dict(type="title", x=2, y=2, w=23, h=5, text=title),
                     dict(type="text", x=2, y=9, w=23, h=5, text="private-note")])
                 for title, y in (("Studio", 21), ("Work", 51))]
        ctx.install_windows(console, monitor, cards, [], base=inspect_canvas(run)["scene_rev"])
        ask(SCOPE, "canvas_inspect", "canvas_apply", "canvas_inspect", "canvas_inspect", "canvas_apply", writes=1)
        run("ai status", "first_apply=rejected", "blocked_applies=1")
        def cover_with_browser(y):
            # A dragged card is now raised. Bring Orbit forward explicitly
            # and check the actual pixels before asking about occlusion.
            ctx.drag_window(console, monitor, 125, y, -75, 15)
            monitor.move(16, 16)
            time.sleep(.45)
            heading = (52, y+17, 22, 5)
            foreground = ctx.window_pixels(monitor, frame(monitor), heading)
            monitor.click(260, 116)
            monitor.move(16, 16)
            deadline = time.monotonic()+8
            while ctx.window_pixels(monitor, frame(monitor), heading) == foreground:
                require(time.monotonic() < deadline, "Orbit did not cover a raised native window")
                time.sleep(.12)
        cover_with_browser(21)
        work = re.search(rb" (\d+)@126,51\b", run("ai layout list", "Local root IDs:"))
        require(work, "Missing Work view")
        run("ai layout pin " + work[1].decode(), "View pinned.")
        hidden = inspect_canvas(run)
        ask(HIDDEN)
        require(inspect_canvas(run) == hidden, "Read-only check modified the display")
        revealed = (127, 20, 21, 5)
        empty = ctx.window_pixels(monitor, frame(monitor), revealed)
        ask(UNCOVER, "canvas_inspect", "canvas_apply", writes=1)
        require(ctx.window_pixels(monitor, frame(monitor), revealed) != empty, "Moved title did not repaint")
        cover_with_browser(18)
        heading = (127, 53, 21, 5)
        before = ctx.window_pixels(monitor, frame(monitor), heading)
        ask(PINNED, "canvas_inspect", "canvas_apply", writes=1)
        require(ctx.window_pixels(monitor, frame(monitor), heading) != before, "Pinned title did not repaint")
        ask(CLOSE_PAIR, "canvas_dismiss", writes=1)
        empty = inspect_canvas(run)
        require(not empty["ai_nodes"] and not empty["occupied"] and empty["browser"] == initial["browser"],
                "Dismissal left a covered or pinned card, or changed Orbit")
    if case in ("all", "windows"):
        from window_access import exercise_windows
        ask(SHOW_RECIPE, "canvas_inspect", "canvas_apply", writes=1)
        exercise_windows(console, monitor, fixture, ask, RECIPE, PAIR[RECIPE], case == "windows")
    run("ai context revoke", "Context revoked")
    ask(PRIVATE)
    run("ai orbit status", "actions=0", "document=0", "shown_document=0")


def selective_cards():
    clock = dict(type="window", x=125, y=9, w=30, h=15, children=[
        dict(type="title", x=2, y=2, w=26, h=5, text=CLOCK),
        dict(type="text", x=2, y=8, w=26, h=5, bindings={"text": "timeA.hms"})])
    recipe = dict(type="window", x=122, y=27, w=36, h=54, children=[
        dict(type="title", x=2, y=2, w=32, h=5, text=RECIPE),
        *(dict(type="text", x=2, y=8+i*6, w=32, h=5, text=label)
          for i, label in enumerate(STEPS))])
    return clock, recipe


def selective(console, monitor, fixture, ask):
    run = console.command
    initial = inspect_canvas(run)
    def samples():
        rgb = frame(monitor)
        # The clock digits tick continuously. Compare its heading and the recipe body.
        return (ctx.window_pixels(monitor, rgb, (127, 11, 26, 5)),
                ctx.window_pixels(monitor, rgb, (124, 29, 32, 48)))

    blank = samples()
    ask(SHOW_CLOCK, "canvas_inspect", "canvas_apply", writes=1)
    ask(SHOW_RECIPE, "canvas_inspect", "canvas_apply", writes=1)
    both = samples()
    require(all(a != b for a, b in zip(blank, both)), "Missing clock or recipe pixels")
    ask(REMOVE_CLOCK, "canvas_inspect", "canvas_dismiss", writes=1)
    scene = inspect_canvas(run)
    require(fixture.same_refs and scene["browser"] == initial["browser"]
            and ctx.scene_summary(scene)[1] == {tuple(PAIR[RECIPE])} and samples() == (blank[0], both[1]),
            "Clock close rotated references or damaged the recipe or Orbit")
    ask(STOP_RETRY, "canvas_dismiss")
    require(inspect_canvas(run) == scene and samples() == (blank[0], both[1]),
            "A declined retry changed the remaining recipe")
    ask(ADD_CLOCK, "canvas_inspect", "canvas_apply", writes=1)
    ask(ctx.REMOVE_RECIPE, "canvas_dismiss", "canvas_dismiss", writes=1)
    scene = inspect_canvas(run)
    require(scene["browser"] == initial["browser"] and ctx.scene_summary(scene)[1] == {tuple(PAIR[CLOCK])}
            and samples() == (both[0], blank[1]), "Dismissal correction removed the wrong window")
    ask(REMOVE_LAST, "canvas_dismiss", writes=1)
    require(samples() == blank and not ctx.scene_summary(inspect_canvas(run))[1], "Clock remained visible")


def flow(console, monitor, fixture, ask, initial):
    run = console.command
    blank = frame(monitor)
    ask(CREATE, "orbit_status", "canvas_inspect", "canvas_apply", "canvas_apply", writes=1)
    run("ai status", "first_apply=rejected", "blocked_applies=1", "feedback_rounds=1")
    scene = inspect_canvas(run)
    counts, boxes = ctx.scene_summary(scene)
    require(scene["scene_rev"] == 1 and counts == {"column": 1, "text": 2} and boxes == {tuple(fixture.box)}
            and ctx.window_pixels(monitor, frame(monitor), fixture.box) != ctx.window_pixels(monitor, blank, fixture.box),
            "Expected one visible card after correction")
    ask(COMPACT, "orbit_controls", "canvas_layout", writes=1)
    ask(LAYOUT, "orbit_controls", "canvas_layout", writes=1)
    run("ai orbit status", "layout=daily", "bound=1", "displayed=1", "actions=0")
    require(ctx.scene_summary(inspect_canvas(run)) == (counts, boxes), "Layout changed the native card")
    x, y, _, _ = fixture.box
    ctx.drag_window(console, monitor, x, y, 125-x, (30 if y < 18 else 12)-y)
    monitor.click(45*8, 40*8)
    monitor.move(16, 16)
    moved = inspect_canvas(run)
    # The serial inspector reports manually placed roots in occupied. Only
    # a fresh, scoped model inspection may issue aliases for content patches.
    require(moved["scene_rev"] == 2 and len(moved["occupied"]) == 1, "Missing manual card")
    fixture.box = [moved["occupied"][0]["bounds"][k] for k in ("x", "y", "w", "h")]
    require(fixture.box[1] != y, "Card did not move")
    before = ctx.window_pixels(monitor, frame(monitor), fixture.box)
    ask(EDIT, "canvas_inspect", "canvas_apply", writes=1)
    edited = inspect_canvas(run)
    require(edited["scene_rev"] == 3 and edited["occupied"] == moved["occupied"] and not edited["ai_nodes"]
            and ctx.window_pixels(monitor, frame(monitor), fixture.box) != before,
            "Patch did not repaint the moved card in place")
    region = (28, 19, 8, 3)  # First letters only, excluding borders, icon and caret.
    hint = ctx.window_pixels(monitor, frame(monitor), region)
    monitor.click(240, 165)
    for key in ctx.ORBIT_DRAFT:
        monitor.key(key)
    monitor.move(16, 16)
    # QMP queues keystrokes. Give the guest a turn to handle input and
    # paint the field before sampling the prefix.
    run("ai orbit status", "window=visible", "actions=0", "document=0")
    draft = ctx.window_pixels(monitor, frame(monitor), region)
    require(draft != hint, "No synthetic draft in the real Orbit field")
    ask(CLOSE, "canvas_dismiss", writes=1)
    after = inspect_canvas(run)
    require(after["scene_rev"] == 4 and not after["ai_nodes"] and not after["occupied"]
            and after["browser"] == initial["browser"],
            "Dismissal failed or changed Orbit")
    ask(INVALID, "orbit_status", "orbit_status")
    run("ai orbit status", "layout=daily", "actions=0", "document=0", "shown_document=0")
    require(ctx.window_pixels(monitor, frame(monitor), region) == draft, "Address draft lost")


def check(arch, mode, case):
    if case == "answers" or (case == "all" and mode == "WA"):
        from answer_test import check_answers
        check_answers(arch, mode)
        if case == "answers":
            return
    with tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = MCPHandler
        fixture.prefab = mode == "WB"
        fixture.visit = case == "visit"
        fixture.snapshots = set()
        cloud = ctx.checks.cloud
        image = vm.verify(arch, orbit=True)
        cloud.canvas.ROOTFS = image / "rootfs.cpio.gz"
        initrd = cloud.test_initrd(Path(tmp), fixture.ca)
        with guest(arch, mode, expand=case not in ("all","launcher","visit","capacity"),
                   initrd=initrd, logs=tmp, accelerate=True) as (_, monitor, serial):
            console = ctx.Console(serial, fixture)
            console.wait(0, b"AIOS: eth0 ready ip=", cloud.PROMPT, timeout=40)
            run = console.command
            run(f"ai endpoint https://10.0.2.2:{fixture.port}", "Endpoint changed.")
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", cloud.PROMPT)
            run("ai on", "Cloud on:")
            run("ai context default", "Default context policy restored.")
            monitor.move(16, 16)
            if case == "dialogue" or (case == "all" and mode == "WA"):
                from dialogue_test import exercise_dialogue
                exercise_dialogue(console, monitor, fixture)
            if case == "capacity":
                from dialogue_test import exercise_capacity
                exercise_capacity(console, monitor, fixture)
            elif case != "dialogue":
                exercise(console, monitor, fixture, case)
            run("ai off", "Key and history cleared.")
            run("ai status", "cloud=off key=missing")
            require(not fixture.errors, "Unexpected HTTPS request")
    print("PASS", arch, mode, case, "MCP, Canvas and Orbit", image.name[:12])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    parser.add_argument("--mode", choices=("WA", "WB", "all"), default="all")
    parser.add_argument("--case", choices=("answers", "dialogue", "capacity", "malformed", "navigation", "flow", "batch", "selective",
                                            "guard", "windows", "launcher", "visit", "all"), default="all",
                        help="visit navigates to example.org. capacity sends up to 16 MiB per loopback POST. all excludes both.")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for arch in vm.ARCHES if args.arch == "all" else (args.arch,):
        for mode in ("WA", "WB") if args.mode == "all" else (args.mode,):
            check(arch, mode, args.case)
