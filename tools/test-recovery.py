"""Exercise inference recovery with a local TLS fixture and read-only guest tools."""
import importlib.util
import json
from pathlib import Path
import tempfile
import threading

from cloud_fixture import Fixture, require


spec = importlib.util.spec_from_file_location("context_guest", Path(__file__).with_name("test-context-guest.py"))
checks = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checks)
cloud = checks.cloud

TIME, INSPECT = "system_time", "canvas_inspect"
RESUME = "[recovery=resume detail=missing_done]"
# Each question starts with one decision. The entries below cover execution
# requests only. A cut closes TLS cleanly after finish_reason.
CASES = {
    "repair": ("read", "cut", "answer"),
    "duplicate": ("read", "cut", "replay"),
    "mixed": ("read", "cut", "mixed"),
    "exhausted": ("read", "cut", "cut"),
    "first": ("cut", "answer"),
    "markup": ("read", "markup", "answer"),
    "partial": ("visible",),
    "denied": ("401",),
    "cancel": ("cut", "wait"),
    "fresh": ("large", "answer"),
}


class RecoveryHandler(checks.ContextHandler):
    def decide(self, prompt, projection):
        require(prompt in CASES, "Unexpected question or extra user message")
        return {"action": "inspect"}

    def execute(self, prompt, tools, request, projection):
        fixture = self.server.fixture
        sequence = CASES[prompt]
        stage = fixture.events.count(prompt)
        require(stage < len(sequence), "Unexpected extra request")
        fixture.events.append(prompt)
        action = sequence[stage]
        messages = request["messages"]
        require(messages[0]["role"] == "system", "Missing system prompt")
        recovering = any(s in ("cut", "markup") for s in sequence[:stage])
        phase = "recovery" if recovering else "tool" if stage else "initial"
        require(projection["phase"] == phase, "Unexpected phase or repeated decision during recovery")
        require(messages[0]["content"].count("[AIOS recovery]") == int(recovering),
                "Missing or leaked recovery instruction")
        names = {t["function"]["name"] for t in request.get("tools", [])}
        if recovering:
            require(messages[1:] == fixture.before_cut, "Recovery changed history or receipts")
            require("system_status" not in names, "Recovery advertised a privileged tool")
        # A second inference can only refer to the original tool and its exact receipt.
        previous = sequence[0] if stage else None
        name = {"read": TIME, "large": INSPECT}.get(previous)
        require(len(tools) == int(bool(name)), "Missing or duplicate tool receipt")
        if name:
            require(tools[0]["tool_call_id"] == "original", "Wrong tool ID")
            receipt = json.loads(tools[0]["content"])
            require(receipt["status"] == "ok" and ("jst" if name == TIME else "ai_nodes") in receipt,
                    "Read-only tool failed")
            if recovering:
                require(name not in names, "Already executed tool still available")
        if action == "401":
            self.headers_for(401)
            return
        self.headers_for(200, "text/event-stream")
        if action in ("read", "replay", "mixed", "large"):
            # Padding makes a valid 64 KiB JSON object without drawing anything.
            args = "{" + " " * 65534 + "}" if action == "large" else "{}"
            calls = []
            if action == "mixed":
                # A valid prefix must not run before a replay in the same batch.
                require(INSPECT in names, "Expected an available read-only tool")
                calls.append({"index": 0, "id": "prefix", "type": "function",
                              "function": {"name": INSPECT, "arguments": "{}"}})
            calls.append({"index": len(calls), "id": "changed" if recovering else "original",
                          "type": "function", "function": {
                              "name": INSPECT if action == "large" else TIME, "arguments": args}})
            self.event({"role": "assistant", "tool_calls": calls}, "tool_calls")
        elif action == "cut":
            fixture.before_cut = messages[1:]
            self.event({"role": "assistant"}, "stop")
            return
        elif action == "markup":
            fixture.before_cut = messages[1:]
            self.event({"content": "  \n "})
            self.event({"content": "<｜"})
            self.event({"content": "｜DSML｜｜"})
            return
        elif action == "visible":
            self.event({"content": "Already visible."}, "stop")
            return
        elif action == "wait":
            self.event({"content": "Waiting."})
            fixture.cancelled.wait(6)
            return
        else:
            self.event({"content": "Finished."}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


def exercise(serial, fixture):
    serial.wait(0, b"Protocol ready 1280x800 uid=1000", b"AIOS: eth0 ready ip=",
                cloud.PROMPT, timeout=40)
    run = serial.command
    endpoint = f"https://10.0.2.2:{fixture.port}"
    run("ai endpoint " + endpoint, "Endpoint changed. Key and history cleared.")
    serial.wait(serial.send("ai key"), b"API key (hidden, session only): ")
    serial.hidden = True
    serial.wait(serial.send(fixture.key), b"Key loaded for " + endpoint.encode(), cloud.PROMPT)
    serial.hidden = False
    run("ai on", "Cloud on:", endpoint)
    for prompt, end in (
        ("repair", "AI done. tools=1"),
        ("duplicate", "AI error: replay_blocked requests=4 tools=1"),
        ("mixed", "AI error: replay_blocked requests=4 tools=1"),
        ("exhausted", "AI error: protocol http=200 detail=missing_done requests=4 tools=1"),
    ):
        reply = run("ask " + prompt, "[system_time ok]", RESUME, end)
        if reply.count(b"[system_time ok]") != 1 or reply.count(RESUME.encode()) != 1:
            raise RuntimeError("Expected one local execution and one continuation")
        if b"[canvas_inspect " in reply:
            raise RuntimeError("Unexpected execution before replay rejection")
        if prompt == "repair":
            run("ai status", "last_issue=missing_done", "last_requests=4", "last_tools=1",
                "action=inspect", "decisions=1",
                "last_commits=0", "resumed=1", "local_receipt=0", "last_outcome=done")
        if prompt in ("duplicate", "mixed"):
            run("ai status", "last_issue=missing_done", "last_outcome=replay_blocked",
                "last_tools=1", "resumed=1")
    run("ask first", RESUME, "Finished.", "AI done. tools=0")
    reply = run("ask markup", "[recovery=resume detail=tool_markup]", "Finished.", "AI done. tools=1")
    if reply.count(b"[system_time ok]") != 1 or b"DSML" in reply:
        raise RuntimeError("Markup leaked or the successful operation was replayed")
    run("ask partial", "Already visible.", "AI error: protocol http=200 detail=missing_done",
        "requests=2 tools=0")
    run("ask denied", "AI error: http http=401", "requests=2 tools=0")
    serial.wait(serial.send("ask cancel"), RESUME.encode(), b"Waiting.")
    try:
        run("ai cancel", "AI cancelled.", timeout=4)
    finally:
        fixture.cancelled.set()
    run("ask fresh", "[canvas_inspect ok]", "Finished.", "AI done. tools=1")
    run("ai status", "last_issue=none", "last_requests=3", "last_tools=1", "resumed=0",
        "action=inspect", "decisions=1", "last_commits=0")
    run("ai off", "Cloud off. Key and history cleared.")
    if b"last_issue=" in run("ai status", "cloud=off key=missing", "turns=0 share=off"):
        raise RuntimeError("Recovery diagnostics survived session revocation")
    expected = [prompt for prompt, sequence in CASES.items() for _ in sequence]
    if (fixture.errors or fixture.events != expected or fixture.pending is not None or
            fixture.decisions != [(prompt, "inspect") for prompt in CASES] or
            len(fixture.snapshots) != len(expected) + len(CASES)):
        raise RuntimeError(f"Unexpected HTTPS trace {fixture.events!r}, errors {fixture.errors!r}")
    print(f"PASS {len(CASES)} decisions, {len(expected)} execution requests, once-only recovery and 64 KiB read-only call")


def main():
    cloud.canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with Fixture(directory) as fixture:
            fixture.http.RequestHandlerClass = RecoveryHandler
            checks.prepare_context(fixture)
            fixture.cancelled = threading.Event()
            with cloud.launch(directory, fixture, staged=True) as vm:
                serial = cloud.Serial(vm, fixture)
                try:
                    exercise(serial, fixture)
                    serial.wait(serial.send("poweroff"), b" ro.", b"Power down")
                    if vm.wait(timeout=10) != 0:
                        raise RuntimeError("QEMU exited with an error")
                finally:
                    if vm.poll() is None:
                        vm.kill()
                    serial.save("recovery")


if __name__ == "__main__":
    main()
