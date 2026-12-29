"""Check outgoing projections and negative receipts via read-only local HTTPS."""
import importlib.util
import json
from pathlib import Path
import tempfile
import threading
from cloud_fixture import Fixture, Handler, require

spec = importlib.util.spec_from_file_location("cloud_test", Path(__file__).with_name("test-cloud.py"))
cloud = importlib.util.module_from_spec(spec)
spec.loader.exec_module(cloud)

LOOKUP = "How does AIOS display a live clock?"
CONTEXT_BUDGET = 4096
BOARD_BUDGET = 32768


def prepare_context(fixture):
    fixture.snapshots = set()
    fixture.release = threading.Event()
    fixture.holding = threading.Event()
    fixture.decisions = []
    fixture.decision_refs = set()
    fixture.pending = None
    fixture.running = None


class ContextHandler(Handler):
    def decide(self, prompt, projection):
        if prompt == LOOKUP and self.server.fixture.pending is None:
            return {"action": "retrieve", "query": "canvas clock"}
        if prompt == "map of Japan":
            return {"action": "canvas", "goal": "graphic"}
        if prompt in ("audit", "hold"):
            return {"action": "inspect"}
        require(prompt in ("minimal", "private", "text only", "text only unlisted", LOOKUP),
                "Unexpected decision question")
        return {"action": "answer"}

    def respond(self, prompt, tools, request):
        test = self.server.fixture
        messages = request["messages"]
        system = messages[0]["content"]
        marker = "[AIOS context] "
        require(messages[0]["role"] == "system" and system.count(marker) == 1, "Missing or duplicate projection")
        block = system.split(marker)[1].splitlines()[0]
        size = len(block.encode())
        require(size <= CONTEXT_BUDGET + BOARD_BUDGET and all(s not in block for s in
                ("private-body", "timeA.", "https://", "http://")), "Oversized or unfiltered projection")
        projection = json.loads(block)
        board_size = 0
        if "board" in projection:
            # Only the whiteboard may consume its separate UTF-8 allowance.
            board_size = len(b',"board":') + len(json.dumps(
                projection["board"], ensure_ascii=False, separators=(",", ":")).encode())
        require(board_size <= BOARD_BUDGET and size-board_size <= CONTEXT_BUDGET,
                "Board and context exceeded their independent budgets")
        require(projection["schema"] == "aios.context/0.1", "Wrong schema")
        require(projection["snapshot"] not in test.snapshots, "Stale snapshot")
        test.snapshots.add(projection["snapshot"])
        if projection["phase"] == "decision":
            more = test.pending == (LOOKUP, "retrieve") and prompt == LOOKUP
            correction = (test.pending == ("minimal", "answer") and prompt == "minimal"
                          and "[AIOS format correction]" in system)
            require(test.pending is None or more or correction, "Decision repeated before execution")
            require(system.count("[AIOS decision]") == 1 and request.get("response_format") == {"type": "json_object"}
                    and not tools and not request.get("tools"), "Decision must return JSON without tool calls")
            # Identical follow-ups are separate turns. Only a complete pair
            # from an earlier question may precede the one live user message.
            prior = messages[1:-1]
            require(messages[-1] == {"role": "user", "content": prompt} and len(prior) % 2 == 0,
                    "Rewritten decision question or incomplete dialogue pair")
            earlier = iter(test.decisions)
            for user, reply in zip(prior[::2], prior[1::2]):
                require(set(user) == set(reply) == {"role", "content"} and user["role"] == "user"
                        and reply["role"] == "assistant" and isinstance(reply["content"], str)
                        and any(prev == user["content"] for prev, _ in earlier),
                        "Invented, reordered or repeated decision history")
            require(system.count("[AIOS knowledge]") == int(more), "Missing or leaked retrieval evidence")
            if more:
                evidence = json.loads(system.split("[AIOS knowledge]")[1].strip().splitlines()[0])
                rows = evidence["results"]
                require(rows and all(r["source"] and "revision" in r and r["text"].strip() for r in rows)
                        and rows[0]["source"] == "canvas.clock" and "timeA.hms" in rows[0]["text"],
                        "Retrieval supplied no relevant clock evidence")
            if prompt == "private":
                require("board" not in projection and projection["coverage"] == "unavailable",
                        "Decision ignored revoked context")
            else:
                board = projection["board"]
                require(board["complete"] and board["frame_ready"] and "dismiss_targets" not in board,
                        "Unverified frame or pre-authorized dismissal")
                for w in board["windows"]:
                    require("dismiss_ref" not in w and not w.get("dismissible") and not w.get("edit_target"),
                            "Premature edit or dismissal grant")
                    if w["role"] == "browser" or w.get("pinned"):
                        require("ref" not in w, "Protected window offered for dismissal")
                        continue
                    ref = w["ref"]
                    require(isinstance(ref, str) and ref.startswith("d") and ref not in test.decision_refs,
                            "Invalid or reused decision target")
                    test.decision_refs.add(ref)
            choice = self.decide(prompt, projection)
            if prompt == "minimal" and not correction:
                choice["answer"] = "Never show this premature draft."
            test.dismiss_targets = set(choice.get("targets", [])) if choice["action"] == "dismiss" else set()
            test.pending = (prompt, choice["action"])
            test.decisions.append(test.pending)
            self.headers_for(200, "text/event-stream")
            self.event({"content": json.dumps(choice, separators=(",", ":"))}, "stop")
            self.wfile.write(b"data: [DONE]\n\n")
            return
        require("[AIOS decision]" not in system, "Decision instructions leaked into execution")
        if projection["phase"] == "initial":
            require(test.pending and test.pending[0] == prompt and test.pending[1] != "retrieve" and not tools,
                    "Missing decision before execution")
            require(set(projection.get("board", {}).get("dismiss_targets", [])) == test.dismiss_targets,
                    "Dismissal grants differ from the selected decision references")
            test.running = test.pending
            test.pending = None
        require(test.pending is None and test.running and test.running[0] == prompt,
                "Tool round outside the decided turn")
        if test.running[1] == "answer":
            require(not any(t["function"]["name"].startswith(("canvas_", "orbit_")) for t in request.get("tools", [])),
                    "Answer unexpectedly granted a canvas or browser tool")
        if test.running[1] == "inspect":
            names = {t["function"]["name"] for t in request.get("tools", [])}
            read_only = {"canvas_inspect", "canvas_discover", "system_time"}
            if projection["phase"] == "recovery":
                require(names <= read_only, "Recovery regained a privileged or write tool")
            else:
                require(names == read_only | {"system_status"}, "Unexpected inspection permissions")
        self.execute(prompt, tools, request, projection)

    def execute(self, prompt, tools, request, projection):
        test = self.server.fixture
        messages = request["messages"]
        names = {t["function"]["name"] for t in request.get("tools", [])}
        test.events.append(prompt)
        if prompt == "audit":
            require("task" in projection and "layout" in projection, "Missing shared task")
            layout = projection["layout"]
            require(layout["scope"] == "related" and layout["frame_ready"], "Unverified board context")
            require(layout["display_revision"] == layout["scene_rev"], "Layout ahead of the display")
            require(layout["positions"]["options"], "No measured positions")
            require(projection["preferences"]["density"] == "compact", "No preference")
            require(projection["phase"] == ("tool" if tools else "initial"), "Wrong phase")
            require("occupied" not in str(tools), "Unfiltered occupied areas")
        elif prompt in ("minimal", "private"):
            require(len(messages) == 2, "Old history")
            require("layout" not in projection and "preferences" not in projection, "Leaked layout")
            if prompt == "private":
                require("board" not in projection and projection["coverage"] == "unavailable"
                        and not any(name.startswith("canvas_") for name in names), "Revocation ignored")
            else:
                require(projection["coverage"] == "board" and projection["board"]["frame_ready"],
                        "Missing default board state")
        elif prompt in ("text only", "text only unlisted"):
            require("layout" not in projection and "canvas_apply" not in names, "Text-only bypass")
        elif prompt == "hold":
            require("layout" in projection, "Missing active consent")
        elif prompt == LOOKUP:
            require(test.decisions[-2:] == [(LOOKUP, "retrieve"), (LOOKUP, "answer")],
                    "Lookup skipped its second decision")
        elif prompt != "map of Japan":
            require(False, "Unexpected turn")
        self.headers_for(200, "text/event-stream")
        if prompt == "text only unlisted":
            # A provider may ignore its advertised tool list. Reject before
            # reading the scene or sending a receipt back to the provider.
            self.call("canvas_inspect", {})
            self.event({}, "tool_calls")
        elif prompt == "audit" and not tools:
            self.call("canvas_inspect", {})
            self.event({}, "tool_calls")
        elif prompt == "map of Japan" and not tools:
            # An ungranted read is final. The provider then falsely claims a
            # drawing. This fixture never constructs an apply or a scene.
            self.call("system_status", {})
            self.event({}, "tool_calls")
        elif prompt == "hold":
            self.event({"content": "Pending."})
            test.holding.set()
            test.release.wait(15)
            return
        else:
            content = "I drew a map!" if prompt == "map of Japan" else "OK."
            self.event({"content": content}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


def exercise(serial, fixture):
    serial.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=", cloud.PROMPT, timeout=40)
    run = serial.command
    endpoint = f"https://10.0.2.2:{fixture.port}"
    run("ai endpoint " + endpoint, "Endpoint changed.")
    serial.wait(serial.send("ai key"), b"API key (hidden, session only): ")
    serial.hidden = True
    serial.wait(serial.send(fixture.key), b"Key loaded for " + endpoint.encode(), cloud.PROMPT)
    serial.hidden = False
    run("ai on", "Cloud on:")
    run("ai context pref next density compact", "preference updated")
    run("ai context share once", "next question")
    run("ask audit", "[canvas_inspect ok]", "AI done. tools=1")
    run("ai context explain", "requests=3", "fields=task,layout")
    reply = run("ask minimal", "OK.")
    require(b"premature draft" not in reply, "Decision text escaped")
    run("ai status", "last_requests=3", "action=answer", "decisions=2", "corrected=1")
    run("ai context share once", "next question")
    run("ask text only", "OK.")
    run("ask text only unlisted", "AI error: unexpected_tools", "requests=2 tools=0")
    reply = run("ask map of Japan", "[system_status denied]", "presentation=not_submitted")
    require(b"I drew a map!" not in reply, "False success escaped")
    run("ai status", "last_commits=0", "evidence=no_apply")
    run("ask " + LOOKUP, "OK.", "AI done. tools=0")
    status = run("ai status", "last_requests=3", "last_tools=0", "last_commits=0",
                 "action=answer", "decisions=2", "retrievals=1", "docs=")
    require(b"docs=0" not in status, "Lookup returned no knowledge")
    run("ai context share once", "next question")
    serial.send("ask hold")
    try:
        # A pending canvas response may be buffered until it is verified.
        require(fixture.holding.wait(15), "Provider did not receive the in-flight shared request")
        run("ai context revoke", "Context revoked")
    finally:
        fixture.release.set()
    run("ai context explain", "share=off")
    run("ask private", "OK.")
    run("ai off", "Key and history cleared.")
    if fixture.errors or len(fixture.events) != 10 or len(fixture.decisions) != 10 or len(fixture.snapshots) != 20:
        raise RuntimeError(f"Projection failure: {fixture.errors!r}")
    print("PASS 20 HTTPS projections, model decisions, retrieval, consent expiry, false claim and revocation")


def main():
    cloud.canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with Fixture(directory) as fixture:
            fixture.http.RequestHandlerClass = ContextHandler
            prepare_context(fixture)
            with cloud.launch(directory, fixture, staged=True) as vm:
                serial = cloud.Serial(vm, fixture)
                try:
                    exercise(serial, fixture)
                    serial.wait(serial.send("poweroff"), b" ro.", b"Power down")
                    if vm.wait(timeout=10):
                        raise RuntimeError("Guest did not shut down")
                finally:
                    if vm.poll() is None:
                        vm.kill()
                    serial.save("context")


if __name__ == "__main__":
    main()
