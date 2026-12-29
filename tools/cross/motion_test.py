"""Sample the live 1280x800 framebuffer of an offline, disposable Windows QEMU guest."""
import argparse
import json
from pathlib import Path
import time

from orbit_test_vm import frame, guest
from grid import Grid
from smoke import inspect_canvas
import vm


def check(arch):
    logs = Path("build/logs") / f"motion-{arch}-{time.time_ns()}"
    with guest(arch, "A", expand=True, logs=logs, resolution=(1280, 800), host_cursor=True) as (_, m, serial):
        def inspect():
            return inspect_canvas(serial.command)

        grid = Grid.of(m)
        orbit = (3, 12, 117, 72)
        tile = (123, 24, 33, 30)
        if inspect()["browser"]["bounds"] != list(orbit):
            raise RuntimeError("Unexpected initial window position")
        # The restore control changes during minimize. Sample only the brand.
        def brand(rgb):
            return b"".join(rgb[row:row+3*224] for row in range(0, 48*3840, 3840))

        fixed = brand(frame(m))

        def trace(box):
            # Sample the two edges of a growing rectangle independently. Both
            # runs should start at the northwest end, including during exit.
            x, y, w, h = box
            axis = [i/40 for i in range(3, 39)]
            coords = [(p, .1) for p in axis] + [(.1, p) for p in axis]
            offsets = [3*(1280*j + i) for u, v in coords for i, j in [grid.point(x+u*w, y+v*h)]]
            samples = []
            start = time.monotonic()
            while time.monotonic() - start < .85:
                rgb = frame(m)
                if brand(rgb) != fixed:
                    raise RuntimeError("System bar moved with a board object")
                samples.append((round(1000*(time.monotonic()-start)), [rgb[i:i+3] for i in offsets]))
                time.sleep(.006)
            return samples

        def verify(label, samples, blank, entering):
            # Never assume how many framebuffer writes a TCG host can capture.
            # A revealed prefix followed by a blank suffix on *both* axes
            # distinguishes a corner reveal from a global fade or a jump cut.
            half = len(blank)//2
            stages = {}
            for ms, pixels in samples:
                changed = [a != b for a, b in zip(pixels, blank)]
                axes = (changed[:half], changed[half:])
                if all(row[0] and not row[-1] and row == sorted(row, reverse=True) for row in axes):
                    stages.setdefault(tuple(map(sum, axes)), ms)
            print(f"{label}: {len(samples)} samples, partial widths/heights out of {half} at ms {stages}", flush=True)
            if not stages or any((p == b) == entering for p, b in zip(samples[-1][1], blank)):
                raise RuntimeError(f"{label}: missing corner reveal or incorrect final pixels")

        start = serial.offset()
        m.key("f2")
        minimized = trace(orbit)
        if inspect()["browser"]["state"] != "hidden":
            raise RuntimeError("Minimize did not finish")
        empty = minimized[-1][1]
        verify("minimize", minimized, empty, False)
        m.key("f1")
        verify("restore", trace(orbit), empty, True)
        if inspect()["browser"]["bounds"] != list(orbit):
            raise RuntimeError("Restore did not return to the original bounds")

        blank = trace(tile)[-1][1]
        x, y, w, h = tile
        node = dict(type="text", x=x, y=y, w=w, h=h, text="Motion")
        wire = json.dumps(dict(base_rev=0, viewport_rev=1, catalog_rev=1,
                               ops=[dict(kind="create", node=node)]), separators=(",", ":")).encode()
        serial.command(f"ai canvas begin {len(wire)}", "CP ready")
        for i in range(0, len(wire), 96):
            serial.command("ai canvas chunk "+wire[i:i+96].hex(), "CP chunk")
        serial.command("ai canvas apply", '"status":"committed"')
        verify("card enter", trace(tile), blank, True)
        shown = inspect()
        if len(shown["ai_nodes"]) != 1:
            raise RuntimeError("Card missing after entrance")
        m.move(*grid.point(x+w-2.3, y+2.3))
        m.button(True)
        m.execute("input-send-event", events=[{"type": "btn", "data": {"button": "left", "down": False}}])
        verify("card exit", trace(tile), blank, False)
        final = inspect()
        if (final["occupied"] or final["ai_nodes"] or final["scene_rev"] != shown["scene_rev"]+1
                or final["browser"] != shown["browser"]):
            raise RuntimeError("Closing one card did not leave Orbit alone")
        if b"Orbit submit" in serial.path.read_bytes()[start:]:
            raise RuntimeError("Motion caused unexpected navigation")
    print("PASS", arch, "offline board transitions and final state")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=vm.ARCHES)
    check(parser.parse_args().arch)
