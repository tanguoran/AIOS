"""Test real WPE playback and new-window navigation in a disposable C guest.

Run from the repository root with python3 -B tools/test-orbit-media.py [--audio].
Only the test initramfs contains the fixture. No UTM, network, or key access.
"""
import argparse
import array
import gzip
import importlib.util
import math
from pathlib import Path
import re
import shutil
import subprocess
import time
import wave


def load(name):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


orbit = load("test-orbit")
media = load("prepare-media")
canvas = orbit.canvas


def fixture(directory):
    # Compile only the loopback listener, outside the production build tree.
    result = subprocess.run([
        ".cache/lima/bin/limactl", "shell", "--workdir", "/", "aios-build", "--",
        "bash", "-ec", """
        tmp=$(mktemp -d)
        trap 'rm -f "$tmp/site"; rmdir "$tmp"' EXIT
        ~/aios/output/host/bin/aarch64-buildroot-linux-musl-gcc -std=c11 -static -Os \
            -Wall -Wextra -Werror -x c - -o "$tmp/site"
        cat "$tmp/site"
        """,
    ], input=Path(__file__).with_name("orbit-media-site.c").read_bytes(),
       stdout=subprocess.PIPE, check=True, timeout=90)
    if result.stdout[:4] != b"\x7fELF":
        raise RuntimeError("Failed to build the test-only ARM64 listener")
    clip = directory / "media.mp4"
    subprocess.run([
        media.find_encoder(directory), "-nostdin", "-loglevel", "error",
        "-f", "lavfi", "-i", "testsrc2=size=320x180:rate=24:duration=12",
        "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=12",
        "-c:v", "libx264", "-pix_fmt", "yuv420p", "-threads:v", "1",
        "-c:a", "aac", "-movflags", "+faststart", clip,
    ], check=True, timeout=60)

    archive = bytearray()
    for inode, (name, content, mode) in enumerate([
        ("usr/bin/orbit-site", result.stdout, 0o100755),
        ("media.mp4", clip.read_bytes(), 0o100644),
        ("TRAILER!!!", b"", 0),
    ], 1):
        path = name.encode() + b"\0"
        fields = (inode, mode, 0, 0, 1, 0, len(content), 0, 0, 0, 0, len(path), 0)
        archive.extend(b"070701" + b"".join(f"{n:08x}".encode() for n in fields) + path)
        archive.extend(b"\0" * (-len(archive) % 4))
        archive.extend(content)
        archive.extend(b"\0" * (-len(archive) % 4))
    target = directory / "media.cpio.gz"
    with (orbit.IMAGES / "rootfs.cpio.gz").open("rb") as source, target.open("xb") as stream:
        shutil.copyfileobj(source, stream)
        stream.write(b"\0" * (-stream.tell() % 4))
        stream.write(gzip.compress(archive, mtime=0))
    return target


def verify_audio(path):
    # Correlate consecutive 100 ms windows with the synthetic tone. Nonempty
    # WAV files, background noise and uninitialized devices do not count.
    with wave.open(str(path), "rb") as wav:
        rate = wav.getframerate()
        if wav.getsampwidth() != 2 or rate != 48000:
            raise RuntimeError("Unexpected QEMU WAV format")
        window = rate // 10
        basis = [complex(math.cos(t), math.sin(t)) for t in
                 (2 * math.pi * 440 * i / rate for i in range(window))]
        consecutive = 0
        for _ in range(wav.getnframes() // window):
            samples = array.array("h", wav.readframes(window))[::wav.getnchannels()]
            power = sum(s * s for s in samples)
            magnitude = abs(sum(s * z for s, z in zip(samples, basis)))
            tone = power > window * 128**2 and 2 * magnitude**2 > .6 * window * power
            consecutive = consecutive + 1 if tone else 0
            if consecutive >= 3:
                print("PASS AAC 440 Hz tone in guest HDA output", path, flush=True)
                return
    raise RuntimeError("No sustained 440 Hz tone in QEMU WAV output")


def exercise(vm, monitor):
    def grab(name, condition, timeout=10):
        deadline = time.monotonic() + timeout
        monitor.move(1080, 520)
        while time.monotonic() < deadline:
            frame = monitor.snapshot(name, .25)
            if condition(frame):
                return frame
        raise RuntimeError("Missing visible state: " + name)

    def visible(frame, color):
        return orbit.crop(frame).count(bytes.fromhex(color)) > 1000

    def click(frame, color):
        x, y, w, h = orbit.block(frame, color, 48)
        monitor.click(x + w // 2, y + h // 2)

    def no_error():
        errors = re.findall(rb"Orbit state [^\n]*result=(?!ok\b)(\w+)", canvas.SERIAL.read_bytes())
        if errors:
            raise RuntimeError(f"Unexpected Orbit error(s): {errors}")

    canvas.expect(vm, b"Orbit WPE started mode=C", timeout=60)
    vm.stdin.write(b"ai status\n")
    canvas.expect(vm, b"cloud=off key=missing")
    grab("01-blank", lambda f: orbit.crop(f, (396, 472, 176, 40)).count(bytes.fromhex("295de6")) > 3000)
    monitor.click(484, 492)
    canvas.expect(vm, b"busy=0 back=0 forward=0 result=ok document=1", timeout=25)
    first = grab("02-popup-blocked", lambda f: visible(f, "8fe276"))
    no_error()
    print("PASS script popup denied without main-document error", flush=True)

    previous = first
    for label, color, document in (("target-blank", "136753", 2), ("window-open", "5e3a90", 4)):
        start = canvas.SERIAL.stat().st_size
        click(previous, color)
        canvas.expect(vm, f"busy=0 back=1 forward=0 result=ok document={document} ".encode(), start)
        grab("03-" + label, lambda f: visible(f, "4a2382"))
        start = canvas.SERIAL.stat().st_size
        monitor.click(48, 164)
        canvas.expect(vm, b"op=back", start)
        canvas.expect(vm, f"busy=0 back=0 forward=1 result=ok document={document + 1} ".encode(), start)
        previous = grab("04-back-" + label, lambda f: visible(f, "8fe276") and visible(f, "932be5"))
        no_error()
        print(f"PASS {label} click navigated in place and Back restored the page", flush=True)

    # Derive the actual movie region from its fixed border and exclude all
    # controls, status text and cursor. Only decoded image pixels change here.
    x, y, w, h = orbit.block(previous, "932be5", 100)
    rect = (x + 16, y + 16, w - 32, h - 32)
    if rect[2] < 150 or rect[3] < 80:
        raise RuntimeError("Video region is missing or too small")

    def movie(frame):
        return orbit.crop(frame, rect)

    def moving(frame, reference):
        if visible(frame, "e50069"):
            raise RuntimeError("HTMLMediaElement reported an error; inspect the failure frame")
        diff = sum(abs(a - b) > 40 for a, b in zip(movie(frame), movie(reference)))
        return visible(frame, "a9dfdf") and diff > rect[2] * rect[3] // 20

    click(previous, "006690")
    first = grab("05-playing", lambda f: moving(f, previous))
    second = grab("06-playing", lambda f: moving(f, first))
    third = grab("07-playing", lambda f: moving(f, second) and moving(f, first))
    click(third, "bd5113")
    grab("08-pausing", lambda f: visible(f, "f5db81"))
    paused = monitor.snapshot("09-paused", .5)
    # A black frame or a poster replacing the image is not a successful pause.
    still = movie(paused)
    for channel in range(3):
        pixels = zip(still[channel::3], still[(channel + 1) % 3::3], still[(channel + 2) % 3::3])
        if sum(a > 180 and b < 80 and c < 80 for a, b, c in pixels) < rect[2] * rect[3] // 50:
            raise RuntimeError("Missing decoded testsrc2 color bars on pause")
    for name in ("10-still", "11-still"):
        if still != movie(monitor.snapshot(name, .45)):
            raise RuntimeError("Decoded frames kept changing while paused")
    click(paused, "006690")
    grab("12-resumed", lambda f: moving(f, paused))
    no_error()
    log = canvas.SERIAL.read_bytes()
    documents = re.findall(rb"Orbit state [^\n]*document=(\d+)", log)
    if log.count(b"Orbit submit") != 3 or any(int(n) > 5 for n in documents):
        raise RuntimeError("Unexpected navigation replay")
    print("PASS H.264 moving video pixels, stable pause, resume and no replay", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--audio", action="store_true", help="check HDA output via QEMU WAV only")
    audio = parser.parse_args().audio
    canvas.LOGS = Path("build/logs/orbit-media-audio" if audio else "build/logs/orbit-media")
    canvas.SERIAL = canvas.LOGS / "orbit-serial.log"
    wav = canvas.LOGS / "guest-output.wav"

    def launch(directory, log, mode, rtc):
        args = ()
        if audio:
            args = ("-audiodev", f"wav,id=audio0,path={wav},out.frequency=48000",
                    "-device", "intel-hda", "-device", "hda-output,audiodev=audio0")
        return orbit.launch(directory, log, mode, rtc, initrd=fixture(directory), extra=args)

    canvas.launch = launch
    canvas.main(exercise, mode="orbit-media")
    if audio:
        verify_audio(wav)


if __name__ == "__main__":
    main()
