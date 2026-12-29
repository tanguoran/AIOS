"""Offline, disposable QEMU acceptance for the native Files desktop.

The fixture seeds data before the first boot and checks the Core after shutdown.
Only unmodified production images receive keyboard, pointer and QMP pixel tests.
"""
from contextlib import contextmanager
from pathlib import Path
import tempfile
import time

from dock_test import Desktop, region, until
from files_test import Machine, check
from input_test import Seat
from orbit_test_vm import frame, guest

SECOND = 78  # first 75 VU + one empty 3 VU column
FOLDER = bytes.fromhex("61b9ff")
DOC = bytes.fromhex("657edc")
PDF = bytes.fromhex("e06758")
IDENTITY = (FOLDER, DOC, PDF)
# Centers in local VU. Explicit Open and Info precede Rename and Favorite.
FAVORITE_X, LOCATE_X = 28.7, 37.1


class Board(Desktop):
    """Private synthetic test data. Compare glyphs in addition to icon counts."""
    def __init__(self, m, s, logdir):
        super().__init__(m, s)
        self.seat = Seat(m)
        self.logdir = logdir
        self.area = (self.lattice.width, self.lattice.height)

    def snap(self, name):
        self.m.move(10, 10)
        time.sleep(.26)
        self.m.execute("screendump", filename=str((self.logdir/(name+".png")).resolve()), format="png")

    def keys(self, *chords, wait=.32):
        self.seat.press(*chords)
        time.sleep(wait)

    def write(self, text, submit=True, burst=False):
        codes = [{" ": "spc", ".": "dot", "-": "minus"}.get(c, c) for c in text]
        (self.seat.burst if burst else self.seat.press)(*codes)
        if submit:
            self.keys("ret", wait=.60)
        else:
            time.sleep(.4)

    def drag(self, x, y, dx, dy):
        for i in range(6):
            self.m.move(*self.lattice.point(x+i*dx/5, y+i*dy/5))
            if not i:
                self.m.button(True)
        self.m.button(False)
        self.m.move(10, 10)
        time.sleep(.45)

    def crop(self, x, y, w, h, rgb=None):
        return region(rgb or frame(self.m), self.m.width, *self.lattice.point(x, y),
                      round(w*self.u), round(h*self.u))

    def icons(self, x, y, width, height, rgb=None):
        rgb = self.crop(x, y, width, height, rgb)
        return tuple(rgb.count(p) for p in IDENTITY)

    def window(self, x=0, y=15):
        return self.icons(x+1.5, y+1.5, 6, 5)[0] > self.u**2

    def rows(self, pattern, x=0, y=15, facets=False, count=None, offset=0, timeout=10):
        # F = ordinary file, D = directory, P = PDF. Hover, selection and
        # changing date strings don't affect these glyph colors.
        top = y+(31 if facets else 25)
        total = count or (4 if facets else 5)
        last = ""

        def verify():
            nonlocal last
            rgb = frame(self.m)
            actual = []
            for i in range(total):
                colors = self.icons(x+offset+2, top+6*i, 5.3, 5.6, rgb)
                if max(colors) > 0.55*self.u**2:
                    actual.append("DFP"[colors.index(max(colors))])
            last = "".join(actual)
            return last == pattern and self.icons(x+1.5, y+1.5, 6, 5, rgb)[0] > self.u**2
        try:
            until(verify, "folder rows", timeout)
        except RuntimeError as exc:
            raise RuntimeError(f"expected {pattern!r} at {x},{y}, got {last!r}") from exc

    def ink(self, x, y, w, h):
        # A binary mask is independent of the blue highlight in a selected row.
        return bytes(v < 145 for v in self.crop(x, y, w, h)[1::3])

    def first(self, x=0, y=15):
        # Remove hover tint before comparing antialiased text.
        self.m.move(10, 10)
        time.sleep(.17)
        return self.ink(x+8, y+25.3, 25, 5.4)

    def filter(self, x, column, row, y=15):
        self.click(x+56, y+16.7)
        self.click(x+17+column, y+20+row, .52)

    def quiet(self):
        super().quiet()
        for token in (b"plan.md", b"brief.md", b"team.txt", b"fixture-3981", b"ghostword",
                      "相机固件".encode(), "标定记录".encode(), b"DESKTOP folders write_failed"):
            check(token not in self.log(), "Private name, draft or write failure in transcript")


def navigate(d):
    d.keys("f5", wait=.57)
    d.click(51, 16, .75)
    d.rows("DDDD")
    root = d.first()
    d.snap("root")
    d.click(71, 43, .64)  # Downloads, 35 rows
    d.rows("FFFFF")
    page1 = d.first()
    d.keys("end")
    check(d.first() != page1, "End did not scroll")
    d.keys("pgdn", wait=.55)
    d.rows("FFF")
    page2 = d.first()
    check(page1 != page2, "Real page transition missing")
    d.keys("alt+left", wait=.55)
    d.rows("DDDD")
    d.keys("alt+right", wait=.55)
    d.rows("FFF")
    check(d.first() == page2, "Forward lost page anchor")
    d.keys("pgup", wait=.55)
    d.rows("FFFFF")
    check(d.first() == page1, "Previous page lost anchor")
    d.keys("alt+up", wait=.55)
    d.rows("DDDD")
    check(bytes.fromhex("dce8ff") in d.crop(23,42,6,2), "Parent did not select our folder")
    d.keys("esc")
    check(d.first() == root, "Wrong parent")
    d.keys("end", "ret", wait=.6)
    d.rows("D")
    d.click(16, 43, .05)
    d.click(16, 43, .65)
    d.rows("FPFDF")
    d.click(21, 25.5, .55)  # First breadcrumb
    d.rows("DDDD")
    d.keys("alt+left", wait=.55)
    d.rows("FPFDF")
    print("PASS folder root, 35 entries, stable page anchor, parent, double-click, breadcrumbs, history", flush=True)


def mirrored(d):
    original = d.first()
    d.click(55, 19, .85)
    d.rows("FPFDF", SECOND)
    check(d.first(SECOND) == original, "Second card has the wrong location")
    d.click(98, 43)
    d.keys("ctrl+r")
    d.write("lens.md")
    d.keys("esc")
    until(lambda: d.first() != original and d.first() == d.first(SECOND), "Rename did not reach both cards")
    d.click(14, 31.6)
    d.write("xzz", submit=False, burst=True)
    d.rows("")
    d.keys("ctrl+a", wait=.02)
    d.write("lens", submit=False, burst=True)
    d.rows("F")
    d.rows("FPFDF", SECOND)
    d.keys("ret")
    d.snap("two")
    d.click(103, 43)
    d.keys("ctrl+r")
    d.write("brief.md")
    d.keys("esc")
    d.rows("")
    d.rows("FPFDF", SECOND)
    d.click(37, 31.5, .55)
    d.rows("FPFDF")
    check(d.first() == d.first(SECOND) != original, "Clear did not recover renamed item")
    d.keys("ctrl+f")
    d.write("zero", submit=False)
    d.rows("")
    d.keys("esc", wait=.52)
    d.rows("FPFDF")
    d.click(98, 43)
    d.keys("spc")
    d.click(129, 48)
    d.write("blue")
    d.click(80+FAVORITE_X, 77.4, .75)
    for x in (0, SECOND):
        until(lambda: bytes.fromhex("f6a629") in d.crop(x+3, 42, 6, 4), "Favorite failed to synchronize")
    d.keys("ctrl+shift+n")
    d.write("samples")
    d.rows("FDPFD", SECOND)
    d.rows("FDPFD")
    d.keys("ret", wait=.53)
    d.rows("", SECOND)
    d.keys("ctrl+n")
    d.write("team.txt")
    d.rows("F", SECOND)
    d.keys("ctrl+n")
    d.write("team.txt")
    check(bytes.fromhex("c23949") in d.crop(93, 52, 26, 6), "Duplicate name not rejected on card")
    d.keys("esc", "alt+up", wait=.58)
    d.rows("FDPFD", SECOND)
    print("PASS independent live typing, cancel, two renames, favorite, tag, mkdir, text and collision", flush=True)


def filtered(d):
    # First card: project + descendants, PDF facet, then follow a result
    # to its actual parent and return without changing the query.
    d.click(46, 31.7, .62)
    d.click(56, 31.7)
    d.snap("filter")
    d.click(58, 39, .54)
    d.rows("PPP", facets=True)
    paths = [d.ink(8, 49.3+i*6, 32, 2) for i in range(3)]
    check(all(any(row) for row in paths) and len(set(paths)) == 3, "Relative parent labels missing")
    d.click(18, 49)
    d.click(LOCATE_X, 77.5, .57)
    d.rows("DPF")
    d.keys("alt+left", wait=.57)
    d.rows("PPP", facets=True)
    # Second card: five intersecting conditions. A non-match must be empty,
    # clearing one condition must not affect either the first card or the rest.
    d.click(96, 31.7)
    d.write("brief")
    d.rows("F", SECOND)
    d.filter(SECOND, 26, 15)  # last day
    d.rows("F", SECOND, facets=True)
    d.filter(SECOND, 37, 21)  # 1..10 MB
    d.rows("", SECOND, facets=True)
    d.filter(SECOND, 26, 21)  # below 1 MB
    d.rows("F", SECOND, facets=True)
    d.filter(SECOND, 8, 30)   # favorite
    d.rows("F", SECOND, facets=True)
    d.filter(SECOND, 24, 30)  # tag
    d.write("wrong")
    d.rows("", SECOND, facets=True)
    d.filter(SECOND, 24, 30)
    d.write("blue")
    d.rows("F", SECOND, facets=True)
    d.click(85, 44, .57)  # name descending
    d.click(151, 31.7, .55)
    check(d.icons(85, 42, 11, 8)[1] > 180, "Grid launch failed")
    d.rows("PPP", facets=True)
    d.snap("filtered")
    # Resize and move, with fresh geometry from the actual VU endpoints.
    d.drag(73.5, 79.6, 0, 3)
    d.drag(26, 18.7, 0, 3)
    d.rows("PPP", y=18, facets=True)
    check(d.crop(9, 85, 10, 1).count(bytes.fromhex("f6f9ff"))>150, "Resize grip did not change frame")
    d.keys("ctrl+d", wait=.68)
    d.keys("ctrl+w", wait=.65)
    d.rows("PPP", y=18, facets=True)
    d.snap("layout")
    print("PASS recursive PDFs, three parent paths, locate, size, time, favorites, label, grid, move and resize", flush=True)


def hierarchy(d):
    d.click(62, 22, .9)
    w, h = d.area
    check(d.window(0, 6), "Maximize did not use full workspace")
    d.rows("PPP", 0, 6, True, offset=31)
    # Expand Projects then Camera, and open Reviews in the directory tree.
    d.click(4.5, 49.5, .65)
    d.click(6.5, 54.5, .65)
    d.snap("tree")
    d.click(16, 64.5, .65)
    d.rows("DPF", 0, 6, offset=31)
    d.click(w-9, 16, .57)
    d.rows("DPF", 0, 6)
    d.keys("alt+left", wait=.55)
    d.rows("PPP", 0, 6, True)
    d.click(w-9, 16, .62)
    d.rows("PPP", 0, 6, True, offset=31)
    d.click(w-12.5, 10, .64)
    d.rows("PPP", y=18, facets=True)
    # Minimize and reach this card via the independent window overview.
    d.click(67, 22, .65)
    check(not d.window(0,18) and d.window(SECOND,15), "Minimize changed a sibling")
    d.keys("f7", "right", "ret", wait=.52)
    d.keys("end", "up", "ret", wait=.8)
    d.rows("PPP", y=18, facets=True)
    print("PASS full screen, two-level tree expansion, sidebar collapse, history, minimize and restore", flush=True)


def restored(d, same_scale=True):
    d.serial.wait("DESKTOP folders restored=2")
    d.rows("PPP", y=18, facets=True)
    check(d.window(SECOND,15) and d.icons(85, 42, 11, 8)[1] > d.u**2, "Filtered grid not restored")
    if same_scale:
        check(d.crop(9,85,10,1).count(bytes.fromhex("f6f9ff")) > 150, "Restored dimensions differ")
    d.snap("restored")
    return restored_pixels(d)


def restored_pixels(d):
    d.m.move(10, 10)
    time.sleep(.4)
    # Navigation history is session-only. Isolate the committed fields, path
    # and result area from the back/forward buttons and the status footer.
    return (d.crop(1,19,73,6), d.crop(16,26,58,5), d.crop(1,32,73,38),
            d.crop(81,16,73,6), d.crop(96,23,58,5), d.crop(81,29,73,32))


def unavailable(d):
    d.serial.wait("DESKTOP folders restored=2")
    time.sleep(.7)
    d.rows("", y=18, facets=True)
    check(d.window(SECOND,15) and not d.icons(85, 42, 11, 8)[1], "Unexpected fallback to a second volume")
    check(not d.icons(2, 48, 6, 22)[0], "Unusable location silently widened to root")
    d.snap("unavailable")
    return d.ink(16, 63, 43, 6)


def more_views(d):
    # Chinese and Japanese composition, then cut and paste inside the guest.
    d.keys("ctrl+f", "ctrl+spc")
    d.write("nihao ", submit=False)
    d.rows("")
    chinese = d.ink(7, 30, 15, 3.5)
    d.keys("ctrl+spc")
    d.write("nihongo ", submit=False)
    d.keys("ret", "ctrl+spc")
    mixed = d.ink(7, 30, 15, 3.5)
    check(any(chinese) and sum(mixed) > sum(chinese), "Missing composed filter characters")
    d.keys("ctrl+a", "ctrl+c", "ctrl+x")
    d.rows("DDDD")
    d.keys("ctrl+v")
    d.rows("")
    check(d.ink(7, 30, 15, 3.5) == mixed, "Internal paste changed composed text")
    d.snap("ime")
    d.keys("esc")
    d.rows("DDDD")
    # Drop a directory into empty space. It remains at the original location.
    d.drag(16, 43, 64, -28)
    d.rows("FFFFF", SECOND)
    d.rows("DDDD")
    d.keys("pgdn", wait=.55)
    d.rows("FFF", SECOND)
    first = d.first(SECOND)
    d.click(67, 19, .6)  # minimize the original card before cold start
    check(not d.window(0,15) and d.window(SECOND,15), "Sibling minimize failed")
    print("PASS Chinese and Japanese input, paste, cancel, drag to new view and paging", flush=True)
    return first


def demo(arch, *, verify=False):
    """A disposable pair and an ordinary offline image, never a daily profile."""
    import subprocess
    import file_disk
    import vm
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        disks = Machine(arch, False, Path(tmp))
        logs = Path("build/logs") / ("folder-demo-" + arch)
        logs.mkdir(exist_ok=True, parents=True)
        disks.logs = logs
        disks.exercise("folders-demo")
        if verify:
            with guest(arch, None, scratch=scratch, logs=logs, host_cursor=True, files="paired",
                       resources=(4, 4096), resolution=(1280,800)) as (_, m, s):
                d = Board(m, s, logs)
                s.wait("DESKTOP folders restored=2")
                d.rows("FFDFD")
                def favorites():
                    rgb = frame(m)
                    return sum(d.icons(86+18*i, 43, 9, 7, rgb)[1] > 100 for i in range(4))
                until(lambda: favorites() == 3, "Initial favorites missing")
                d.snap("demo")
                d.click(15, 49)
                d.click(FAVORITE_X, 77.5)
                until(lambda: favorites() == 4, "Favorite did not enter the other view")
                d.click(FAVORITE_X, 77.5)
                until(lambda: favorites() == 3, "Removed favorite remained in the other view")
                d.quiet()
                print("PASS", arch, "folder playground, live favorite 3 -> 4 -> 3", flush=True)
            return 0
        launch = vm.command(arch, disks.objects, root=disks.root, accelerate=True,
                            cpus=4, memory_mib=4096, resolution=vm.saved_resolution())
        launch[launch.index("-name")+1] = f"AIOS {arch} Files (temporary, offline)"
        print("Offline demo. All changes are discarded when you exit this VM.", flush=True)
        with file_disk.attached(launch, disks.objects, arch, disks.profile):
            return subprocess.call(launch, env=vm.guest_environment(launch))


def test(arch, orbit=False, linux=False):
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        disks = Machine(arch, orbit, Path(tmp), linux)
        base = Path("build/logs")/f"folders-{arch}-{disks.profile}"
        base.mkdir(exist_ok=True, parents=True)
        disks.logs = base
        disks.exercise("folders-seed")

        @contextmanager
        def boot(label, media="paired", size=(1280,800)):
            directory = base/label
            opts = dict(scratch=scratch, files=media, logs=directory, host_cursor=True,
                        resources=(4, 4096), resolution=size)
            if linux:
                opts.update(initrd=disks.initrd, linux_image=disks.linux_volume)
            print("BOOT", arch, disks.profile, label, media, size, flush=True)
            with guest(arch, "A" if orbit or linux else None, **opts) as (_, m, s):
                d = Board(m, s, directory)
                try:
                    data = s.command("status", "storage=ready")
                    check(b"Architecture: "+arch.encode() in data, "Wrong kernel architecture")
                    health = {"absent":"offline", "read-only":"read_only"}.get(media, "ready")
                    check(b"Files state="+health.encode() in s.command("files status","AIOS > "),
                          "Unexpected file disk state")
                    if orbit or linux:
                        s.wait("Orbit WPE started")
                    if linux:
                        s.wait("LINUX ready app=wechat")
                    yield d
                    if label != "browse":
                        d.quiet()
                except Exception:
                    d.snap("failure")
                    raise
            if media in ("paired", "replaced"):
                check(b"AIOS: file volume read-only" in d.log(), "Unsafe shutdown of temporary volume")

        with boot("browse") as d:
            navigate(d)
            mirrored(d)
            filtered(d)
            hierarchy(d)
            d.click(15, 74)  # clear transient selection
            d.snap("before")
            before = restored_pixels(d)
            d.quiet()
            d.keys("ctrl+f")
            d.write("ghostword", submit=False)
            d.rows("", y=18, facets=True)
        disks.exercise("folders-audit")
        with boot("restart") as d:
            check(restored(d) == before, "Restart changed visible rows or committed controls")
        with boot("resolution", size=(1366, 768)) as d:
            restored(d, False)
        with boot("absent", "absent") as d:
            unmounted = unavailable(d)
        with boot("substitute", "replaced") as d:
            check(unavailable(d) != unmounted, "Missing and replaced volumes must be distinct")
        with boot("readonly", "read-only") as d:
            restored(d)
            d.keys("ctrl+shift+n")
            d.rows("PPP", y=18, facets=True)
        disks.exercise("folders-replace")
        with boot("removed") as d:
            unavailable(d)
            d.click(23, 28.5, .57)  # explicit recovery from missing location
            d.rows("DDDD", y=18)
            d.click(71.4,22,.67)
            check(d.window(SECOND,15) and not d.window(0,18), "Close did not isolate sibling")
            d.click(151.4,19,.67)
            check(not d.window(SECOND,15), "Second card was not closed")
        disks.exercise("folders-empty")
        with boot("closed") as d:
            check(not d.window(0,18) and not d.window(SECOND,15), "Closed card reappeared")
            d.keys("f7", "ret", "end", *["up"]*5, "ret", wait=.83)
            # The floating launcher can still occupy the first grid cell
            # while Files is placed. Find the actual title icon and drag the
            # card to the left for the fixed-coordinate IME and drop checks.
            def title():
                rgb = frame(d.m)
                for x in range(0, d.area[0] - 70):
                    if d.icons(x+1.5, 16.5, 6, 5, rgb)[0] > d.u**2:
                        return (x,)
            left, = until(title, "No Files window after launcher selection")
            if left:
                d.drag(left + 20, 19, -left - 8, 0)
            d.rows("DDDD")
            d.snap("dock")
            saved = more_views(d)
        with boot("paged") as d:
            d.serial.wait("DESKTOP folders restored=2")
            d.rows("FFF", SECOND)
            check(not d.window(0,15) and d.first(SECOND) == saved,
                  "Lost minimized sibling or page anchor over cold restart")
            d.keys("f7", "right", "ret", wait=.52)
            d.keys("end", "up", "ret", wait=.8)
            d.rows("DDDD")
            d.rows("FFF", SECOND)
            d.snap("page-restored")
            print("PASS cold restart retained minimized state and second-page anchor", flush=True)
            # Renaming a directory on the left has to update the right card's
            # title and path without resetting its page or replacing its view.
            old = d.ink(88, 17, 22, 4)
            old_path = d.ink(108, 23, 28, 5)
            d.click(16, 43)
            d.keys("ctrl+r")
            d.write("media")
            until(lambda: d.ink(88, 17, 22, 4) != old and d.ink(108, 23, 28, 5) != old_path,
                  "A sibling did not follow its directory by ID")
            d.rows("FFF", SECOND)
            check(d.first(SECOND) == saved, "Renaming a directory lost the page anchor")
            renamed = d.ink(88, 17, 22, 4)
        with boot("renamed") as d:
            d.serial.wait("DESKTOP folders restored=2")
            d.rows("DDDD")
            d.rows("FFF", SECOND)
            check(d.first(SECOND) == saved and d.ink(88, 17, 22, 4) == renamed,
                  "A restart lost the renamed directory or its page")
            d.snap("synchronized")
            print("PASS linked parent rename, updated breadcrumb and same identity after reboot", flush=True)
        if disks.profile == "base":
            disks.exercise("folders-pages")
        print("PASS", arch, disks.profile, "native Files: navigation, filtering, sync, restore and volume identity", flush=True)
