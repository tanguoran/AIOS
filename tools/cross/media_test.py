"""Exercise the trusted composer with disposable QEMU disks, synthetic audio
and a local HTTPS server. Never read a key, host microphone or user file.
"""
import argparse
import base64
import hmac
import io
import json
import math
import os
from pathlib import Path
import re
import struct
import tempfile
import threading
import time
import wave

import context_test as ctx
from cloud_fixture import Fixture, Handler, require, RequestError
from grid import Grid
from orbit_test_vm import frame, guest
import vm

SEARCH = "check sources"
SOURCE = "https://example.org/space"
COMPARE = "compare public sources"
OTHER_SOURCE = "https://example.org/second"
SPOKEN = "turn speech into text"
QUESTION = "check note"
DOCUMENT = "check guide"
PICTURE = "check image"
IDENTIFIER = "file-api-media_fixture"
SENTINEL = "disposable-media-sentinel"
LOOP = "read this response"
CHINESE = "speak the Chinese reply"
DISABLED = "search disabled"


class MediaHandler(Handler):
    def send_json(self, obj, status=200):
        self.headers_for(status)
        self.wfile.write(json.dumps(obj).encode("utf-8"))

    def request_media(self, method):
        f = self.server.fixture
        try:
            require(hmac.compare_digest(self.headers.get("Authorization", ""), "Bearer " + f.key),
                    "Missing local mock auth")
            if method == "DELETE":
                require(self.path == "/files/"+IDENTIFIER and f.uploaded, "Unscoped file deletion")
                f.uploaded = False
                f.events.append("delete")
                self.send_json(dict(id=IDENTIFIER, deleted=not f.fail_delete))
                return
            size = int(self.headers.get("Content-Length", "0"))
            require(0 < size < 12_000_000, "Unbounded request")
            raw = self.rfile.read(size)
            if self.path == "/v1/tools/search":
                data = json.loads(raw)
                query = data.get("query")
                require(query in ("test source","other source","unavailable source")
                        and data == dict(query=query, type="text", count=5, need_content=False),
                        "Unexpected search payload")
                if query=="unavailable source":
                    f.events.append("outage")
                    self.headers_for(503)
                    return
                if query=="other source":
                    f.events.append("other")
                    self.send_json(dict(results=[
                        dict(url=OTHER_SOURCE, title="Other source", summary="Independent second result."),
                        dict(url=SOURCE, title="Already seen", summary="Another excerpt.")]))
                    return
                f.events.append("lookup")
                self.send_json(dict(results=[
                    dict(url="file:///invalid", title="Rejected", summary="invalid URL"),
                    dict(url=SOURCE, title="Example source", summary="Only this snippet is evidence."),
                    dict(url=SOURCE, title="Second", snippet="duplicate URL", content=SENTINEL),
                    dict(url="https://example.org/no-summary", title="No evidence")]))
                return
            if self.path == "/v1/tools/asr":
                require(b'name="file"; filename="speech.wav"' in raw and b"audio/wav" in raw and
                        b"RIFF" in raw, "Expected microphone WAV")
                with wave.open(io.BytesIO(raw[raw.index(b"RIFF"):]), "rb") as track:
                    require(track.getframerate() == 16000 and track.getsampwidth() == 2 and
                            track.getnchannels() == 1 and 1600 < track.getnframes() < 48000 and
                            track.readframes(track.getnframes()).count(0) < 2*track.getnframes()*.94,
                            "Unexpected captured PCM")
                f.events.append("hear")
                if f.delay_asr:
                    f.release.wait(5)
                self.send_json(dict(text=SPOKEN))
                return
            if self.path == "/files":
                pdf = b'filename="attachment.pdf"' in raw
                purpose = b"rich_layout_recognition" if pdf else b"user_data"
                require(not f.uploaded and b"01-note.txt" not in raw and b"06-guide.pdf" not in raw
                        and (pdf or b'filename="attachment.txt"' in raw)
                        and raw.index(b'name="purpose"') < raw.index(purpose) < raw.index(b'name="file"')
                        and (f.pdf if pdf else f.text) in raw, "File purpose, name or revision")
                f.uploaded = True
                f.events.append("layout" if pdf else "upload")
                if f.hold_receipt:
                    f.release.wait(5)
                self.send_json(dict(id=IDENTIFIER))
                return
            require(self.path == "/chat/completions", "Unexpected media path")
            require(SENTINEL.encode() not in raw and f.key.encode() not in raw, "Unexpected private data")
            self.chat(f, json.loads(raw))
        except (ConnectionError, OSError):
            pass  # Timeout/cancellation closes the connection.
        except Exception as e:
            f.errors.append(str(e) if isinstance(e, RequestError) else type(e).__name__)
            self.headers_for(400)

    def do_DELETE(self):
        self.request_media("DELETE")

    def do_POST(self):
        self.request_media("POST")

    def chat(self, f, obj):
        tools = {t["function"]["name"]: t["function"] for t in obj.get("tools", [])}
        messages = obj["messages"]
        require(obj["stream"] and obj["model"] == "deepseek-flash", "Incompatible model")
        index = max(i for i, m in enumerate(messages) if m["role"] == "user")
        user = messages[index]["content"]
        prior = json.dumps(messages[:index])
        require(IDENTIFIER not in prior and "data:image" not in prior and "01-note" not in prior
                and "02-image" not in prior and "06-guide" not in prior and "inline media accepted" not in prior, "Attachment replay")
        if isinstance(user, list):
            require(len(user) == 2 and user[0]["type"] == "text", "Missing current prompt")
            data = user[1]
            user = user[0]["text"]
            if user in (QUESTION, DOCUMENT):
                require(data == {"type": "file", "file_id": IDENTIFIER} and f.uploaded, "Wrong document reference")
            elif user == PICTURE:
                require(data == {"type":"image_url", "image_url":{"url": f.image}}, "Incorrect inline image")
            else:
                raise RequestError("Unexpected rich message")
            f.events.append("inline")
            if f.hold_chat:
                f.release.wait(6)
            answer = "inline media accepted"
        elif user == "plain":
            f.events.append("plain")
            answer = "OK."
        elif user == SEARCH:
            if index+1 == len(messages):
                require("web_search" in tools and tools["web_search"]["parameters"]["required"]==["query"],
                        "Search not discoverable")
                f.events.append("request")
                self.headers_for(200, "text/event-stream")
                self.call("web_search", {"query": "test source"})
                self.event({}, "tool_calls")
                self.wfile.write(b"data: [DONE]\n\n")
                return
            data = json.loads(messages[-1]["content"])
            require(messages[-1]["role"]=="tool" and messages[-1]["tool_call_id"]=="call_web_search"
                    and data["status"]=="ok" and [r["source"] for r in data["results"]]==[1,1]
                    and data["results"][0]["summary"].startswith("Only this"), "Search result or call ID")
            f.events.append("grounded")
            answer = "Verified web result [1]."
        elif user == COMPARE:
            queries = ("test source","unavailable source","other source","test source")
            ids = ["lookup_"+str(i) for i in range(len(queries))]
            if index+1 == len(messages):
                f.events.append("batch")
                self.headers_for(200, "text/event-stream")
                self.event({"role":"assistant","tool_calls":[
                    {"index":i,"id":ids[i],"type":"function",
                     "function":{"name":"web_search","arguments":json.dumps({"query":query})}}
                    for i,query in enumerate(queries)]})
                self.event({}, "tool_calls")
                self.wfile.write(b"data: [DONE]\n\n")
                return
            receipts = messages[index+2:]
            require([m["tool_call_id"] for m in receipts if m["role"]=="tool"]==ids,
                    "Search batch call ID pairing")
            a,b,c,d = [json.loads(m["content"]) for m in receipts]
            require([hit["source"] for hit in a["results"]]==[1,1] and
                    b["status"]=="unavailable" and b["http"]==503 and
                    [hit["source"] for hit in c["results"]]==[2,1] and
                    d["status"]=="rejected" and d["error"]=="invalid_query",
                    "Partial failure, duplicate search or citation numbering")
            f.events.append("compared")
            answer = "Two sources [1] [2], one unavailable."
        elif user == DISABLED:
            require("web_search" not in tools, "Disabled tool still offered")
            f.events.append("disabled")
            answer = "No search."
        elif user == SPOKEN:
            f.events.append("spoken")
            answer = "语音输入成功。"
        elif user == CHINESE:
            f.events.append("answer")
            answer = "你好，我是你的白板助手。长按下方的输入球，说完停一下，就能自动提问。"
        elif user == LOOP:
            f.events.append("answer")
            answer = "This is a long enough response to exercise the local speech player. " * 4
        else:
            raise RequestError("Unexpected or malformed user message")
        self.headers_for(200, "text/event-stream")
        self.event({"content":answer}, "stop")
        self.wfile.write(b"data: [DONE]\n\n")


def guide(directory):
    # A one-page raster PDF with a known text answer. No local path, font
    # package, personal file or web content is required.
    from PIL import Image, ImageDraw
    page = Image.new("RGB", (900, 420), "white")
    draw = ImageDraw.Draw(page)
    draw.rectangle((60,55,110,360), fill="#255AE2")
    draw.text((145,115), "AIOS SAMPLE", fill="#123264", font_size=40)
    draw.text((145,190), "Access code: 74261", fill="black", font_size=60)
    target = directory/"test-06-guide.pdf"
    page.save(target, "PDF", resolution=100)
    return target.read_bytes()


def tone(directory, silence=False):
    # Neutral 440 Hz test signal, repeated with a long pause. SDL consumes
    # stereo S16LE at 48kHz and arecord delivers a real mono 16kHz stream.
    raw = b"".join(struct.pack("<hh", *([int(9500*math.sin(2*math.pi*i*440/48000))]*2))
                   for i in range(24000))
    (directory/"mic.raw").write_bytes(((bytes(len(raw)) if silence else raw)+bytes(48000*4*2))*100)


def exercise(arch, scenario, *, linux=False, base=False):
    from PIL import Image
    cloud = ctx.checks.cloud
    openssl = vm.PROJECT/".cache/win/debug/mingw64/bin"
    if (openssl/"openssl.exe").is_file() and str(openssl) not in os.environ["PATH"].split(os.pathsep):
        os.environ["PATH"] = str(openssl)+os.pathsep+os.environ["PATH"]
    mode = None if base else "WA"
    archive = vm.verify(arch, orbit=not base)
    cloud.canvas.ROOTFS = archive/"rootfs.cpio.gz"
    # Exercise the cloud path without any user disk, credential or live endpoint.
    # The optional Linux runtime is read-only with a fresh home and no app network.
    runtime = None
    if linux:
        import linux_guest
        _, cloud.canvas.ROOTFS, runtime = linux_guest.artifacts(arch)
    logs = Path("build/logs")/("media-"+("linux-" if linux else "base-" if base else "")+f"{arch}-{scenario}")
    logs.mkdir(parents=True, exist_ok=True)
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as td, Fixture(Path(td)) as f:
        path = Path(td)
        f.http.RequestHandlerClass = MediaHandler
        f.uploaded = f.delay_asr = f.fail_delete = f.hold_chat = f.hold_receipt = False
        f.release = threading.Event()
        tone(path, scenario=="silence")
        files = None
        if scenario in ("files","all"):
            from files_test import Machine
            from apps_test import preview_files
            preview_files(path)
            f.pdf = guide(path)
            f.text = (path/"test-01-note.txt").read_bytes()
            f.image = "data:image/png;base64,"+base64.b64encode((path/"test-02-image.png").read_bytes()).decode()
            Image.new("RGB", (160, 140), "#888888").save(path/"test-04-photo.jpg")
            (path/"test-05-data.bin").write_bytes(b"\x00\xff\x00data")
            Machine(arch, not base, path, public_download=not base).exercise("apps-previews")
            files="mock-apps" if linux else "mock-media"
        initrd = cloud.test_initrd(path, f.ca)
        def connect(serial):
            con = ctx.Console(serial, f)
            con.wait(0, b"AIOS: eth0 ready ip=", cloud.PROMPT)
            run = con.command
            if linux:
                serial.wait("LINUX ready app=terminal", timeout=120)
            run("ai status","cloud=off key=missing")
            run(f"ai endpoint https://10.0.2.2:{f.port}", "Endpoint changed.")
            con.wait(con.send("ai key"), b"API key (hidden, session only): ")
            con.wait(con.send(f.key), b"Key loaded for ", cloud.PROMPT)
            run("ai on", "Cloud on:")
            run("ai context default", "Default context policy restored.")
            return run

        with guest(arch, mode, initrd=initrd, logs=path, scratch=scratch, files=files, accelerate=True,
                   terminal_fixture=runtime, synthetic_audio=True, resources=(6, 6144)) as (_, m, serial):
            run = connect(serial)
            m.move(16,16)
            f.events.clear()
            g = Grid.of(m)

            def snap(name):
                Image.frombytes("RGB", (m.width,m.height), frame(m)).save(logs/(name+".png"))

            def until(test, why, seconds=16):
                end=time.monotonic()+seconds
                while time.monotonic()<end:
                    require(not f.errors, why+" "+str(f.errors))
                    if test():
                        return
                    time.sleep(.16)
                raise RequestError(why+" events="+str(f.events))

            def status():
                return run("ai status")

            def click(x,y,pause=.33):
                m.click(*g.point(x,y))
                m.move(16,16)
                time.sleep(pause)

            def key(name,wait=.27):
                m.key(name)
                time.sleep(wait)

            def begin():
                m.move(*g.point(g.width//2,g.height-5))
                m.button(True)
                time.sleep(.72)
                m.button(False)
                time.sleep(.12)

            def idle():
                return b"last_outcome=done" in (state:=status()) and b"turn=active" not in state

            def played():
                output=path/"speaker.raw"
                if not output.exists():
                    return False
                # On Windows SDL keeps the output exclusively locked until
                # QEMU exits. Inspect actual samples below after poweroff.
                return output.stat().st_size>125000

            try:
                if scenario in ("voice","all","silence"):
                    reply=run("ask "+(CHINESE if scenario=="silence" else LOOP))
                    require(b"AI done." in reply, "Unexpected speech receipt "+
                            str(re.findall(rb"AI [a-zA-Z]+[.:]?|tools=[0-9]+|AIOS >", reply)))
                    snap("speaking")
                    until(played, "Silent speaker")
                    run("ai status", "voice=playing")
                    if scenario=="silence":
                        # Only this Mandarin sentence can contribute samples
                        # to this capture. Check PCM after shutdown as well.
                        until(lambda: b"voice=idle" in status(), "Mandarin playback did not finish", 35)
                        print("PASS Mandarin playback through Ekho, ALSA, virtio-snd and SDL",flush=True)
                    else:
                        click(g.width//2-22,g.height-5)
                        until(lambda: b"voice=idle" in status(), "Stop playback", 4)
                        print("PASS English playback through eSpeak NG, ALSA, virtio-snd, SDL and stop",flush=True)
                    begin()
                    snap("listening")
                    if scenario=="silence":
                        until(lambda: b"voice=idle" in status(), "Silence timeout")
                        require(f.events==["answer"], "Silence was uploaded")
                        print("PASS silence")
                    else:
                        until(lambda: "spoken" in f.events and idle(),"Voice auto-submit")
                        require(f.events==["answer","hear","spoken"], "Duplicate speech")
                        print("PASS hold, release, silence, ASR and exactly one transcript",flush=True)
                        # Interrupt an in-flight recognition; no subsequent prompt.
                        f.delay_asr=True
                        begin()
                        until(lambda: f.events.count("hear")==2,"Second recognition")
                        key("esc")
                        f.release.set()
                        until(lambda: b"voice=idle" in status(),"Speech cancel")
                        require(f.events.count("spoken")==1, "Late speech submitted")
                        print("PASS ASR cancellation",flush=True)
                if scenario in ("search","all"):
                    f.events.clear()
                    response=run("ask "+SEARCH, "AI done.", "Verified web result [1].", "Example source", SOURCE)
                    require(response.count(SOURCE.encode())==1 and f.events==["request","lookup","grounded"],
                            "Search request count or duplicate sources")
                    print("PASS search, verified citations, filtered URLs, no duplicate source",flush=True)
                    click(g.width//2+15,g.height-5)
                    snap("sources")
                    if scenario == "all":
                        # Compare the ink of the complete pasted URL against
                        # real key events. Do not submit or navigate.
                        from input_test import Seat
                        seat = Seat(m)
                        click(108,71)
                        click(101,81)
                        def ink():
                            pixels = seat.settled((329,742,490,28))
                            return bytes(c < 125 for c in pixels[1::3])
                        before = ink()
                        seat.press("ctrl+v")
                        pasted = ink()
                        seat.press("ctrl+a", "backspace")
                        sym = {":":"shift+semicolon", "/":"slash", ".":"dot"}
                        seat.press(*(sym.get(c,c) for c in SOURCE))
                        require(pasted!=before and pasted==ink(), "Source copy lost the URL")
                        seat.press("ctrl+a", "backspace")
                        require(f.events==["request","lookup","grounded"], "Source click sent a query")
                        print("PASS full URL copied to internal clipboard and pasted",flush=True)
                    key("esc")
                    f.events.clear()
                    response=run("ask "+COMPARE, "AI done.", "Two sources [1] [2]", SOURCE, OTHER_SOURCE)
                    require(f.events==["batch","lookup","outage","other","compared"] and
                            all(response.count(url.encode())==1 for url in (SOURCE,OTHER_SOURCE)),
                            "Batched search traffic or evidence mismatch")
                    print("PASS grouped search, provider error, deduplication and stable citations",flush=True)
                    key("f6",.54)
                    snap("settings")
                    # The model answer can still occupy a preferred slot.
                    # Locate the real switch by its left (on) fill on each
                    # settings row, regardless of the card's placement.
                    rgb = frame(m)
                    def blue(x, y):
                        i = (y*m.width+x)*3
                        r, green, b = rgb[i:i+3]
                        return r<110 and green<155 and b>220
                    rows = [g.point(0, n)[1] for n in (67.5, 74.5)]
                    xs = [x for x in range(m.width) if all(blue(x, y) for y in rows)]
                    require(len(xs)>=10,"Unable to find enabled AI switches")
                    # Both coloured icons also share a few pixels. The
                    # switch is the rightmost shared run, inside the card.
                    for y in rows:
                        m.click(max(xs)-4, y)
                        m.move(16,16)
                        time.sleep(.4)
                    snap("disabled")
                    key("f6")
                    run("ask "+DISABLED,"AI done.")
                    require(f.events[-1]=="disabled" and b"voice=idle" in status(), "Disabled switches")
                    print("PASS search and speech settings",flush=True)
                if files:
                    f.events.clear()
                    via_prompt = scenario == "files" or linux
                    if via_prompt:
                        # Open My Files from a draft, then detach the selection
                        # and check the exact text and absence of any upload.
                        key("slash")
                        key("p")
                        snap("pick")
                        click(g.width//2-19.2,g.height-5,.72)
                    else:
                        key("f5",.6)
                        click(51,16,.72)
                    snap("root")
                    click(71,43,.63)
                    snap("downloads")

                    def select(index):
                        key("home")
                        for _ in range(index):
                            key("down",.1)
                        snap("selected")
                        click(33,18.9)
                        snap("attachment")

                    def submit(question):
                        for c in question:
                            m.key("spc" if c==" " else c)
                        m.key("ret")
                        m.move(16,16)

                    if via_prompt:
                        select(0)
                        click(g.width//2+23,g.height-12.8)
                        snap("detached")
                        submit("lain")
                        until(lambda: "plain" in f.events and idle(),"Prompt picker draft retention")
                        require(f.events==["plain"], "Detached file reached model")
                        print("PASS + picker preserved draft, detached file excluded", flush=True)
                        f.events.clear()
                    select(0)
                    key("esc")
                    require(not f.events,"Esc sent file")
                    select(0)
                    submit(QUESTION)
                    until(lambda: "delete" in f.events and idle(),"Upload and cleanup")
                    require(f.events==["upload","inline","delete"], "Wrong file lifecycle")
                    print("PASS explicit attachment, Core snapshot, file ID and deletion", flush=True)
                    select(1)
                    submit(PICTURE)
                    until(lambda: f.events.count("inline")==2 and idle(),"Inline image")
                    require(f.events==["upload","inline","delete","inline"], "Image went to Files API")
                    run("ask "+LOOP, "AI done.")
                    print("PASS inline image and no attachment replay",flush=True)
                    f.fail_delete=True
                    select(0)
                    submit(QUESTION)
                    until(lambda: f.events.count("delete")==2 and idle(),"Cleanup status")
                    click(g.width//2+15,g.height-5)
                    snap("unconfirmed")
                    key("esc")
                    f.hold_chat=True
                    f.release.clear()
                    select(0)
                    submit(QUESTION)
                    until(lambda: f.events.count("inline")==4,"File for cancellation")
                    key("esc")
                    f.release.set()
                    until(lambda: f.events.count("delete")==3 and b"turn=active" not in status(), "Cancel cleanup")
                    print("PASS cleanup when interrupted or DELETE is unconfirmed",flush=True)
                    f.fail_delete=f.hold_chat=False
                    f.hold_receipt=True
                    f.release.clear()
                    select(0)
                    submit(QUESTION)
                    until(lambda: f.events.count("upload")==4,"Wait for file receipt")
                    key("esc")
                    f.release.set()
                    until(lambda: f.events.count("delete")==4 and b"turn=active" not in status(), "Late receipt cleanup")
                    require(f.events[-2:]==["upload","delete"] and not f.uploaded, "Cancelled attachment reached chat "+str(f.events))
                    print("PASS cancellation while awaiting file ID, no inference and scoped deletion", flush=True)
                    f.hold_receipt=False
                    select(5)
                    submit(DOCUMENT)
                    until(lambda: f.events.count("delete")==5 and idle(), "PDF layout and cleanup")
                    require(f.events[-3:]==["layout","inline","delete"], "Wrong PDF purpose")
                    run("ask "+LOOP,"AI done.")
                    print("PASS PDF layout mode, anonymous filename, cleanup and no replay", flush=True)
                require(not f.errors,"Unexpected TLS error")
            except Exception:
                snap("failure")
                log=serial.path.read_bytes()
                print("Diagnostic", f.events, f.errors,
                      re.findall(rb"(?:voice|last_issue|last_outcome|last_http|cloud|model|turn)=[a-zA-Z_0-9-]+",
                                 log)[-12:],
                      "SDL marks", (b"disk" in log, b"SDL" in log),
                      "audio bytes", (path/"speaker.raw").stat().st_size if (path/"speaker.raw").exists() else -1)
                raise
            finally:
                f.release.set()
                run("ai off")
                end=time.monotonic()+16
                while b"cloud=off key=missing" not in status():
                    require(time.monotonic()<end, "Mock credential retained")
                    time.sleep(.15)
        if scenario in ("all","voice","silence"):
            samples = (path/"speaker.raw").read_bytes()
            require(len(samples)-samples.count(0)>(150000 if scenario=="silence" else 5000),
                    "No sustained non-silent audio")
            print("PASS non-silent audio bytes",len(samples)-samples.count(0))
        if scenario in ("search","all"):
            # Same private object volume. The new instance starts without a
            # credential, receives a fresh fixture session and must still
            # omit search and keep the speaker off for a long answer.
            f.events.clear()
            with guest(arch, mode, initrd=initrd, logs=path/"restart", scratch=scratch, files=files,
                       terminal_fixture=runtime, accelerate=True, resources=(4, 4096)) as (_, _, serial):
                run = connect(serial)
                try:
                    run("ask "+DISABLED, "AI done.")
                    run("ask "+LOOP, "AI done.")
                    require(f.events==["disabled","answer"] and not f.errors, "Preferences did not survive reboot")
                    run("ai status", "voice=idle")
                finally:
                    run("ai off")
                    run("ai status","cloud=off key=missing")
                print("PASS both AI preferences persisted across a clean reboot",flush=True)
    print("PASS",arch,scenario,"media", "with Linux runtime" if linux else "base" if base else "standalone")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("arch", choices=("x86_64","aarch64","all"))
    parser.add_argument("--case", choices=("search","files","voice","silence","all"),default="all")
    profile = parser.add_mutually_exclusive_group()
    profile.add_argument("--base", action="store_true", help="Use the base image without WebKit or Orbit")
    profile.add_argument("--linux", action="store_true",
                         help="Mount the local Linux runtime with no app networks and a temporary home")
    args=parser.parse_args()
    for arch in (("x86_64","aarch64") if args.arch=="all" else (args.arch,)):
        exercise(arch,args.case,linux=args.linux,base=args.base)
        if args.case=="all":
            exercise(arch,"silence",linux=args.linux,base=args.base)
