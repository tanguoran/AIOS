"""Exercise long read-only tool chains in a disposable ARM64 guest over local HTTPS."""
import importlib.util
import json
from pathlib import Path
import tempfile

from cloud_fixture import Fixture, require


spec = importlib.util.spec_from_file_location("context_guest", Path(__file__).with_name("test-context-guest.py"))
checks = importlib.util.module_from_spec(spec)
spec.loader.exec_module(checks)
cloud = checks.cloud

# Seven different batches and one final answer exceed both former turn limits.
TIME, INSPECT, DISCOVER = "system_time", "canvas_inspect", "canvas_discover"
CHAIN = [(TIME,), (INSPECT, DISCOVER), (TIME, INSPECT), (DISCOVER, TIME),
         (INSPECT, TIME), (DISCOVER, INSPECT), (TIME, INSPECT, DISCOVER)]
BATCHES = {"chain": CHAIN, "loop": [(INSPECT,)] * 3, "recover": [(INSPECT,)]}


class ChainHandler(checks.ContextHandler):
    def decide(self, prompt, projection):
        require(prompt in BATCHES, "Unexpected test question")
        return {"action": "inspect"}

    def execute(self, prompt, tools, request, projection):
        events = self.server.fixture.events
        stage = events.count(prompt)
        require(projection["phase"] == ("tool" if stage else "initial"), "Wrong inspection phase")
        batches = BATCHES[prompt]
        require(stage < len(batches) or (prompt != "loop" and stage == len(batches)),
                "Unexpected continuation")
        previous = [name for batch in batches[:stage] for name in batch]
        require(len(tools) == len(previous), "Wrong number of tool receipts")
        for i, (name, tool) in enumerate(zip(previous, tools)):
            require(tool["tool_call_id"] == f"{prompt}_{i}", "Out-of-order tool receipt")
            result = json.loads(tool["content"])
            require(result["status"] == "ok", "Read-only tool failed")
            field = {TIME: "jst", INSPECT: "ai_nodes", DISCOVER: "features"}[name]
            require(field in result, "Mismatched tool response")
        events.append(prompt)
        self.headers_for(200, "text/event-stream")
        if stage == len(batches):
            self.event({"content": "Finished."})
            self.event({}, "stop")
        else:
            # New transport IDs must not disguise an unchanged inspection loop.
            calls = [{"index": i, "id": f"{prompt}_{len(tools) + i}", "type": "function",
                      "function": {"name": name, "arguments": "{}"}}
                     for i, name in enumerate(batches[stage])]
            self.event({"role": "assistant", "tool_calls": calls})
            self.event({}, "tool_calls")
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
    run("ask chain", "Finished.", "AI done. tools=14", timeout=30)
    run("ai status", "last_requests=9", "last_tools=14", "last_commits=0", "action=inspect", "decisions=1")
    run("ask loop", "AI error: tool_loop requests=4 tools=3")
    run("ask recover", "[canvas_inspect ok]", "Finished.", "AI done. tools=1")
    run("ai status", "last_requests=3", "last_tools=1", "last_commits=0", "action=inspect", "decisions=1")
    run("ai off", "Cloud off. Key and history cleared.")
    run("ai status", "cloud=off key=missing", "turns=0 share=off", "tool_policy=deadline")
    expected = ["chain"] * 8 + ["loop"] * 3 + ["recover"] * 2
    if (fixture.errors or fixture.events != expected or fixture.pending is not None or
            fixture.decisions != [(prompt, "inspect") for prompt in BATCHES] or
            len(fixture.snapshots) != len(expected) + len(BATCHES)):
        raise RuntimeError(f"Unexpected HTTPS trace {fixture.events!r}, errors {fixture.errors!r}")
    print("PASS 3 decisions, 13 execution requests, 14-tool chain, loop stop and next-turn recovery")


def main():
    cloud.canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with Fixture(directory) as fixture:
            fixture.http.RequestHandlerClass = ChainHandler
            checks.prepare_context(fixture)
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
                    serial.save("tool-chain")


if __name__ == "__main__":
    main()
