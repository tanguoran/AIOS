"""Check actual WA HTTPS requests against a disposable loopback provider."""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import threading
import time

import vm
from orbit_test_vm import frame, guest
from smoke import inspect_canvas
from cloud_fixture import Fixture, require

spec = importlib.util.spec_from_file_location("context_guest", "tools/test-context-guest.py")
checks = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checks)
QUESTION = "Describe the placement of Memo."
INVENTORY = "what is on whiteboard"
DISMISS = "remove memo"
DENY = "do not remove memo"
DISMISS_CLOCKS = "remove all clocks"
KEEP_CLOCKS = "do not remove all clocks"
RECIPE = "麻婆豆腐做法"
DISMISS_STEPS = ("deny", "inventory", "forged", "rejected", "reverse", "closed", "empty",
                 "parallel", "parallel-final")
PARALLEL_IDS = ("close_clock_one", "close_clock_two")
TWO_CLOCKS = "show me two clocks"
CREATE_IDS = ("create_clock_one", "create_clock_two")
CREATE_STEPS = ("inspect-pair", "create-pair", "pair-final")
ORBIT = "Where is Orbit?"
PLAN = "open Orbit"
TOOLBAR = "change the layout"
CLOCK = "show me a clock"
CLOCK_REPLY = "Clock ready."
CLOCK_STEPS = {
    "missing_done": ["inspect", "placeholder", "repair", "drop-done"],
    "args_json": ["inspect", "bad-args", "json-repair", "answer"],
}
TOOLBAR_REPLIES = {
    "clarify": "Which layout would you like to change?",
    "bottom": "I moved the toolbar to the bottom.",
    "left": "I moved the toolbar to the left.",
    "reject": "The layout request was rejected. Nothing changed.",
}


class BoardHandler(checks.ContextHandler):
    def parallel(self, name, ids, arguments):
        calls = [dict(index=i, id=call_id, type="function",
                      function=dict(name=name, arguments=json.dumps(arguments[i])))
                 for i, call_id in enumerate(ids)]
        self.event({"role": "assistant", "tool_calls": calls}, "tool_calls")

    def create_clocks(self, tools, request, ctx):
        test = self.server.fixture
        step = len(test.events) - len(DISMISS_STEPS)
        require(0 <= step < 3 and ctx["phase"] == ("initial", "tool", "final")[step]
                and ctx["coverage"] == "board" and "layout" not in ctx and "task" not in ctx,
                "Unexpected parallel creation phase or scope")
        board = ctx["board"]
        final = step == 2
        titles = ("Clock", "JST Clock")
        rows = {w.get("title"): w for w in board["windows"]}
        require(board["revision"] == test.create_revision + int(final) and
                len(rows) == len(board["windows"]) and set(rows) == {"Orbit", RECIPE, *(titles if final else ())}
                and rows["Orbit"]["bounds"] == test.orbit_bounds and rows["Orbit"]["protected"]
                and rows[RECIPE]["bounds"] == [125, 9, 27, 24] and rows[RECIPE]["role"] == "content"
                and "dismiss_targets" not in board and "dismissal" not in board,
                "Wrong creation frame, stale dismissal or changed recipe and Orbit")
        names = {t["function"]["name"] for t in request.get("tools", [])}
        require("canvas_dismiss" not in names and "orbit_layout" not in names and
                len(tools) == (0, 1, 3)[step], "Unexpected tools for parallel creation")
        if step:
            inspect = json.loads(tools[0]["content"])
            require(tools[0]["tool_call_id"] == "call_canvas_inspect" and inspect["status"] == "ok"
                    and inspect["scene_rev"] == test.create_revision, "Missing original inspection")
        if final:
            require(not names and {r["tool_call_id"] for r in tools[1:]} == set(CREATE_IDS),
                    "Missing parallel creation receipt or unexpected retry")
            for tool in tools[1:]:
                receipt = json.loads(tool["content"])
                require(receipt["status"] == "committed" and receipt["created_roots"] == 2 and
                        receipt["scene_rev"] == board["revision"], "Inconsistent creation receipts")
            require(all(rows[t]["role"] == "clock" and not rows[t].get("obscured") for t in titles),
                    "Missing or obscured clocks after parallel creation")
            test.created_boxes = {tuple(rows[t]["bounds"]) for t in titles}
        else:
            require(("canvas_apply" if step else "canvas_inspect") in names, "Missing creation opportunity")
        test.events.append(CREATE_STEPS[step])
        self.headers_for(200, "text/event-stream")
        if not step:
            self.call("canvas_inspect", {})
            self.event({}, "tool_calls")
        elif not final:
            def create(title):
                node = dict(type="column", children=[dict(type="title", text=title),
                            dict(type="text", bindings={"text": "timeA.hms"})])
                return dict(base_rev=inspect["scene_rev"], viewport_rev=inspect["viewport_rev"],
                            catalog_rev=inspect["catalog_rev"], ops=[dict(kind="create", node=node)])
            self.parallel("canvas_apply", CREATE_IDS, [create(t) for t in titles])
        else:
            self.event({"content": "Two clocks ready."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    def dismiss_clocks(self, prompt, tools, request, ctx):
        test = self.server.fixture
        board = ctx["board"]
        require(len(test.events) < len(DISMISS_STEPS), "Unexpected additional dismissal request")
        step = DISMISS_STEPS[len(test.events)]
        expected = {"deny": KEEP_CLOCKS, "inventory": INVENTORY}.get(step, DISMISS_CLOCKS)
        require(prompt == expected, "Unexpected dismissal question")
        final = step in ("rejected", "closed", "parallel-final")
        removed = step in ("closed", "empty", "parallel-final")
        require(ctx["coverage"] == "board" and "layout" not in ctx and "task" not in ctx and
                ctx["phase"] == ("final" if final else "initial") and bool(tools) == final,
                "Wrong dismissal scope or phase")
        rows = {w.get("title"): w for w in board["windows"]}
        clocks = set(test.clock_boxes)
        titles = {"Orbit", RECIPE} | (set() if removed else clocks)
        require(set(rows) == titles and len(rows) == len(board["windows"]) and
                board["revision"] == test.dismiss_revision + int(removed) and
                rows["Orbit"]["bounds"] == test.orbit_bounds and rows["Orbit"]["protected"] and
                rows[RECIPE]["role"] == "content" and rows[RECIPE]["bounds"] == [125, 9, 27, 24],
                "Partial removal, stale revision or changed non-clock windows")
        if not removed:
            require(all(rows[t]["role"] == "clock" and rows[t]["bounds"] == test.clock_boxes[t]
                        for t in clocks), "Wrong clock classification or placement")
            if step != "parallel":
                require(rows["Clock"]["manual"] and rows["Clock"]["protected"], "Missing manual placement")

        functions = {t["function"]["name"]: t["function"] for t in request.get("tools", [])}
        granted = step in ("forged", "reverse", "parallel")
        allowed = clocks if granted else set()
        require(("canvas_dismiss" in functions) == granted and
                {t for t, row in rows.items() if row.get("dismissible")} == allowed and
                {t for t, row in rows.items() if "dismiss_ref" in row} == allowed,
                "Wrong batch dismissal grant")
        if granted:
            schema = functions["canvas_dismiss"]["parameters"]
            require(set(schema["properties"]) == {"targets"} and schema["required"] == ["targets"]
                    and schema["properties"]["targets"]["type"] == "array"
                    and schema["additionalProperties"] is False, "Missing explicit batch target contract")
            refs = board["dismiss_targets"]
            require(isinstance(refs, list) and len(refs) == 2 and all(isinstance(r, str) and r for r in refs)
                    and len(set(refs)) == 2 and set(refs) == {rows[t]["dismiss_ref"] for t in clocks},
                    "Missing or duplicated per-window references")
            require(test.seen_refs.isdisjoint(refs), "Reused a previous turn's dismissal grant")
            test.seen_refs.update(refs)
            targets = [refs[0], refs[1] + "9"] if step == "forged" else refs[::-1]
        else:
            require("dismiss_targets" not in board, "Dismissal targets leaked beyond their grant")
        if final:
            ids = PARALLEL_IDS if step == "parallel-final" else ("call_canvas_dismiss",)
            require(not functions and len(tools) == len(ids) and {t["tool_call_id"] for t in tools} == set(ids),
                    "Missing or duplicated dismissal receipt")
            for tool in tools:
                receipt = json.loads(tool["content"])
                require(receipt["status"] == ("committed" if removed else "rejected") and
                        (step != "parallel-final" or receipt["count"] == 2), "Incorrect batch receipt")
        if final and removed:
            require(board["dismissal"] == "verified" and board["dismissed_count"] == 2,
                    "No verified two-clock removal")
        else:
            require("dismissal" not in board and "dismissed_count" not in board,
                    "Unexpected or replayed dismissal evidence")

        test.events.append(step)
        self.headers_for(200, "text/event-stream")
        if step == "parallel":
            self.parallel("canvas_dismiss", PARALLEL_IDS, [{"targets": [ref]} for ref in targets])
        elif granted or prompt == KEEP_CLOCKS:
            # A provider ignoring the negation must fail before dispatch.
            self.call("canvas_dismiss", {"targets": targets if granted else ["d0_1", "d0_2"]})
            self.event({}, "tool_calls")
        else:
            text = ("Both clocks closed." if removed else "Nothing was closed.") if final else "No change."
            self.event({"content": text}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    def clock(self, tools, request, ctx):
        """A malformed sample and its repair are one turn, never a real model test."""
        test = self.server.fixture
        step = len(test.events)
        repair = test.clock_case == "args_json"
        phases = ("initial", "tool", "recovery" if repair else "tool", "final")
        require(step < 4 and ctx["phase"] == phases[step], "Repeated or skipped clock request")
        require(ctx["coverage"] == "board" and "layout" not in ctx and "task" not in ctx,
                "Clock request unexpectedly shared task details")
        board = ctx["board"]
        require(board["revision"] == int(step == 3), "Rejected clock changed the scene")
        require(len(board["windows"]) == 1 + int(step == 3) and
                any(w.get("title") == "Orbit" and w["role"] == "browser" and w["protected"]
                    and w["bounds"] == test.orbit_bounds for w in board["windows"]),
                "Missing Orbit or leaked placeholder window")
        names = {entry["function"]["name"] for entry in request.get("tools", [])}
        expected = ["call_canvas_inspect"] if repair else ["call_canvas_inspect"] + ["call_canvas_apply"] * 2
        require([t["tool_call_id"] for t in tools] == expected[:step],
                "Unexpected clock tool sequence")
        require("orbit_layout" not in names, "Clock request entered Orbit planning")
        if repair and step == 2:
            require(not names and request.get("response_format") == {"type": "json_object"},
                    "Clock repair must request a single JSON object without tools")
        else:
            require("response_format" not in request, "Clock response stuck in JSON mode")
        if repair:
            messages = request["messages"]
            require([m["content"] for m in messages if m["role"] == "user"] == [CLOCK],
                    "Clock repair changed the original question")
            system = messages[0]["content"]
            require(system.count("[AIOS drawing recovery]") == int(step == 2) and "bad_clock" not in system,
                    "Clock recovery instruction escaped its phase or leaked a discarded call")
            if step == 1:
                test.clock_chain = messages[1:]
            if step >= 2:
                require(messages[1:] == test.clock_chain,
                        "Clock repair lost the inspect receipt or added an invented tool call")
            require(system.count("[AIOS canvas result] committed") == int(step == 3),
                    "Wrong structured clock receipt")
        if step == 0:
            require("canvas_inspect" in names, "Clock inspection unavailable")
            name, args = "canvas_inspect", {}
        elif step < 3:
            inspect = json.loads(tools[0]["content"])
            require(inspect["status"] == "ok" and inspect["scene_rev"] == board["revision"],
                    "Missing clock inspection")
            if step == 1 or not repair:
                require("canvas_apply" in names, "Missing canvas_apply opportunity")
            if step == 2 and not repair:
                rejected = json.loads(tools[-1]["content"])
                require(rejected["status"] == "rejected" and rejected["issue"] == "missing_live_time",
                        "Static clock content did not fail the live time check")
            title = dict(type="title", text="Clock test" if step == 1 else "Clock")
            value = (dict(type="text", text="test") if step == 1 else
                     dict(type="text", bindings={"text": "timeA.hms"}))
            name = "canvas_apply"
            args = dict(base_rev=inspect["scene_rev"], viewport_rev=inspect["viewport_rev"],
                        catalog_rev=inspect["catalog_rev"],
                        ops=[dict(kind="create", node=dict(type="column", children=[title, value]))])
        else:
            require(not names, "Clock completion still offered tools")
            if not repair:
                receipt = json.loads(tools[-1]["content"])
                require(receipt["status"] == "committed" and receipt["scene_rev"] == 1,
                        "Clock correction did not commit exactly once")
            clocks = [w for w in board["windows"] if w["role"] == "clock"]
            require(len(clocks) == 1 and not clocks[0].get("obscured"),
                    "No unobstructed clock on the final frame")
            test.clock_bounds = clocks[0]["bounds"]
        test.events.append(CLOCK_STEPS[test.clock_case][step])
        self.headers_for(200, "text/event-stream")
        if repair and step == 1:
            # The SSE and its terminal marker are valid. Only arguments are incomplete.
            self.event({"role": "assistant", "tool_calls": [
                {"index": 0, "id": "bad_clock", "type": "function",
                 "function": {"name": name, "arguments": '{"ops":['}}]}, "tool_calls")
        elif repair and step == 2:
            self.event({"content": json.dumps(args, separators=(",", ":"))}, "stop")
        elif step == 3:
            self.event({"content": CLOCK_REPLY}, "stop")
            if not repair:
                return  # Drop only the final DONE in the post-commit failure case.
        else:
            self.call(name, args)
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")

    def toolbar(self, tools, request, board):
        test = self.server.fixture
        case = test.toolbar_case
        messages = request["messages"]
        latest = next(m for m in reversed(messages) if m["role"] == "user")
        require(latest["content"] == TOOLBAR and "response_format" not in request,
                "Rewritten layout prompt or JSON planner")
        functions = [t["function"] for t in request.get("tools", [])]
        require([f["name"] for f in functions] == ([] if tools else ["orbit_layout"]),
                "Unexpected layout permissions")
        browsers = [w for w in board["windows"] if w["role"] == "browser"]
        require(len(browsers) == 1 and browsers[0]["title"] == "Orbit" and
                browsers[0]["protected"] and browsers[0]["bounds"] == test.orbit_bounds and
                all("title" not in w for w in board["windows"] if w["role"] != "browser"),
                "Wrong toolbar target or unrelated window names")
        if tools:
            require(case != "clarify" and len(tools) == 1 and
                    tools[0]["tool_call_id"] == "call_orbit_layout", "Unexpected layout receipt")
            receipt = json.loads(tools[0]["content"])
            if case == "reject":
                require(receipt["status"] == "rejected" and browsers[0]["toolbar"] == "left",
                        "Layout with a navigation field was not rejected atomically")
            else:
                require(receipt["status"] == "committed" and receipt["layout"] == case
                        and receipt["navigation"] is False and browsers[0]["toolbar"] == case
                        and browsers[0]["controls_displayed"] is True,
                        "Missing layout commit or displayed controls")
        else:
            schema = functions[0]["parameters"]
            require(set(schema["properties"]) == set(schema["required"]) == {"tab", "layout", "controls"}
                    and schema["additionalProperties"] is False, "Invalid toolbar schema")
        test.events.append("layout-final" if tools else "layout-initial")
        self.headers_for(200, "text/event-stream")
        if tools or case == "clarify":
            self.event({"content": TOOLBAR_REPLIES[case]}, "stop")
        else:
            args = dict(tab="tabA", layout="bottom" if case == "reject" else case, controls=[
                dict(type="text_input", id="address", submit="Web.Navigate"),
                dict(type="button", action="Web.Back"),
                dict(type="button", action="Web.Navigate", source="address"),
                dict(type="surface", source="Web.PageView"),
            ])
            if case == "reject":
                args["open"] = "targetA"
            self.call("orbit_layout", args)
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")

    def respond(self, prompt, tools, request):
        if prompt not in (QUESTION, INVENTORY, DISMISS, DENY, ORBIT, PLAN, TOOLBAR, CLOCK,
                          DISMISS_CLOCKS, KEEP_CLOCKS, TWO_CLOCKS):
            return super().respond(prompt, tools, request)
        test = self.server.fixture
        messages = request["messages"]
        system = messages[0]["content"]
        tag = "[AIOS context] "
        require(system.count(tag) == 1, "Expected a single projection")
        block = system.split(tag)[1]
        ctx = json.loads(block)
        require(len(block.encode()) <= 1200 and ctx["snapshot"] not in test.snapshots,
                "Stale or oversized projection")
        test.snapshots.add(ctx["snapshot"])
        require(all(word not in block for word in ("private-body", "timeA.", "https://", "http://")),
                "Raw board content leaked")
        board = ctx["board"]
        require(board["complete"] and board["frame_ready"], "Unconfirmed window list")
        if test.dismiss:
            if prompt == TWO_CLOCKS:
                return self.create_clocks(tools, request, ctx)
            return self.dismiss_clocks(prompt, tools, request, ctx)
        if prompt == CLOCK:
            return self.clock(tools, request, ctx)
        phase = "initial" if not tools else "final" if prompt in (DISMISS, TOOLBAR) else "tool"
        require(ctx["phase"] == phase, "Incorrect request phase")
        if prompt == TOOLBAR:
            return self.toolbar(tools, request, board)
        if prompt == PLAN:
            require(request["response_format"]["type"] == "json_object", "Expected Orbit planning")
            require(len(board["windows"]) == 3 and "Clock" not in block, "Wrong planner scope")
            require(any(w.get("title") == "Orbit" and w["role"] == "browser" for w in board["windows"]),
                    "Planner missing the browser")
            test.events.append("board")
            self.headers_for(200, "text/event-stream")
            self.event({"content": '{"ui":null,"open":null}'}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        require("response_format" not in request and "board.windows" in system and
                "Proactively illustrate" not in system, "Board question routed to layout planning")
        windows = {w["title"]: w for w in board["windows"] if "title" in w}
        unnamed = [w for w in board["windows"] if "title" not in w]
        require(len(unnamed) == int("Clock" in test.windows) and
                all(w["role"] == "content" for w in unnamed), "Unexpected plain text exposure")
        require(set(windows) == test.windows, "Wrong visible window names")
        if "Orbit" in test.windows:
            require(windows["Orbit"]["role"] == "browser" and windows["Orbit"]["protected"]
                    and windows["Orbit"]["bounds"] == test.orbit_bounds, "Wrong browser state")
        else:
            require(board["orbit"] == "hidden", "Missing hidden browser state")
        if "MEMO" in windows:
            memo = windows["MEMO"]
            require(memo["bounds"] == [131, 60, 27, 24] and memo["manual"] and memo["protected"]
                    and memo["role"] == "content" and windows["Clock"]["bounds"] == [128, 21, 27, 12],
                    "Incorrect placement after dragging")
        names = {t["function"]["name"] for t in request.get("tools", [])}
        permitted = prompt == DISMISS and "MEMO" in windows and not tools
        require(("canvas_dismiss" in names) == permitted and
                any(w.get("dismissible") for w in windows.values()) == permitted, "Invalid dismissal grant")
        if test.shared:
            layout = ctx["layout"]
            require(layout["scope"] == "related" and layout["frame_ready"] and
                    layout["display_revision"] == layout["scene_rev"], "Frame mismatch")
            views = layout["views"]
            require(len(views) == 1 and views[0]["bounds"] == [131, 60, 27, 24],
                    "Wrong or stale target")
            view = views[0]
            require(view["mention"] == 1 and view["role"] == "content" and view["manual"]
                    and not view["editable"] and not view.get("selected"), "Wrong visibility or rights")
        else:
            require(ctx["coverage"] == "board" and "layout" not in ctx, "Turn grant carried over")
        test.events.append("board")
        self.headers_for(200, "text/event-stream")
        if prompt == DENY:
            # An unlisted call must be rejected before it can change the board.
            self.call("canvas_dismiss", {})
            self.event({}, "tool_calls")
        elif prompt == INVENTORY:
            self.event({"content": "Provider sees " + ", ".join(sorted(windows)) + "."}, "stop")
        elif prompt == ORBIT:
            state = "visible" if "Orbit" in windows else board["orbit"]
            self.event({"content": "Provider reports Orbit " + state + "."}, "stop")
        elif prompt == DISMISS and permitted and test.execute:
            test.windows.remove("MEMO")
            self.call("canvas_dismiss", {})
            self.event({}, "tool_calls")
        elif prompt == DISMISS:
            if tools:
                require(json.loads(tools[-1]["content"])["status"] == "committed"
                        and board["dismissal"] == "verified" and not names, "No verified tool result")
            self.event({"content": "Provider confirmed." if tools else "Provider made no change."}, "stop")
        elif test.shared and not tools:
            self.call("canvas_inspect", {})
            self.event({}, "tool_calls")
        else:
            if tools:
                receipt = json.loads(tools[-1]["content"])
                require(receipt["ai_nodes"] == [] and "occupied" not in receipt, "Unexpected edit access")
                require(receipt["ai_nodes_scope"] == "editable_only", "Unqualified node list")
            self.event({"content": "OK."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


class Console:
    """Adapt the local HTTPS checks to the Windows QEMU serial transport."""
    def __init__(self, serial, fixture):
        self.serial, self.fixture = serial, fixture
        self.hidden = False

    def send(self, line):
        offset = self.serial.offset()
        for byte in (line + "\n").encode():
            self.serial.process.stdin.write(bytes([byte]))
            time.sleep(.025)
        return offset

    def wait(self, start, *tokens, timeout=45):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            data = self.serial.path.read_bytes()
            require(self.fixture.key.encode() not in data, "Unexpected serial echo")
            if all(t in data[start:] for t in tokens):
                return data[start:]
            if self.serial.process.poll() is not None:
                break
            time.sleep(.05)
        raise RuntimeError("Missing serial response " + repr(tokens) + repr(self.fixture.errors))

    def command(self, line, *tokens):
        data = self.wait(self.send(line), b"AIOS > ")
        for token in tokens:
            require(token.encode() in data, "Missing " + token + " " + repr(self.fixture.errors))
        return data


def check_toolbar(console, monitor, fixture):
    run = console.command

    def state(edge):
        bound = int(edge != "none")
        status = run("ai orbit status").decode().split()
        require({"mode=A", "layout=" + edge, f"bound={bound}", f"displayed={bound}",
                 "actions=0", "document=0", "shown_document=0"} <= set(status),
                "Unexpected navigation or binding state for " + edge)
        canvas = inspect_canvas(run)
        require(canvas["browser"] == dict(state="visible", protected=True, bounds=fixture.orbit_bounds),
                "Toolbar change moved the browser")
        canvas.pop("display_input", None)
        return canvas

    original = state("none")
    for case, reply in TOOLBAR_REPLIES.items():
        fixture.toolbar_case = case
        start = len(fixture.events)
        calls = int(case != "clarify")
        data = run("ask " + TOOLBAR, reply, f"AI done. tools={calls}")
        require(data.count(reply.encode()) == 1 and b"[presentation=" not in data,
                "Model response replaced or obscured by a canvas receipt")
        require(fixture.events[start:] == ["layout-initial"] + ["layout-final"] * calls,
                "Unexpected layout requests")
        edge = {"clarify": "none", "reject": "left"}.get(case, case)
        require(state(edge) == original, "Toolbar change altered the whiteboard")
        if calls:
            # At 8 px/VU this moved window's content spans (4,184)..(932,712).
            # The first control is the address field, inset 8 px from the bar.
            rgb = frame(monitor)
            for side, y in (("bottom", 656), ("left", 184)):
                def row(dy):
                    offset = ((y + dy) * monitor.width + 30) * 3
                    return rgb[offset:offset + 144*3]
                visible = (row(4).count(b"\xf4\xf7\xfb") >= 130 and
                           row(13).count(b"\xff\xff\xff") >= 130 and
                           row(43).count(b"\xff\xff\xff") >= 130)
                require(visible == (side == edge), "Wrong address bar pixels for " + case)


def install_windows(console, monitor, cards, move, base=0):
    """Install synthetic starting state, then drag selected windows by tablet."""
    run = console.command
    data = json.dumps(dict(base_rev=base, viewport_rev=1, catalog_rev=1,
                           ops=[dict(kind="create", node=c) for c in cards]),
                      separators=(",", ":")).encode()
    run(f"ai canvas begin {len(data)}", "CP ready")
    for pos in range(0, len(data), 96):
        run("ai canvas chunk " + data[pos:pos+96].hex(), "CP chunk")
    run("ai canvas apply", '"status":"committed"')
    for card in move:
        drag_window(console, monitor, card["x"], card["y"], 6, 12)


def drag_window(console, monitor, x, y, dx, dy):
    x, y = (x+4)*8, (y+3)*8
    offset = console.serial.offset()
    monitor.move(x, y)
    monitor.button(True)
    monitor.move(x+dx*8, y+dy*8)
    monitor.button(False)
    console.wait(offset, b"CP move view-")


def check_dismiss_clocks(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    fixture.orbit_bounds = [2, 12, 117, 72]
    fixture.seen_refs = set()

    def card(title, x, y):
        # An incidental timestamp in the recipe must not make it a clock.
        children = [dict(type="title", x=2, y=2, w=23, h=5, text=title)]
        if title == RECIPE:
            children.append(dict(type="text", x=2, y=9, w=23, h=5, text="private-body"))
        children.append(dict(type="text", x=2, y=16 if title == RECIPE else 9, w=23, h=5,
                             bindings={"text": "timeA.hms"}))
        return dict(type="window", x=x, y=y, w=27, h=24 if title == RECIPE else 18, children=children)

    def titles(rgb):
        boxes = [[125, 9, 27, 24], *fixture.clock_boxes.values()]
        return [b"".join(rgb[(row*monitor.width + (x+3)*8)*3:(row*monitor.width + (x+24)*8)*3]
                         for row in range((y+2)*8, (y+7)*8)) for x, y, _, _ in boxes]

    blank = frame(monitor)
    cards = [card(RECIPE, 125, 9), card("JST Clock", 125, 36), card("Clock", 122, 57)]
    install_windows(console, monitor, cards, cards[-1:])
    fixture.clock_boxes = {"JST Clock": [125, 36, 27, 18], "Clock": [128, 69, 27, 18]}
    monitor.move(16, 16)
    before = inspect_canvas(run)
    fixture.dismiss_revision = before["scene_rev"]
    run("ask " + KEEP_CLOCKS, "AI error: unexpected_tools")
    run("ask " + INVENTORY, "No change.", "AI done. tools=0")
    require(inspect_canvas(run) == before, "Negation or inventory changed the scene")
    visible = titles(frame(monitor))
    require(all(a != b for a, b in zip(titles(blank), visible)), "Missing initial window pixels")
    run("ask " + DISMISS_CLOCKS, "[canvas_dismiss rejected]", "Nothing was closed.", "AI done. tools=1")
    run("ai status", "last_requests=2", "last_tools=1", "last_commits=0")
    require(inspect_canvas(run) == before and titles(frame(monitor)) == visible, "Rejected batch changed the scene")

    # Both windows must still accept pointer capture after the forged last target.
    for box, dx in zip(fixture.clock_boxes.values(), (3, -3)):
        drag_window(console, monitor, box[0], box[1], dx, 0)
        box[0] += dx
    monitor.move(16, 16)
    before = inspect_canvas(run)
    require(before["scene_rev"] == fixture.dismiss_revision + 2, "Lost hit targets after rejection")

    def close_pair(scene, calls):
        fixture.dismiss_revision = scene["scene_rev"]
        reply = run("ask " + DISMISS_CLOCKS, "[canvas_dismiss committed]", "Both clocks closed.",
                    f"AI done. tools={calls}")
        require(reply.count(b"[canvas_dismiss committed]") == 1, "Repeated batch execution")
        run("ai status", "last_requests=2", f"last_tools={calls}", "last_applies=1", "last_commits=1")
        after = inspect_canvas(run)
        require(after["scene_rev"] == fixture.dismiss_revision + 1 and after["browser"] == scene["browser"]
                and titles(frame(monitor)) == [visible[0], *titles(blank)[1:]], "Partial dismissal or changed recipe")
        return after

    after = close_pair(before, 1)
    run("ask " + DISMISS_CLOCKS, "No change.", "AI done. tools=0")
    require(inspect_canvas(run) == after, "Repeated dismissal changed the board")

    # A new pair and two separate provider calls still require one local transaction.
    install_windows(console, monitor, cards[1:], [], base=after["scene_rev"])
    fixture.clock_boxes = {t["children"][0]["text"]: [t[k] for k in ("x", "y", "w", "h")] for t in cards[1:]}
    fresh = inspect_canvas(run)
    require(fresh["scene_rev"] == after["scene_rev"] + 1 and
            all(a != b for a, b in zip(titles(blank), titles(frame(monitor)))), "Missing recreated clock pixels")
    after = close_pair(fresh, 2)
    fixture.create_revision = after["scene_rev"]
    reply = run("ask " + TWO_CLOCKS, "[canvas_inspect ok]", "[canvas_apply committed]",
                "Two clocks ready.", "AI done. tools=3", "presentation=shown evidence=verified")
    require(reply.count(b"[canvas_inspect ok]") == reply.count(b"[canvas_apply committed]") == 1,
            "Repeated inspection or creation")
    run("ai status", "last_requests=3", "last_tools=3", "last_applies=1", "last_commits=1",
        "last_apply=committed", "presentation=shown evidence=verified matched=2")
    created = inspect_canvas(run)
    # Larger serial inspections replace ai_nodes with counts and up to three root boxes.
    def summary(scene):
        if scene.get("truncated"):
            count = sum(scene["public_types"].values())
            bounds = scene["root_bounds"]
        else:
            count = len(scene["ai_nodes"])
            bounds = [n["bounds"] for n in scene["ai_nodes"] if n["parent"] == 0]
        return count, {tuple(b[k] for k in ("x", "y", "w", "h")) for b in bounds}

    old_count, old_boxes = summary(after)
    count, current_boxes = summary(created)
    boxes = current_boxes - old_boxes
    require(created["scene_rev"] == fixture.create_revision + 1 and count == old_count + 6 and
            old_boxes < current_boxes and
            len(boxes) == 2 and boxes == fixture.created_boxes and created["browser"] == after["browser"]
            and titles(frame(monitor))[0] == visible[0], "Partial creation or changed recipe and Orbit")
    status = run("ai orbit status").decode().split()
    require({"layout=none", "bound=0", "actions=0", "document=0", "shown_document=0"} <= set(status),
            "Clock operations changed Orbit state")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    require(not fixture.errors and tuple(fixture.events) == DISMISS_STEPS + CREATE_STEPS,
            "Unexpected batch clock traffic")


def board(console, monitor, fixture):
    # Only synthetic windows on a disposable disk are used for tool calls.
    cards = [
        dict(type="window", x=125, y=48, w=27, h=24, children=[
            dict(type="title", x=2, y=2, w=23, h=5, text="MEMO"),
            dict(type="text", x=2, y=9, w=23, h=5, text="private-body"),
            dict(type="text", x=2, y=16, w=23, h=5, bindings={"text": "timeA.hms"})]),
        dict(type="label", x=122, y=9, w=27, h=12, text="Clock"),
        dict(type="text", x=125, y=36, w=27, h=9, text="private-body"),
    ]
    run = console.command
    help_text = run("ai help", "window titles and bounds", "ai context status")
    require(b"ai local" not in help_text, "Unexpected offline reply command")
    run("ask " + INVENTORY, "Inference unavailable. Connect a model.")
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    fixture.windows = {"Orbit"}
    fixture.orbit_bounds = [2, 12, 117, 72]
    fixture.shared = fixture.execute = False
    for _ in range(2):
        run("ask " + INVENTORY, "Provider sees Orbit.", "AI done. tools=0")
    # Browser without a toolbar, then moved, hidden and restored. Merely
    # mentioning Orbit must not start the browser's JSON control planner.
    run("ask " + ORBIT, "Provider reports Orbit visible.")
    monitor.move(57*8, 12*8+20)
    monitor.button(True)
    monitor.move(54*8, 18*8+20)
    monitor.button(False)
    fixture.orbit_bounds = [0, 18, 117, 72]
    run("ask " + ORBIT, "Provider reports Orbit visible.")
    monitor.key("f2")
    fixture.windows.clear()
    run("ask " + ORBIT, "Provider reports Orbit hidden.")
    monitor.key("f1")
    fixture.windows.add("Orbit")
    run("ask " + ORBIT, "Provider reports Orbit visible.")
    install_windows(console, monitor, cards, cards[:2])
    fixture.windows.update({"MEMO", "Clock"})
    run("ask " + INVENTORY, "Provider sees Clock, MEMO, Orbit.")
    fixture.shared = True
    run("ai context share once", "next question")
    run("ask " + QUESTION, "[canvas_inspect ok]", "AI done. tools=1")
    fixture.shared = False
    run("ask " + QUESTION, "OK.")
    run("ask " + DENY, "AI error: unexpected_tools")
    run("ask " + DISMISS, "Provider made no change.")
    run("ask " + INVENTORY, "Provider sees Clock, MEMO, Orbit.")
    fixture.execute = True
    run("ask " + DISMISS, "[canvas_dismiss committed]", "Provider confirmed.", "AI done. tools=1")
    run("ask " + DISMISS, "Provider made no change.")
    run("ask " + INVENTORY, "Provider sees Clock, Orbit.")
    run("ask " + PLAN, "AI error: orbit_no_plan")
    check_toolbar(console, monitor, fixture)
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    run("ask " + INVENTORY, "Inference unavailable. Connect a model.")
    require(not fixture.errors and fixture.events.count("board") == 18, "Unexpected provider traffic")


def check_clock(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    before = inspect_canvas(run)
    require(before["scene_rev"] == 0 and not before["ai_nodes"] and
            before["browser"] == dict(state="visible", bounds=[2, 12, 117, 72], protected=True),
            "Expected a fresh WA desktop")
    fixture.orbit_bounds = before["browser"]["bounds"]

    def orbit_unchanged():
        status = run("ai orbit status").decode().split()
        require({"mode=A", "layout=none", "bound=0", "actions=0", "document=0",
                 "shown_document=0"} <= set(status), "Clock request affected Orbit")

    orbit_unchanged()
    repair = fixture.clock_case == "args_json"
    markers = (("[recovery=resume detail=args_json]", CLOCK_REPLY, "AI done. tools=2") if repair else
               ("[canvas_apply rejected]", "[missing_live_time]", "AI recovered. recovery=local detail=missing_done"))
    response = run("ask " + CLOCK, "[canvas_inspect ok]", "[canvas_apply committed]",
                   "presentation=shown evidence=verified", *markers)
    require(response.count(b"[canvas_inspect ok]") == response.count(b"[canvas_apply committed]") == 1
            and response.count(b"[recovery=resume") == int(repair), "Unexpected clock replay")
    if repair:
        require(response.count(CLOCK_REPLY.encode()) == 1 and b"[canvas_apply rejected]" not in response,
                "Malformed tool reached dispatch or final clock reply was lost")
    run("ai status", "last_issue=" + fixture.clock_case, "last_requests=4",
        "last_tools=2" if repair else "last_tools=3", "last_applies=1" if repair else "last_applies=2",
        "last_commits=1", "last_apply=committed", f"resumed={int(repair)}", f"local_receipt={int(not repair)}")
    after = inspect_canvas(run)
    require(after["scene_rev"] == 1 and after["browser"] == before["browser"]
            and len(after["ai_nodes"]) == 3, "Unexpected scene after clock recovery")
    root, title, digits = after["ai_nodes"]
    require(root["parent"] == 0 and title["parent"] == digits["parent"] == root["id"] and
            digits["type"] == "text" and
            [root["bounds"][k] for k in ("x", "y", "w", "h")] == fixture.clock_bounds,
            "Mismatch between final board and local clock")

    # Sample only the actual clock children. A changing OS header, answer
    # preview, pointer or unrelated web surface cannot count as a ticking clock.
    def crop(rgb, node):
        x, y, w, h = (node["bounds"][k] * 8 for k in ("x", "y", "w", "h"))
        return b"".join(rgb[(row * monitor.width + x) * 3:(row * monitor.width + x + w) * 3]
                        for row in range(y, y + h))

    rgb = frame(monitor)
    if repair:
        # The UI preview starts at (88, 95) VU. Check that the brief model
        # reply produced text there, without a long JSON or recovery notice.
        def ink(x, w):
            return sum(channel < 190 for y in range(93*8, 97*8)
                       for channel in rgb[(y*monitor.width + x*8)*3:(y*monitor.width + (x+w)*8)*3:3])
        require(ink(88, 15) > 24 and ink(108, 6) == 0, "Expected a short visible clock reply")
    heading = crop(rgb, title)
    values = {crop(rgb, digits)}
    end = time.monotonic() + 8
    while len(values) < 3 and time.monotonic() < end:
        time.sleep(.3)
        rgb = frame(monitor)
        require(crop(rgb, title) == heading, "Clock heading moved between ticks")
        sample = crop(rgb, digits)
        if all(sum(a != b for a, b in zip(sample, prior)) > 48 for prior in values):
            values.add(sample)
    require(len(values) == 3, "No two distinct clock ticks in the live text region")
    orbit_unchanged()
    require(inspect_canvas(run) == after, "Clock ticks changed the scene or Orbit")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    require(not fixture.errors and fixture.events == CLOCK_STEPS[fixture.clock_case],
            "Unexpected clock provider traffic")


def run_guest(arch, clock=None, *, dismiss=False):
    with tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = BoardHandler
        fixture.clock_case = clock
        fixture.dismiss = dismiss
        fixture.snapshots = set()
        fixture.release = threading.Event()
        checks.cloud.canvas.ROOTFS = vm.verify(arch, orbit=True) / "rootfs.cpio.gz"
        initrd = checks.cloud.test_initrd(Path(tmp), fixture.ca)
        with guest(arch, "WA", initrd=initrd, logs=tmp, accelerate=True) as (_, monitor, serial):
            console = Console(serial, fixture)
            if clock or dismiss:
                console.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=",
                             checks.cloud.PROMPT, timeout=40)
                console.command(f"ai endpoint https://10.0.2.2:{fixture.port}", "Endpoint changed.")
            else:
                checks.exercise(console, fixture)
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", b"AIOS > ")
            if dismiss:
                check_dismiss_clocks(console, monitor, fixture)
            elif clock:
                check_clock(console, monitor, fixture)
            else:
                board(console, monitor, fixture)
    if dismiss:
        print("PASS", arch, "WA mock HTTPS, atomic clock dismissal and creation, recipe and Orbit preserved")
    elif clock:
        print("PASS", arch, "WA mock HTTPS,", clock, "recovery, live clock ticks, no replay or navigation")
    else:
        print("PASS", arch, "WA HTTPS, 18 board and 7 toolbar requests, verified dismissal and relayout")


def test(arch, clock_only=False, dismiss_only=False):
    if dismiss_only:
        return run_guest(arch, dismiss=True)
    if not clock_only:
        run_guest(arch)
        run_guest(arch, dismiss=True)
    for case in CLOCK_STEPS:
        run_guest(arch, clock=case)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--clock-only", action="store_true", help="Run only the isolated clock regressions")
    group.add_argument("--dismiss-only", action="store_true", help="Run only batch clock dismissal and creation")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for target in vm.ARCHES if args.arch == "all" else (args.arch,):
        test(target, args.clock_only, args.dismiss_only)
