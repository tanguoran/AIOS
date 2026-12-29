"""Observe the real guest's outgoing messages using only loopback TLS and synthetic turns."""
import json
import re
import secrets
import time

from cloud_fixture import Handler, require
from input_test import Seat


def pair(question, answer):
    return [dict(role="user", content=question), dict(role="assistant", content=answer)]


class DialogueHandler(Handler):
    def respond(self, prompt, tools, request):
        f = self.server.fixture
        require(f.pending_chat, "Unexpected extra generation")
        expected, history, reply, step = f.pending_chat.pop(0)
        messages = request["messages"]
        if getattr(f, "expected_model", None):
            require(request["model"] == f.expected_model, "Incorrect model after switching")
        require(prompt == expected and messages[0]["role"] == "system" and
                messages[0]["content"].count("[AIOS context] ") == 1, "Missing fresh prompt or board")
        live = messages[1 + len(history):]
        require(messages[1:1+len(history)] == history and live and
                live[0] == dict(role="user", content=expected), "Incomplete or unauthorized dialogue history")
        require(len(live) == (3 if step else 1) and len(tools) == step, "Lost or repeated live tool chain")
        if step:
            require(tools[0]["tool_call_id"] == "call_system_time" and live[1]["role"] == "assistant" and
                    live[1]["tool_calls"][0]["id"] == "call_system_time" and
                    json.loads(tools[0]["content"])["status"] == "ok", "Tool receipt was not preserved")
            if f.live_tool is None:
                f.live_tool = live[1:]
            require(f.live_tool == live[1:], "A retry changed a completed tool call")
        f.wire_sizes.append(int(self.headers["Content-Length"]))
        if reply in (400, 413, 422):
            self.headers_for(reply)
            code = "context_length_exceeded" if reply == 400 else "invalid_schema"
            self.wfile.write(json.dumps(dict(error=dict(code=code, message="private-error-marker"))).encode())
            return
        self.headers_for(200, "text/event-stream")
        if reply is None:
            self.call("system_time", {})
            self.event({}, "tool_calls")
        else:
            self.event({"role": "assistant", "reasoning_content": "private-reasoning-marker"})
            # Large Unicode strings expand under the fixture's JSON escaping.
            # Split like a streaming provider, including across serial packet boundaries.
            for start in range(0, len(reply), 16384):
                last = start + 16384 >= len(reply)
                self.event({"content": reply[start:start+16384]}, "stop" if last else None)
        self.wfile.write(b'data: {"choices":[],"usage":{"prompt_tokens":54321}}\n\ndata: [DONE]\n\n')


class AlternateHandler(DialogueHandler):
    chat_path = "/v1/chat/completions"


def exercise_dialogue(console, monitor, fixture):
    run = console.command
    handler = fixture.http.RequestHandlerClass
    fixture.http.RequestHandlerClass = DialogueHandler
    fixture.live_tool = None
    fixture.pending_chat, fixture.wire_sizes = [], []
    history = []

    def expect(question, answer, *, skip=0, step=0):
        fixture.pending_chat.append((question, history[2*skip:], answer, step))

    def checked():
        require(not fixture.errors and not fixture.pending_chat, "A dialogue POST was lost or malformed")

    def ask(question, answer, save=True):
        expect(question, answer)
        response = run("ask " + question, "AI done. tools=0")
        # On busy ARM guests the kernel can interrupt ttyAMA0 in the
        # middle of a serial write. Remove only this exact diagnostic for
        # comparison. Still check every payload byte and the next POST.
        payload = re.sub(rb"\[ *\d+\.\d{6}\] hrtimer: interrupt took \d+ ns\r?\n", b"", response)
        require(answer.encode() in payload, "Visible response was clipped")
        require(all(b"private-reasoning-marker" not in data for data in (response, payload)),
                "Visible response included reasoning")
        checked()
        if save:
            history.extend(pair(question, answer))

    def rekey():
        fixture.key = secrets.token_urlsafe(32)
        console.wait(console.send("ai key"), b"API key (hidden, session only): ")
        console.wait(console.send(fixture.key), b"Key loaded for ", b"AIOS > ")
        run("ai status", "cloud=off key=loaded", "turns=0 share=off")
        run("ai on", "Cloud on:")
        history.clear()

    try:
        run("ai status", "turns=0 share=off", "turn_ms=600000", "args_bytes=65536", "timeout_ms=180000")
        # Copy a full-length reply from the *actual* answer card and submit
        # it through the orb. This covers both input paths in one session.
        pasted = "begin-" + "a" * (16384-10) + "-end"
        ask("first", pasted)
        expect(pasted, "Received.")
        seat = Seat(monitor)
        time.sleep(.45)
        monitor.click(752, 760)
        time.sleep(.45)
        seat.press("ctrl+c", "esc")
        seat.open()
        seat.press("ctrl+v")
        time.sleep(.6)
        seat.press("ret")
        deadline = time.monotonic() + 30
        while fixture.pending_chat and not fixture.errors and time.monotonic() < deadline:
            time.sleep(.1)
        checked()
        history.extend(pair(pasted, "Received."))
        time.sleep(.6)
        run("ai status", "turns=2 share=off", "history_sent=1 ", "prompt_tokens=54321")
        for i in range(10):
            ask("more", f"reply-{i}-" + "x" * 30000 + "-tail")
        ask("recall", "OK.")
        require(fixture.wire_sizes[-1] > 256*1024, "POST still capped at 256 KiB")
        run("ai status", "turns=13 share=off", "history_sent=12 ")
        print("PASS 16 KiB answer -> clipboard -> orb, repeated prompts, 12 intact prior pairs,",
              fixture.wire_sizes[-1], "POST bytes", flush=True)

        # The one-turn grant is consumed, and no response based on it may
        # become ordinary history. Ignore neither unrelated 4xx nor denial.
        run("ai context share once", "next question")
        ask("scoped", "Do not forward.", save=False)
        expect("bad", 422)
        failure = run("ask bad", "AI error: http http=422")
        checked()
        require(b"private-error-marker" not in failure, "Upstream error escaped")
        run("ai status", "turns=13 share=off", "history_retries=0 ")
        expect("time", None)
        expect("time", 400, step=1)
        expect("time", "Done.", skip=1, step=1)
        run("ask time", "Done.", "AI done. tools=1")
        checked()
        run("ai status", "turns=13 share=off", "history_sent=12 ", "history_retries=1 ",
            "last_requests=3 ", "mcp_calls=1")
        print("PASS rejected size after one real read, stable tool ID, one retry, no tool replay", flush=True)

        # Clearing through K must leave the cloud enabled. Do not touch
        # any personal disks or the user's running VM.
        seat.press("k")
        time.sleep(.5)
        monitor.click(400, 604)
        monitor.move(16, 16)
        time.sleep(.5)
        run("ai status", "turns=0 share=off", "cloud=on key=loaded")
        history.clear()
        ask("later", "A.")
        ask("later", "B.")
        expect("shorter", 413)
        expect("shorter", "C.", skip=1)
        run("ask shorter", "C.", "AI done. tools=0")
        checked()
        run("ai status", "turns=3 share=off", "history_sent=1 ", "history_retries=1 ")
        run("ai context revoke", "Context revoked")
        run("ai status", "turns=0 share=off")
        history.clear()
        ask("private", "No history.", save=False)
        run("ai context default", "Default context policy restored.")
        ask("new", "Fresh.")
        run("ai forget", "History cleared.")
        run("ai status", "turns=0 share=off")
        print("PASS K clear, 413, revoke, one-shot isolation, forget, no upstream error text", flush=True)
        history.clear()
        ask("full", "begin-" + "界" * ((256 * 1024 - 10) // 3) + "-end")
        ask("tail", "End.")
        run("ai status", "turns=2 share=off", "history_sent=1 ")
        run("ai forget", "History cleared.")
        print("PASS 256 KiB UTF-8 answer, serial delivery and next POST", flush=True)

        # Each rejection must shed complete pairs. Exhaust a compatible
        # server's unknown context limit without discarding local history.
        history.clear()
        for i in range(8):
            ask("repeat", str(i) + "x" * 1023)
        for skip in (0, 1, 2, 5):
            expect("reduce", 400, skip=skip)
        expect("reduce", "Reduced.", skip=8)
        run("ask reduce", "Reduced.", "AI done. tools=0")
        checked()
        run("ai status", "turns=9 share=off", "history_sent=0 ", "history_retries=4 ", "last_requests=5 ")
        run("ai forget", "History cleared.")
        history.clear()
        expect("empty", 413)
        run("ask empty", "AI error: http http=413")
        checked()
        run("ai status", "turns=0 share=off", "history_retries=0 ", "last_requests=1 ")
        run("ai forget", "History cleared.")
        print("PASS four size retries retained local pairs, no retry without history", flush=True)

        # A timeout change is not a new recipient. A model change, credential
        # replacement, disabling cloud or changing the endpoint is. Verify
        # both local counters and actual messages on the next request.
        status = run("ai status")
        model = next(x[6:].decode() for x in status.split() if x.startswith(b"model="))
        ask("before-timeout", "Keep this.")
        run("ai timeout 300000", "Timeout updated.")
        run("ai timeout 300001", "Use 500..300000 ms.")
        run("ai status", "timeout_ms=300000", "turns=1 share=off")
        ask("after-timeout", "Same session.")
        run("ai timeout 180000", "Timeout updated.")
        fixture.expected_model = "test-other-model"
        run("ai model " + fixture.expected_model, "Model updated. History cleared.")
        run("ai status", "turns=0 share=off")
        history.clear()
        ask("after-model", "Fresh model.")
        fixture.expected_model = model
        run("ai model " + model, "Model updated. History cleared.")
        history.clear()
        ask("original-model", "Fresh again.")
        rekey()
        ask("after-key", "New key.")
        base = f"https://10.0.2.2:{fixture.port}"
        run("ai endpoint " + base + "/v1", "Endpoint changed. Key and history cleared.")
        run("ai status", "cloud=off key=missing", "turns=0 share=off")
        fixture.http.RequestHandlerClass = AlternateHandler
        rekey()
        ask("at-v1", "Separate path.")
        run("ai off", "Key and history cleared.")
        run("ai status", "cloud=off key=missing", "turns=0 share=off")
        rekey()
        ask("after-off", "Reconnected.")
        run("ai endpoint " + base, "Endpoint changed. Key and history cleared.")
        fixture.http.RequestHandlerClass = DialogueHandler
        rekey()
        ask("original-endpoint", "No older messages.")
        run("ai forget", "History cleared.")
        print("PASS timeout preserves history, model, key, endpoint and cloud-off isolate actual POSTs", flush=True)
    finally:
        fixture.expected_model = None
        fixture.http.RequestHandlerClass = handler


class CapacityHandler(DialogueHandler):
    # Opt-in loopback stress test. Keep the smaller guard on all other fixtures.
    max_request_bytes = 16 * 1024 * 1024


def exercise_capacity(console, monitor, fixture):
    """Fill the local window through the real orb without serializing answers to the console."""
    seat = Seat(monitor)
    handler = fixture.http.RequestHandlerClass
    fixture.http.RequestHandlerClass = CapacityHandler
    fixture.pending_chat, fixture.wire_sizes = [], []
    history = []
    try:
        for index in range(34):
            # About 522 kB per encoded pair, leaving room for the full tool
            # catalog in a 32-pair POST. At 33 pairs the history must roll over.
            answer = f"pair-{index:02d}-" + '"' * 261000
            fixture.pending_chat.append(("a", history[-64:], answer, 0))
            seat.open()
            seat.press("a", "ret")
            until = time.monotonic() + 65
            time.sleep(.4)
            while True:
                metrics = console.command("ai status")
                if b"turn=active" not in metrics or fixture.errors:
                    break
                require(time.monotonic() < until, "Long response did not complete")
                time.sleep(.3)
            if fixture.pending_chat or fixture.errors:
                keys = (b"turns=", b"history_sent=", b"prompt_bytes=", b"last_http=",
                        b"last_outcome=", b"last_issue=", b"last_requests=")
                counts = [v.decode("ascii") for v in metrics.split() if v.startswith(keys)]
                raise RuntimeError(f"Capacity turn {index+1} failed. {counts} {fixture.errors}")
            sent, kept = min(32, index), min(32, index+1)
            require({b"last_outcome=done", b"history_retries=0", f"turns={kept}".encode(),
                     f"history_sent={sent}".encode(), f"prompt_bytes={fixture.wire_sizes[-1]}".encode()}
                    <= set(metrics.split()), "Unexpected delivery counts at pair " + str(index+1))
            history.extend(pair("a", answer))
            if (index+1) % 8 == 0 or index >= 32:
                print("PASS", index+1, "answers,", sent, "prior pairs in", fixture.wire_sizes[-1],
                      "POST bytes,", kept, "retained", flush=True)
        require(len(fixture.wire_sizes)==34 and min(fixture.wire_sizes[-2:])>16_700_000,
                "Did not reach the local request boundary")
        console.command("ai forget", "History cleared.")
        console.command("ai status", "turns=0 share=off")
        print("PASS full-size HTTPS POST and rolling eviction of whole escaped pairs", flush=True)
    finally:
        fixture.http.RequestHandlerClass = handler
