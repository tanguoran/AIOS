"""Exercise the real compositor and WebKit on disposable disks, without AI credentials."""
import argparse
import json
import math
from pathlib import Path
import time

from grid import Grid, up
from orbit_test_vm import guest, frame
from orbit_public_test import orbit
from smoke import inspect_canvas
import vm


def check(arch, mode, resolution, scene=False, pictures=False):
    width, height = resolution
    grid = Grid.screen(width, height)
    unit, w, h = grid.unit, grid.width, grid.height
    location = Path("build/logs") / f"workspace-{arch}-{mode}-{width}x{height}"
    with guest(arch, mode, expand=True, scene=scene, resolution=resolution, logs=location, host_cursor=True) as (_, m, serial):
        def shot(name):
            if pictures:
                m.execute("screendump", filename=str(location.resolve() / (name + ".png")), format="png")

        pos = grid.point

        def click(x, y):
            m.click(*pos(x, y))

        def drag(x, y, dx, dy):
            m.move(*pos(x, y))
            m.button(True)
            m.move(*pos(x+dx, y+dy))
            m.button(False)

        def expect(state, bounds=None):
            deadline = time.monotonic()+15
            while time.monotonic() < deadline:
                browser = inspect_canvas(serial.command,settle=5)["browser"]
                if browser["state"] == state and browser.get("bounds") == bounds:
                    return
            raise RuntimeError(f"Expected {state} {bounds}, got {browser}")

        original = [3, 12, 117, 72]
        expect("visible", original)
        click(111.5, 14.5)
        expect("hidden")
        click(43, 3)
        expect("visible", original)
        click(106.5, 14.5)
        expect("visible", [0, 6, w, h-6])
        time.sleep(.6)
        m.move(width-2, height-2)
        rgb = frame(m)
        # Top strip touches both screen edges. Check the opaque edges of the
        # trusted app frame at the vertical midpoint and at its foot.
        def pixel(x, y):
            i = 3*(y*width+x)
            return rgb[i:i+3].hex()
        shot("max")
        if any(pixel(x, 1) != 'fafcff' for x in (0, width-1)):
            raise RuntimeError("System bar is not full width")
        left, top, span, high = grid.rect(*grid.usable())
        for x, y, dx, dy in [(left, height//2, -1, 0), (left+span-1, height//2, 1, 0),
                             (width//2, top+high-1, 0, 1)]:
            edge = ('9dbaf9', 'b4c6dc')
            if pixel(x, y) not in edge or (0 <= x+dx < width and 0 <= y+dy < height and
                                           pixel(x+dx, y+dy) in edge):
                raise RuntimeError(f"Maximized app at {(x, y)} disagrees with {grid}")
        if not scene and mode in ("A","B"):
            # A full application still leaves the system strip operable.
            # Probe the actual modal pixels before clicking a control. The
            # empty-inbox and day sheets are shorter and vertically centered.
            dx,dy=(w-160)//2,(h-100)//2
            def control(x,y,color):
                left,top=pos(dx+x-3,dy+y-2)
                right,bottom=pos(dx+x+3,dy+y+2)
                deadline=time.monotonic()+10
                while time.monotonic()<deadline:
                    image=frame(m)
                    ink=sum(image[(j*width+left)*3:(j*width+right)*3].count(bytes.fromhex(color))
                            for j in range(top,bottom))
                    if ink>(right-left)*(bottom-top)//3:
                        return
                    time.sleep(.08)
                raise RuntimeError("Missing system panel control "+str((x,y,color)))

            def close_panel(x,y):
                click(dx+x,dy+y)
                deadline=time.monotonic()+8
                while frame(m)[3*width:3*width+3].hex()!="fafcff":
                    if time.monotonic()>=deadline:
                        raise RuntimeError("System panel still covering the workspace")
                    time.sleep(.08)
                expect("visible",[0,6,w,h-6])

            start=serial.offset()
            click(56,3)
            control(73,40,"eff4ff")
            click(dx+73,dy+40)
            control(118,20,"315eee")
            shot("month")
            click(dx+80,dy+40)
            control(58,40,"eff4ff")
            close_panel(118,40)
            click(68,3)
            control(126,16,"315eee")
            shot("library")
            close_panel(126,16)
            # Direct settings remain available even when no free rectangle
            # exists on the board. Verify the actual panel, not just focus.
            def settings_visible(visible, dark):
                deadline = time.monotonic()+10
                while time.monotonic()<deadline:
                    image = frame(m)
                    ink = image.count(bytes.fromhex("5e60ce"))  # moon icon tile
                    top_ink = image[3*width:3*width+3].hex()
                    if (ink > 3*unit*unit)==visible and top_ink==("151f30" if dark else "fafcff"):
                        return
                    time.sleep(.12)
                raise RuntimeError("Settings did not change above the maximized app")
            click(80,3)
            settings_visible(True, False)
            m.key("spc")
            settings_visible(True, True)
            shot("settings")
            m.key("spc")
            settings_visible(True, False)
            m.key("f6")
            settings_visible(False, False)
            expect("visible", [0,6,w,h-6])
            if b"Orbit submit" in serial.path.read_bytes()[start:]:
                raise RuntimeError("A system panel click reached the browser")
            print("PASS",arch,mode,resolution,"calendar, month, day, library and settings over maximized Orbit",flush=True)
        click(w-13.5, 8.5)
        expect("visible", original)
        drag(36, 14, -6, -9)
        original = [0, 6, 117, 72]
        expect("visible", original)
        # A real card in space beyond the old viewport, including the right edge.
        # Deliberately request a partial last cell. The right edge stays
        # at the work area end after the frame expands to whole cells.
        x = w-up(16)
        node = dict(type="text", x=w-16, y=12, w=16, h=9, text="Sample")
        wire = json.dumps(dict(base_rev=0, viewport_rev=1, catalog_rev=1,
                               ops=[dict(kind="create", node=node)]), separators=(",", ":")).encode()
        serial.command(f"ai canvas begin {len(wire)}", "CP ready")
        for i in range(0,len(wire),96):
            serial.command("ai canvas chunk "+wire[i:i+96].hex(), "CP chunk")
        serial.command("ai canvas apply", '"status":"committed"')
        created=inspect_canvas(serial.command,settle=5)
        if len(created["ai_nodes"])!=1 or created["ai_nodes"][0]["bounds"]!=dict(x=x,y=12,w=18,h=9):
            raise RuntimeError("Missing right-edge card before drag")
        drag(x+4, 16, 0, 12)
        m.move(*pos(w-5, 28))
        end=time.monotonic()+7
        while True:
            current=inspect_canvas(serial.command,settle=5)
            if current["scene_rev"]>created["scene_rev"]:
                break
            if time.monotonic()>=end:
                raise RuntimeError("The right-edge card never moved")
            time.sleep(.075)
        shot("card")
        roots=current["occupied"]+[r for r in current["ai_nodes"] if not r["parent"]]
        if len(roots)!=1 or roots[0]["bounds"]["y"]!=24:
            raise RuntimeError("Card did not snap to the intended row")
        tile = roots[0]["bounds"]
        click(tile["x"]+tile["w"]-2.3, tile["y"]+2.3)
        end=time.monotonic()+7
        while True:
            scene_after=inspect_canvas(serial.command,settle=5)
            if not scene_after["occupied"] and not scene_after["ai_nodes"]:
                break
            if time.monotonic()>=end:
                raise RuntimeError("Dragged view did not close")
            time.sleep(.075)
        bw = up(max(math.ceil(300/unit), min(42, math.ceil(480/unit))))
        bh = up(max(math.ceil(44/unit), min(6, math.ceil(72/unit))))

        def close_window(x):
            start = serial.offset()
            click(x, 8.5)
            serial.wait("remaining=0 rss_kib=0 fds=0", start, timeout=45)
            expect("collapsed", [0, 6, bw, bh])
            records = serial.path.read_bytes()[start:]
            if records.count(b"Orbit closed") != 1 or b"Orbit WPE started" in records or b"Orbit submit" in records:
                raise RuntimeError("Expected one direct close without a restart or navigation")

        close_window(113.5)
        drag(1, 6+bh/2, 11, 9)
        expect("collapsed", [12, 15, bw, bh])
        shot("launcher")
        start = serial.offset()
        click(23, 15+bh/2)
        online = mode in ("W", "WA", "WB")
        for ch in ("example.org" if online else "127.0.0.1:8777/"):
            if ch == ":":
                orbit.chord(m, "shift", "semicolon")
            else:
                m.key({".":"dot", "/":"slash"}.get(ch, ch))
        if b"Orbit WPE started" in serial.path.read_bytes()[start:]:
            raise RuntimeError("Typing alone restarted WebKit")
        click(12+bw-24/unit, 15+bh/2)
        serial.wait("Orbit WPE started", start)
        serial.wait("Orbit submit id=1 op=navigate", start)
        serial.wait("result=ok document=1", start)
        expect("visible", original)
        time.sleep(.9)
        shot("fresh")
        click(103.5, 8.5)
        expect("visible", [0, 6, w, h-6])
        if mode not in ("C","W"):
            serial.command("ai orbit status", "layout=daily")
            deadline=time.monotonic()+80
            while b"content=1" not in serial.command("ai orbit status", "AIOS > "):
                if time.monotonic()>deadline:
                    raise RuntimeError("New page did not reach WebKit framebuffer")
                time.sleep(.5)
        else:
            serial.wait("frame=1", start)
            time.sleep(1)
        shot("page")
        if serial.path.read_bytes()[start:].count(b"Orbit submit") != 1:
            raise RuntimeError("Resize replayed the original navigation")
        close_window(w-3.5)
        if not online and mode in ("A", "B"):
            # Reopen with a previously bound maximized layout. Only the
            # Core serial advances. The WebKit action and document reset.
            start = serial.offset()
            click(11, 6+bh/2)
            orbit.type_address(m, "127.0.0.1:8777/")
            m.key("ret")
            serial.wait("Orbit WPE started", start)
            serial.wait("Orbit submit id=1 op=navigate", start)
            serial.wait("back=0 forward=0 result=ok document=1", start)
            expect("visible", [0, 6, w, h-6])
            serial.command("ai orbit status", "layout=daily")
            if serial.path.read_bytes()[start:].count(b"Orbit submit") != 1:
                raise RuntimeError("Reopening a bound window repeated a navigation")
    print("PASS", arch, mode, resolution, "full work area, card, session teardown, launcher, fresh page")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=vm.ARCHES)
    parser.add_argument("--mode", choices=("A","B","C","W","WA","WB"), default="A",
                        help="W, WA and WB will access example.org over HTTPS")
    parser.add_argument("--scene", action="store_true")
    parser.add_argument("--resolution", default="1920x1080")
    parser.add_argument("--pictures", action="store_true")
    args = parser.parse_args()
    check(args.arch, args.mode, vm.parse_resolution(args.resolution), args.scene, args.pictures)
