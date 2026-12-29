"""Model-tool, WPE and pointer integration. Uses a blank temporary disk and a loopback TLS fixture."""
import argparse
import json
import math
import os
from pathlib import Path
import re
import tempfile
import time

from grid import Grid, up
import context_test as ctx
from cloud_fixture import Fixture, Handler, require
from orbit_test_vm import frame, guest
import vm

def capture(monitor, label):
    if not os.environ.get("AIOS_CARD_EVIDENCE"):
        return
    target = (Path("build") / ("web-cards-" + label + ".png")).resolve()
    monitor.execute("screendump", filename=str(target), format="png")


def sample():
    steps = ["五花肉冷水下锅，加姜片煮至刚熟。", "放凉，切成薄片。", "青蒜切段，蒜白与蒜叶分开。", "小火煸炒肉片至卷边。",
             "加豆瓣酱和豆豉炒出红油。", "放入蒜白，烹少量生抽。", "加入蒜叶翻匀，趁热装盘。"]
    recipe = dict(op="create", title="回锅肉", resizable=True, viewportVU=dict(w=36, h=54),
                  data=[dict(id="s"+str(i), kind="check", value=t) for i, t in enumerate(steps)],
                  style=dict(background="#fffaf2", accent="#be4d1b", padding=14, gap=8),
                  elements=[
                      dict(id="tag", kind="badge", text="川菜  /  两人份"),
                      dict(id="name", kind="heading", text="家常回锅肉"),
                      *[dict(id="s"+str(i), kind="check") for i in range(len(steps))],
                      dict(id="save", kind="button", bind="progress.save"),
                      dict(id="memo", kind="input", text="个人备注"),
                  ])
    timer = dict(op="create", title="倒计时", viewportVU=dict(w=30, h=19),
                 data=[dict(id="timer", kind="timer", value=1200)],
                 style=dict(background="#172f3f", color="#ffffff", accent="#176d68", align="center"),
                 elements=[dict(id="label", kind="text", text="小火慢煮"),
                           dict(id="timer", kind="countdown", style=dict(fontSize=38)),
                           dict(id="buttons", kind="row"),
                           dict(id="pause", kind="button", parent="buttons", text="暂停 / 继续",
                                bind="timer.toggle", target="timer"),
                           dict(id="reset", kind="button", parent="buttons", text="复位",
                                bind="timer.reset", target="timer")])
    return [recipe, timer]


class CardsHandler(Handler):
    def respond(self, prompt, tools, request):
        f = self.server.fixture
        system = request["messages"][0]["content"]
        expected = f.prompt
        extra = {}
        if f.email:
            refs = re.findall(r"\bemailRef\d+_\d+\b", prompt)
            require(len(refs)==1, "Missing per-turn contact input")
            expected = expected.replace(f.email, refs[0])
            extra["email"] = refs[0]
            require(not any(t["function"]["name"]=="orbit_open" for t in request.get("tools", [])),
                    "Email granted navigation")
        require(all(addr not in str(request) for addr in f.private_addresses), "Raw contact address leaked")
        require(prompt == expected and system.count("[AIOS context] ") == 1, "Unexpected request")
        require("privatedraft" not in str(request) and "secretmemo" not in str(request)
                and "secretlist" not in str(request)
                and "challenge" not in str(request) and "personal.sqlite3" not in str(request),
                "Private input or a service secret was shared")
        data = json.loads(system.split("[AIOS context] ")[1].splitlines()[0])
        require("board" in data, "Missing board in request")
        board = data["board"]
        require(board["frame_ready"] and board["complete"], "Missing complete display")
        names = {row["function"]["name"] for row in request.get("tools", [])}
        replies = [json.loads(row["content"]) for row in tools]
        if replies and replies[-1].get("action")=="create" and replies[-1].get("object_ref"):
            require(names=={"canvas_web_apply"} and data["phase"]=="tool","Unexpected tools after record creation")
            ops=request["tools"][0]["function"]["parameters"]["properties"]["ops"]
            props=ops["items"]["properties"]
            require(ops["maxItems"]==1 and props["op"]["enum"]==["create"] and
                    props["object_ref"]["enum"]==[replies[-1]["object_ref"]] and
                    not {"data","target","unbound","changes"}.intersection(props),
                    "View attachment schema reopened unrelated mutations")
        require([t["tool_call_id"] for t in tools] == [f"step_{i}" for i in range(len(f.events))],
                "Unpaired tool receipt")
        if getattr(f, "base", False):
            require("web_cards" not in board and all(w["role"] == "system_settings" for w in board["windows"]) and
                    not any(n.startswith(("canvas_web_", "orbit_")) for n in names),
                    "Base test unexpectedly has a renderer")
            if "system_object_apply" in names:
                action = next(row["function"] for row in request["tools"]
                              if row["function"]["name"]=="system_object_apply")
                require("open" not in action["parameters"]["properties"]["action"]["enum"],
                        "Open offered without a renderer")
        elif f.launcher:
            launcher = next((w for w in board["windows"] if w["role"] == "address_launcher"), {})
            require(launcher.get("state") == "collapsed" and not launcher.get("controls_displayed"),
                    "Empty launcher was advertised as a displayed browser")
        elif f.catalog_probe and "system_status" in names:
            require("canvas_layout" not in names and not any(n.startswith("orbit_") for n in names),
                    "Storage sharing exposed an app capability")
        else:
            browser = next((w for w in board["windows"] if w["role"] == "browser"), {})
            require(browser.get("controls_displayed") and browser.get("toolbar") == "daily", "Default controls unavailable")
        if f.catalog_probe:
            f.catalog_probe(request.get("tools", []), board["windows"])
        cards = {w["title"]: w for w in board["windows"] if w["role"] == "web_card"}
        if os.environ.get("AIOS_CARD_EVIDENCE") and not replies and not cards and not getattr(f, "base", False):
            # Save only static function descriptions, never prompts or runtime references.
            prefs = [r for r in request.get("tools", []) if r["function"]["name"] in
                     {"system_settings_read", "system_settings_show"}]
            if len(prefs)==2:
                (Path("build") / "settings-tools.json").write_text(
                    json.dumps(prefs, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
            subset = {"system_object_apply", "system_objects_list", "system_clock",
                      "system_calculate", "system_device", "system_agenda"}
            if subset <= names:
                schema = [r for r in request["tools"] if r["function"]["name"] in subset]
                (Path("build") / "local-services-tools.json").write_text(
                    json.dumps(schema, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
        if os.environ.get("AIOS_CARD_EVIDENCE") and cards and "system_objects_list" in names and not replies:
            # A sample of the real model-facing catalog. Never write messages,
            # user values, responses, object identities or connection settings.
            subset = ("canvas_web_inspect", "canvas_web_apply", "system_objects_list", "system_object_apply")
            schema = [r for r in request["tools"] if r["function"]["name"] in subset]
            if len(schema)==len(subset):
                (Path("build") / "web-cards-tools.json").write_text(
                    json.dumps(schema, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
        call = f.plan(cards, board, names, replies, **extra)
        if call:
            calls = []
            for i, (name, args) in enumerate(call if isinstance(call, list) else [call]):
                expired = name == "aios_retrieve" and f.events == ["aios_retrieve"]*4
                require(name in names or expired, "Missing " + name)
                calls.append(dict(index=i, id=f"step_{len(f.events)}", type="function",
                                  function=dict(name=name, arguments=json.dumps(args, ensure_ascii=False))))
                f.events.append(name)
            self.headers_for(200, "text/event-stream")
            self.event({"role": "assistant", "tool_calls": calls}, "tool_calls")
        else:
            f.last = cards
            if replies and any(event in f.events for event in ("canvas_web_apply", "canvas_dismiss", "system_object_apply", "system_settings_show", "terminal_style",
                                                               "linux_app", "dock_card", "canvas_arrange")):
                require(not names and data["phase"] == "final", "Write reopened after terminal result")
            self.headers_for(200, "text/event-stream")
            self.event({"content": "Verified."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


def state(run):
    data = run("ai canvas cards")
    # A mouse release queued in evdev can follow this serial read. Only
    # repeat the read-only probe on the shell's explicit interaction guard.
    deadline = time.monotonic() + 3
    while b"Busy. Finish the current interaction first." in data and time.monotonic() < deadline:
        time.sleep(.1)
        data = run("ai canvas cards")
    match = re.search(rb'CP (\{"cards":.*?\})', data)
    if not match:
        # A redacted transport diagnosis, never dump console input or keys.
        flags = [token.decode() for token in (b"Busy.", b"CP ", b"Invalid command.", b"AIOS > ") if token in data]
        require(False, "Missing card diagnostics " + str(flags))
    return json.loads(match.group(1))


def check(arch, mode, reboot=False, *, scenario=None, test_overlay=None, catalog_probe=None,
          expand=True, third_boot=None, terminal=False, installed_browser=None, file_volume=False,
          resolution=vm.DEFAULT_RESOLUTION, host_cursor=False):
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl / "openssl.exe").is_file() and str(openssl) not in os.environ["PATH"].split(os.pathsep):
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp, Fixture(Path(tmp)) as fixture:
        fixture.http.RequestHandlerClass = CardsHandler
        cloud = ctx.checks.cloud
        fixture.base = mode is None
        fixture.catalog_probe = catalog_probe
        fixture.launcher = not expand
        image = vm.verify(arch, orbit=not fixture.base)
        cloud.canvas.ROOTFS = image / "rootfs.cpio.gz"
        terminal_fixture = None
        if terminal:
            import linux_guest
            require(not reboot and mode == "WA" and test_overlay is None, "Unexpected terminal fixture")
            _, cloud.canvas.ROOTFS, terminal_fixture = linux_guest.artifacts(arch)
        initrd = cloud.test_initrd(Path(tmp), fixture.ca)
        if test_overlay is not None:
            # Only this disposable first boot gets the probe. The reboot
            # below uses the unmodified image and the same temporary disk.
            with initrd.open("ab") as out:
                out.write(b"\0" * (-out.tell() % 4))
                out.write(test_overlay)
        options = dict(scratch=scratch, accelerate=True, resources=None if fixture.base else (6, 8192))
        if file_volume:
            import file_disk
            require(terminal and mode == "WA" and installed_browser is None, "Expected isolated WA file volume")
            objects = file_disk.state_disk(Path(tmp), arch, mode)
            vm.provision(arch, objects, root=image)
            file_disk.create(objects, arch, mode)
            options["files"] = "mock-apps"
        if installed_browser is not None:
            import apps_test
            require(terminal and not expand and installed_browser in ("netsurf", "chrome"),
                    "Expected an isolated Linux launcher scenario")
            # Seed packages on a fresh WA volume. No production HOME,
            # live credentials or external connectivity for Linux clients.
            apps_test.prepare(arch, Path(tmp), online=True, chrome=installed_browser == "chrome")
            options["files"] = "mock-apps"
        with guest(arch, mode, initrd=initrd, logs=tmp, expand=expand, terminal_fixture=terminal_fixture,
                   resolution=resolution, host_cursor=host_cursor, **options) as (_, monitor, serial):
            console = ctx.Console(serial, fixture)
            console.wait(0, b"AIOS: eth0 ready ip=", cloud.PROMPT, timeout=50)
            run = console.command
            if not fixture.base:
                run("ai orbit status", "layout=daily", "displayed=1" if expand else "displayed=0",
                    "bound=1", "actions=0", "document=0")
                capture(monitor, "orbit")
            run(f"ai endpoint https://10.0.2.2:{fixture.port}", "Endpoint changed.")
            console.wait(console.send("ai key"), b"API key (hidden, session only): ")
            console.wait(console.send(fixture.key), b"Key loaded for ", cloud.PROMPT)
            run("ai on", "Cloud on:")
            run("ai context default", "Default context policy restored.")
            monitor.move(16, 16)

            fixture.private_addresses = set()
            def ask(prompt, plan, gesture=None, *, email=None, type_text=None):
                fixture.email = email
                if email:
                    fixture.private_addresses.add(email)
                fixture.prompt, fixture.plan = prompt, plan
                fixture.events.clear()
                fixture.last = None
                if gesture:
                    if gesture == "orb":
                        g = Grid.of(monitor)
                        monitor.click(*g.point(g.width // 2, g.height - 5))
                    else:
                        monitor.key("slash")
                    if type_text is not None:
                        # The system-input test composes non-ASCII text with
                        # real QMP keys before the single explicit submission.
                        type_text()
                    else:
                        for c in prompt:
                            monitor.key("spc" if c == " " else c)
                    monitor.key("ret")
                    monitor.move(16, 16)
                    until = time.monotonic() + 65
                    while True:
                        result = run("ai status")
                        if b"turn=active" not in result and (fixture.last is not None or fixture.errors):
                            break
                        require(time.monotonic() < until, "Timed out after " + gesture)
                        time.sleep(.15)
                    ok = b"last_outcome=done" in result
                else:
                    result = run("ask " + prompt, timeout=65)
                    ok = b"Verified." in result
                if not ok:
                    if terminal:
                        print("Terminal events", fixture.events, "diagnostics",
                              re.findall(rb"(?:terminal_style|style_issues|last_error|last_outcome|error|issue|phase|reason)=[a-z_]+",
                                         result + run("ai status"))[-10:])
                    print("Diagnostics", [m.decode() for m in re.findall(
                        rb'(?:CARDS_|WIDGET_|DESKTOP |The whiteboard is updating\.|AI error:|\[canvas_web_)[^\r\n]{0,120}', serial.path.read_bytes())][-16:])
                require(ok and not fixture.errors, "Model loop failed " + str(fixture.errors))
                print("PASS", prompt, fixture.events, flush=True)
                return fixture.last

            after_restart = (scenario or exercise)(ask, run, monitor, serial)
            run("ai off", "Key and history cleared.")
            run("ai status", "cloud=off key=missing")
            if reboot and not fixture.base:
                before = state(run)["cards"]
            require(not fixture.errors, "Unexpected HTTPS request")
        if reboot and fixture.base:
            # No card controller in the base image. This scenario owns the
            # interval spent powered off and an entirely offline second boot.
            require(callable(after_restart), "Missing base reboot check")
            after_restart(arch, scratch, fixture)
        elif reboot:
            # Boot the ordinary rootfs, without the model fixture's test CA
            # or any injected credential. Only open persistent views resume.
            with guest(arch, mode, logs=Path(tmp)/"restart", resolution=resolution,
                       host_cursor=host_cursor, **options) as (_, monitor, serial):
                run = ctx.Console(serial, fixture).command
                run("ai status", "cloud=off key=missing")
                deadline = time.monotonic()+max(50,20*len(before))
                while True:
                    snap = state(run)
                    rows = snap["cards"]
                    if not snap["pending"] and len(rows)==len(before) and all(row[4] for row in rows):
                        break
                    require(time.monotonic()<deadline, "Wrong resumed set " + str(snap))
                    time.sleep(.15)
                signature = lambda v: sorted((r[3], r[5], r[7], r[9]) for r in v)
                require(signature(rows)==signature(before), "Lost geometry, progress or binding on reboot")
                if callable(after_restart):
                    after_restart(run, monitor, serial, rows)
                elif not rows:
                    hidden_recipe = after_restart
                    require(hidden_recipe, "Missing saved key")
                    run("ai canvas cards open " + hidden_recipe, "CP pending")
                    while True:
                        rows = state(run)["cards"]
                        if rows and rows[0][4]:
                            break
                        require(time.monotonic()<deadline, "Timed out reopening after reboot")
                    require(len(rows)==1 and rows[0][5]==2 and rows[0][8] and rows[0][9],
                            "Saved progress did not survive a clean reboot")
                require(b"WIDGET_SAVE " not in serial.path.read_bytes(), "Reopening replayed a save")
                # QuickBar clamps its initial size in physical pixels (Host::collapse).
                unit = Grid.of(monitor).unit
                width = min(max(42, math.ceil(300 / unit)), math.ceil(480 / unit))
                height = min(max(6, math.ceil(44 / unit)), math.ceil(72 / unit))
                run("ai orbit status", "actions=0", "document=0", "window=collapsed",
                    f"bounds=0,6,{up(width)},{up(height)}")
                print("PASS", arch, mode, "reboot, restored geometry and no save replay", flush=True)
            if third_boot:
                with guest(arch, mode, logs=Path(tmp)/"third", resolution=(1600,900), **options) as (_, monitor, serial):
                    run = ctx.Console(serial, fixture).command
                    run("ai status", "cloud=off key=missing")
                    third_boot(run, monitor, serial)
    print("PASS", arch, "base system MCP" if mode is None else mode + " WebView MCP and Orbit", image.name[:12])


def exercise(ask, run, monitor, serial):
    def wait_state(predicate, message, timeout=16):
        until = time.monotonic() + timeout
        while True:
            data = state(run)
            cards = {row[0]: row for row in data["cards"]}
            if not data["pending"] and predicate(cards):
                return cards
            if time.monotonic() >= until:
                capture(monitor, "failed")
                raise RuntimeError(message + " " + str(data))

    def sample_area(box, offset=0, height=None):
        x, y, w, h = box
        return ctx.window_pixels(monitor, frame(monitor), (x+1, y+offset, w-2, height or h-1-offset))

    def create(cards, board, names, replies):
        if not replies:
            require(not cards and board["web_cards"]["slots"] == 10, "Daily guest has fixtures")
            require("canvas_web_inspect" not in names, "Stale inspection")
            bad = sample()
            bad[1]["elements"][-1]["bind"] = "network.open"
            return "canvas_web_apply", dict(ops=bad)
        if len(replies) == 1:
            require(not cards and replies[-1].get("error") == "invalid_binding" and
                    replies[-1]["op_index"] == 1 and names == {"canvas_web_apply"},
                    f"Invalid batch. Visible={len(cards)}, issue={replies[-1].get('error')}, "
                    f"index={replies[-1].get('op_index')}, tools={sorted(names)}")
            too_big = sample()
            too_big[1]["viewportVU"] = dict(w=140, h=70)
            return "canvas_web_apply", dict(ops=too_big)
        if len(replies) == 2:
            require(not cards and replies[-1].get("error") == "no_space" and
                    replies[-1]["largest_viewportVU"]["h"] >= 19, "Missing placement feedback")
            return [("canvas_web_apply", dict(ops=[op])) for op in sample()]
        require(replies[-1].get("verified") and set(cards) == {"回锅肉", "倒计时"}, "Missing visible pair")
        # The final answer has no further write grants. User controls remain available.
        require(not cards["倒计时"]["resizable"] and "ref" not in cards["倒计时"] and
                set(cards["倒计时"].get("user_actions", [])) == {"timer.toggle", "timer.reset"} and
                set(cards["回锅肉"].get("user_actions", [])) == {"check", "input", "progress.save"},
                "Incomplete user actions or stale grant in terminal context")
        require(len(replies) == 4 and replies[-1] == replies[-2] and len(replies[-1]["results"]) == 2,
                "Split batch or inconsistent receipt")
    pair = ask("make a checklist recipe and a countdown", create, "slash")
    capture(monitor, "created")
    run("ai status", "last_commits=1", "web_display=verified", "feedback_rounds=2")
    views = wait_state(lambda v: len(v) == 2 and v[0][9], "Missing views or grant")
    recipe, timer = views[0][3], views[1][3]
    require(recipe == pair["回锅肉"]["bounds"] and timer == pair["倒计时"]["bounds"], "Wrong geometry")
    require(not views[0][8] and not views[0][5] and b"WIDGET_SAVE" not in serial.path.read_bytes(),
            "Trial or first paint saved data")
    x, y = Grid.of(monitor).point(*recipe[:2])
    initial, running = views[1][12][0]
    require(running and 0 < initial <= 1200, "Timer did not start in Core")
    digits = sample_area(timer, 4, 6)
    monitor.click(x+23, y+96)
    monitor.click(x+23, y+158)
    wait_state(lambda v: v[0][5] == 2, "Checkbox input not received")
    start = serial.offset()
    monitor.click(x+115, y+390)
    wait_state(lambda v: v[0][8] and b"WIDGET_SAVE slot=0 verified=1" in serial.path.read_bytes()[start:],
               "Click did not verify saved progress")
    require(serial.path.read_bytes()[start:].count(b"WIDGET_SAVE slot=0 verified=1") == 1,
            "Lost or replayed save")
    # Three clicks on another card need not take a whole second. Wait for
    # a new Core projection, then independently verify WPE painted it.
    def expect_tick(before, pixels):
        changed = wait_state(lambda v: v[1][12][0][1] and 0 < v[1][12][0][0] < before,
                             "Countdown projection did not advance", timeout=5)
        until = time.monotonic() + 3
        while sample_area(timer, 4, 6) == pixels:
            require(time.monotonic() < until, "Countdown advanced but WPE did not repaint")
            time.sleep(.08)
        return changed[1][12][0][0]

    ticked = expect_tick(initial, digits)
    print("PASS countdown projection and pixels", initial, "->", ticked, flush=True)
    for paused in (True, False):
        monitor.click(timer[0]*8+54, timer[1]*8+116)
        monitor.move(16, 16)
        current = wait_state(lambda v: v[1][12][0][1] == (not paused), "Timer toggle did not reach Core", timeout=5)
        remaining = current[1][12][0][0]
        time.sleep(.3)
        held = sample_area(timer, 4, 6)
        if paused:
            time.sleep(1.5)
            paused_sample = next(row[12][0] for row in state(run)["cards"] if row[0] == 1)
            require(paused_sample == [remaining, False] and sample_area(timer, 4, 6) == held,
                    "Paused timer changed in Core or WPE")
        else:
            expect_tick(remaining, held)
    monitor.move(x+100, y+305)
    for down in (True, False):
        monitor.input({"type": "btn", "data": {"button": "wheel-down", "down": down}})
    # WPE can publish several scroll offsets per wheel event. A tap at
    # offset 6, for instance, lands on the very last row of this surface
    # while the field is still moving. Wait for both edges of the input
    # to be drawn at the reported position on two consecutive samples.
    previous = None

    def input_visible(v):
        nonlocal previous
        offset = v[0][6]
        center = 437 - offset
        if not v[0][4] or center < 21 or center + 21 >= recipe[3]*8:
            previous = None
            return False
        rgb = frame(monitor)
        def border(dy):
            start = ((y+center+dy)*monitor.width+x+30)*3
            return rgb[start:start+210*3].count(bytes.fromhex("bbc6d6")) > 190
        if not (any(border(i) for i in range(-21, -16)) and any(border(i) for i in range(17, 22))):
            previous = None
            return False
        stable = previous == offset
        previous = offset
        return stable

    views = wait_state(input_visible, "Scrolled input did not settle on screen")
    scroll = views[0][6]
    monitor.click(x+85, y+437-scroll)
    for k in "privatedraft":
        monitor.key(k)
    grab_x = x + recipe[2]*4
    monitor.move(grab_x, y+7)
    monitor.button(True)
    monitor.move(grab_x-24, y+31)
    monitor.button(False)
    monitor.move(16, 16)
    moved = wait_state(lambda v: v[0][3][:2] == [recipe[0]-3, recipe[1]+3], "Drag did not snap")
    require(moved[0][6] == scroll and moved[0][5] == 2, "Drag lost scroll or checks")
    moved_box = moved[0][3]
    before = sample_area(moved_box)
    until = time.monotonic()+5
    while before.count(bytes.fromhex("142035")) <= 12:
        require(time.monotonic() < until, "Draft was not drawn")
        time.sleep(.05)
        before = sample_area(moved_box)
    capture(monitor, "moved")

    def modify(cards, board, names, replies):
        w = cards["回锅肉"]
        require(w["card"] == pair["回锅肉"]["card"] and w["manual"] and w["bounds"] == moved_box,
                "Stale card reference or geometry after dragging")
        if not replies:
            require(cards["倒计时"].get("editable") and not cards["倒计时"]["resizable"],
                    "A fixed size must not block edits")
            require(w["revision"] == 1 and w["checked_count"] == 2 and w["editable"] and w.get("selected"),
                    "Missing live state or opening the prompt lost the pointed card")
            return "canvas_web_inspect", dict(target=w["ref"])
        if len(replies) == 1:
            r = replies[-1]
            require(r["checked"] == ["s0", "s1"] and r["revision"] == 1, "Missing checked IDs")
            require(all("text" not in n for n in r["document"]["elements"] if n["kind"] == "check"),
                    "Business values copied to element definitions")
            changes = [dict(id=n["id"], style=dict(fontSize=21, weight=600)) for n in r["document"]["elements"]
                       if n["kind"] == "check" and n["id"] not in r["checked"]]
            return "canvas_web_apply", dict(ops=[dict(op="patch", target=r["target"],
                                                      revision=r["revision"], changes=changes)])
        require(replies[-1].get("verified") and w["revision"] == 2 and w["checked_count"] == 2,
                "Unverified patch or lost state")
    ask("make its remaining steps larger", modify, "orb")
    edited = wait_state(lambda v: v[0][2] == 2 and v[0][4], "Missing updated document")
    require(edited[0][1] == moved[0][1] and edited[0][6] == scroll and edited[1][2] == 1 and
            edited[1][10] > moved[1][10] and sample_area(moved_box) != before, "Edit reset or failed to repaint")
    capture(monitor, "edited")

    def stale(cards, board, names, replies):
        if not replies:
            return "canvas_web_apply", dict(ops=[dict(op="close", target=cards["倒计时"]["ref"], revision=1),
                                                dict(op="patch", target=cards["回锅肉"]["ref"], revision=1,
                                                     title="Stale")])
        require(replies[-1].get("error") == "stale_revision" and len(cards) == 2, "Stale partial write")
    ask("Test a stale change.", stale)
    run("ai status", "last_commits=0")

    def expand(cards, board, names, replies):
        w = cards["回锅肉"]
        if not replies:
            return "canvas_web_apply", dict(ops=[dict(op="layout", target=w["ref"], revision=2, mode="window")])
        require(w["mode"] == "window" and w["bounds"] == Grid.of(monitor).usable() and replies[-1]["verified"],
                "Missing maximized viewport")
    ask("Expand the recipe.", expand)
    enlarged = wait_state(lambda v: v[0][7] and v[0][4], "Maximized viewport failed")
    require(enlarged[0][5] == 2 and enlarged[0][1] == views[0][1], "Expansion replaced the WebView")
    require(sample_area(enlarged[0][3]).count(bytes.fromhex("142035")) > 12, "Patch lost the draft")
    capture(monitor, "full")

    def edit_full(cards, board, names, replies):
        w = cards["回锅肉"]
        require(w["mode"] == "window" and w["checked_count"] == 2, "Lost maximized checklist")
        if not replies:
            return "canvas_web_inspect", dict(target=w["ref"])
        if len(replies) == 1:
            doc = replies[0]["document"]
            require(any(n["id"] == "tag" for n in doc["elements"]), "Missing original badge")
            return "canvas_web_apply", dict(ops=[dict(
                op="patch", target=w["ref"], revision=replies[0]["revision"], remove=["tag"],
                append=[dict(id="footer", kind="badge", text="已完成两步",
                             style=dict(background="#7027bc", color="#ffffff"))])])
        require(replies[-1].get("verified") and w["revision"] == 3, "Missing structural edit")

    ask("move the badge to the bottom and show my progress", edit_full, "orb")
    changed = wait_state(lambda v: v[0][2] == 3 and v[0][4], "Missing in-window edit")
    pixels = sample_area(changed[0][3])
    require(changed[0][1] == views[0][1] and changed[0][7] and changed[0][5] == 2 and
            pixels.count(bytes.fromhex("7027bc")) > 100 and pixels.count(bytes.fromhex("142035")) > 12,
            "Missing footer pixels or an editor reset while the card was maximized")
    monitor.click(1244, 60)
    wait_state(lambda v: v[0][3] == moved_box and v[0][4] and v[0][6] == scroll,
               "Restore missed original rectangle or scroll position")
    run("ai canvas cards revoke", "CP revoked")
    wait_state(lambda v: not v[0][9] and v[0][4] and v[1][4], "Stale grant after revocation")
    denied = sample_area(timer, 4, 6)
    time.sleep(1.25)
    require(sample_area(timer, 4, 6) == denied, "Clock still live after revocation")
    run("ai canvas cards enable", "CP enabled")
    wait_state(lambda v: v[0][9], "Rebind failed")

    def close(cards, board, names, replies):
        if not replies:
            return "canvas_dismiss", dict(targets=[cards["回锅肉"]["ref"]])
        require(set(cards) == {"倒计时"} and replies[-1].get("verified") and
                replies[-1]["results"][0]["closed"], "Wrong post-close inventory")
    ask("Close the recipe.", close)
    wait_state(lambda v: list(v) == [1], "Unrelated countdown changed")
    recipe_key = re.search(rb"CP ([0-9a-f]{24})", run("ai canvas cards list"))
    require(recipe_key, "Missing the most recently closed object")
    capture(monitor, "closed")
    monitor.key("f3")
    # F3 starts a new WebView. Its guest cold-start budget is 40 seconds,
    # including rebinding and the first rendered projection (card_manager.cpp).
    saved = wait_state(lambda v: 0 in v and v[0][4] and v[0][5] == 2 and v[0][8],
                       "Reopen saved object", timeout=45)
    require(saved[0][1] > views[0][1] and saved[1][1] == views[1][1], "Generation did not change")
    require(serial.path.read_bytes().count(b"WIDGET_SAVE ") == 1, "Save replayed during edit or restore")

    def close_all(cards, board, names, replies):
        if not replies:
            return "canvas_web_apply", dict(ops=[dict(op="close", target=w["ref"])
                                                 for w in cards.values()])
        require(not cards and replies[-1].get("verified"), "Partial close or stale inventory")
    ask("Close the remaining cards.", close_all)
    wait_state(lambda v: not v, "Unreleased card")

    def ten(cards, board, names, replies):
        if not replies:
            require(not cards and board["web_cards"]["slots"] == 10, "Unreleased slot")
            return "canvas_web_apply", dict(ops=[
                dict(op="create", title=f"Card {i}", viewportVU=dict(w=16, h=9),
                     data=[dict(id="value", kind="counter", value=i*2)],
                     elements=[dict(id="value", kind="counter"),
                               dict(id="next", kind="button", bind="counter.increment", target="value")])
                for i in range(10)])
        require(len(cards) == 10 and replies[-1].get("verified") and len(replies[-1]["results"]) == 10,
                "Ten-card transaction or final projection missing")
    # The restore click above parks the guest cursor at (1244, 60).
    # Its tail intersects the second digit crop. Move it before creating
    # the board, so no evdev or compositing latency can pollute the baseline.
    monitor.move(16, 16)
    ten_cards = ask("Create ten counters.", ten)
    initial = wait_state(lambda v: len(v) == 10 and all(row[4] and row[11] == 1 for row in v.values()),
                         "Ten committed WebViews missing")
    first = ten_cards["Card 0"]["bounds"]
    second = ten_cards["Card 1"]["bounds"]
    slot = next(i for i, row in initial.items() if row[3] == first)
    boxes = [ten_cards[f"Card {i}"]["bounds"] for i in range(10)]

    def counter_frame():
        # One composed frame for the entire board. Reading each window
        # separately can span the transition from trial surfaces to content.
        pixels = frame(monitor)
        return tuple(ctx.window_pixels(monitor, pixels, (x+1, y+2, w-4, 2)) for x, y, w, _ in boxes)

    def ink_counts(areas):
        return [sum(c < 100 for c in area[::3]) for area in areas]

    def stable_counters(v):
        nonlocal previous
        areas = counter_frame()
        if previous is not None and areas != previous:
            print("Counter frame changed before click", ink_counts(previous), ink_counts(areas), flush=True)
        stable = areas == previous
        previous = areas
        return (stable and len(set(areas)) == 10 and min(ink_counts(areas)) > 10 and set(v) == set(initial) and
                all(row[4] and row[11] == 1 and row[1] == initial[i][1] for i, row in v.items()))

    previous = None
    wait_state(stable_counters, "Missing ten distinct counter values before interaction")
    before = previous
    capture(monitor, "ten-before")
    monitor.click((first[0]+8)*8, first[1]*8+50)
    monitor.move(16, 16)
    # SQLite acknowledgement and the WPE paint happen independently. Do
    # not re-send the click or infer failure from one fixed-delay snapshot.
    updated = wait_state(lambda v: slot in v and v[slot][11] >= 2,
                         "Counter click did not reach its record")
    require(set(updated) == set(initial) and all(
        row[1] == initial[i][1] and row[11] == (2 if i == slot else 1) for i, row in updated.items()
    ), "One counter event changed a sibling or wrote more than once")
    def painted(v):
        nonlocal after
        after = counter_frame()
        changed = [i for i, (old, new) in enumerate(zip(before, after)) if old != new]
        if any(i != 0 for i in changed):
            capture(monitor, "ten-changed")
            raise RuntimeError(f"Counter click changed siblings: {changed}, ink {ink_counts(before)} -> {ink_counts(after)}")
        return (v[slot][4] and changed == [0] and after[0] not in before and ink_counts(after)[0] > 10
                and set(v) == set(updated) and all(row[11] == updated[i][11] for i, row in v.items()))

    after = None
    wait_state(painted, "Counter state committed without a visible update")
    capture(monitor, "ten-clicked")

    def exchange(cards, board, names, replies):
        if not replies:
            ops = [dict(op="layout", target=cards[name]["ref"], revision=cards[name]["revision"], at=pos[:2])
                   for name, pos in (("Card 0", second), ("Card 1", first))]
            return "canvas_web_apply", dict(ops=ops)
        require(cards["Card 0"]["bounds"] == second and cards["Card 1"]["bounds"] == first and
                replies[-1].get("verified"), "Atomic exchange failed")

    ask("Swap the first two counters.", exchange)
    swapped = (after[1], after[0], *after[2:])
    wait_state(lambda v: len(v) == 10 and counter_frame() == swapped and all(
        row[1] == initial[i][1] and row[11] == (2 if i == slot else 1) for i, row in v.items()
    ), "Layout reset local state or changed a sibling")
    capture(monitor, "ten")
    ask("Close all ten counters.", close_all)
    require(serial.path.read_bytes().count(b"WIDGET_SAVE ") == 1, "Reused slot inherited a grant")
    run("ai orbit status", "actions=0", "document=0", "layout=daily")
    return recipe_key[1].decode()


def main(scenario=exercise):
    parser = argparse.ArgumentParser(description=scenario.__doc__ or __doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    parser.add_argument("--mode", choices=("WA", "WB", "all"), default="WA")
    parser.add_argument("--reboot", action="store_true", help="Reopen saved progress after a clean guest restart")
    args = parser.parse_args()
    for target in vm.ARCHES if args.arch == "all" else (args.arch,):
        for profile in ("WA", "WB") if args.mode == "all" else (args.mode,):
            check(target, profile, args.reboot, scenario=scenario)


if __name__ == "__main__":
    main()
