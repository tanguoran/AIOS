"""Check WA and WB HTTPS requests against a disposable loopback provider."""
import argparse
from collections import Counter
import importlib.util
import json
import os
from pathlib import Path
import tempfile
import time

import vm
from image import Archive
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
DISMISS_STEPS = ("deny", "inventory", "forged", "rejected", "reverse", "closed", "report", "empty",
                 "parallel", "parallel-final")
PARALLEL_IDS = ("close_clock_one", "close_clock_two")
TWO_CLOCKS = "show me two clocks"
CREATE_IDS = ("create_clock_one", "create_clock_two")
CREATE_STEPS = ("inspect-pair", "create-pair", "pair-final")
REMOVE_IT = "remove it"
EDIT_QUESTIONS = ("change hi to yo and make it bold", "rename Clock to JST Clock",
                  "change yo to hi and rename JST Clock to Clock", "remove that hi")
EDIT_TITLES = ("Clock", "Clock", "JST Clock", "Clock", "Clock")
EDIT_CARD = [68, 90, 8, 9]
EDIT_CLOCK = [125, 21, 27, 18]
EDIT_TARGETS = ((EDIT_CARD,), (EDIT_CLOCK,), (EDIT_CARD, EDIT_CLOCK))
EDIT_CALLS = (3, 2, 3, 1)  # inspect + patch attempts, then a separate dismissal question
SHOW_RECIPE = "show two cards at exact coordinates"
REMOVE_RECIPE = "remove the recipe"
KEEP_RECIPE = "do not remove the recipe"
DISMISS_NOTE = "Ya no necesito la nota."
INVALID_CHOICE = "Which cards are present?"
RECIPE_TITLE = "青椒肉丝"
RECIPE_BOX = [122, 9, 36, 54]
MEMO_BOX = [125, 69, 30, 13]
RECIPE_STEPS = ("切肉丝", "切青椒", "腌肉", "热锅", "炒肉丝", "炒青椒", "调味")
CONTENT = "show me a recipe of huiguorou in chinese"
PARAGRAPHS = ["回锅肉", "五花肉切片，煸炒出油。"]
# The first line forces wrapping beside Orbit. At full width this column
# exceeds the area budget even with compact padding.
CARD_LINES = ("五花肉蒜苗豆瓣酱姜片料酒豆豉甜面酱酱油葱段白糖花椒少许食用油准备好备用",
              "洗净五花肉。", "加葱姜煮熟。", "放凉后切片。", "蒜苗切段。", "热锅放入肉片。",
              "炒出油后放入豆瓣酱。", "炒出红油。", "加甜面酱和少许糖。", "放入蒜苗。", "翻炒均匀出锅。")
FALSE_CLAIM = "I successfully displayed the recipe on the whiteboard."
GIVE_UP = "I gave up trying to fit this card."
LONG_LINE = "回锅肉"*18  # 54 Chinese characters, 162 UTF-8 bytes
EXHAUSTED = ("inspect", "oversized", "oversized", "oversized", "oversized", "recover")
CONTENT_STEPS = {
    "oversized": EXHAUSTED,
    "invalid": EXHAUSTED,
    "no_apply": ("inspect", "claim", "recover"),
    "card": ("inspect", "long_line", "oversized", "give_up", "corrected", "confirm"),
}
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
ORBIT_OPEN = "open https://example.org/orbitfixture"
ORBIT_UI = {
    "open": ("open targetA", "AI error: orbit_target_not_selected"),
    "custom": ("Arrange the address field and buttons above the page.", "Applied the new controls."),
    "style": ("Keep the positions and change only the colors.", "Updated the colors."),
    "describe": ("Where is the address bar?", "The address bar is above the page, left of Go."),
    "repair": ("Put those controls below the page.", "Moved the controls below the page."),
    "reject": ("Try another arrangement.", "Kept the current arrangement."),
    "page": ("Hide all the controls and keep just the page.", "Only the page remains."),
    "group": ("Group a status label and icon above the page and float Back over it.",
              "Added the status group and floating button."),
    "compact": ("Switch to the compact navigation prefab.", "Applied the compact navigation bar."),
}
ORBIT_DRAFT = "quartzsmoke"
NAV_PREFAB = "app/orbit/NavigationBar@1.0.0"
PAGE_PREFAB = "app/orbit/Page@1.0.0"
PREFAB_UI = {
    "embedded": ("Put a compact navigation bar below the page.", "The compact controls are below the page."),
    "bind": ("Add a separate back button.", "The extra binding was rejected."),
    "navigate": ("Make the bar more spacious.", "The navigation request was rejected."),
    "normal": ("Switch to the normal navigation prefab.", "Applied the normal navigation bar."),
}
LIGHT_PREFAB = "app/orbit/NavigationBar@2.0.0"
LIGHT_CASES = {"daily": "daily", "dense": "compact", "reading": "reading"}
for variant_id, variant in LIGHT_CASES.items():
    for suite in (ORBIT_UI, PREFAB_UI):
        suite[variant_id] = (f"Use the light {variant} navigation preset.", f"Applied the {variant} preset.")
REJECTED_LAYOUTS = {"reject", "bind", "navigate"}


def check_layout_schema(schema, prefab=False):
    require(set(schema["properties"]) == {"version", "width", "height", "nodes", "background", "ref", "variant"}
            and schema["required"] == ["version"] and schema["additionalProperties"] is False,
            "Wrong canvas scene or prefab contract")
    node = schema["properties"]["nodes"]["items"]["properties"]
    if prefab:
        raw = json.dumps(schema)
        require('"bind"' not in raw and "tabA." not in raw and "prefab" in node["type"]["enum"]
                and not ({"surface", "button", "text_input"} & set(node["type"]["enum"]))
                and {NAV_PREFAB, PAGE_PREFAB} <= set(node["ref"]["enum"]),
                "Prefab-only layout exposed private bindings or lost an embedded prefab")
        return
    require({"group", "prefab", "ellipse", "text", "line", "surface", "button", "text_input", "panel"}
            <= set(node["type"]["enum"]) and {"children", "visible_when", "overlay", "bind", "style"} <= node.keys()
            and "busy" in node["visible_when"]["enum"] and "tabA.address" in node["bind"]["enum"],
            "Missing general layout features or active provider ports")


def orbit_ui_plan(case, overlap=False):
    if case in LIGHT_CASES:
        return dict(version="0.3", ref=LIGHT_PREFAB, variant=LIGHT_CASES[case])
    if case in ("compact", "normal"):
        return dict(version="0.3", ref=NAV_PREFAB, variant=case)
    if case in PREFAB_UI:
        plan = dict(version="0.3", width=116, height=66, nodes=[
            dict(type="prefab", ref=NAV_PREFAB, variant="compact", x=0, y=57, w=116, h=9),
            dict(type="prefab", ref=PAGE_PREFAB, x=0, y=0, w=116, h=57),
        ])
        if case == "bind":
            plan["nodes"][0]["w"] = 100
            plan["nodes"].append(dict(type="button", bind="tabA.back", x=102, y=58, w=7, h=7))
        elif case == "navigate":
            plan["open"] = "targetA"
        return plan
    if case == "group":
        return dict(version="0.3", width=116, height=66, background="ink", nodes=[
            dict(type="surface", bind="tabA.page", x=0, y=12, w=116, h=54),
            dict(type="group", x=4, y=1, w=52, h=10, children=[
                dict(type="ellipse", x=0, y=0, w=9, h=9, visible_when="idle",
                     style=dict(tone="rose", variant="filled")),
                dict(type="text", x=10, y=0, w=30, h=8, font=18, text="Ready", style=dict(tone="teal")),
                dict(type="line", x=10, y=8, w=30, h=1, style=dict(tone="blue")),
            ]),
            dict(type="button", bind="tabA.forward", x=17, y=32, w=8, h=8, overlay=True, visible_when="canBack"),
            dict(type="button", bind="tabA.back", x=5, y=32, w=8, h=8, overlay=True,
                 style=dict(shape="round", tone="teal", variant="filled")),
        ])
    if case in ("page", "reject"):
        plan = dict(version="0.3", width=116, height=66, background="ink",
                    nodes=[dict(type="surface", bind="tabA.page", x=0, y=0, w=116, h=66)])
        if case == "reject":
            plan["open"] = "targetA"  # Never a layout grant.
        return plan
    if case == "left":
        return dict(version="0.3", width=116, height=66, background="ink", nodes=[
            dict(type="surface", bind="tabA.page", x=38, y=0, w=78, h=66),
            dict(type="panel", x=1, y=0, w=36, h=19, style=dict(tone="teal", variant="filled")),
            dict(type="text_input", bind="tabA.address", x=2, y=1, w=34, h=7,
                 style=dict(shape="round", variant="outline")),
            dict(type="button", bind="tabA.back", x=2, y=10, w=8, h=7),
            dict(type="button", bind="tabA.go", x=12, y=10, w=24, h=7),
        ])
    bar = 57 if case in ("bottom", "repair") else 0
    tone = "blue" if case == "custom" else "teal"
    return dict(version="0.3", width=116, height=66, background="ink", nodes=[
        dict(type="surface", bind="tabA.page", x=0, y=0 if bar else 10, w=116, h=56),
        dict(type="panel", x=2, y=bar, w=101, h=9, style=dict(tone=tone, shape="soft", variant="filled")),
        dict(type="text_input", bind="tabA.address", x=4, y=bar+1, w=75, h=7,
             style=dict(tone="blue", shape="round", variant="outline")),
        dict(type="button", bind="tabA.go", x=83, y=bar+1, w=18, h=7,
             style=dict(tone=tone, shape="soft", variant="filled", display="label")),
        dict(type="button", bind="tabA.back", x=92 if overlap else 104, y=bar+1, w=7, h=7),
    ])


class OrbitUIHandler(checks.ContextHandler):
    """Keep navigation, layout and read-only questions separate, including during repair."""
    def respond(self, prompt, tools, request):
        wire = str(request).lower()
        require(not any(s in wire for s in (ORBIT_DRAFT, "example.org", "orbitfixture", "orbit_layout")),
                "Orbit draft, literal navigation target or obsolete app layout tool escaped the guest")
        system = request["messages"][0]["content"]
        if self.server.fixture.prefab:
            # A malicious tool call may be echoed in its assistant message.
            # The tool schema, current state and tool receipts cannot reveal ports.
            require("tabA." not in system and all("tabA." not in t["content"] for t in tools),
                    "A private prefab port was offered or copied into a receipt")
        if "[AIOS decision]" in system:
            require('{"action":"canvas_layout"}' in system, "Layout provider missing from the decision")
        super().respond(prompt, tools, request)

    def check_browser(self, ctx, current):
        test = self.server.fixture
        board = ctx["board"]
        require(board["complete"] and board["frame_ready"] and board["revision"] == 0
                and len(board["windows"]) == 1, "Unverified Orbit frame or unexpected canvas write")
        browser = board["windows"][0]
        layout = LIGHT_CASES.get(current, current if current in ("none", "compact", "normal") else "custom")
        require(browser["role"] == "browser" and browser["title"] == browser["layout_provider"] == "Orbit"
                and browser["protected"]
                and browser["bounds"] == test.orbit_bounds and browser["viewport_vu"] == [116, 66]
                and browser.get("toolbar", "none") == layout and browser.get("controls_displayed", False) == (layout != "none")
                and not ({"url", "draft", "history", "screenshot", "document", "page_text"} & browser.keys()),
                "Wrong Orbit viewport, private browser state or stale toolbar")
        require(browser.get("scene") == (orbit_ui_plan(current) if layout != "none" else None),
                "Browser context lost committed geometry or style, or projected an uncommitted draft")
        require(browser.get("visibility") == ({"idle": True, "canBack": False} if current == "group" else None),
                "Conditional state did not match the displayed scene or exposed private slot state")
        return layout

    def decide(self, prompt, projection):
        test = self.server.fixture
        require(prompt == test.ui_cases[test.ui_case][0], "Wrong or unredacted Orbit question")
        self.check_browser(projection, test.ui_previous)
        return {"action": {"open": "orbit_open", "describe": "answer"}.get(test.ui_case, "canvas_layout")}

    def open_or_describe(self, tools, request, ctx, answer):
        test = self.server.fixture
        case = test.ui_case
        phase = ctx["phase"]
        names = {entry["function"]["name"] for entry in request.get("tools", [])}
        require(not tools and names <= {"system_status", "system_time"}, "Unexpected Orbit tools or receipts")
        self.check_browser(ctx, test.ui_previous)
        if case == "open":
            attempt = len(test.events)
            system = request["messages"][0]["content"]
            users = [m["content"] for m in request["messages"] if m["role"] == "user"]
            require(not names and request["response_format"] == {"type": "json_object"}
                    and phase == ("tool" if attempt else "initial") and attempt <= 2
                    and users == [ORBIT_UI["open"][0]] and "targetA" in system
                    and system.count("[AIOS Orbit validation]") == attempt
                    and ("missing_initial_ui" in system) == (attempt > 0)
                    and ("node_overlap" in system) == (attempt == 2),
                    "Missing layout feedback or a changed Orbit target")
            # Missing UI and overlap both fail before any grant. The last
            # response explicitly declines the target and cannot bind either.
            answer = json.dumps(dict(open=None if attempt == 2 else "targetA",
                                     ui=orbit_ui_plan("custom", overlap=attempt == 1) if attempt else None))
        else:
            require(phase == "initial" and "response_format" not in request and test.ui_previous == "style",
                    "Read-only address question re-entered planning or missed the styled layout")
        test.events.append((case, phase))
        self.headers_for(200, "text/event-stream")
        self.event({"content": answer}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    def execute(self, prompt, tools, request, ctx):
        test = self.server.fixture
        case = test.ui_case
        question, answer = test.ui_cases[case]
        require(prompt == question and ctx["coverage"] == "board", "Wrong Orbit question or scope")
        if case in ("open", "describe"):
            return self.open_or_describe(tools, request, ctx, answer)
        step = len(tools)
        attempts = 2 if case == "repair" else 1
        final = step == attempts
        phase = "final" if final else "tool" if step else "initial"
        require("response_format" not in request and ctx["phase"] == phase and step <= attempts
                and all(t["tool_call_id"] == "call_canvas_layout" for t in tools),
                "Wrong Orbit execution phase, permission or receipt")
        functions = [t["function"] for t in request.get("tools", [])]
        require([f["name"] for f in functions] == ([] if final else ["canvas_layout"]),
                "Orbit retry lost its tool or acquired additional capabilities")
        if not final:
            check_layout_schema(functions[0]["parameters"], test.prefab)
        current = case if final and case not in REJECTED_LAYOUTS else test.ui_previous
        layout = self.check_browser(ctx, current)
        if step and case == "repair":
            rejected = json.loads(tools[0]["content"])
            feedback = rejected["feedback"]
            require(rejected.get("diagnostic") == {"at": "nodes[4]", "parent_wh": [116, 66],
                    "conflicts_with": "nodes[3]", "conflict_xywh": [83, 58, 18, 7],
                    "proposed_xywh": [92, 58, 7, 7]}, "Missing concrete layout correction")
            require(rejected["status"] == "rejected" and feedback["issue"] == "node_overlap"
                    and feedback["attempt"] == 1 and feedback["retries_left"] == 3 and feedback["committed"] is False,
                    "Missing corrective feedback for overlapping buttons")
        if final:
            receipt = json.loads(tools[-1]["content"])
            if case in REJECTED_LAYOUTS:
                require(receipt["status"] == "rejected" and "feedback" not in receipt,
                        "Layout granted a forbidden action or allowed an unauthorized retry")
                if case == "bind":
                    require(receipt["error"] == "private_prefab", "Expected private binding denial")
            else:
                require(receipt["status"] == "committed" and receipt["layout"] == layout
                        and receipt["navigation"] is False, "Missing non-navigating layout commit")
                if test.prefab:
                    require(not receipt.get("order"), "Prefab receipt exposed internal wiring")
        test.events.append((case, phase))
        self.headers_for(200, "text/event-stream")
        if final:
            self.event({"content": answer}, "stop")
        else:
            self.call("canvas_layout", orbit_ui_plan(case, overlap=case == "repair" and not step))
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")


class ContentHandler(checks.ContextHandler):
    """A failed drawing may request content once, with all tools withdrawn."""
    @staticmethod
    def column(lines):
        children = [dict(type="title", text=PARAGRAPHS[0]), *(dict(type="text", text=s) for s in lines)]
        return dict(type="column", children=children)

    @staticmethod
    def check_feedback(receipt, attempt, issue, available):
        feedback = receipt["feedback"]
        require(receipt["status"] == "rejected" and feedback["committed"] is False and feedback["attempt"] == attempt
                and feedback["retries_left"] == 4-attempt and feedback["issue"] == issue
                and "draft-line" not in str(receipt) and LONG_LINE not in str(receipt),
                "Wrong rejection feedback, retry budget or leaked draft")
        if issue == "invalid_request":
            require(receipt["error"] == issue and receipt["field"] == "text" and receipt["op_index"] == 0,
                    "Missing text field diagnostic on the first creation")
        else:
            fit = receipt["draft_fit"]
            require(receipt["issue"] == issue and receipt["action"] and fit["fits"] is False
                    and fit["available_vu"] == available and fit["excess_h"] == fit["measured_vu"][1]-available[1] > 0,
                    "Missing size diagnostic or correction hint")

    def decide(self, prompt, projection):
        require(prompt == CONTENT and projection["board"]["revision"] == 0,
                "Unexpected recipe prompt or starting scene")
        fit = projection["board"]["fit"]
        # Orbit leaves a 38 VU wide stationary slot to the right. Width
        # and height must describe the same usable rectangle.
        require(fit["stationary_vu"] == [38, 56] and fit["nodes_left"] == 24 and fit["marks_left"] == 1024
                and fit["area_left"] >= 38*56 and fit["text_bytes"] == 160 and fit["body_rows"] > 0
                and 0 < fit["title_cjk"] <= fit["body_cjk_per_row"] < len(CARD_LINES[0]),
                "Decision missing measured space or Chinese line budgets")
        self.server.fixture.content_fit = fit
        return {"action": "canvas", "goal": "default"}

    def execute(self, prompt, tools, request, ctx):
        test = self.server.fixture
        case = test.content_case
        step = len(test.events) - test.content_start
        stages = CONTENT_STEPS[case]
        require(prompt == CONTENT and step < len(stages), "Repeated recipe request")
        stage = stages[step]
        messages = request["messages"]
        system = messages[0]["content"]
        names = {entry["function"]["name"] for entry in request.get("tools", [])}
        phase = "final" if stage in ("recover", "confirm") else "initial" if not step else "tool"
        require(ctx["phase"] == phase and ctx["coverage"] == "board" and
                "task" not in ctx and "layout" not in ctx, "Wrong recipe phase or scope")
        board = ctx["board"]
        rows = {w.get("title"): w for w in board["windows"]}
        committed = stage == "confirm"
        require(board["frame_ready"] and board["complete"] and board["revision"] == int(committed)
                and len(rows) == len(board["windows"]) == 1 + int(committed)
                and rows["Orbit"]["bounds"] == test.orbit_bounds and rows["Orbit"]["protected"],
                "Unexpected recipe scene or Orbit moved")
        if phase != "final":
            require(board.get("fit") == test.content_fit, "Capacity changed before any recipe commit")
        require(all(line not in system for line in CARD_LINES) and GIVE_UP not in str(messages),
                "Draft text entered the system context or the discarded answer was replayed")
        require(system.count("[AIOS revise]") == int(stage == "corrected"),
                "Missing or repeated background correction after the premature answer")
        require(system.count("[AIOS text recovery]") == int(stage == "recover") and
                ("response_format" in request) == (stage == "recover"),
                "Missing or repeated structured text recovery")
        call = None
        if stage == "recover":
            reason = "no_apply" if case == "no_apply" else "size_limit"
            require(request["response_format"] == {"type": "json_object"} and not request.get("tools")
                    and not tools and reason in system and messages[1:] == [{"role": "user", "content": CONTENT}]
                    and all(value not in system for value in (CONTENT, FALSE_CLAIM, "draft-line", "[AIOS knowledge]")),
                    "Text recovery exposed tools, old messages or a discarded draft")
            answer = FALSE_CLAIM if case == "invalid" else json.dumps({"paragraphs": PARAGRAPHS}, ensure_ascii=False)
        elif stage == "inspect":
            require(not tools and "canvas_inspect" in names, "Missing initial recipe inspection")
            schema = next(t["function"]["parameters"] for t in request["tools"]
                          if t["function"]["name"] == "canvas_inspect")
            require("draft" in schema["properties"] and "draft" not in schema.get("required", []),
                    "Read-only draft measurement was not advertised as optional")
            call = "canvas_inspect", {"draft": self.column(CARD_LINES)} if case == "card" else {}
        else:
            attempts = sum(s in ("long_line", "oversized", "corrected") for s in stages[:step])
            require([t["tool_call_id"] for t in tools] == ["call_canvas_inspect"] + ["call_canvas_apply"]*attempts,
                    "Missing recipe receipt or repeated tool")
            inspected = json.loads(tools[0]["content"])
            require(inspected["status"] == "ok" and inspected["scene_rev"] == 0 and not inspected["ai_nodes"]
                    and inspected["layout"] == "fit" and inspected["options"]
                    and all(slot["revision"] == 0 for slot in inspected["options"])
                    and all(inspected[k] == test.content_fit[k] for k in ("nodes_left", "area_left", "marks_left")),
                    "Default inspection lost placement options, changed the scene or misstated the budget")
            if case == "card":
                fit = inspected["draft_fit"]
                require(fit["fits"] is True and fit["available_vu"] == test.content_fit["stationary_vu"]
                        and len(fit["measured_vu"]) == 2 and fit["excess_h"] == 0
                        and all(0 < n <= limit for n, limit in zip(fit["measured_vu"], fit["available_vu"]))
                        and len(fit["child_heights_vu"]) == 1+len(CARD_LINES) and fit["child_heights_vu"][1] == 6
                        and all(line not in str(inspected) for line in (PARAGRAPHS[0], *CARD_LINES)),
                        "Incorrect draft wrapping, dimensions or echoed text")
            else:
                require("draft_fit" not in inspected, "Draft measurement returned without a draft")
            if attempts and not committed:
                require("canvas_apply" in names and names <= {"canvas_inspect", "canvas_discover", "canvas_apply"},
                        "Correction lost the write opportunity or regained unrelated tools")
                issue = "invalid_request" if case == "card" and attempts == 1 else "size_limit"
                self.check_feedback(json.loads(tools[-1]["content"]), attempts, issue, test.content_fit["stationary_vu"])
            if stage == "claim":
                answer = FALSE_CLAIM
            elif stage == "give_up":
                answer = GIVE_UP
            elif stage == "confirm":
                receipt = json.loads(tools[-1]["content"])
                card = rows[PARAGRAPHS[0]]
                require(not names and receipt["status"] == "committed" and receipt["scene_rev"] == 1
                        and card["role"] == "content" and not card.get("obscured")
                        and card["bounds"][2:] == inspected["draft_fit"]["measured_vu"],
                        "Missing committed card or another write opportunity")
                test.card_bounds = card["bounds"]
                answer = "菜谱已显示。"
            else:
                require("canvas_apply" in names, "Recipe composition unavailable")
                # Each revision is distinct. Even 17 short rows exceed 56 VU.
                if stage == "oversized":
                    lines = [f"draft-line {n}" for n in range(20-attempts)]
                else:
                    lines = [LONG_LINE] if stage == "long_line" else CARD_LINES
                node = self.column(lines)
                call = "canvas_apply", dict(base_rev=inspected["scene_rev"], viewport_rev=inspected["viewport_rev"],
                                            catalog_rev=inspected["catalog_rev"], ops=[dict(kind="create", node=node)])
        test.events.append(stage)
        self.headers_for(200, "text/event-stream")
        if call:
            self.call(*call)
            self.event({}, "tool_calls")
        else:
            self.event({"content": answer}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


class BoardHandler(checks.ContextHandler):
    def decide(self, prompt, projection):
        """Script model choices from the current board. No guest keyword routing is needed."""
        test = self.server.fixture
        windows = projection.get("board", {}).get("windows", [])
        if prompt in (INVENTORY, DENY, KEEP_CLOCKS, KEEP_RECIPE, ORBIT):
            return {"action": "answer"}
        if prompt == PLAN:
            return {"action": "orbit_open", "site": "Orbit", "hostname": "example.org"}
        if prompt == TOOLBAR:
            return {"action": "canvas_layout"}
        if prompt == QUESTION:
            return {"action": "inspect" if test.shared else "answer"}
        if prompt == SHOW_RECIPE:
            return {"action": "canvas", "sizing": "exact"}
        if prompt in (CLOCK, TWO_CLOCKS):
            return {"action": "canvas", "goal": "live_time", "sizing": "fit"}
        if prompt in EDIT_QUESTIONS[:-1]:
            rows = {tuple(w["bounds"]): w for w in windows}
            selected = [rows[tuple(box)] for box in EDIT_TARGETS[EDIT_QUESTIONS.index(prompt)]]
            require(all(w["editable"] and not w.get("protected") and "ref" in w for w in selected),
                    "Decision missing a public edit candidate")
            return {"action": "canvas", "relation": "update", "targets": [w["ref"] for w in selected]}
        if prompt == REMOVE_IT:
            matches = [w for w in windows if w.get("selected")]
            require(len(matches) == int(bool(test.events)) and all(w["bounds"] == EDIT_CARD for w in matches),
                    "Missing selection or stale pointer in decision")
        elif prompt == EDIT_QUESTIONS[-1]:
            matches = [w for w in windows if w.get("mention") == 1]
            require(len(matches) == 1 and matches[0]["bounds"] == EDIT_CARD and matches[0]["manual"]
                    and "title" not in matches[0], "Dragged text not resolved privately in decision")
        elif prompt == DISMISS_CLOCKS:
            matches = [w for w in windows if w["role"] == "clock"]
            require(len(matches) in (0, 2), "Partial clock set at decision time")
        elif prompt == DISMISS:
            matches = [w for w in windows if w.get("title") == "MEMO"]
            require(bool(matches) == ("MEMO" in test.windows) and all(w["manual"] for w in matches),
                    "Wrong dragged memo at decision time")
        elif prompt in (REMOVE_RECIPE, DISMISS_NOTE, INVALID_CHOICE):
            rows = {w.get("title"): w for w in windows}
            require(all(label not in str(windows) for label in RECIPE_STEPS), "Switch labels leaked into decision")
            if prompt == INVALID_CHOICE:
                # A valid member cannot redeem a fabricated second member.
                return {"action": "dismiss", "targets": [rows[RECIPE_TITLE]["ref"], "d0_forged"]}
            if test.recipe_case in ("empty", "repeat"):
                require(set(rows) == ({"Orbit"} if test.recipe_case == "empty" else {"Orbit", "Memo"}),
                        "Decision reused a removed recipe")
                return {"action": "answer"}
            if prompt == DISMISS_NOTE:
                matches = [rows["Memo"]]
            else:
                require(rows[RECIPE_TITLE]["role"] == "controls" and rows[RECIPE_TITLE]["bounds"] == RECIPE_BOX
                        and not rows[RECIPE_TITLE].get("obscured"), "Missing recipe in the displayed frame")
                test.memo_ref = rows["Memo"]["ref"]
                matches = [rows[RECIPE_TITLE]]
        else:
            return super().decide(prompt, projection)
        return {"action": "dismiss", "targets": [w["ref"] for w in matches]} if matches else {"action": "answer"}

    def parallel(self, name, ids, arguments):
        calls = [dict(index=i, id=call_id, type="function",
                      function=dict(name=name, arguments=json.dumps(arguments[i])))
                 for i, call_id in enumerate(ids)]
        self.event({"role": "assistant", "tool_calls": calls}, "tool_calls")

    def recipe(self, prompt, tools, request, ctx):
        test = self.server.fixture
        case = test.recipe_case
        step = len(tools)
        require(prompt == {"create": SHOW_RECIPE, "deny": KEEP_RECIPE, "note": DISMISS_NOTE}.get(case, REMOVE_RECIPE)
                and ctx["coverage"] == "board" and "layout" not in ctx and "task" not in ctx,
                "Unexpected recipe question or scope")
        board = ctx["board"]
        windows = board["windows"]
        rows = {w.get("title"): w for w in windows}
        functions = {t["function"]["name"]: t["function"] for t in request.get("tools", [])}
        cards = case != "empty" and (case != "create" or step == 2)
        closed = case in ("repeat", "note") or (case == "close" and step == 1)
        note_closed = case == "note" and step == 1
        expected = {"Orbit": [2, 12, 117, 72]}
        if cards and not note_closed:
            expected["Memo"] = MEMO_BOX
            if not closed:
                expected[RECIPE_TITLE] = RECIPE_BOX
                require(rows[RECIPE_TITLE]["role"] == "controls", "Missing interactive recipe")
        require(board["revision"] == int(cards) + int(closed) + int(note_closed) and len(rows) == len(windows) and
                {title: w["bounds"] for title, w in rows.items()} == expected and rows["Orbit"]["protected"]
                and all(label not in str(board) for label in RECIPE_STEPS), "Stale frame or leaked switch labels")
        grant = not step and case in ("forged", "multiple", "stale", "close", "note")
        chosen = "Memo" if case == "note" else RECIPE_TITLE
        candidates = {title: w["dismiss_ref"] for title, w in rows.items() if "dismiss_ref" in w}
        require(("canvas_dismiss" in functions) == grant and ("dismiss_targets" in board) == grant and
                set(candidates) == ({chosen} if grant else set()), "Wrong execution grant after decision")
        call = None
        if case == "empty":
            answer = "No cards."
        elif case == "repeat":
            require(not tools and "dismiss_scope" not in board and test.running[1] == "answer",
                    "Repeat could retarget a remaining card")
            answer = "Already closed."
        elif case == "deny":
            # The model cannot close even a visible view after a negation.
            call = "canvas_dismiss", {}
        elif case == "create":
            if not tools:
                call = "canvas_inspect", {}
            elif len(tools) == 1:
                inspect = json.loads(tools[0]["content"])
                recipe = dict(type="window", x=122, y=9, w=36, h=54, state={}, children=[
                    dict(type="title", x=2, y=2, w=32, h=5, text=RECIPE_TITLE)])
                for i, label in enumerate(RECIPE_STEPS):
                    key = f"step{i}"
                    recipe["state"][key] = False
                    recipe["children"].append(dict(type="switch", x=2, y=8+i*6, w=32, h=5, text=label,
                        bindings={"value": "state." + key},
                        events={"changeRequested": dict(route="local", target=key, map="value")}))
                memo = dict(type="window", x=125, y=69, w=30, h=13, children=[
                    dict(type="title", x=2, y=1, w=26, h=5, text="Memo"),
                    dict(type="text", x=2, y=6, w=26, h=5, text="private-body")])
                call = "canvas_apply", dict(base_rev=inspect["scene_rev"], viewport_rev=inspect["viewport_rev"],
                    catalog_rev=inspect["catalog_rev"], ops=[dict(kind="create", node=n) for n in (recipe, memo)])
            else:
                receipt = json.loads(tools[-1]["content"])
                require(len(tools) == 2 and receipt["status"] == "committed" and
                        receipt["created_roots"] == 2, "Recipe setup rejected")
                answer = "Cards ready."
        elif grant:
            target = candidates[chosen]
            require(set(functions) == {"canvas_dismiss"} and board["dismiss_targets"] == [target],
                    "Only the decided window can be closed")
            schema = functions["canvas_dismiss"]["parameters"]
            targets = schema["properties"]["targets"]
            require(targets["minItems"] == targets["maxItems"] == 1 and targets["items"]["enum"] == [target]
                    and target not in test.recipe_refs, "Invalid or reused execution references")
            test.recipe_refs.add(target)
            if case == "forged":
                test.stale_ref = target
                target += "_forged"
            elif case == "stale":
                target = test.stale_ref
            # A decision candidate was visible, but never selected for execution.
            selected = [target, test.memo_ref] if case == "multiple" else [target]
            call = "canvas_dismiss", {"targets": selected}
        else:
            receipt = json.loads(tools[0]["content"])
            require(step == 1 and not functions and tools[0]["tool_call_id"] == "call_canvas_dismiss",
                    "Extra removal attempt or missing recipe receipt")
            if closed:
                require(receipt["status"] == "committed" and board["dismissal"] == "verified"
                        and board["dismissed_count"] == 1, "Recipe removal was not verified")
                answer = "Memo closed." if note_closed else "Recipe closed."
            else:
                require(receipt["status"] == "rejected" and "dismissal" not in board,
                        "Invalid semantic dismissal was accepted")
                answer = "Nothing closed."
        test.events.append((case, step))
        self.headers_for(200, "text/event-stream")
        if call:
            self.call(*call)
            self.event({}, "tool_calls")
        else:
            self.event({"content": answer}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")

    def edit(self, prompt, tools, request, ctx):
        test = self.server.fixture
        board = ctx["board"]
        if prompt == REMOVE_IT:
            windows = board["windows"]
            require(not tools and ctx["phase"] == "initial" and board["revision"] == test.edit_revision,
                    "Stale pointer context")
            require(len(windows) == 3 and {w["role"]: w["bounds"] for w in windows} ==
                    {"browser": test.orbit_bounds, "clock": EDIT_CLOCK, "content": EDIT_CARD},
                    "Missing windows after focus change")
            if not test.events:
                require(test.running[1] == "answer" and "dismiss_scope" not in board and
                        "dismiss_targets" not in board and not any(
                            w.get("selected") or w.get("dismissible") or "dismiss_ref" in w for w in windows),
                        "Orbit click left a native selection or dismissal grant")
                answer = "Which window?"
            else:
                card = next(w for w in windows if w["role"] == "content")
                require(test.events == [REMOVE_IT] and card["dismissible"]
                        and board["dismiss_targets"] == [card["dismiss_ref"]]
                        and [t["function"]["name"] for t in request["tools"]] == ["canvas_dismiss"],
                        "A click did not grant dismissal of the selected card alone")
                # A grant is not a command. Leave the card for subsequent edit tests.
                answer = "No change."
            test.events.append(REMOVE_IT)
            self.headers_for(200, "text/event-stream")
            self.event({"content": answer}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        question, step = test.edit_question, len(tools)
        dismiss = question == 3
        calls = EDIT_CALLS[question]
        final = step == calls
        require(prompt == EDIT_QUESTIONS[question] and step <= calls and ctx["coverage"] == "board"
                and "layout" not in ctx and "task" not in ctx and
                ctx["phase"] == ("initial" if not step else "final" if final else "tool"),
                "Unexpected edit scope or phase")
        rows = {tuple(w["bounds"]): w for w in board["windows"]}
        orbit = rows[tuple(test.orbit_bounds)]
        clock = rows[tuple(EDIT_CLOCK)]
        card = rows.get(tuple(EDIT_CARD))
        expected = set() if dismiss or final else {tuple(box) for box in EDIT_TARGETS[question]}
        require({box for box, row in rows.items() if row.get("edit_target") is True} == expected,
                "Wrong edit target set or stale grant")
        require(board["revision"] == test.edit_revision + int(final) and
                len(rows) == len(board["windows"]) == 3 - int(dismiss and final) and
                orbit["title"] == "Orbit" and orbit["protected"] and not orbit.get("editable") and
                clock["role"] == "clock" and clock["title"] == EDIT_TITLES[question + int(final)]
                and clock["editable"] and not clock.get("protected"),
                "Stale edit context, changed Orbit, moved or replaced clock")
        if not (dismiss and final):
            require(card and not card.get("obscured") and card["manual"] and
                    card["position_locked"] and card["editable"] and
                    not card.get("protected") and "title" not in card and card["role"] == "content",
                    "Dragged private text was exposed or made read-only")
            if not final and question != 1:
                require(card.get("mention") == 1, "Missing private text match")
        names = {entry["function"]["name"] for entry in request.get("tools", [])}
        if final:
            receipt = json.loads(tools[-1]["content"])
            require(not names and receipt["status"] == "committed" and "dismiss_targets" not in board,
                    "Missing edit commit or extra permissions")
            if dismiss:
                require(not card and board["dismissal"] == "verified" and board["dismissed_count"] == 1,
                        "Wrong window closed or unverified dismissal")
            else:
                require(receipt["scene_rev"] == board["revision"], "Wrong edit revision")
        elif dismiss:
            require(names == {"canvas_dismiss"} and card.get("dismissible") and
                    board["dismiss_targets"] == [card["dismiss_ref"]] and
                    not clock.get("dismissible") and not orbit.get("dismissible"),
                    "Bad scope for removal of a short text view")
        else:
            require({"canvas_inspect", "canvas_apply"} <= names and
                    not ({"canvas_dismiss", "canvas_layout"} & names), "Wrong edit tools")
            if step:
                inspect = json.loads(tools[0]["content"])
                require(tools[0]["tool_call_id"] == "call_canvas_inspect" and
                        inspect["status"] == "ok" and inspect["scene_rev"] == test.edit_revision and
                        inspect["ai_nodes_scope"] == "editable_only" and "occupied" not in inspect,
                        "Wrong edit inspection")
                nodes = inspect["ai_nodes"]
                roots = {tuple(n["bounds"][k] for k in ("x", "y", "w", "h")): n
                         for n in nodes if not n["parent"]}
                note = roots[tuple(EDIT_CARD)]
                face = roots[tuple(EDIT_CLOCK)]
                ids = {n["id"] for n in nodes}
                require(len(nodes) == len(ids) == 4 and len(roots) == 2 and
                        all("text" not in n for n in nodes) and note["type"] == "text" and
                        note["manual"] and note["text_source"] == "literal" and
                        (question == 0 or note.get("style") == "strong"),
                        "Missing editable root, lost style or leaked body")
                children = [n for n in nodes if n["parent"] == face["id"]]
                titles = [n for n in children if n.get("style") == "heading"]
                require(len(titles) == 1 and titles[0]["text_source"] == "literal" and
                        any(n["text_source"] == "timeA.hms" for n in children),
                        "Missing editable heading or clock source")
                title = titles[0]["id"]
                if step == 1:
                    require(test.edit_ids.isdisjoint(ids), "Reused an edit alias from an earlier turn")
                    test.edit_ids.update(ids)
                    if question == 1:
                        test.previous_title = title
                ops = []
                if question == 0 and step == 1:
                    # The clock heading is visible and has a valid alias from
                    # this inspection. This turn only selected the note.
                    ops.append(dict(kind="patch", target=title, set=dict(text="Other")))
                elif question != 1:
                    ops.append(dict(kind="patch", target=note["id"],
                                    set=dict(text="yo", style="strong") if not question else dict(text="hi")))
                if question:
                    # Inject a stale final reference. Neither edit may commit.
                    target = test.previous_title if question == 2 and step == 1 else title
                    ops.append(dict(kind="patch", target=target, set=dict(text=EDIT_TITLES[question+1])))
                if step == 2:
                    rejected = json.loads(tools[-1]["content"])
                    require(rejected["status"] == "rejected" and rejected["error"] == "invalid_or_stale_target",
                            "Unselected root or expired alias was not rejected")
                args = {k: inspect[k] for k in ("viewport_rev", "catalog_rev")}
                args.update(base_rev=inspect["scene_rev"], ops=ops)
        test.events.append((question, step))
        self.headers_for(200, "text/event-stream")
        if final:
            self.event({"content": "Closed." if dismiss else "Edited."}, "stop")
        else:
            if dismiss:
                self.call("canvas_dismiss", {"targets": board["dismiss_targets"]})
            elif not step:
                self.call("canvas_inspect", {})
            else:
                self.call("canvas_apply", args)
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")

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
        require("canvas_dismiss" not in names and "canvas_layout" not in names and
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
        if step == "report":
            require(ctx["phase"] == "final" and not tools and not request.get("tools")
                    and len(request["messages"]) == 2 and "[AIOS receipt]" in request["messages"][0]["content"]
                    and board["dismissal"] == "verified" and board["dismissed_count"] == 2
                    and board["revision"] == test.dismiss_revision + 1, "Reporting regained tools or lost evidence")
            test.events.append(step)
            self.headers_for(200, "text/event-stream")
            self.event({"content": "Both clocks closed."}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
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
                require(rows["Clock"]["manual"] and rows["Clock"]["position_locked"] and
                        rows["Clock"]["editable"] and not rows["Clock"].get("protected"),
                        "Missing manual placement or edit capability")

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
        if step == "closed":
            self.event({"content": "<｜｜DSML｜｜function_calls>"}, "stop")
        elif step == "parallel":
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
        require("canvas_layout" not in names, "Clock request received application layout access")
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
        require([f["name"] for f in functions] == ([] if tools else ["canvas_layout"]),
                "Unexpected layout permissions")
        browsers = [w for w in board["windows"] if w["role"] == "browser"]
        require(len(browsers) == 1 and browsers[0]["title"] == browsers[0]["layout_provider"] == "Orbit" and
                browsers[0]["protected"] and browsers[0]["bounds"] == test.orbit_bounds and
                browsers[0]["viewport_vu"] == [116, 66] and
                all("title" not in w for w in board["windows"] if w["role"] != "browser"),
                "Wrong toolbar target or unrelated window names")
        expected = {"left": "bottom", "reject": "left"}.get(case)
        if tools and case != "reject":
            expected = case
        require(browsers[0].get("scene") == (orbit_ui_plan(expected) if expected else None),
                "Wrong control geometry or a rejected layout replaced the previous frame")
        if tools:
            require(case != "clarify" and len(tools) == 1 and
                    tools[0]["tool_call_id"] == "call_canvas_layout", "Unexpected layout receipt")
            receipt = json.loads(tools[0]["content"])
            require(browsers[0]["toolbar"] == "custom" and browsers[0]["controls_displayed"] is True,
                    "Custom controls were not displayed")
            if case == "reject":
                require(receipt["status"] == "rejected" and "feedback" not in receipt,
                        "Layout with a navigation field was not rejected atomically")
            else:
                require(receipt["status"] == "committed" and receipt["layout"] == "custom"
                        and receipt["navigation"] is False,
                        "Missing layout commit or displayed controls")
        else:
            check_layout_schema(functions[0]["parameters"])
        test.events.append("layout-final" if tools else "layout-initial")
        self.headers_for(200, "text/event-stream")
        if tools or case == "clarify":
            self.event({"content": TOOLBAR_REPLIES[case]}, "stop")
        else:
            args = orbit_ui_plan("bottom" if case == "reject" else case)
            if case == "reject":
                args["open"] = "targetA"
            self.call("canvas_layout", args)
            self.event({}, "tool_calls")
        self.wfile.write(b"data: [DONE]\n\n")

    def execute(self, prompt, tools, request, ctx):
        if prompt not in (QUESTION, INVENTORY, DISMISS, DENY, ORBIT, PLAN, TOOLBAR, CLOCK,
                          DISMISS_CLOCKS, KEEP_CLOCKS, TWO_CLOCKS, REMOVE_IT, *EDIT_QUESTIONS,
                          SHOW_RECIPE, REMOVE_RECIPE, KEEP_RECIPE, DISMISS_NOTE):
            return super().execute(prompt, tools, request, ctx)
        test = self.server.fixture
        messages = request["messages"]
        system = messages[0]["content"]
        board = ctx["board"]
        require(board["complete"] and board["frame_ready"], "Unconfirmed window list")
        if test.recipe:
            return self.recipe(prompt, tools, request, ctx)
        if test.edit:
            return self.edit(prompt, tools, request, ctx)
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
            require(len(board["windows"]) == 3 and "Clock" not in str(board), "Wrong planner scope")
            require(any(w.get("title") == "Orbit" and w["role"] == "browser" for w in board["windows"]),
                    "Planner missing the browser")
            test.events.append("board")
            self.headers_for(200, "text/event-stream")
            self.event({"content": '{"ui":null,"open":null}'}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        require("response_format" not in request and
                (test.running[1] != "answer" or "board.windows" in system),
                "Board question routed to the wrong execution prompt")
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
            require(memo["bounds"] == [131, 60, 27, 24] and memo["manual"] and memo["position_locked"]
                    and memo["editable"] and not memo.get("protected")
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
                    and view["protected"] and view["editable"] and not view.get("selected"),
                    "Wrong visibility or rights")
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
                roots = [n for n in receipt["ai_nodes"] if not n["parent"]]
                require(len(roots) == 3 and sum(bool(n.get("manual")) for n in roots) == 2 and
                        "occupied" not in receipt and "private-body" not in tools[-1]["content"],
                        "Missing editable nodes or exposed non-public text")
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

    def command(self, line, *tokens, timeout=45):
        data = self.wait(self.send(line), b"AIOS > ", timeout=timeout)
        for token in tokens:
            require(token.encode() in data, "Missing " + token + " " + repr(self.fixture.errors))
        return data


def check_toolbar(console, monitor, fixture):
    run = console.command

    def state(layout):
        bound = int(layout != "none")
        status = run("ai orbit status").decode().split()
        require({"mode=A", "layout=" + layout, f"bound={bound}", f"displayed={bound}",
                 "actions=0", "document=0", "shown_document=0"} <= set(status),
                "Unexpected navigation or binding state for " + layout)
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
        require(state("custom" if calls else "none") == original, "Toolbar change altered the whiteboard")
        if calls:
            # The moved content starts at (4,184) px. The two model scenes
            # put a teal panel at y=57 or y=0 VU, then a white address field.
            rgb = frame(monitor)
            for side, y in (("bottom", 184 + 57*8), ("left", 184)):
                def row(dy):
                    offset = ((y + dy) * monitor.width + 60) * 3
                    return rgb[offset:offset + 144*3]
                visible = (row(4).count(bytes.fromhex("00746c")) >= 130 and
                           row(13).count(b"\xff\xff\xff") >= 130 and
                           row(58).count(b"\xff\xff\xff") >= 130)
                require(visible == (side == ("left" if case == "reject" else case)),
                        "Wrong address bar pixels for " + case)


def check_orbit_ui(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    monitor.move(16, 16)
    fixture.orbit_bounds = [2, 12, 117, 72]
    fixture.ui_previous = "none"
    mode = "B" if fixture.prefab else "A"

    def state(layout):
        status = set(run("ai orbit status").decode().split())
        bound = int(layout != "none")
        require({"mode=" + mode, "layout=" + layout, f"bound={bound}", f"displayed={bound}",
                 "actions=0", "document=0", "shown_document=0"} <= status,
                "Layout did not reach the frame or triggered navigation")
        canvas = inspect_canvas(run)
        require(canvas["browser"] == dict(state="visible", protected=True, bounds=fixture.orbit_bounds)
                and canvas["scene_rev"] == 0 and not canvas["ai_nodes"],
                "Orbit layout touched the outer frame or native whiteboard")

    def sample(x, y, w=1, h=1):
        # Content starts at (2.5, 17) VU. Sample half a VU inside each x cell.
        return window_pixels(monitor, rgb, (3+x, 17+y, w, h))

    state("none")
    for case, (question, reply) in fixture.ui_cases.items():
        fixture.ui_case = case
        start = len(fixture.events)
        if case == "open":
            run("ask " + ORBIT_OPEN, reply)
            run("ai status", "last_requests=4", "last_tools=0", "last_commits=0", "feedback_rounds=2",
                "action=orbit_open")
            require(fixture.events == [("open", "initial"), ("open", "tool"), ("open", "tool")] and not fixture.errors,
                    "Expected two corrections before the declined navigation")
            state("none")
            continue
        if case == "describe":
            run("ask " + question, reply, "AI done. tools=0")
            run("ai status", "last_requests=2", "last_tools=0", "last_commits=0", "action=answer")
            require(fixture.events[start:] == [(case, "initial")] and not fixture.errors,
                    "Address question triggered extra model calls")
            state("custom")
            rgb = frame(monitor)
            require(sample(7, 3, 36, 3) == draft, "Read-only question altered the local draft")
            continue
        calls = 2 if case == "repair" else 1
        serial = run("ask " + question, reply, f"AI done. tools={calls}")
        phases = ["initial"] + ["tool"]*(calls-1) + ["final"]
        require(fixture.events[start:] == [(case, phase) for phase in phases] and not fixture.errors
                and serial.count(reply.encode()) == 1 and b"[presentation=" not in serial,
                "Missing layout reply or unexpected retry")
        run("ai status", f"last_requests={calls+2}", f"last_tools={calls}", f"last_applies={calls}",
            f"last_commits={int(case not in REJECTED_LAYOUTS)}", f"feedback_rounds={calls-1}", "local_receipt=0",
            "action=canvas_layout")
        state(LIGHT_CASES.get(case, case if case in ("compact", "normal") else "custom"))
        rgb = frame(monitor)
        if case == "custom":
            hint = sample(7, 3, 36, 3)
            monitor.click(240, 172)
            for key in ORBIT_DRAFT:
                monitor.key(key)
            monitor.move(16, 16)
            state("custom")
            rgb = frame(monitor)
            draft = sample(7, 3, 36, 3)
            require(draft != hint, "The custom address field did not accept keyboard input")
        if case in ("custom", "style", "repair", "reject"):
            y = 57 if case in ("repair", "reject") else 0
            accent = bytes.fromhex("2159da" if case == "custom" else "00746c")
            require(sample(113, y+3) == bytes.fromhex("101d31")*64
                    and sample(80, y+3) == accent*64
                    and sample(84, y+2, 15, 5).count(accent) > 2000
                    and sample(7, y+3, 36, 3) == draft
                    and sample(80, 3 if y else 60) == b"\xff"*192,
                    "Missing panel, active Go button, draft or expected position in " + case)
            if case == "repair":
                repaired = sample(0, 0, 115, 65)
            elif case == "reject":
                require(sample(0, 0, 115, 65) == repaired, "Forbidden open partially changed the browser")
        elif case == "page":
            require(all(sample(1, y, 112, 7) == b"\xff"*(112*7*64*3) for y in (1, 58)),
                    "Removing the controls left visible toolbar pixels")
        elif case == "group":
            require(sample(7, 4) == bytes.fromhex("b12c59")*64
                    and sample(20, 9) == bytes.fromhex("2159da")*64
                    # Low-contrast teal text on ink must become readable.
                    and sample(20, 2, 17, 6).count(bytes.fromhex("101d31")) > 2000
                    and sample(20, 2, 17, 6).count(bytes.fromhex("ffffff")) > 10
                    and sample(6, 33, 6, 6).count(b"\xff\xff\xff") < 300
                    and sample(18, 34, 6, 6) == b"\xff"*(6*6*64*3),
                    "Missing conditional ellipse, group offset, text, line or overlaid control")
        elif case in LIGHT_CASES:
            height = {"daily": 58, "dense": 46, "reading": 38}[case]
            def row(y):
                i = ((17*8+y)*monitor.width+200)*3
                return rgb[i:i+3*600]
            require(row(0) != b"\xff"*1800 and row(height-1) != row(0)
                    and row(height)==b"\xff"*1800, "Wrong responsive preset height")
        elif case in ("compact", "normal"):
            height = 6 if case == "compact" else 7
            require(sample(30, 0, 40) == bytes.fromhex("f4f7fb")*(40*64)
                    and sample(75, 2, 10, 2) == b"\xff"*(10*2*64*3)
                    and sample(30, height, 40) == b"\xff"*(40*64*3)
                    and sample(30, 57, 40) == b"\xff"*(40*64*3),
                    "Missing full navigation prefab or old embedded bar survived")
        else:
            require(sample(30, 57, 40) == bytes.fromhex("f4f7fb")*(40*64)
                    and sample(75, 60, 10, 2) == b"\xff"*(10*2*64*3)
                    and sample(30, 0, 40) == b"\xff"*(40*64*3), "Wrong embedded navigation or page pixels")
            if case == "embedded":
                embedded = sample(0, 0, 115, 65)
            else:
                require(sample(0, 0, 115, 65) == embedded, "Denied edit changed the embedded layout")
        if case not in REJECTED_LAYOUTS:
            fixture.ui_previous = case
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")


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


def check_recipe(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    fixture.recipe_refs = set()
    fixture.recipe_case = "empty"
    run("ask " + REMOVE_RECIPE, "No cards.", "AI done. tools=0")
    monitor.move(16, 16)
    blank = frame(monitor)
    fixture.recipe_case = "create"
    run("ask " + SHOW_RECIPE, "[canvas_inspect ok]", "[canvas_apply committed]", "Cards ready.",
        "AI done. tools=2", "presentation=shown evidence=verified")
    before = inspect_canvas(run)
    rgb = frame(monitor)
    card, memo = (window_pixels(monitor, rgb, box) for box in (RECIPE_BOX, MEMO_BOX))
    require(card != window_pixels(monitor, blank, RECIPE_BOX) and memo != window_pixels(monitor, blank, MEMO_BOX),
            "Missing recipe or memo pixels")

    for case in ("deny", "forged", "multiple", "stale"):
        fixture.recipe_case = case
        if case == "deny":
            run("ask " + KEEP_RECIPE, "AI error: unexpected_tools")
        else:
            run("ask " + REMOVE_RECIPE, "[canvas_dismiss rejected]", "Nothing closed.", "AI done. tools=1")
        run("ai status", "last_commits=0")
        rgb = frame(monitor)
        require(inspect_canvas(run) == before and window_pixels(monitor, rgb, RECIPE_BOX) == card and
                window_pixels(monitor, rgb, MEMO_BOX) == memo, "Rejected dismissal changed a window")

    run("ask " + INVALID_CHOICE, "AI error: invalid_decision", "requests=1 tools=0")
    run("ai status", "last_requests=1", "last_tools=0", "last_commits=0")
    require(fixture.pending == (INVALID_CHOICE, "dismiss") and inspect_canvas(run) == before,
            "A fabricated decision reached execution or changed the frame")
    fixture.pending = None

    # Toggle the first step. At 8 px/VU the left end of its track turns blue.
    fixture.recipe_case = "close"
    offset = console.serial.offset()
    monitor.click(126*8, 156)
    console.wait(offset, b"CP local event=", b"type=switch")
    monitor.move(16, 16)
    active = inspect_canvas(run)
    i = (156*monitor.width + 126*8)*3
    require(active["scene_rev"] == before["scene_rev"] and active["display_input"] > before["display_input"]
            and rgb[i:i+3] == b"\xff\xff\xff" and frame(monitor)[i:i+3] == b"\x31\x5e\xee",
            "Switch click failed to update local input or visible state")
    start = len(fixture.events)
    keyboard_dismiss(run, monitor, fixture, REMOVE_RECIPE)
    after = inspect_canvas(run)
    rgb = frame(monitor)
    require(not fixture.errors and fixture.events[start:] == [("close", 0), ("close", 1)]
            and len(fixture.events) == 13 and after["scene_rev"] == before["scene_rev"] + 1
            and after["browser"] == before["browser"] and
            window_pixels(monitor, rgb, RECIPE_BOX) == window_pixels(monitor, blank, RECIPE_BOX)
            and window_pixels(monitor, rgb, MEMO_BOX) == memo, "Wrong window removed, repeated call or changed Memo")
    fixture.recipe_case = "repeat"
    run("ask " + REMOVE_RECIPE, "Already closed.", "AI done. tools=0")
    run("ai status", "last_requests=2", "last_tools=0", "last_commits=0", "local_receipt=0")
    require(fixture.events[-1] == ("repeat", 0) and len(fixture.events) == 14 and not fixture.errors and
            inspect_canvas(run) == after and window_pixels(monitor, frame(monitor), MEMO_BOX) == memo,
            "Repeat changed Memo or Orbit")
    # Express the intent without a legacy removal command or the English title.
    fixture.recipe_case = "note"
    run("ask " + DISMISS_NOTE, "[canvas_dismiss committed]", "Memo closed.", "AI done. tools=1")
    run("ai status", "last_requests=3", "last_tools=1", "last_commits=1", "dismissal=verified")
    empty = inspect_canvas(run)
    require(empty["scene_rev"] == after["scene_rev"] + 1 and empty["browser"] == before["browser"] and
            window_pixels(monitor, frame(monitor), MEMO_BOX) == window_pixels(monitor, blank, MEMO_BOX) and
            fixture.events[-2:] == [("note", 0), ("note", 1)], "Cross-language decision missed the memo")
    run("ai orbit status", "actions=0", "document=0", "shown_document=0")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")


def window_pixels(monitor, rgb, bounds):
    x, y, w, h = (v*8 for v in bounds)
    return b"".join(rgb[(row*monitor.width + x)*3:(row*monitor.width + x+w)*3] for row in range(y, y+h))


def scene_summary(scene):
    # Larger serial replies retain type counts and up to three root boxes.
    if scene.get("truncated"):
        counts = scene["public_types"]
        bounds = scene["root_bounds"]
    else:
        counts = Counter(node["type"] for node in scene["ai_nodes"])
        bounds = [node["bounds"] for node in scene["ai_nodes"] if node["parent"] == 0]
    return counts, {tuple(b[k] for k in ("x", "y", "w", "h")) for b in bounds}


def keyboard_dismiss(run, monitor, fixture, question, covered=None):
    start = len(fixture.events)
    monitor.key("slash")
    for char in question:
        monitor.key("spc" if char == " " else char)
    if covered is not None:
        require(window_pixels(monitor, frame(monitor), EDIT_CARD) != covered, "Input bar did not cover the note")
    monitor.key("ret")
    end = time.monotonic() + 20
    while len(fixture.events) != start + 2 or b"turn=active" in run("ai status"):
        require(not fixture.errors and time.monotonic() < end,
                "Keyboard dismissal failed " + repr(fixture.errors))
        time.sleep(.1)
    run("ai status", "last_requests=3", "last_tools=1", "last_commits=1",
        "last_outcome=done", "local_receipt=0", "dismissed_count=1 dismissal=verified")


def check_edits(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    fixture.orbit_bounds = [2, 12, 117, 72]
    fixture.edit_ids = set()
    clock = dict(type="window", x=125, y=21, w=27, h=18, children=[
        dict(type="title", x=2, y=2, w=23, h=5, text="Clock"),
        dict(type="text", x=2, y=9, w=23, h=5, bindings={"text": "timeA.hms"})])
    note = dict(type="text", x=122, y=75, w=8, h=9, text="hi")

    def pixels(rgb, bounds):
        return window_pixels(monitor, rgb, bounds)

    blank = pixels(frame(monitor), EDIT_CARD)
    install_windows(console, monitor, [clock, note], [])
    drag_window(console, monitor, note["x"], note["y"], EDIT_CARD[0]-note["x"], EDIT_CARD[1]-note["y"])
    monitor.move(16, 16)
    scene = inspect_canvas(run)
    rgb = frame(monitor)
    selected_pixels = previous = pixels(rgb, EDIT_CARD)
    heading = pixels(rgb, [127, 23, 23, 5])
    require(scene["scene_rev"] == 2 and previous != blank, "Setup or drag failed")

    # Clicking the blank browser surface changes focus without moving Orbit.
    # Submit over serial so no additional pointer event can clear a stale selection.
    selected = run("ai context status", "selected=").split(b"selected=")[1].split()[0]
    require(selected.isdigit() and int(selected), "Dragging the note did not select it")
    run("ai layout list", f"{int(selected)}@{EDIT_CARD[0]},{EDIT_CARD[1]}(manual)")
    monitor.click(45*8, 40*8)
    run("ai context status", "selected=0")
    previous = pixels(frame(monitor), EDIT_CARD)
    # Selection adds the corner close control. Check the rest of the card
    # byte-for-byte, then compare each subsequent state to its own baseline.
    def content(p):
        stride = EDIT_CARD[2]*8*3
        return b"".join(p[y*stride:y*stride+(stride-32*3 if y<32 else stride)]
                        for y in range(EDIT_CARD[3]*8))
    require(previous != selected_pixels and content(previous) == content(selected_pixels),
            "Selection did not show a close button or disturbed the note")
    fixture.edit_revision = scene["scene_rev"]
    run("ask " + REMOVE_IT, "Which window?", "AI done. tools=0")
    run("ai status", "last_requests=2", "last_tools=0", "last_commits=0")
    after = inspect_canvas(run)
    rgb = frame(monitor)
    require(fixture.events == [REMOVE_IT] and after["scene_rev"] == scene["scene_rev"] and
            after["browser"] == scene["browser"] and pixels(rgb, EDIT_CARD) == previous and
            pixels(rgb, [127, 23, 23, 5]) == heading, "Ambiguous dismissal changed the board")
    monitor.click((EDIT_CARD[0]+4)*8, (EDIT_CARD[1]+4)*8)
    monitor.move(16, 16)  # Keep the software pointer outside the pixel sample.
    run("ai context status", "selected=" + selected.decode())
    require(pixels(frame(monitor), EDIT_CARD)==selected_pixels, "The selected close control did not return")
    run("ask " + REMOVE_IT, "No change.", "AI done. tools=0")
    run("ai status", "last_requests=2", "last_tools=0", "last_commits=0")
    require(fixture.events == [REMOVE_IT, REMOVE_IT], "Unexpected selection request count")
    require(inspect_canvas(run)["scene_rev"] == scene["scene_rev"], "Dismissal ran without a model call")
    require(content(pixels(frame(monitor), EDIT_CARD)) == content(previous), "Selection changed the contents of the card")
    monitor.click(136*8, 60*8)

    for i, question in enumerate(EDIT_QUESTIONS):
        fixture.edit_question = i
        fixture.edit_revision = scene["scene_rev"]
        start = len(fixture.events)
        if i == 3:
            # Place the last request through the UI. The expanded draft
            # covers the note, but must not obscure it in the submitted frame.
            keyboard_dismiss(run, monitor, fixture, question, previous)
        else:
            attempts = EDIT_CALLS[i] - 1
            response = run("ask " + question, "[canvas_inspect ok]", "[canvas_apply committed]",
                           "Edited.", f"AI done. tools={1+attempts}", "presentation=shown evidence=verified")
            require(response.count(b"[canvas_apply rejected]") == attempts-1 and
                    response.count(b"[canvas_apply committed]") == 1, "Repeated or partial edit")
            run("ai status", f"last_requests={3+attempts}", f"last_applies={attempts}", "last_commits=1",
                f"presentation=shown evidence=verified matched={1+int(i == 2)}")
        require(fixture.events[start:] == [(i, n) for n in range(EDIT_CALLS[i]+1)],
                "Wrong edit tool sequence")
        after = inspect_canvas(run)
        require(after["scene_rev"] == scene["scene_rev"] + 1 and after["browser"] == scene["browser"],
                "Edit was split or moved Orbit")
        rgb = frame(monitor)
        card = pixels(rgb, EDIT_CARD)
        title = pixels(rgb, [127, 23, 23, 5])
        require((card != previous) == (i != 1) and (card == blank) == (i == 3) and
                (title != heading) == (i in (1, 2)), "Wrong card or heading pixels after edit")
        previous, heading, scene = card, title, after

    # Renaming a clock must preserve the live binding.
    digits = pixels(rgb, [127, 30, 23, 5])
    end = time.monotonic() + 6
    while pixels(frame(monitor), [127, 30, 23, 5]) == digits:
        require(time.monotonic() < end, "Clock stopped ticking after edits")
        time.sleep(.25)
    status = run("ai orbit status").decode().split()
    require({"layout=none", "bound=0", "actions=0", "document=0", "shown_document=0"} <= set(status),
            "Native edit changed Orbit")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")
    require(not fixture.errors and len(fixture.events) == 15, "Unexpected edit traffic")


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
    run("ai status", "last_requests=3", "last_tools=1", "last_commits=0")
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
        run("ai status", "last_requests=4" if calls == 1 else "last_requests=3",
            f"last_tools={calls}", "last_applies=1", "last_commits=1", "local_receipt=0")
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
    run("ai status", "last_requests=4", "last_tools=3", "last_applies=1", "last_commits=1",
        "last_apply=committed", "presentation=shown evidence=verified matched=2")
    created = inspect_canvas(run)
    old_types, old_boxes = scene_summary(after)
    types, current_boxes = scene_summary(created)
    boxes = current_boxes - old_boxes
    require(created["scene_rev"] == fixture.create_revision + 1 and sum(types.values()) == sum(old_types.values()) + 6 and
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
    run("ai status", "last_issue=" + fixture.clock_case, "last_requests=5",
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


def check_content(console, monitor, fixture):
    run = console.command
    run("ai on", "Cloud on:")
    run("ai context default", "Default context policy restored.")
    before = inspect_canvas(run)
    require(before["scene_rev"] == 0 and not before["ai_nodes"] and
            before["browser"] == dict(state="visible", bounds=[2, 12, 117, 72], protected=True),
            "Expected an empty WA canvas next to Orbit")
    fixture.orbit_bounds = before["browser"]["bounds"]
    monitor.move(16, 16)
    for case, steps in CONTENT_STEPS.items():
        fixture.content_case = case
        fixture.content_start = len(fixture.events)
        response = run("ask " + CONTENT, "[canvas_inspect ok]")
        require(not fixture.errors and tuple(fixture.events[fixture.content_start:]) == steps,
                "Unexpected text recovery sequence")
        require(all(token.encode() not in response for token in (FALSE_CLAIM, GIVE_UP, LONG_LINE, "paragraphs", "draft-line")),
                "Untrusted success, discarded answer, raw JSON or draft reached the user")
        commits = int(case == "card")
        rejected = steps.count("oversized") + steps.count("long_line")
        attempts = commits + rejected
        require(response.count(b"[canvas_apply rejected]") == rejected
                and response.count(b"[size_limit]") == steps.count("oversized")
                and response.count(b"[invalid_request]") == steps.count("long_line")
                and response.count(b"[canvas_apply committed]") == commits, "Unexpected drawing or retry")
        status = run("ai status", "action=canvas", "decisions=1", f"last_requests={1+len(steps)}",
                     f"last_tools={1+attempts}", f"last_applies={attempts}", f"last_commits={commits}",
                     f"preflights={int(case == 'card')}", "first_apply=rejected" if attempts else "first_apply=none",
                     f"blocked_applies={rejected}", f"feedback_rounds={min(3, rejected)}")
        after = inspect_canvas(run)
        if not commits:
            reason = b"size_limit" if rejected else b"no_apply"
            require(after == before and b"presentation=not_submitted" in status and b"evidence=" + reason in status,
                    "Failed content request changed the scene or lost its reason")
            if case == "invalid":
                require(b"text_recovery=failed" in status and b"local_receipt=1" in status,
                        "Ordinary prose was accepted as structured content")
            else:
                require(b"text_recovery=shown" in status and b"local_receipt=0" in status
                        and all(response.count(line.encode()) == 1 for line in PARAGRAPHS),
                        "Valid cloud paragraphs lost or duplicated after a failed drawing")
            continue
        types, roots = scene_summary(after)
        require(b"presentation=shown evidence=verified" in status and b"text_recovery=shown" not in status
                and after["scene_rev"] == 1 and after["browser"] == before["browser"]
                and types == {"column": 1, "text": 1+len(CARD_LINES)}, "Missing narrow card or changed Orbit")
        x, y, w, h = fixture.card_bounds
        require(roots == {tuple(fixture.card_bounds)} and x >= fixture.orbit_bounds[0]+fixture.orbit_bounds[2]
                and x+w <= 160 and y+h <= 100, "Wrong card bounds or overlap with Orbit")
        # At 8 px/VU two wrapped 16 px lines have 24 px centre spacing.
        # Count visible text bands, bridging short gaps inside the glyphs.
        pixels = window_pixels(monitor, frame(monitor), fixture.card_bounds)
        stride = w*8*3
        bands = []
        previous = -10
        for row in range(h*8):
            ink = sum(channel < 190 for channel in pixels[row*stride:(row+1)*stride:3])
            if ink < 5:
                continue
            if row-previous > 5:
                bands.append(0)
            bands[-1] += ink
            previous = row
        require(len(bands) == len(CARD_LINES)+2 and min(bands) > 24,
                "Missing heading, wrapped ingredient line or distinct recipe steps")
    run("ai orbit status", "actions=0", "document=0", "shown_document=0")
    run("ai off", "Key and history cleared.")
    run("ai status", "cloud=off key=missing")


def run_guest(arch, clock=None, *, dismiss=False, edit=False, recipe=False, content=False,
              orbit_ui=False, prefab=False):
    orbit_ui = orbit_ui or prefab
    with tempfile.TemporaryDirectory(dir="build") as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = OrbitUIHandler if orbit_ui else ContentHandler if content else BoardHandler
        fixture.prefab = prefab
        fixture.ui_cases = PREFAB_UI if prefab else ORBIT_UI
        fixture.clock_case = clock
        fixture.dismiss = dismiss
        fixture.edit = edit
        fixture.recipe = recipe
        checks.prepare_context(fixture)
        checks.cloud.canvas.ROOTFS = vm.verify(arch, orbit=True) / "rootfs.cpio.gz"
        initrd = checks.cloud.test_initrd(Path(tmp), fixture.ca)
        if orbit_ui:
            # Keep the synthetic target offline even under a navigation regression.
            # The WA egress broker rejects loopback before connect. Append only to
            # the disposable initramfs that already contains the local test CA.
            guard = Archive()
            guard.add("etc/hosts", "127.0.0.1 localhost example.org\n")
            guard.add("TRAILER!!!", mode=0)
            with initrd.open("ab") as out:
                out.write(b"\0" * (-out.tell() % 4))
                out.write(guard.data)
        with guest(arch, "WB" if prefab else "WA", initrd=initrd, logs=tmp, accelerate=True) as (_, monitor, serial):
            console = Console(serial, fixture)
            if clock or dismiss or edit or recipe or content or orbit_ui:
                console.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=",
                             checks.cloud.PROMPT, timeout=40)
                console.command(f"ai endpoint https://10.0.2.2:{fixture.port}", "Endpoint changed.")
            else:
                checks.exercise(console, fixture)
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", b"AIOS > ")
            if orbit_ui:
                check_orbit_ui(console, monitor, fixture)
            elif content:
                check_content(console, monitor, fixture)
            elif recipe:
                check_recipe(console, monitor, fixture)
            elif edit:
                check_edits(console, monitor, fixture)
            elif dismiss:
                check_dismiss_clocks(console, monitor, fixture)
            elif clock:
                check_clock(console, monitor, fixture)
            else:
                board(console, monitor, fixture)
            decisions = (len(fixture.ui_cases) if orbit_ui else len(CONTENT_STEPS) if content
                         else 10 if recipe else 6 if edit else 7 if dismiss
                         else 1 if clock else 30)
            require(fixture.pending is None and len(fixture.decisions) == decisions and
                    len(fixture.snapshots) == decisions + len(fixture.events),
                    "Skipped or repeated decision or execution request")
    if prefab:
        print("PASS", arch, "WB mock HTTPS, embedded prefabs, private binding and navigation denial, full prefab")
    elif orbit_ui:
        print("PASS", arch, "WA mock HTTPS, canvas_layout, redacted navigation, group, overlay, draft and prefab")
    elif content:
        print("PASS", arch, "WA mock HTTPS, draft fit, bounded revisions, structured text recovery and narrow Chinese card")
    elif recipe:
        print("PASS", arch, "WA mock HTTPS, multilingual dismissal, invalid decision, local switch and keyboard")
    elif edit:
        print("PASS", arch, "WA mock HTTPS, Orbit deselection, dragged text and clock edits, stale alias, batch and removal")
    elif dismiss:
        print("PASS", arch, "WA mock HTTPS, atomic clock dismissal and creation, recipe and Orbit preserved")
    elif clock:
        print("PASS", arch, "WA mock HTTPS,", clock, "recovery, live clock ticks, no replay or navigation")
    else:
        print("PASS", arch, "WA mock HTTPS, 30 decisions and 35 execution requests, dismissal and relayout")


def test(arch, clock_only=False, dismiss_only=False, edit_only=False, recipe_only=False, content_only=False,
         orbit_ui_only=False, prefab_only=False):
    if prefab_only:
        return run_guest(arch, prefab=True)
    if orbit_ui_only:
        return run_guest(arch, orbit_ui=True)
    if content_only:
        return run_guest(arch, content=True)
    if recipe_only:
        return run_guest(arch, recipe=True)
    if edit_only:
        return run_guest(arch, edit=True)
    if dismiss_only:
        return run_guest(arch, dismiss=True)
    if not clock_only:
        run_guest(arch)
        run_guest(arch, dismiss=True)
        run_guest(arch, edit=True)
        run_guest(arch, recipe=True)
        run_guest(arch, content=True)
        run_guest(arch, orbit_ui=True)
        run_guest(arch, prefab=True)
    for case in CLOCK_STEPS:
        run_guest(arch, clock=case)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), nargs="?", default="all")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--clock-only", action="store_true", help="Run only the isolated clock regressions")
    group.add_argument("--dismiss-only", action="store_true", help="Run only batch clock dismissal and creation")
    group.add_argument("--edit-only", action="store_true", help="Run only in-place editing and short text removal")
    group.add_argument("--recipe-only", action="store_true", help="Run only the interactive recipe removal test")
    group.add_argument("--content-only", action="store_true", help="Run only draft, revision and text recovery tests")
    group.add_argument("--orbit-ui-only", action="store_true", help="Run only the Orbit layout and styling tests")
    group.add_argument("--prefab-only", action="store_true", help="Run the separate WB prebound layout tests")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    for target in vm.ARCHES if args.arch == "all" else (args.arch,):
        test(target, args.clock_only, args.dismiss_only, args.edit_only, args.recipe_only, args.content_only,
             args.orbit_ui_only, args.prefab_only)
