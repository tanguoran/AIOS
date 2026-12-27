"""Import synthetic pre-service cards, reboot into an ordinary offline image, then retire a copy."""
import argparse
import gzip
import json
from pathlib import Path
import shutil
import tempfile
import time
import zlib

from image import Archive
from orbit_test_vm import guest
from system_objects_test import box_pixels, dialog, wait
from cloud_fixture import require
import vm

# These are synthetic archived AIO1 snapshots, not a model response. No key
# or mount point can be supplied from the command line.
ELEMENTS, HTML = "a" * 24, "b" * 24
SAMPLES = {
    ELEMENTS: dict(title="Original", style=dict(color="#753181", padding=12),
                   elements=[dict(kind="check", id="c", text="Saved checklist"),
                             dict(kind="countdown", id="t", seconds=600),
                             dict(kind="counter", id="n", value=2)]),
    HTML: dict(title="Archived",
               html='<label><input type="checkbox" id="c">Saved HTML</label>'
                    '<div id="t" data-bind="timer.remaining" data-seconds="900"></div>'
                    '<span id="n" data-bind="counter.value" data-value="3"></span>',
               css="body{color:#753181;padding:12px;font-size:18px}"),
}


def seed(arch, directory, *, base=None):
    archive = Archive()
    commands = ["mkdir /data/objects/widgets"]
    for i, (key, document) in enumerate(SAMPLES.items()):
        file = "1000-" + key.encode().hex()
        old = dict(document=document, checked=["c"], viewportVU=dict(w=32, h=23))
        body = b"AIO1" + (1).to_bytes(8, "big") + json.dumps(old, separators=(",", ":")).encode()
        record = body + zlib.crc32(file.encode() + body).to_bytes(4, "big")
        archive.add("fixture-" + str(i), record, 0o100600)
        commands.append(f"cat /fixture-{i} > /data/objects/widgets/{file}")
    return seed_volume(arch, directory, archive, commands, base=base)


def seed_overlay(archive, commands):
    script = Path("board/virt/overlay/etc/aios-data").read_text(encoding="utf8")
    marker = ": >/run/aios-mounted"
    require(script.count(marker) == 1, "Object mount entry changed")
    commands = ["set -eu", "umask 077", "test ! -e /data/objects", "mkdir /data/objects", *commands]
    # Inject at first mount only in this test initramfs. Never modify a
    # production image or permit a pre-existing data directory.
    archive.add("etc/aios-data", script.replace(marker, marker + "\n" + "\n".join(commands)), 0o100755)
    archive.add("TRAILER!!!", mode=0)
    return gzip.compress(archive.data, mtime=0)


def seed_volume(arch, directory, archive, commands, *, base=None):
    source = base or vm.verify(arch, orbit=True) / "rootfs.cpio.gz"
    target = directory / "migration.cpio.gz"
    with source.open("rb") as src, target.open("xb") as dst:
        shutil.copyfileobj(src, dst)
        dst.write(b"\0" * (-dst.tell() % 4))
        dst.write(seed_overlay(archive, commands))
    return target


def console(serial):
    def run(line, *tokens):
        data = serial.command(line, b"AIOS > ")
        for token in tokens:
            require(token.encode() in data, "Missing " + token)
        return data
    run("ai status", "cloud=off key=missing")
    return run


def settled_content(monitor, box, expected=None):
    # Sample just the body, including the old check label, timer and count.
    # Stamps can be acknowledged one frame before the projected data paints.
    previous = None
    end = time.monotonic() + 8
    while time.monotonic() < end:
        pixels = box_pixels(monitor, box, top=1, height=box[3]-2)
        if pixels == previous and pixels.count(bytes.fromhex("753181")) > 16 and (
                expected is None or pixels == expected):
            return pixels
        previous = pixels
        time.sleep(.25)
    raise RuntimeError("Restored label, timer or count did not paint as expected")


def check(arch):
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        folder = Path(tmp)
        opts = dict(scratch=scratch, accelerate=True, resources=(6, 8192))
        expected = {}
        with guest(arch, "A", expand=True, logs=folder, initrd=seed(arch, folder), **opts) as (_, monitor, serial):
            run = console(serial)
            run("objects list", "Objects empty")
            run("ai canvas cards list", ELEMENTS, HTML)
            for i, key in enumerate(SAMPLES):
                run("ai canvas cards open " + key, "CP pending")
                data = wait(run, monitor, lambda d: len(d["cards"]) == i+1 and all(c[4] for c in d["cards"]),
                            "Imported view missing")
                view = next(v for v in data["cards"] if v[0] == i)
                left, running = view[12][0]
                require(view[5] == 1 and view[11] == 1 and running and 570 + i*300 < left <= 600 + i*300,
                        "Lost archived defaults or check mark")
                run("objects timer.pause " + key + " t", "Objects committed rev=2")
                run("objects counter.increment " + key + " n", "Objects committed rev=3")
                run("objects info " + key + " t", "rev=3 memos=0 checks=1 timers=1 counters=1 state=paused")
                ready = wait(run, monitor, lambda d: all(v[11] == 3 for v in d["cards"]), "No new projection")
                view = next(v for v in ready["cards"] if v[0] == i)
                require(not view[12][0][1], "Timer still running")
                pixels = settled_content(monitor, view[3])
                expected[tuple(view[3])] = (view[12], pixels)
            require(len(expected) == 2, "Imported views overlap")
        # No overlay on the second boot. The real object database supersedes
        # the old snapshot, even if both files still exist on the volume.
        with guest(arch, "A", logs=folder/"restart", **opts) as (_, monitor, serial):
            run = console(serial)
            data = wait(run, monitor, lambda d: len(d["cards"]) == 2 and all(v[4] for v in d["cards"]),
                        "Both migrated views must resume")
            for v in data["cards"]:
                timers, pixels = expected[tuple(v[3])]
                require(v[11] == 3 and v[5] == 1 and v[12] == timers, "Reboot re-imported archived data")
                settled_content(monitor, v[3], pixels)
            run("objects delete " + ELEMENTS, "awaiting_confirmation")
            dialog(monitor, True)
            monitor.click(93*8, 64*8)
            monitor.move(16, 16)
            dialog(monitor, False)
            wait(run, monitor, lambda d: len(d["cards"]) == 1 and not d["deleting"])
            require(ELEMENTS.encode() not in run("ai canvas cards list", HTML), "Legacy copy not retired")
            run("ai canvas cards open " + ELEMENTS, "CP unavailable")
            run("objects info " + HTML + " t", "rev=3", "state=paused")
        print("PASS", arch, "offline archived elements and HTML import, persistent changes and confirmed retirement",
              vm.folder(arch, orbit=True).name[:12], flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*vm.ARCHES, "all"), default="all", nargs="?")
    target = parser.parse_args().arch
    for arch in vm.ARCHES if target == "all" else (target,):
        check(arch)
