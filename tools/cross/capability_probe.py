"""Check the documented MCP union against model-facing descriptors in an isolated WA guest."""
import argparse
import importlib.util
import json
import os
from pathlib import Path

import web_cards_test as wc
from cloud_fixture import require
from html_cards_test import make, write
import vm


def snapshot(target, expected, terminal=True):
    tools = {}

    def collect(offered, windows):
        # Preserve the shape of parameter constraints, never any frame reference.
        # This callback receives only schemas and synthetic test windows.
        labels = {w["ref"]: "<"+w["role"]+">" for w in windows if "ref" in w}

        def normalize(item):
            if isinstance(item, list):
                return [normalize(x) for x in item]
            if isinstance(item, dict):
                return {k: normalize(v) for k, v in item.items()}
            return labels.get(item, item) if isinstance(item, str) else item

        for tool in offered:
            fn = tool["function"]
            name = fn["name"]
            require(tool["type"]=="function" and fn.get("description") and fn["parameters"]["type"]=="object",
                    "Incomplete runtime descriptor "+name)
            if name == "canvas_arrange":
                props = fn["parameters"]["properties"]
                require(set(props)=={"action","style","focus","share","side","resize"} and
                        set(props["style"]["enum"])=={"balanced","columns","rows","focus"} and
                        props["share"]["minimum"]==35 and props["share"]["maximum"]==75 and
                        not fn["parameters"]["additionalProperties"], "Wrong arrangement schema")
            if name == "system_object_apply":
                props = fn["parameters"]["properties"]
                if "data" in props:
                    require("drawing" in props["data"]["items"]["properties"]["kind"]["enum"] and
                            not any(action.startswith("drawing.") for action in props["action"]["enum"]),
                            "Drawing field absent or local edits exposed to inference")
            if name == "canvas_web_apply":
                props = fn["parameters"]["properties"]["ops"]["items"]["properties"]
                if "data" in props:
                    require("drawing" in props["data"]["items"]["properties"]["kind"]["enum"] and
                            "drawing.surface" in fn["description"], "Missing drawing editor contract")
            if name in ("system_settings_show","system_settings_read"):
                keys = fn["parameters"]["properties"]["items"]["items"]["enum"]
                require({"read_aloud","web_search"}.issubset(keys), "Missing assistant settings")
            if name == "web_search":
                schema = fn["parameters"]
                require(schema["required"] == ["query"] and set(schema["properties"]) == {"query"} and
                        not schema["additionalProperties"], "Search should accept only a public query")
            if name in ("aios_retrieve","web_search"):
                query = fn["parameters"]["properties"]["query"]
                require(query["maxLength"] == 512 and "512 UTF-8 bytes" in query["description"],
                        "Wrong dialogue retrieval budget")
            # Prefer the initial, unconstrained full catalog with a WebView
            # present. Do not replace it with the post-write restricted list.
            if name not in tools or ("<web_card>" in labels.values() and len(offered)>1):
                tools[name] = normalize(tool)

    def exercise(ask, run, monitor, serial):
        def status(cards, board, names, replies):
            if not replies:
                require("system_status" in names, "One-time grant did not expose system_status")
                require(not {"linux_app", "dock_card", "canvas_arrange"}.intersection(names),
                        "One-off storage grant exposed the launcher")
                return "system_status", {}
            require("system_status" not in names, "Storage grant was retained after use")

        def create(cards, board, names, replies):
            if not replies:
                require("web_search" in names, "Missing optional public web search")
                require("system_status" not in names and "canvas_web_inspect" not in names,
                        "Unexpected storage or view grant")
                return write(make("Sample", "<section>Sample</section>", "section{padding:16px}", 12))
            require(replies[0]["verified"] and len(cards)==1, "Missing synthetic view")

        def inspect(cards, board, names, replies):
            if not replies:
                require("canvas_apply" not in names and "canvas_web_inspect" in names,
                        "Wrong scope before inspection")
                return "canvas_inspect", {}
            require("canvas_apply" in names, "Missing native transaction schema after inspection")

        if terminal:
            serial.wait("LINUX ready app=terminal")
        run("ai share status", "Storage state permitted for next question only.")
        ask("Check storage availability", status)
        ask("Draw a sample WebView", create)
        def arrange(cards, board, names, replies):
            if not replies:
                require("canvas_arrange" in names and board["arrangement"]["gap_vu"]==3 and
                        cards["Sample"].get("arrange_ref"), "Arrangement offer missing")
                return "canvas_arrange", {"style":"columns","resize":False}
            require(not names and len(replies)==1 and replies[0].get("verified") and
                    replies[0]["resized"]==0 and replies[0]["count"]==2,
                    "Unverified layout "+str(replies))
        ask("Organize these windows in columns without resizing", arrange)
        ask("Check the usable canvas", inspect)
        run("ai orbit status", "actions=0", "document=0")

        def design(cards, board, names, replies):
            require("folders" in board["dock"]["keys"], "Missing live launcher catalog")
            if not terminal:
                require("linux_apps" not in board and not {"terminal","wechat","gtk","app0"}.intersection(
                    board["dock"]["keys"]), "Linux catalog was published without a runtime")
            tiles = [dict(key="folders", x=0, y=0, w=39, h=36, tone="mint"),
                     dict(key="preferences", x=40, y=0, w=40, h=17, style="row"),
                     dict(key="inbox", x=40, y=18, w=40, h=18, style="row", tone="violet")]
            if not replies:
                require("dock_card" in names and not board["dock"]["visible"], "Missing Dock permission")
                return "dock_card", dict(action="show", slots=[tiles[0], dict(tiles[1], x=30)])
            if len(replies)==1:
                require(names=={"dock_card"} and replies[0].get("error")=="invalid_slot_layout"
                        and not board["dock"]["visible"], "Bad proposal changed the launcher")
                return "dock_card", dict(action="show", accent="mint", slots=tiles)
            require(len(replies)==2 and replies[-1].get("verified") and
                    any(w["role"]=="dock_card" for w in board["windows"]) and board["dock"]["visible"]
                    and board["dock"]["slots"][0]["key"]=="folders", "Missing composed launcher")

        def hide(cards, board, names, replies):
            if not replies:
                require(board["dock"]["visible"], "Lost current launcher")
                return "dock_card", {"action":"hide"}
            require(len(replies)==1 and replies[0].get("verified") and not board["dock"]["visible"],
                    "Closing the launcher did not withdraw its hits")

        ask("把程序坞排成左边我的文件，右边设置和提醒", design)
        wc.capture(monitor, target+"-dock-custom")
        def switch(cards, board, names, replies):
            if not replies:
                return "dock_card", dict(action="show", view="windows", position=dict(x=140, y=94))
            panel = next((w for w in board["windows"] if w["role"]=="dock_card"), {})
            if len(replies)==1:
                require(names=={"dock_card"} and replies[0].get("error")=="invalid_position" and
                        panel.get("view")=="apps" and panel["bounds"]==[36,33,87,54],
                        "Invalid placement changed the current launcher")
                return "dock_card", dict(action="show", view="windows", position=dict(x=25, y=13))
            require(replies[-1].get("verified") and panel.get("view")=="windows" and
                    panel["bounds"]==[24,12,87,54] and len(board["dock"]["slots"])==3,
                    "Window overview lost position, layout, or hits")

        def compact(cards, board, names, replies):
            if not replies:
                return "dock_card", dict(action="show", preset="compact", accent="violet")
            dock=board["dock"]
            require(replies[-1].get("verified") and dock["preset"]=="compact" and "slots" not in dock and
                    any(w["role"]=="dock_card" and w["view"]=="apps" and w["bounds"][:2]==[24,12]
                        for w in board["windows"]), "Compact preset left stale bindings")

        def reset(cards, board, names, replies):
            if not replies:
                return "dock_card", dict(action="reset")
            dock=board["dock"]
            require(replies[-1].get("verified") and dock["preset"]=="grid" and dock["accent"]=="blue" and
                    any(w["role"]=="dock_card" and w["bounds"]==[36,33,87,54] for w in board["windows"]),
                    "Reset did not restore grid and position")

        ask("show window overview on the left", switch, "orb")
        wc.capture(monitor, target+"-dock-window")
        ask("use compact dock", compact, "orb")
        wc.capture(monitor, target+"-dock-compact")
        ask("Reset the Dock", reset)
        ask("hide the dock", hide, "orb")
        require(b"LINUX process app=" not in serial.path.read_bytes(), "A design ran a program")
        if not terminal:
            require("terminal_style" not in tools and "linux_app" not in tools,
                    "Standalone WA exposed a Linux capability")
            return
        from input_test import Seat
        from orbit_test_vm import frame
        from dock_test import until
        seat = Seat(monitor)
        terminal_views = []
        def control(action, expected, *, window=None, extra=None, app="terminal"):
            def plan(cards, board, names, replies):
                visible = [w for w in board["windows"] if w["role"]=="linux_app" and w["app"]==app]
                if not replies:
                    require("linux_app" in names and "privatedraft" not in str(board),
                            "Missing Linux tool or private content shared")
                    require("terminal" in {a["id"] for a in board["linux_apps"]}, "Missing live app IDs")
                    args = {"action":action, "app":app}
                    if window is not None:
                        args["window"] = window
                    if extra:
                        args.update(extra)
                    return "linux_app", args
                require(len(replies)==1, "Repeated a native action")
                r = replies[0]
                if expected in ("opened","activated","window_closed"):
                    require(r.get("verified") and r.get("status")=="committed" and r["state"]==expected,
                            "Unverified native action "+str(r))
                    if expected=="window_closed":
                        require(not visible, "Closed surface still on the board")
                    else:
                        require(len(visible)==1 and visible[0]["state"]=="visible", "Missing actual surface")
                        if app=="terminal":
                            terminal_views.append(visible[0]["window"])
                else:
                    require(r.get("error")==expected and not r.get("verified") and not r.get("requested"),
                            "Unexpected acceptance "+str(r))
            return plan

        ask("Check that only an application can be opened", control("open","invalid_arguments",
                                                                   extra={"command":"exit"}))
        ask("Do not open an unknown app", control("open","unknown_app",app="app5"))
        require(b"LINUX process app=" not in serial.path.read_bytes(), "Unapproved launch")
        ask("打开终端", control("open","opened"))
        serial.wait("LINUX presented app=terminal", timeout=90)
        ask("Bring Terminal to the front", control("open","activated"))
        require(len(set(terminal_views))==1 and serial.path.read_bytes().count(b"LINUX process app=terminal ")==1,
                "Duplicate process on activation")
        until(lambda: frame(monitor).count(bytes.fromhex("101928")) > 90000,
              "Missing default terminal palette")
        seat.type("echo privatedraft")
        seat.press("ret")

        def style(cards, board, names, replies):
            if not replies:
                require("terminal_style" in names, "Missing terminal style capability")
                return "terminal_style", {"theme":"paper", "command":"exit"}
            if len(replies)==1:
                require(replies[0].get("status")=="rejected" and names=={"terminal_style"},
                        "Unexpected style result " + str((replies[0].get("status"), replies[0].get("error"), sorted(names))))
                return "terminal_style", {"theme":"paper", "font_size":16, "cursor":"beam"}
            require(len(replies)==2 and replies[-1].get("status")=="committed" and
                    replies[-1].get("verified") and not replies[-1].get("executed_command"),
                    "No terminal host acknowledgement")

        ask("Make the terminal light with a 16 point font and a beam cursor", style)
        until(lambda: frame(monitor).count(bytes.fromhex("f8f7f2")) > 90000,
              "Changing the live terminal palette failed")
        require(b"LINUX exit app=terminal" not in serial.path.read_bytes(), "Command reached shell")
        print("PASS terminal_style visual change, input privacy and command rejection", flush=True)
        seat.press("ctrl+alt+t")
        seat.type("exit")
        seat.press("ret")
        serial.wait("LINUX exit app=terminal code=0", timeout=35)
        start = serial.offset()

        def cursor_only(cards, board, names, replies):
            if not replies:
                require("terminal_style" in names, "Closed Terminal lost its style provider")
                return "terminal_style", {"cursor": "underline"}
            require(len(replies) == 1 and replies[0].get("status") == "committed"
                    and replies[0].get("verified") and replies[0].get("executed_command") is False,
                    "Missing appearance-only commit while closed")

        ask("Change just the Terminal cursor to underline for the next open", cursor_only)
        require(b"LINUX process app=terminal" not in serial.path.read_bytes()[start:],
                "Changing a preference must not start a process")
        seat.press("ctrl+alt+t")
        serial.wait("LINUX presented app=terminal", start, 60)
        until(lambda: frame(monitor).count(bytes.fromhex("f8f7f2")) > 90000,
              "A partial preference or reopening reset the Terminal palette")
        print("PASS closed Terminal style without launch, partial update and next open", flush=True)
        ask("Reject stale window", control("close","unknown_window",window=terminal_views[0]))
        require(b"LINUX close app=terminal " not in serial.path.read_bytes()[start:], "Stale target reached client")
        ask("Close Terminal", control("close","window_closed"))
        ask("Close Terminal again", control("close","no_window"))
        require(serial.path.read_bytes()[start:].count(b"LINUX close app=terminal ")==1,
                "Wrong number of native close requests")
        ask("打开微信", control("open","opened",app="wechat"))
        ask("关闭微信窗口", control("close","window_closed",app="wechat"))
        print("PASS scoped app launch, no duplicates, stale reference refused, Terminal and WeChat withdrawn",
              flush=True)

    wc.check(target, "WA", scenario=exercise, catalog_probe=collect, terminal=terminal)
    require(set(tools)==set(expected), "Check tool differences "+str(sorted(set(expected)^set(tools))))
    print("PASS", target, len(tools), "documented MCP functions observed in WA", flush=True)
    return [tools[name] for name in sorted(tools)]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    kind = parser.add_mutually_exclusive_group()
    kind.add_argument("--export", action="store_true", help="Write sanitized examples to the build directory")
    kind.add_argument("--standalone", action="store_true", help="Force WA without a Linux volume, assert 2 tools are absent")
    args = parser.parse_args()
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    spec = importlib.util.spec_from_file_location("guide", vm.PROJECT/"tools/check-capabilities.py")
    guide = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(guide)
    expected = guide.catalog()["MCP 函数"]
    sample = vm.PROJECT / "docs/capabilities.tools.json"
    reference = None if args.export else json.loads(sample.read_text(encoding="utf-8"))
    for arch in vm.ARCHES if args.arch=="all" else (args.arch,):
        # An ordinary Orbit-only checkout still exercises its complete catalog.
        # Export always requires a matching Linux runtime on every requested arch.
        import linux_guest
        terminal = not args.standalone
        if terminal and not args.export:
            try:
                linux_guest.artifacts(arch)
            except (RuntimeError, OSError, ValueError) as exc:
                print("Checking standalone WA without terminal:", exc, flush=True)
                terminal = False
        required = set(expected) if terminal else set(expected) - {"terminal_style","linux_app"}
        schemas = snapshot(arch, required, terminal)
        if reference is None:
            reference = schemas
        baseline = reference if terminal else [row for row in reference
                                               if row["function"]["name"] not in ("terminal_style","linux_app")]
        require(schemas == baseline, "MCP parameters changed. Review docs/capabilities.md and "
                "regenerate the examples with tools/cross/capability_probe.py all --export")
        print("PASS", arch, "MCP descriptions and parameter schemas", flush=True)
        if args.export:
            dest = Path("build")/("capabilities-"+arch+".json")
            dest.write_bytes((json.dumps(schemas, ensure_ascii=False, indent=2)+"\n").encode("utf-8"))


if __name__ == "__main__":
    main()
