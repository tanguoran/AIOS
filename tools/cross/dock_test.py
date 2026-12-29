"""Disposable QMP checks for local window management. No key or real account."""
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time

from orbit_test_vm import frame, guest
from cloud_fixture import require
from grid import Grid


def until(predicate, why, timeout=20):
    end = time.monotonic()+timeout
    while time.monotonic() < end:
        value = predicate()
        if value:
            return value
        time.sleep(.14)
    raise RuntimeError(why)


def sample(rgb, width, x, y):
    p = (y * width+x)*3
    return tuple(rgb[p:p+3])


def region(rgb, width, x, y, w, h):
    return b"".join(rgb[(r*width+x)*3:(r*width+x+w)*3] for r in range(y, y+h))


def gtk_bounds(m):
    """Find the focused GTK frame after its natural size settles at 8 px/VU."""
    rgb = frame(m)
    grid = Grid.of(m)
    _, row = grid.point(0, 14)
    border = [x for x in range(m.width) if sample(rgb, m.width, x, row) == (157, 186, 249)]
    if len(border) < 2:
        return None
    left, stop = border[0], border[-1]+1
    # The logical origin is inset when the pixel extent is not a whole
    # number of cells. Check both edges against that same grid phase.
    step = grid.unit * 3
    if (left-grid.left) % step == (stop-grid.left) % step == 0 and stop-left >= 135*grid.unit:
        return left, stop


def tab_x(left, width, action, *, fixed=False):
    """Logical center of a floating system control, never a client widget."""
    controls = {"drag": -3.5, "hide": 3.5, "close": 8.5} if fixed else {
        "drag": -6, "maximize": 1, "hide": 6, "close": 11}
    return left + width/2 + controls[action]


def key(m, *keys):
    for name in keys:
        m.key(name)
        time.sleep(.11)
    time.sleep(.25)


def right(m, x, y):
    m.move(x, y)
    for down in (True, False):
        m.input({"type": "btn", "data": {"button": "right", "down": down}})
    time.sleep(.35)


class Desktop:
    def __init__(self, m, serial):
        self.m = m
        self.serial = serial
        self.lattice = Grid.of(m)
        self.u = self.lattice.unit
        self.x = self.lattice.width // 2
        self.y = self.lattice.height-5
        self.fixed = {}

    def presented(self, app, start=0, backend="wayland", *, timeout=120):
        token = "LINUX presented app=" + app
        self.serial.wait(token, start, timeout=timeout)
        line = until(lambda: re.search(token.encode() +
                rb" view=(\d+) backend=(\w+) popup=0 fixed=(\d) buffer=(\d+x\d+) box=([\d,]+)\n",
                self.serial.path.read_bytes()[start:].replace(b"\r", b"")), "No complete window record")
        require(line[2].decode() == backend, "Unexpected display backend")
        box = tuple(map(int, line[5].split(b",")))
        self.fixed[app, int(line[1])] = line[3] == b"1"
        if app == "wechat":
            require(line[3] == b"1", "WeChat login size hints missing")
            require(line[4] == (b"280x380" if self.u < 12 else b"560x760"), "Inaccurate density")
        return int(line[1]), box

    def click(self, x, y, delay=.35):
        self.m.click(*self.lattice.point(x, y))
        time.sleep(delay)

    def button(self, steps):
        self.click(self.x+8*steps, self.y)

    def grid(self):
        self.button(-1)

    def dock_visible(self):
        # The library icon is present with or without a browser.
        x, y = self.lattice.point(self.x+16, self.y)
        rgb = frame(self.m)
        r = round(2.75 * self.u)
        icon = region(rgb, self.m.width, x-r, y-r, 2*r, 2*r)
        return icon.count(bytes.fromhex("f3a12c")) > 100

    def evidence(self, name):
        if not os.environ.get("AIOS_LINUX_EVIDENCE"):
            return
        path = Path("build") / ("linux-lab-" + name + ".png")
        self.m.execute("screendump", filename=str(path.resolve()), format="png")

    def log(self):
        return self.serial.path.read_bytes().replace(b"\r", b"")

    def quiet(self):
        data = self.serial.command("ai status", "AIOS > ")
        require(b"cloud=off key=missing" in data and b"turns=0" in data, "Unwanted inference")
        require(b"Orbit submit" not in self.log(), "Window action started a navigation")


def dock(arch):
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as name:
        opts = dict(host_cursor=True, scratch=scratch, resources=(4, 4096))
        with guest(arch, None, logs=Path(name)/"base", **opts) as (_, m, s):
            desk = Desktop(m, s)
            require(not desk.dock_visible(), "Dock should start folded")
            key(m, "f7")
            until(desk.dock_visible, "Base F7 failed")
            key(m, "esc")
            until(lambda: not desk.dock_visible(), "Escape did not fold the Dock")
            from cards_test import drag
            def folder_at(x, y):
                icon = region(frame(m), m.width, x-36, y-36, 72, 72)
                return icon.count(bytes.fromhex("268bef")) > 500
            desk.grid()
            until(lambda: folder_at(400,394), "One click did not paint the launcher card")
            desk.click(71,38.7)
            until(lambda: not folder_at(400,394), "Window tab did not change the card")
            desk.click(58,38.7)
            until(lambda: folder_at(400,394), "Application tab was not restored")
            drag(m,640,309,-200,-96)
            until(lambda: folder_at(200,298), "The launcher did not move with the grip")
            desk.grid()
            until(lambda: not desk.dock_visible(), "Grid button did not fold the card")
            desk.grid()
            until(lambda: folder_at(200,298), "Reopening lost the drag position")
            desk.click(145,12)
            until(lambda: not folder_at(200,298) and desk.dock_visible(), "Outside click leaked")
            key(m, "f7")
            until(lambda: not desk.dock_visible(), "Dismissal failed to hand back input")
            desk.quiet()
        with guest(arch, "A", logs=Path(name)/"before", **opts) as (_, m, s):
            desk = Desktop(m, s)
            s.wait("Orbit WPE started")
            desk.grid()
            until(desk.dock_visible, "Four-square control did not open the Dock")
            desk.button(-2)
            s.wait("DOCK action=0 app=orbit")
            time.sleep(.6)
            data = s.command("ai orbit status", "AIOS > ")
            require(b"window=visible" in data and b"actions=0" in data, "Dock did not restore Orbit")
            # Top-to-bottom menu, last two entries unpin and move to front.
            desk.grid()
            right(m, 512, 760)
            key(m, "end", "up", "ret")
            s.wait("DOCK preferences pins=1 auto=0", timeout=8)
            key(m, "esc", "esc", "f7", "ret", "end", "up", "ret")
            s.wait("DOCK preferences pins=1 auto=1", timeout=8)
            desk.quiet()
        with guest(arch, "A", logs=Path(name)/"after", **opts) as (_, m, s):
            desk = Desktop(m, s)
            s.wait("DOCK ready pins=1 auto=1", timeout=10)
            require(b"window=collapsed" in s.command("ai orbit status", "AIOS > "), "Pin launched Orbit")
            desk.grid()
            until(desk.dock_visible, "Reboot failed to restore the Dock")
            m.move(1120, 100)
            until(lambda: not desk.dock_visible(), "Auto hide did not release the underlying workspace")
            desk.quiet()
    print("PASS", arch, "base and Orbit Dock, paired dismissal, right click, pin and auto-hide reboot", flush=True)

def probe_image(arch, boot, folder, variant):
    """Only a throwaway compositor receives a diagnostic hook."""
    import image
    import linux_guest as linux
    from orbit_compile import toolchain
    options = {"stall": ["-DAIOS_TEST_STALL"], "disconnect": ["-DAIOS_TEST_DISCONNECT"],
               "x11": ["-DAIOS_TEST_X11"], "profile": ["-include", "tools/test-linux-profile.h"]}[variant]
    exe = folder / ("compositor-" + variant)
    env, _, _ = toolchain(arch)
    subprocess.run([*linux.bridge_args(arch), *options, "-o", exe], env=env, check=True)
    part = image.Archive()
    part.add("usr/bin/aios-wayland", exe.read_bytes(), 0o100755)
    addition = folder / (variant + ".cpio.gz")
    part.write(addition)
    result = folder / (variant + ".initrd")
    with result.open("xb") as output:
        for name in (boot, addition):
            output.write(b"\0" * (-output.tell() % 4))
            with name.open("rb") as f:
                shutil.copyfileobj(f, output)
    return result


class Lab(Desktop):
    def __init__(self, m, serial):
        super().__init__(m, serial)
        for app in ("wechat", "gtk"):
            serial.wait("LINUX ready app=" + app, timeout=45)
        require(b"LINUX process" not in self.log(), "Boot must not start a Linux client")

    def wechat(self):
        self.grid()
        until(self.dock_visible, "Missing Dock")
        now = time.monotonic()
        start = self.serial.offset()
        self.button(-2)
        view, box = self.presented("wechat", start)
        print("WeChat Wayland, first composite %.2f s" % (time.monotonic()-now), box, flush=True)
        time.sleep(1.25)
        return view, box

    def client(self, box, fx, fy):
        x, y, w, h = box
        self.click(x + w*fx, y+3+(h-3)*fy)

    def proxy_shown(self, box):
        # Only a small subregion of the bottom action is sampled. No QR
        # image is written, and no proxy, credentials or network are used.
        x, y, w, h = box
        x0, y0 = self.lattice.point(x + .22*w, y + .83*h)
        buf = region(frame(self.m), self.m.width, x0, y0, round(.56*w*self.u), round(.13*h*self.u))
        return sum(buf[i] < 20 and buf[i+1] > 150 and buf[i+2] < 155
                   for i in range(0, len(buf), 3)) > 1000

    def proxy(self, box):
        require(not self.proxy_shown(box), "Unexpected initial page")
        self.client(box, .76, .058)
        until(lambda: self.proxy_shown(box), "Proxy settings did not open after guest pointer click", 12)

    def check_tab(self, box):
        # The client draws its own close affordance. The host tab must react
        # to hover by itself and stop intercepting the old shoulder.
        from cards_test import drag
        x, y, w, _ = box
        cx, cy = self.lattice.point(tab_x(x, w, "close", fixed=True), y+1.5)
        def red():
            return sample(frame(self.m), self.m.width, cx, cy) == (241, 108, 104)
        self.m.move(25, 30)
        until(red, "Missing compact system close button")
        self.m.move(cx, cy)
        until(lambda: not red(), "The tab did not show its controls")
        self.m.move(round((x+4)*self.u), round((y+11)*self.u))
        until(red, "Moving into the client did not clear the hover glyph")
        start = self.serial.offset()
        drag(self.m, round((x+3)*self.u), cy, 42, 11)
        time.sleep(.35)
        tail = self.serial.path.read_bytes()[start:]
        require(b"LINUX geometry app=wechat" not in tail and red(),
                "Transparent shoulder still moved the window")
        print("PASS compact host tab, hover and transparent shoulders", flush=True)

    def lifetime(self, box, view):
        x, y, w, h = box
        self.click(tab_x(x, w, "hide", fixed=True), y+1.5)
        until(lambda: not self.proxy_shown(box), "Minimize left the client visible")
        time.sleep(.45)
        self.grid()
        self.button(-2)
        until(lambda: self.proxy_shown(box), "Restoring an existing window lost the page")
        require(self.log().count(b"LINUX process app=wechat ") == 1, "Duplicate launch on restore")
        self.close(box, view)
        until(lambda: not self.proxy_shown(box), "Stale pixels after close")

    def close(self, box, view):
        x, y, w, h = box
        start = self.serial.offset()
        self.click(tab_x(x, w, "close", fixed=True), y+1.5)
        self.serial.wait(f"LINUX unmapped app=wechat view={view} ", start, 25)
        self.serial.wait("LINUX exit app=wechat code=0", start, 25)
        time.sleep(.45)

    def quiet(self):
        super().quiet()
        require(not any(t in self.log() for t in (b"LINUX disconnected", b"LINUX failure",
                b"Kernel panic", b"segfault at")), "Unexpected client/compositor failure")


def mixed(arch, folder, boot, opts):
    import legacy_objects_test as legacy
    from system_objects_test import wait
    from cards_test import drag
    source = legacy.seed(arch, folder, base=boot)
    with guest(arch, "A", logs=folder / "mix", initrd=source, **opts) as (_, m, serial):
        desk = Lab(m, serial)
        run = legacy.console(serial)
        run("ai canvas cards open " + legacy.HTML, "CP pending")
        card = wait(run, m, lambda d: len(d["cards"]) == 1 and d["cards"][0][4],
                    "Missing WebView")["cards"][0][3]
        key(m, "f1")
        time.sleep(1)
        view, box = desk.wechat()
        # The first click outside the menu must not reach the client.
        desk.grid()
        desk.button(1)
        desk.client(box, .76, .058)
        time.sleep(.45)
        require(not desk.proxy_shown(box) and desk.dock_visible(), "Menu clicked through to WeChat")
        desk.proxy(box)
        x, y, w, h = box
        drag(m, round(tab_x(x, w, "drag", fixed=True)*8), y*8+12, (122-x)*8, (18-y)*8)
        serial.wait("LINUX geometry app=wechat", timeout=10)
        box = (122, 18, w, h)
        require(f"box=123,18,{w},{h}".encode() in desk.log(), "Window did not snap to the board")
        until(lambda: desk.proxy_shown(box), "Lost frame after moving WeChat")
        desk.grid()
        desk.button(1)
        key(m, "end", "ret")
        serial.wait("DOCK action=0 app= kind=2 accepted=1", timeout=10)
        # Hover changes the shade of blue. Check the actual checkbox fill
        # and prove that the same physical target toggles on the next click.
        def checked():
            rgb = region(frame(m), m.width, card[0]*8+12, card[1]*8+17, 18, 19)
            return sum(rgb[i+2] - rgb[i] > 100 for i in range(0, len(rgb), 3)) > 50
        m.move(1220, 35)
        legacy.settled_content(m, card)
        require(checked(), "Seeded checkbox was not checked")
        desk.grid()
        desk.click(card[0]+2.5, card[1]+3.5)
        m.move(1220, 35)
        legacy.settled_content(m, card)
        require(desk.dock_visible() and checked(), "Menu clicked through to HTML")
        desk.click(card[0]+2.5, card[1]+3.5)
        m.move(1220, 35)
        legacy.settled_content(m, card)
        require(not checked(), "Second click did not reach HTML after dismissal")
        desk.click(card[0]+2.5, card[1]+3.5)
        m.move(1220, 35)
        legacy.settled_content(m, card)
        require(checked(), "Checkbox could not be returned to its original state")
        desk.evidence(arch + "-mix")
        desk.lifetime(box, view)
        legacy.settled_content(m, card)
        run("ai orbit status", "window=visible", "actions=0")
        desk.quiet()
    print("PASS", arch, "Orbit, WebView, WeChat, snapping, overview, minimize, restore and unmap", flush=True)


def density(arch, folder, boot, opts):
    with guest(arch, "A", logs=folder / "dense", initrd=boot, resolution=(2560, 1440),
               **dict(opts, resources=(6, 8192))) as (_, m, serial):
        desk = Lab(m, serial)
        view, box = desk.wechat()
        desk.check_tab(box)
        desk.proxy(box)
        desk.grid()
        until(desk.dock_visible, "High-DPI Dock did not open")
        m.move(350, 300)
        time.sleep(.6)
        desk.evidence(arch + "-2x")
        desk.grid()
        desk.lifetime(box, view)
        next_view, box = desk.wechat()
        require(next_view > view, "Relaunch recycled the stale window identity")
        desk.close(box, next_view)
        desk.quiet()
    print("PASS", arch, "unmodified offline lab, 2560x1440, 2x buffer, real client relaunch", flush=True)


def widescreen(arch, folder, boot, opts):
    """Exercise the unmodified image at a non-integral VU pitch."""
    from cards_test import drag
    with guest(arch, "A", logs=folder / "wide", initrd=boot, resolution=(1920, 1080),
               **opts) as (_, m, serial):
        desk = Lab(m, serial)
        key(m, "f7", "left", "ret")
        # A second activation while the application is still starting
        # must never create a second login process.
        key(m, "f7", "left", "ret")
        if desk.dock_visible():
            key(m, "f7")
        view, box = desk.presented("wechat")
        time.sleep(1.25)
        desk.proxy(box)
        x, y, w, h = box
        sx, sy = round(tab_x(x, w, "drag", fixed=True)*desk.u), round((y+1.5)*desk.u)
        drag(m, sx, sy, 5-sx, 20-sy)
        serial.wait(f"LINUX geometry app=wechat view={view} box=0,6,{w},{h}", timeout=12)
        until(lambda: desk.proxy_shown((0, 6, w, h)), "Client does not reach usable top-left")
        desk.grid()
        until(desk.dock_visible, "Wide Dock missing")
        right(m, round((desk.x-16)*desk.u), round(desk.y*desk.u))
        key(m, "home", "down", "down", "ret")
        serial.wait("DOCK action=2 app=wechat kind=5 accepted=1", timeout=8)
        serial.wait(f"LINUX unmapped app=wechat view={view} ", timeout=25)
        serial.wait("LINUX exit app=wechat code=0", timeout=25)
        require(desk.log().count(b"LINUX process app=wechat ") == 1, "Duplicate keyboard launch")
        desk.quiet()
    print("PASS", arch, "1920x1080, keyboard launch, fractional input, top-left clamp and Dock close", flush=True)


def isolation(arch, folder, boot, opts):
    from cards_test import drag
    source = probe_image(arch, boot, folder, "stall")
    with guest(arch, "A", logs=folder / "isolation", initrd=source, **opts) as (_, m, serial):
        desk = Lab(m, serial)
        view, wx = desk.wechat()
        key(m, "f7", "ret", "down", "down", "ret")
        desk.presented("gtk")
        serial.wait("TEST GTK stopped", timeout=8)
        desk.grid()
        desk.button(-3)  # unpinned GTK is now on the right of WeChat
        serial.wait("DOCK action=0 app=wechat kind=5 accepted=1", timeout=8)
        desk.proxy(wx)
        desk.grid()
        until(desk.dock_visible, "Dock blocked behind stopped client", timeout=5)
        require(b"TEST GTK continued" not in desk.log(), "No proof of interaction during stall")
        print("PASS", arch, "confirmed GTK stopped, raised WeChat, accepted click and opened Dock", flush=True)
        desk.evidence(arch + "-isolation")
        serial.wait("TEST GTK continued", timeout=60)
        desk.grid()
        desk.close(wx, view)
        # Keyboard must reach GTK, not Orbit, a web card or the prompt.
        time.sleep(.8)
        # The GTK natural size can change after the first map (font metrics).
        # Anchor clicks and the resize grip to the actual settled frame.
        left, stop = until(lambda: gtk_bounds(m), "Missing GTK frame after closing the other window")
        m.click(left+50, 139)
        time.sleep(.45)
        def entry():
            return region(frame(m), m.width, left+16, 129, 155, 22)
        before = entry()
        key(m, "a", "i", "o", "s")
        until(lambda: sum(a != b for a, b in zip(before, entry())) > 280, "No GTK input")
        # This GTK control uses a distinct native xdg_popup. It must
        # receive local coordinates and must not create a second task.
        # Even the natural size of the combo depends on the selected font.
        # Find its arrow after editing, before the next control's caption.
        rgb = frame(m)
        arrow = next((x for x in range(left+236, left+385)
                      if any(max(sample(rgb, m.width, x, y)) < 128 for y in range(135, 146))), None)
        require(arrow is not None, "Missing GTK combo arrow")
        m.click(arrow+4, 140)
        serial.wait("LINUX presented app=gtk view=2 backend=wayland popup=1", timeout=10)
        time.sleep(.45)
        typed = entry()
        m.click(left+110, 200)
        serial.wait("LINUX unmapped app=gtk view=2 popup=1", timeout=10)
        until(lambda: sum(a != b for a, b in zip(typed, entry())) > 200, "Popup selection not applied")
        m.click(arrow+110, 381)  # standard font chooser, a second real toplevel
        serial.wait("LINUX presented app=gtk view=3 backend=wayland popup=0", timeout=12)
        time.sleep(.65)
        desk.grid()
        desk.button(1)
        m.move(150, 20)
        time.sleep(.4)
        desk.evidence(arch + "-group")
        key(m, "esc", "esc", "esc")
        serial.wait("LINUX unmapped app=gtk view=3 popup=0", timeout=10)
        time.sleep(.6)
        # F6 remains a shell key while a client owns keyboard focus.
        key(m, "f6")
        time.sleep(.6)
        key(m, "spc")
        def theme():
            return sample(frame(m), m.width, 300, 9)
        until(lambda: theme() == (21, 31, 48), "F6 failed to reach settings over GTK")
        key(m, "spc")
        until(lambda: theme() == (250, 252, 255), "Temporary settings did not reset")
        key(m, "f6")
        time.sleep(.6)
        # Resize, maximize and restore the unmodified client via AIOS chrome.
        left, stop = until(lambda: gtk_bounds(m), "Missing GTK frame after settings")
        rgb = frame(m)
        bottom = next((y+1 for y in range(m.height-1, 590, -1)
                       if sample(rgb, m.width, left+65, y) == (157, 186, 249)), 0)
        grid = desk.lattice
        require(bottom and (bottom-grid.top) % (3*grid.unit) == 0, "Missing settled lower edge of the GTK frame")
        origin = (left-grid.left)//grid.unit
        drag(m, stop-11, bottom-11, 135*grid.unit-(stop-left), grid.point(0, 6+78)[1]-bottom)
        serial.wait(f"LINUX geometry app=gtk view=1 box={origin},6,135,78", timeout=10)
        time.sleep(.8)
        def top_right():
            return region(frame(m), m.width, 1210, 58, 50, 25)
        desktop = top_right()
        desk.click(tab_x(origin, 135, "maximize"), 7.5)
        until(lambda: top_right() != desktop, "GTK maximize did not fill workspace")
        desk.click(grid.width-12.5, 7.5)
        until(lambda: top_right() == desktop, "GTK restore lost prior size")
        desk.click(tab_x(origin, 135, "close"), 7.5)
        serial.wait("LINUX unmapped app=gtk view=1 ", timeout=20)
        desk.quiet()
    print("PASS", arch, "GTK resumed, keyboard, popup, chooser, settings, resize, maximize, restore, graceful close", flush=True)


def disconnect(arch, folder, boot, opts):
    source = probe_image(arch, boot, folder, "disconnect")
    with guest(arch, "A", logs=folder / "disconnect", initrd=source, **opts) as (_, m, serial):
        desk = Lab(m, serial)
        view, box = desk.wechat()
        desk.proxy(box)
        key(m, "f7", "ret", "down", "down", "ret")
        old, _ = desk.presented("gtk")
        serial.wait(f"LINUX unmapped app=gtk view={old} ", timeout=12)
        serial.wait("LINUX exit app=gtk code=1", timeout=25)
        require(b"LINUX close app=gtk" not in desk.log(), "Disconnect went through normal close")
        until(lambda: desk.proxy_shown(box), "Disconnected client still obscures its neighbor")
        # Reopen the same catalog entry. The compositor must have retained
        # its own identity sequence across the lost client connection.
        start = serial.offset()
        key(m, "f7", "ret", "down", "down", "ret")
        current, _ = desk.presented("gtk", start)
        require(current > old, "A disconnected window identity was reused")
        time.sleep(1)
        until(lambda: not desk.proxy_shown(box), "GTK window absent after client restart")
        # The GTK client can change its natural width after it has measured
        # fonts. Target the replacement by its Dock entry, not an old pixel.
        desk.grid()
        until(desk.dock_visible, "Dock missing after client restart")
        right(m, round((desk.x-16)*desk.u), round(desk.y*desk.u))
        key(m, "end", "up", "ret")
        serial.wait(f"LINUX close app=gtk view={current} requested=1", start, 10)
        serial.wait(f"LINUX unmapped app=gtk view={current} ", start, 20)
        serial.wait("LINUX exit app=gtk code=0", start, 25)
        until(lambda: desk.proxy_shown(box), "Lost other app during GTK restart")
        require(desk.log().count(b"LINUX process app=wechat ") == 1, "Restarted unrelated client")
        desk.close(box, view)
        desk.quiet()
    print("PASS", arch, "GTK client connection lost, window removed, clean relaunch, WeChat preserved",
          flush=True)


def x11(arch, folder, boot, opts):
    source = probe_image(arch, boot, folder, "x11")
    with guest(arch, "A", logs=folder / "x11", initrd=source, **opts) as (_, m, serial):
        desk = Lab(m, serial)
        key(m, "f7", "ret", "down", "down", "ret")
        view, (x, y, w, h) = desk.presented("gtk", backend="xwayland")
        time.sleep(.8)
        image = region(frame(m), m.width, x*8+12, (y+3)*8+8, w*8-24, (h-3)*8-16)
        require(image.count(b"\xff\xff\xff") > 360 and image.count(b"\0\0\0") > 80, "X11 pixels missing")
        # Xwayland can report a fixed size for xeyes. Use the actual
        # toplevel hints, even though the test borrows the GTK slot.
        desk.click(tab_x(x, w, "close", fixed=desk.fixed["gtk", view]), y+1.5)
        serial.wait(f"LINUX unmapped app=gtk view={view} ", timeout=20)
        desk.quiet()
    print("PASS", arch, "test-only Xwayland xeyes client displayed and closed", flush=True)


def linux(arch):
    import linux_guest
    _, boot, disk = linux_guest.artifacts(arch)
    opts = dict(linux_image=disk, host_cursor=True, resources=(4, 6144))
    with tempfile.TemporaryDirectory(dir="build") as tmp:
        folder = Path(tmp)
        density(arch, folder, boot, opts)
        widescreen(arch, folder, boot, opts)
        mixed(arch, folder, boot, opts)
        isolation(arch, folder, boot, opts)
        disconnect(arch, folder, boot, opts)
        x11(arch, folder, boot, opts)
    print("PASS", arch, "AIOS Linux lab, temporary disks, no guest network or cloud model", flush=True)
