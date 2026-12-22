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


class ContextHandler(Handler):
    def respond(self, prompt, tools, request):
        test = self.server.fixture
        messages = request["messages"]
        marker = "[AIOS context] "
        require(messages[0]["content"].count(marker) == 1, "Missing or duplicate projection")
        projection = json.loads(messages[0]["content"].split(marker)[1])
        require(projection["schema"] == "aios.context/0.1", "Wrong schema")
        require(projection["snapshot"] not in test.snapshots, "Stale snapshot")
        test.snapshots.add(projection["snapshot"])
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
            test.release.wait(5)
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
    run("ai context explain", "requests=2", "fields=task,layout")
    run("ask minimal", "OK.")
    run("ai context share once", "next question")
    run("ask text only", "OK.")
    run("ask text only unlisted", "AI error: unexpected_tools", "requests=1 tools=0")
    reply = run("ask map of Japan", "[system_status denied]", "presentation=not_submitted")
    require(b"I drew a map!" not in reply, "False success escaped")
    run("ai status", "last_commits=0", "evidence=no_apply")
    run("ai context share once", "next question")
    serial.wait(serial.send("ask hold"), b"Pending.")
    try:
        run("ai context revoke", "Context revoked")
    finally:
        fixture.release.set()
    run("ai context explain", "share=off")
    run("ask private", "OK.")
    run("ai off", "Key and history cleared.")
    if fixture.errors or len(fixture.events) != 9:
        raise RuntimeError(f"Projection failure: {fixture.errors!r}")
    print("PASS 9 HTTPS projections, consent expiry, text-only, unlisted tool, false claim and in-flight revocation")


def main():
    cloud.canvas.LOGS.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        directory = Path(tmp)
        with Fixture(directory) as fixture:
            fixture.http.RequestHandlerClass = ContextHandler
            fixture.snapshots = set()
            fixture.release = threading.Event()
            with cloud.launch(directory, fixture) as vm:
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
