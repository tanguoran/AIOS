"""Loopback HTTPS fixture for the AIOS streaming client. No external requests."""

import hmac
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import secrets
import ssl
import subprocess
import tempfile
import threading
import time


class Fixture:
    """Use with Fixture(tmpdir) as server. Only fixed event names enter the trace."""

    def __init__(self, tmpdir):
        self.tmpdir = tmpdir
        self.key = secrets.token_urlsafe(32)
        self.clock_answer = None
        self.errors = []
        self.events = []

    def __enter__(self):
        self.files = tempfile.TemporaryDirectory(dir=self.tmpdir)
        directory = Path(self.files.name)
        self.ca = directory / "fixture.pem"
        private = directory / "fixture.key"
        config = directory / "openssl.cnf"
        config.write_text("""[req]
distinguished_name = dn
prompt = no
x509_extensions = extensions
[dn]
CN = AIOS disposable test server
[extensions]
basicConstraints = critical,CA:TRUE
keyUsage = critical,keyCertSign,digitalSignature,keyEncipherment
extendedKeyUsage = serverAuth
subjectAltName = IP:10.0.2.2,IP:127.0.0.1
""")
        subprocess.run(["openssl", "req", "-new", "-x509", "-nodes", "-newkey", "rsa:2048",
                        "-sha256", "-days", "7", "-config", config, "-keyout", private,
                        "-out", self.ca], check=True, capture_output=True, timeout=15)
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        context.load_cert_chain(self.ca, private)
        self.http = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
        self.http.fixture = self
        self.http.socket = context.wrap_socket(self.http.socket, server_side=True)
        self.port = self.http.server_port
        self.worker = threading.Thread(target=self.http.serve_forever, daemon=True)
        self.worker.start()
        return self

    def __exit__(self, *exc):
        self.http.shutdown()
        self.http.server_close()
        self.worker.join()
        self.files.cleanup()


class RequestError(Exception):
    pass


def require(condition, message):
    if not condition:
        raise RequestError(message)


class Handler(BaseHTTPRequestHandler):
    max_request_bytes = 1024 * 1024
    chat_path = "/chat/completions"

    def finish(self):
        super().finish()
        # A connection-delimited HTTP response needs TLS close_notify. Simply
        # dropping the socket is an unexpected EOF with the guest's OpenSSL.
        try:
            self.connection.settimeout(1)
            self.connection.unwrap().close()
        except OSError:
            pass

    def log_message(self, *args):
        pass  # Never persist headers, URLs, or request content.

    def headers_for(self, status, mime="application/json"):
        self.send_response(status)
        self.send_header("Content-Type", mime)
        self.send_header("Connection", "close")
        self.end_headers()

    def do_GET(self):
        fixture = self.server.fixture
        if self.path != "/models" or "Authorization" in self.headers:
            fixture.errors.append("Expected unauthenticated GET /models")
            self.headers_for(400)
            return
        fixture.events.append("models")
        self.headers_for(401)

    def do_POST(self):
        fixture = self.server.fixture
        try:
            require(self.path == self.chat_path, "Unexpected POST path")
            require(hmac.compare_digest(self.headers.get("Authorization", ""), "Bearer " + fixture.key),
                    "Incorrect authorization header")
            require(self.headers.get_content_type() == "application/json", "Expected JSON")
            require("text/event-stream" in self.headers.get("Accept", ""), "Expected SSE")
            size = int(self.headers.get("Content-Length", 0))
            require(0 < size <= self.max_request_bytes, "Invalid request length")
            request = json.loads(self.rfile.read(size))
            require(request["stream"] is True, "Expected streaming request")
            messages = request["messages"]
            user = max(i for i, item in enumerate(messages) if item["role"] == "user")
            prompt = messages[user]["content"].strip()
            reviews = [i for i, item in enumerate(messages) if item["role"] == "user"
                       and "[AIOS visual review]" in item["content"]]
            if reviews:
                require(reviews == [user], "Repeated or leaked visual review")
                prior = [m["content"] for m in messages[:user] if m["role"] == "user"]
                require(prior and prior[-1] in ("show me the time", "compare two queues"),
                        "Missing original question")
                require(all(t["function"]["name"] != "system_status" for t in request["tools"]),
                        "Review must not request storage access")
                if prior[-1] == "compare two queues":
                    require(messages[user - 1]["content"] == "First answer.", "Missing draft")
                    fixture.events.append("review:unavailable")
                    self.headers_for(503)
                    return
                require(fixture.clock_answer and messages[user - 1]["role"] == "assistant"
                        and messages[user - 1]["content"] == fixture.clock_answer,
                        "Missing provisional clock answer")
                prompt = "clock review"
            tools = [item for item in messages[user + 1:] if item["role"] == "tool"]
            self.respond(prompt, tools, request)
        except (ConnectionError, ssl.SSLError):
            pass  # Timeout and cancellation deliberately close the connection.
        except (RequestError, KeyError, TypeError, ValueError, AttributeError, IndexError) as exc:
            # Only expose our own fixed diagnostics, never rejected request bytes.
            fixture.errors.append(str(exc) if isinstance(exc, RequestError) else "Invalid request")
            self.headers_for(400)

    def event(self, delta, finish=None):
        chunk = {"object": "chat.completion.chunk",
                 "choices": [{"index": 0, "delta": delta, "finish_reason": finish}]}
        data = b"data: " + json.dumps(chunk, separators=(",", ":")).encode() + b"\r\n\r\n"
        # Fragment the SSE framing separately from the JSON argument fragments.
        self.wfile.write(data[:3])
        time.sleep(0.005)
        self.wfile.write(data[3:])

    def call(self, name, args):
        raw = json.dumps(args, separators=(",", ":"))
        split = len(raw) // 2
        self.event({"role": "assistant", "tool_calls": [
            {"index": 0, "id": "call_" + name, "type": "function",
             "function": {"name": name, "arguments": raw[:split]}}]})
        self.event({"tool_calls": [{"index": 0, "function": {"arguments": raw[split:]}}]})

    def respond(self, prompt, tools, request):
        events = self.server.fixture.events
        comparison = "compare pipes and shared memory"
        require(prompt in {"draw", "time", "show me the time", "clock review", comparison, "status", "json",
                           "compare two queues", "compare without charts",
                           "broken", "slow", "bad", "cancel", "unknown", "remember", "recall", "fresh"},
                "Expected fixture prompt")
        require(len(tools) <= (2 if prompt in ("draw", "clock review", comparison) else 1),
                "Expected fewer tool rounds")
        if not tools and prompt in (comparison, "cancel") and self.server.fixture.clock_answer:
            history = [(msg["role"], msg.get("content")) for msg in request["messages"][1:-1]]
            require(history == [("user", "fresh"), ("assistant", "Blue.")],
                    "Visual turns must not replace or extend ordinary history")

        def result(name):
            require(tools[-1]["tool_call_id"] == "call_" + name, "Expected matching tool call ID")
            value = json.loads(tools[-1]["content"])
            require(isinstance(value, dict), "Expected object tool result")
            return value

        call = None
        pieces = ()
        if prompt == "compare without charts":
            require(all(not t["function"]["name"].startswith("canvas_") for t in request["tools"]),
                    "Text-only turns should not offer any canvas tools")
            if not tools:
                events.append("private:attempt")
                call = ("canvas_apply", {"base_rev": 0, "viewport_rev": 1, "preset": "clock"})
            else:
                require(result("canvas_apply")["status"] == "suppressed", "Expected local veto")
                events.append("private:suppressed")
                pieces = ("Text only.",)
        elif prompt == "compare two queues":
            events.append("review:draft")
            pieces = ("First answer.",)
        elif prompt == "show me the time":
            if not tools:
                events.append("clock:time")
                call = ("system_time", {})
            else:
                # Deliberately finish as plain text so the local reviewer must intervene.
                reply = result("system_time")
                require(reply.get("status") == "ok" and reply.get("jst"), "Expected clock reading")
                events.append("clock:text")
                pieces = ("JST ", reply["jst"])
                self.server.fixture.clock_answer = "".join(pieces)
        elif prompt == "clock review":
            if not tools:
                events.append("review:inspect")
                call = ("canvas_inspect", {})
            elif len(tools) == 1:
                scene = result("canvas_inspect")
                require(scene["status"] == "ok", "Expected successful clock inspection")
                call = ("canvas_apply", {"base_rev": scene["scene_rev"],
                                         "viewport_rev": scene["viewport_rev"], "preset": "clock"})
                events.append("review:apply")
            else:
                require(result("canvas_apply")["status"] == "committed", "Expected reviewed clock")
                events.append("review:committed")
                pieces = ("Clock ", "displayed.")
        elif prompt == comparison:
            if not tools:
                events.append("explorer:inspect")
                call = ("canvas_inspect", {})
            elif len(tools) == 1:
                scene = result("canvas_inspect")
                require(scene["status"] == "ok" and scene["drawing"] == "available"
                        and scene["occupied"] == [] and scene["ai_nodes"] == [],
                        "Expected an empty canvas with visuals enabled")
                items = [{"label": "Pipes", "detail": "The kernel buffers a stream of bytes between processes."},
                         {"label": "Shared memory", "detail": "Both processes map the same pages and coordinate access."}]
                call = ("canvas_apply", {"base_rev": scene["scene_rev"], "viewport_rev": scene["viewport_rev"],
                                         "preset": "explorer", "title": "IPC comparison", "items": items})
                events.append("explorer:apply")
            else:
                require(result("canvas_apply")["status"] == "committed", "Expected comparison card")
                events.append("explorer:committed")
                pieces = ("Comparison ", "ready.")
        elif prompt == "draw":
            if not tools:
                events.append("draw:inspect")
                call = ("canvas_inspect", {})
            elif len(tools) == 1:
                scene = result("canvas_inspect")
                require(scene["status"] == "ok", "Expected successful inspect")
                node = {"name": "note", "type": "column", "x": 8, "y": 15, "w": 64, "h": 18,
                        "pad": 2, "children": [{"type": "title", "text": "AIOS online"}]}
                call = ("canvas_apply", {"base_rev": scene["scene_rev"],
                                         "viewport_rev": scene["viewport_rev"],
                                         "ops": [{"kind": "create", "node": node}]})
                events.append("draw:apply")
            else:
                require(result("canvas_apply")["status"] == "committed", "Expected committed scene")
                events.append("draw:committed")
                pieces = ("Canvas ", "ready.")
        elif prompt in ("time", "status", "unknown"):
            name = {"time": "system_time", "status": "system_status",
                    "unknown": "system.poweroff"}[prompt]
            if not tools:
                events.append(prompt)
                call = (name, {})
            else:
                reply = result(name)
                status = reply.get("error") or reply.get("status")
                if prompt == "time":
                    require(status == "ok" and reply.get("jst"), "Expected JST result")
                    pieces = ("Clock ", "ready.")
                elif prompt == "status":
                    require(status in ("denied", "ok"), "Expected status decision")
                    pieces = ("Access ", "granted." if status == "ok" else "denied.")
                else:
                    require(status in ("unknown_tool", "denied", "blocked"), "Expected blocked tool")
                    status = "blocked"
                    pieces = ("Blocked.",)
                events.append(f"{prompt}:{status}")
        else:
            events.append(prompt)
            if prompt in ("remember", "recall", "fresh"):
                history = [(msg["role"], msg.get("content")) for msg in request["messages"][1:-1]]
                expected = [("user", "remember"), ("assistant", "Blue.")] if prompt == "recall" else []
                require(history == expected, "Unexpected history or cross-scope disclosure")
                pieces = ("Blue.",)
            if prompt == "bad":
                self.headers_for(401)
                return
            if prompt == "json":
                require(request["response_format"]["type"] == "json_object", "Expected JSON mode")
                pieces = ('{"ok":', "true}")
            if prompt == "slow":
                time.sleep(6)
                pieces = ("Slow reply.",)

        self.headers_for(200, "text/event-stream")
        if prompt == "broken":
            self.event({"content": "Partial"})
            return  # Premature EOF, no finish_reason or [DONE].
        if prompt == "cancel":
            self.event({"content": "Waiting"})
            time.sleep(8)
            pieces = (" finished.",)
        if call:
            self.call(*call)
        for piece in pieces:
            self.event({"content": piece})
        self.event({}, "tool_calls" if call else "stop")
        self.wfile.write(b"data: [DONE]\n\n")
