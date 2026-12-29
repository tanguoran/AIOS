"""Orbit frame lifecycle checks for mcp_test.py --case windows."""
from context_test import ORBIT_DRAFT, scene_summary, window_pixels
from cloud_fixture import require
from orbit_test_vm import frame
from smoke import inspect_canvas


def exercise_windows(console, monitor, fixture, ask, recipe, recipe_box, type_draft):
    run = console.command
    initial = inspect_canvas(run)
    body = (124, 29, 32, 48)
    recipe_pixels = window_pixels(monitor, frame(monitor), body)
    start = console.serial.offset()
    from grid import Grid
    full = Grid.of(monitor).usable()
    normal = [0, 6, 117, 69]
    refs = []

    def operate(question, action, state, bounds=None, *, dismiss=False, rejection=None):
        before = inspect_canvas(run)["browser"]
        tool = "canvas_dismiss" if dismiss else "canvas_window"
        status = "rejected" if rejection else "committed"

        def request(names, replies, board):
            rows = {w["title"]: w for w in board["windows"]}
            require(set(rows) == {"Orbit", recipe} and rows[recipe]["bounds"] == recipe_box
                    and board["revision"] == initial["scene_rev"], "Missing or changed recipe during " + question + (" result" if replies else " request"))
            app = rows["Orbit"]
            expected_state = state if replies else before["state"]
            expected_box = bounds if replies else before.get("bounds")
            launcher = expected_state in ("closed", "collapsed")
            require(app["state"] == expected_state
                    and app["role"] == ("address_launcher" if launcher else "browser")
                    and app["maximized"] == (expected_box == full)
                    and app["bounds"] == (expected_box or [0, 0, 0, 0]),
                    "Stale frame in model context for " + question)
            if replies:
                require(len(replies) == 1 and replies[0]["status"] == status and not names,
                        "Wrong app receipt or replay opportunity for " + question)
                result = replies[0]
                if rejection:
                    require(result.get("error") == rejection, "Wrong app rejection for " + question)
                else:
                    require(result["action"] == action and result["state"] == state
                            and result["verified"] == (status == "committed")
                            and result.get("bounds") == bounds and result["maximized"] == app["maximized"],
                            "Window receipt disagreed with displayed state for " + question)
                return
            ref = app["ref"]
            schema = names["canvas_window"]["parameters"]["properties"]
            require(ref not in refs and "close_confirmation" not in app and "confirmed" not in schema
                    and schema["target"]["enum"] == [ref]
                    and set(schema["action"]["enum"]) == set(app["actions"]) and action in app["actions"],
                    "Window actions or target do not match the current app state")
            refs.append(ref)
            target = rows[recipe]["ref"]
            choices = names["canvas_dismiss"]["parameters"]["properties"]["targets"]["items"]["enum"]
            require(set(choices) == ({target, ref} if "close" in app["actions"] else {target}),
                    "Dismissal menu diverged from per-view actions")
            if dismiss:
                # The mixed call deliberately violates the single-app rule.
                return tool, {"targets": [target, ref] if rejection else [ref]}
            args = dict(action=action, target=ref)
            if action in ("move", "resize"):
                args["bounds"] = bounds
            if rejection == "stale_frame":
                args["target"] = refs[-2]
            elif rejection == "invalid_bounds":
                args["bounds"] = [0, 0, *bounds[2:]]
            elif rejection == "invalid_arguments":
                args["confirmed"] = True
            return tool, args

        fixture.window = request
        ask(question, tool, writes=int(status == "committed"))
        fixture.window = None
        scene = inspect_canvas(run)
        app = scene["browser"]
        require(app["state"] == state and (not bounds or app["bounds"] == bounds)
                and scene["scene_rev"] == initial["scene_rev"]
                and scene_summary(scene)[1] == {tuple(recipe_box)},
                "Displayed app or card geometry disagrees with the model receipt")
        if bounds != full:
            require(window_pixels(monitor, frame(monitor), body) == recipe_pixels,
                    "The unrelated recipe was altered or left covered")

    operate("Move Orbit to the upper left.", "move", "visible", [0, 6, 117, 72])
    operate("Reduce Orbit height by three units.", "resize", "visible", normal)
    operate("Minimize the last window.", "minimize", "visible", normal, rejection="stale_frame")
    operate("Move Orbit over the system bar.", "move", "visible", normal, rejection="invalid_bounds")
    operate("Minimize Orbit.", "minimize", "hidden")
    operate("Bring Orbit back.", "restore", "visible", normal)
    operate("Maximize Orbit.", "maximize", "visible", full)
    operate("Restore Orbit to its former size.", "restore", "visible", normal)

    # The full suite already left a synthetic address in the field.
    region = (26, 13, 8, 3)
    if type_draft:
        hint = window_pixels(monitor, frame(monitor), region)
        monitor.click(224, 117)
        for key in ORBIT_DRAFT:
            monitor.key(key)
    monitor.click(121 * 8, 23 * 8)
    monitor.move(16, 16)
    draft = window_pixels(monitor, frame(monitor), region)
    require(not type_draft or draft != hint, "Missing synthetic address draft")
    operate("Close the recipe and Orbit.", "close", "visible", normal, dismiss=True, rejection="separate_window_action")
    operate("Close Orbit with a legacy parameter.", "close", "visible", normal, rejection="invalid_arguments")
    require(window_pixels(monitor, frame(monitor), region) == draft
            and b"Orbit closed" not in console.serial.path.read_bytes()[start:],
            "Rejected close lost input or ended the session")
    run("ai orbit status", "layout=daily", "displayed=1", "service=1", "actions=0")
    # WA closes a visible app with canvas_window. WB exercises the alternative
    # canvas_dismiss route with a minimized but still live session. Neither
    # path receives any pointer or keyboard input to complete the close.
    if fixture.prefab:
        operate("Minimize Orbit again.", "minimize", "hidden")
    operate("Close Orbit.", "close", "collapsed", [0, 6, 42, 6], dismiss=fixture.prefab)
    run("ai status", "window_op=close", "window_result=committed", "window_state=collapsed")
    console.wait(start, b"remaining=0 rss_kib=0 fds=0")
    rgb = frame(monitor)
    require(window_pixels(monitor, rgb, (6, 8, 27, 2)).count(b"\xff\xff\xff") > 2200
            and window_pixels(monitor, rgb, (37, 7, 4, 4)).count(bytes.fromhex("c8d6f5")) > 500,
            "Expected an empty address launcher and disabled submit button")
    launcher = [12, 15, 42, 6]
    operate("Move the address bar.", "move", "collapsed", launcher)
    operate("Hide the address bar.", "minimize", "closed")
    operate("Restore the address bar.", "restore", "collapsed", launcher)
    operate("Close the address bar.", "close", "closed", dismiss=not fixture.prefab)
    operate("Bring the address bar back.", "restore", "collapsed", launcher)
    records = console.serial.path.read_bytes()[start:]
    require(records.count(b"Orbit closed") == 1 and b"Orbit WPE started" not in records
            and b"Orbit submit" not in records, "Frame operations started a session or navigated")
