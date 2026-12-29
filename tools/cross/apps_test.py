"""Files, installer, terminal and installed GUIs. All volumes are disposable.

Default tests stay offline. --online adds the two real, keyless network profiles.
--chrome also requires an operator-supplied Google package under the local cache.
"""
from pathlib import Path
import io
import shutil
import tarfile
import tempfile
import time

import linux_disk
import linux_guest
from files_test import Machine, check
from folder_test import Board
from dock_test import tab_x, until
from orbit_test_vm import guest, frame

# A locally supplied package is never copied to the source, runtime or release.
CHROME = {"x86_64": "41145cd1d7b45a1e6138cb5dd57af3ceadd500693c011638c9befc8be8cede84",
          "aarch64": "532edb79c34742f2c1a474581ac519c0bcb9fa0a9428e69aa581334e52646d5b"}


def fixture(arch, pkg):
    for role, path, name, sha, url in linux_disk.packages(arch, tests=True):
        if name == pkg and role == "t":
            linux_disk.fetch(path, sha, url)
            return path
    raise ValueError("Missing test fixture")


def invalid_path(arch):
    def tar(path, data):
        output = io.BytesIO()
        with tarfile.open(fileobj=output, mode="w:gz") as a:
            prop = tarfile.TarInfo(path)
            prop.size = len(data)
            a.addfile(prop, io.BytesIO(data))
        return output.getvalue()

    def member(name, data):
        return (f"{name:<16}{0:<12}{0:<6}{0:<6}{100644:<8}{len(data):<10}".encode()
                + b"\x60\n" + data + (b"\n" if len(data) & 1 else b""))

    control = "Package: test-path\nArchitecture: " + linux_disk.ARCHES[arch] + "\nVersion: 1\n"
    return (b"!<arch>\n" + member("debian-binary", b"2.0\n")
            + member("control.tar.gz", tar("./control", control.encode()))
            + member("data.tar.gz", tar("./../discard", b"test")))


def preview_files(work):
    from PIL import Image
    (work/"test-01-note.txt").write_text("AIOS preview\n你好，文件卡片\n" + "example\n"*18 + "End",
                                        encoding="utf-8")
    Image.new("RGB", (200, 150), "#ad485e").save(work/"test-02-image.png")
    (work/"test-03-bad.deb").write_bytes(b"not a package")


def prepare(arch, work, chrome=False, online=False, wx=False):
    paths = {"05-browser.deb": fixture(arch, "netsurf-gtk"),
             "06-editor.deb": fixture(arch, "l3afpad"),
             "04-other.deb": fixture("aarch64" if arch == "x86_64" else "x86_64", "l3afpad")}
    if chrome:
        browser = linux_disk.NATIVE / f"google-chrome-stable_current_{linux_disk.ARCHES[arch]}.deb"
        check(browser.is_file() and linux_disk.digest(browser) == CHROME[arch],
              "Supply the approved Chrome build in the private cache and check its SHA-256")
        paths["08-chrome.deb"] = browser
    for name, path in paths.items():
        shutil.copyfile(path, work / ("test-" + name))
    preview_files(work)
    (work/"test-07-traversal.deb").write_bytes(invalid_path(arch))
    disks = Machine(arch, True, work, linux=wx or not online, public_download=online)
    disks.exercise("apps-seed")
    return disks


def boot(disks, scratch, label):
    online = disks.profile != "linux"
    _, initrd, volume = linux_guest.artifacts(disks.arch)
    return guest(disks.arch, "WA" if online else "A", initrd=initrd,
                 linux_image=volume, linux_online=disks.profile == "linux-online",
                 apps_online=online, files="public-apps" if online else "paired",
                 scratch=scratch, resources=(4, 6144), logs=disks.logs / label)

class Session(Board):
    """Drive only user input and assert rendered pixels on the active guest."""
    primary = bytes.fromhex("315eee")

    def downloads(self, pattern="FFFFF", *, installer=True):
        if installer:
            self.serial.wait("APPS installer ready", timeout=60)
        self.keys("f5", wait=.72)
        self.click(51, 16, .6)
        self.rows("DDDD")
        self.click(71, 43, .6)
        self.rows(pattern)

    def key_text(self, text):
        punctuation = {" ": "spc", ".": "dot", "-": "minus", ";": "semicolon", ":": "shift+semicolon",
                       "/": "slash", "'": "apostrophe", "\\": "backslash", "&": "shift+7",
                       "=": "equal", "[": "bracket_left", "]": "bracket_right", "$": "shift+4",
                       "(": "shift+9", ")": "shift+0", ">": "shift+dot", "!": "shift+1"}
        for c in text:
            self.seat.press(punctuation.get(c, c))

    def open(self, index):
        self.keys("home", *(["down"]*(index-1)), "ret", wait=.48)

    def preview(self):
        self.click(15, 43, .055)
        self.click(15, 43, .4)
        until(lambda: self.crop(105, 80, 15, 5).count(self.primary) > 1500, "Text preview")
        ink = self.ink(40, 28, 55, 47)
        check(ink.count(1) > 750, "Empty document")
        self.keys("pgdn")
        check(ink != self.ink(40, 28, 55, 47), "Preview did not paginate")
        self.click(46, 83)
        check(ink == self.ink(40, 28, 55, 47), "First page did not return")
        self.snap("text-preview")
        self.keys("esc")
        self.rows("FFFFF")
        self.click(15, 49)
        self.click(5, 77)
        until(lambda: self.crop(64, 39, 32, 24).count(bytes.fromhex("ad485e")) > 36000,
              "Missing PNG image")
        self.snap("image-preview")
        self.click(112, 83)
        self.rows("FFFFF")
        print("PASS text double click, next/previous page and PNG Open button", flush=True)

    def sheet(self, kind, timeout=60):
        # The 90x60 dialog is centered with its origin on the nearest cell.
        x, y = (3*(((n-size)//2+1)//3) for n, size in zip(self.area, (90, 60)))

        def verify():
            rgb = frame(self.m)
            # The error button starts 4 VU farther right than the confirm
            # button. The error sheet shows text instead of progress.
            wide = self.crop(x+65, y+52, 4, 3, rgb).count(self.primary) > 550
            done = self.crop(x+4, y+36, 80, 6, rgb).count(bytes.fromhex("118073")) > 40
            if kind == "error":
                return (not wide and self.crop(x+70, y+52, 13, 3, rgb).count(self.primary) > 1200
                        and sum(v < 150 for v in self.crop(x+4, y+29, 35, 3, rgb)[1::3]) > 130)
            return wide and done == (kind == "installed")
        try:
            until(verify, "Unexpected installer state, expected " + kind, timeout)
        except RuntimeError:
            self.snap("failed-" + kind)
            raise

    def invalid(self):
        failures = set()
        for n, reason in ((3,"invalid"), (4,"arch"), (7,"path")):
            self.open(n)
            if n == 7:
                self.sheet("confirm")
                self.click(110, 73)
            self.sheet("error")
            self.snap("reject-" + reason)
            failures.add(self.ink(40, 42, 78, 5))
            self.keys("esc")
            self.rows("FFFFF")
        check(len(failures) >= 2, "Missing architecture diagnostic")
        self.open(5)
        self.sheet("confirm")
        self.keys("ret")
        self.sheet("confirm")
        self.click(92, 73)
        self.rows("FFFFF")
        check(b"LINUX process app=app" not in self.log(), "Cancel launched an application")
        print("PASS malformed, foreign architecture and escaping path rejected, cancel preserved", flush=True)

    def install(self, index, label):
        start = time.monotonic()
        self.open(index)
        self.sheet("confirm", 180)
        self.snap(label+"-confirm")
        self.click(110, 73)
        self.sheet("installed", 330)
        self.snap(label+"-installed")
        print("PASS", label, "installation, elapsed", round(time.monotonic()-start, 1), "s", flush=True)

    def launch(self, app, *, again=False, wait=70):
        start = self.serial.path.stat().st_size
        if again:
            # F7 highlights All Apps. Its last app precedes six system entries.
            self.keys("f7", "ret", "end", *(["up"]*6), "ret", wait=.65)
        else:
            self.click(110, 73, .65)
        return self.presented(app, start, timeout=wait)[1]

    def restore_browser(self, box):
        # Reopening an installed package must find and restore its existing
        # window. Launching another process would lose the user's session.
        x, y, w, h = box
        self.click(tab_x(x, w, "hide"), y+1.5, .78)
        self.rows("FFFFF")
        self.click(15, 43)
        self.open(5)
        self.sheet("installed")
        self.click(110, 73, .68)
        self.browser(False)
        check(self.log().count(b"LINUX process app=app0 ") == 1, "Existing app launched twice")
        print("PASS package reopened the minimized browser without starting a process", flush=True)

    def browser(self, online):
        def welcome():
            return self.crop(60, 22, 44, 8).count(bytes.fromhex("94adff")) > 10000
        until(welcome, "Missing NetSurf welcome page", 45)
        self.snap("netsurf")
        if online:
            self.keys("ctrl+l", "ctrl+a")
            self.key_text("https://www.debian.org/")
            self.keys("ret")
            until(lambda: not welcome(), "The active site did not change", 45)
            # Debian's public site includes the characteristic Debian red.
            until(lambda: frame(self.m).count(bytes.fromhex("c70036")) > 26,
                  "No Debian page rendered", 60)
            self.snap("netsurf-https")
        print("PASS NetSurf", "public HTTPS" if online else "offline render", flush=True)

    def chrome_terms_visible(self):
        until(lambda: self.crop(105, 81, 11, 7).count(bytes.fromhex("4285f4"))>400,
              "No Chrome first-run prompt", 90)

    def chrome_first_run(self):
        self.chrome_terms_visible()
        self.snap("google-chrome-first-run")
        self.quiet()
        print("PASS official Chrome, first-run terms screen, no decisions", flush=True)

    def keyboard(self):
        """Use only the disposable guest clipboard. No host integration."""
        def ink():
            # Compare only the launcher text, independent of the blinking caret.
            self.m.move(10, 10)
            time.sleep(.28)
            return self.ink(5, 7.8, 11, 2.4)

        def marker():
            rgb = frame(self.m)
            color = bytes.fromhex("c746a5")
            left, right, top, bottom = 2000, 0, 2000, 0
            for y in range(100, self.m.height-8):
                line = rgb[y*self.m.width*3:(y+1)*self.m.width*3]
                x = line.find(color)
                if x >= 0:
                    left, right = min(left, x//3), max(right, line.rfind(color)//3)
                    top, bottom = min(top,y), max(bottom,y)
            if right-left >= 80:
                return left, right, (top+bottom)//2
            return None

        self.click(12,9)
        self.keys("ctrl+a")
        self.key_text("guestclip")
        expected=ink()
        self.keys("ctrl+a")
        self.key_text("sessionfile")
        self.keys("ctrl+a","ctrl+c","esc")
        start=self.serial.offset()
        self.keys("ctrl+alt+t")
        self.serial.wait("LINUX presented app=terminal", start, 60)
        time.sleep(1.4)
        self.key_text("sleep 75")
        self.keys("ret", wait=.55)
        self.keys("ctrl+c")
        self.key_text("test -s ")
        self.keys("ctrl+shift+v")
        self.key_text(r" && printf '\033[48;2;199;70;165mguestclip\033[0m\n'")
        self.keys("ret")
        try:
            x1,x2,y=until(marker,"Ctrl+C or paste to VTE did not reach the PTY",16)
            width=x2-x1
            self.keys("ctrl+equal","ctrl+equal",wait=.65)
            until(lambda: (b:=marker()) and b[1]-b[0]>width+5, "Terminal zoom failed", 5)
            self.keys("ctrl+0",wait=.65)
            x1,x2,y=until(lambda: (b:=marker()) and b[1]-b[0]==width and b,"Terminal zoom reset failed")
            self.m.move(x1+1,y)
            self.m.button(True)
            for x in range(x1+4,x2,5):
                self.m.move(x,y)
            self.m.move(x2-1,y)
            self.m.button(False)
            time.sleep(.35)
            self.keys("ctrl+shift+c",wait=.75)
            self.snap("terminal-selection")
            self.click(12,9)
            self.keys("ctrl+a","ctrl+v",wait=.56)
            actual=ink()
            check(expected.count(1)>90 and sum(a!=b for a,b in zip(expected,actual))<48,
                  "VTE selection did not copy back to the guest launcher")
            self.keys("ctrl+a","backspace","esc","ctrl+alt+t",wait=.6)
            self.key_text("exit")
            self.keys("ret")
            self.serial.wait("LINUX exit app=terminal code=0",start,35)
        finally:
            self.snap("terminal-keyboard")
        check(b"guestclip" not in self.log() and b"sessionfile" not in self.log(),"Input escaped")
        print("PASS Ctrl+C, VTE paste, zoom, reset, VTE copy and terminal reactivation",flush=True)

    def terminal(self, online, again=False):
        start = self.serial.path.stat().st_size
        self.keys("ctrl+alt+t")
        self.serial.wait("LINUX presented app=terminal", start, 65)
        until(lambda: frame(self.m).count(bytes.fromhex("101928")) > 95000,
              "No terminal on the desktop", 15)
        time.sleep(1.1)
        # The shell condition writes a unique true-color swatch via VTE. No
        # app state or PTY backchannel is available to the desktop or fixture.
        probe = "test -t 0 && test $(id -u) = 1012 && "
        probe += ("test -f sessionfile" if again else "echo saved > sessionfile")
        if online and not again:
            probe += " && curl -fs --max-time 26 https://www.debian.org/ -o /dev/null"
        probe += r" && printf '\033[48;2;55;181;104m               \033[0m\n'"
        self.key_text(probe)
        self.keys("ret")
        try:
            until(lambda: frame(self.m).count(bytes.fromhex("37b568")) > 1000,
                  "Terminal UID, PTY, storage or HTTPS probe failed", 38)
        finally:
            self.snap("terminal-reboot" if again else "terminal")
        self.key_text("exit")
        self.keys("ret")
        self.serial.wait("LINUX exit app=terminal code=0", start, 35)
        self.quiet()
        check(not any(word in self.log() for word in (b"sessionfile", b"01-note", b"05-browser",
              b"test -t", b"08-chrome", b"www.debian.org")), "Private terminal or file data in logs")
        print("PASS terminal interactive PTY, uid, exit",
              "reopened file" if again else "HTTPS" if online else "local file", flush=True)


def previews(arch):
    """Previews are part of the Files UI, even without Orbit or the Linux runtime."""
    from PIL import Image
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as name:
        work = Path(name)
        preview_files(work)
        Image.new("RGB", (192, 152), "#555555").save(work/"test-04-photo.jpg")
        (work/"test-05-data.bin").write_bytes(b"\x00\xff\x00data")
        disks = Machine(arch, False, work)
        disks.exercise("apps-previews")
        with guest(arch, None, scratch=scratch, files="paired",
                   resources=(4, 4096), logs=disks.logs/"apps-previews-ui") as (_, m, s):
            desk = Session(m, s, s.path.parent)
            desk.downloads(installer=False)
            desk.preview()
            desk.open(4)
            until(lambda: desk.crop(64, 39, 32, 24).count(bytes.fromhex("555555")) > 26000,
                  "Missing JPEG image")
            desk.snap("jpeg-preview")
            desk.keys("esc")
            desk.rows("FFFFF")
            for n, reason in ((3, "no-installer"), (5, "unsupported")):
                desk.open(n)
                desk.sheet("error")
                desk.snap(reason)
                desk.keys("esc")
                desk.rows("FFFFF")
            check(b"LINUX process app=" not in desk.log(), "Preview launched an application")
    print("PASS", arch, "base text, PNG, JPEG, unsupported binary and unavailable installer", flush=True)


def check_homes(disks, scratch):
    """A separate instrumented WA guest, after checking the production image.

    Run two real installed applications at once. The temporary compositor
    checks its UID-specific marker and kernel routes before every first map.
    """
    from dock_test import probe_image
    check(disks.profile == "WA", "Use a keyless, temporary desktop for the home checks")
    _, initrd, volume = linux_guest.artifacts(disks.arch)
    probe = probe_image(disks.arch, initrd, Path(scratch.name), "profile")
    for phase in ("written", "restored"):
        with guest(disks.arch, "WA", initrd=probe, linux_image=volume, apps_online=True,
                   files="public-apps", scratch=scratch, resources=(4, 6144),
                   logs=disks.logs / ("apps-private-"+phase)) as (_, m, serial):
            desk = Session(m, serial, serial.path.parent)
            serial.wait("APPS installer ready", timeout=50)
            serial.wait("TEST independent network and home app=terminal "+phase, timeout=50)
            desk.rows("FFFFF", timeout=40)
            check(b"LINUX process app=" not in desk.log(), "A saved application started by itself")
            desk.click(15, 43)
            desk.open(5)
            desk.sheet("installed")
            x, y, w, _ = desk.launch("app0")
            serial.wait("TEST independent network and home app=app0 "+phase, timeout=40)
            desk.browser(False)
            if phase == "written":
                desk.click(tab_x(x, w, "hide"), y+1.5, .7)
                desk.rows("FFFFF")
                desk.click(15, 43)
                desk.install(6, "l3afpad")
            desk.launch("app1", again=phase == "restored")
            serial.wait("TEST independent network and home app=app1 "+phase, timeout=40)
            desk.terminal(True, again=True)
            check(b"LINUX exit app=app" not in desk.log() and b"TEST Linux profile failure" not in desk.log(),
                  "An installed application lost its private session")
    print("PASS", disks.arch, "concurrent installed apps and terminal, separate homes and routes", flush=True)


def test(arch, online=False, chrome=False):
    for wx in ((False, True) if online else (False,)):
        scratch = tempfile.TemporaryDirectory(dir="build")
        with scratch as name:
            disks = prepare(arch, Path(name), chrome=chrome, online=online, wx=wx)
            if online and not chrome:
                disks.logs = disks.logs/"open-source"
                disks.logs.mkdir(exist_ok=True)
            print("APPS", arch, disks.profile, flush=True)
            with boot(disks, scratch, "apps-open") as (_, m, serial):
                desk = Session(m, serial, serial.path.parent)
                desk.downloads()
                desk.preview()
                desk.invalid()
                desk.install(5, "netsurf")
                desk.click(92, 73)
                desk.rows("FFFFF")
                desk.open(5)
                desk.sheet("installed")
                print("PASS duplicate kept the installed version", flush=True)
                box = desk.launch("app0")
                desk.browser(online)
                if not online:
                    desk.restore_browser(box)
                desk.terminal(online)

            with boot(disks, scratch, "apps-reopen") as (_, m, serial):
                desk = Session(m, serial, serial.path.parent)
                serial.wait("APPS installer ready", timeout=50)
                serial.wait("LINUX ready app=terminal", timeout=50)
                time.sleep(1)
                check(b"LINUX process app=" not in desk.log(), "Reboot replayed an execution")
                desk.launch("app0", again=True)
                desk.browser(False)
                desk.terminal(online, again=True)
                if not online:
                    desk.keyboard()
                print("PASS F7 after reboot, no auto-execution", flush=True)
            if chrome or not online:
                with boot(disks, scratch, "apps-chrome" if chrome else "apps-editor") as (_, m, serial):
                    desk = Session(m, serial, serial.path.parent)
                    # Reuse restored Downloads. Only a key press and a local
                    # install action, never accept terms for the operator.
                    serial.wait("APPS installer ready", timeout=50)
                    time.sleep(1)
                    desk.rows("FFFFF")
                    desk.click(15, 43)
                    desk.install(8 if chrome else 6, "chrome" if chrome else "editor")
                    desk.launch("app1", wait=210)
                    if chrome:
                        desk.chrome_first_run()
                    else:
                        desk.snap("l3afpad")
                        check(b"LINUX process app=app0 " not in desk.log(), "Wrong slot launched")
                        print("PASS independent second app L3afpad", flush=True)
            if online and not wx and not chrome:
                check_homes(disks, scratch)
            print("PASS", arch, disks.profile, "file preview, .deb, Wayland, terminal and reboot", flush=True)


def launcher(arch, *, chrome=False):
    """Pair mock tool calls with an actual installed app and physical input."""
    import web_cards_test as wc

    browser = "chrome" if chrome else "netsurf"
    title = "Google Chrome" if chrome else "NetSurf"

    def exercise(ask, run, m, serial):
        desk = Session(m, serial, serial.path.parent)
        desk.downloads()
        desk.install(8 if chrome else 5, browser)
        desk.click(92, 73)
        desk.rows("FFFFF")
        check(b"LINUX process app=" not in desk.log(), "Installer launched an application")

        def listed(board, app="app0"):
            catalog = {a["id"]: a["name"] for a in board["linux_apps"]}
            wc.require(catalog.get("app0") == title and "app1" not in catalog, "Wrong installation scope")
            wc.require("app0" in board["dock"]["keys"] and "app1" not in board["dock"]["keys"],
                       "Dock and launcher used different catalogs")
            wc.require(not any(value in str(board) for value in ("05-browser.deb", "08-chrome.deb", "/app/")),
                       "File identity leaked")
            return [w for w in board["windows"] if w.get("app") == app]

        def design(cards, board, names, replies):
            wc.require(not listed(board), "Composition started the browser")
            if not replies:
                wc.require("dock_card" in names and "linux_app" in names, "Missing live catalog")
                return "dock_card", dict(action="show", accent="violet",
                                         slots=[dict(key="app0", x=0, y=0, w=80, h=36, tone="blue")])
            wc.require(replies[-1].get("verified") and board["dock"]["visible"], "Unverified launcher")

        def control(action, expected, app="app0"):
            def plan(cards, board, names, replies):
                rows = listed(board, app)
                if not replies:
                    wc.require("linux_app" in names, "Missing Linux capability")
                    args = dict(action=action, app=app)
                    if rows:
                        args.update(window=rows[0]["window"])
                    if app == "app0" and expected == "opened":
                        state = next(a["state"] for a in board["linux_apps"] if a["id"] == app)
                        wc.require(state == ("exited" if chrome else "idle"), "Incorrect last client exit state")
                    if expected == "activated":
                        wc.require(rows[0]["state"] == "minimized", "Minimized state missing")
                    return "linux_app", args
                wc.require(len(replies) == 1 and replies[0].get("verified") and replies[0]["state"] == expected,
                           "Unverified installed app action " + str(replies))
                wc.require((not rows) if action == "close" else len(rows) == 1 and rows[0]["state"] == "visible",
                           "Actual window does not match its receipt")
            return plan

        def verify_browser():
            if chrome:
                # The only input into this window is the host minimize button.
                # Never respond to the operator's first-run terms or log in.
                desk.chrome_terms_visible()
                wc.capture(m, arch+"-chrome-tab")
            else:
                desk.browser(False)

        ask("put " + browser+" on my dock", design, "orb")
        wc.capture(m, arch+"-dock-installed")
        check(b"LINUX process app=" not in desk.log(), "Redesign ran the package")
        # The first page contains one browser. The built-in second page
        # must still expose all the other programs and system actions.
        desk.click(87, 82.4)
        until(lambda: desk.crop(45, 62, 10, 10).count(bytes.fromhex("268bef")) > 550,
              "Other applications inaccessible")
        desk.click(73, 82.4)
        start = serial.offset()
        desk.click(80, 55)
        _, (x, y, w, h) = desk.presented("app0", start, timeout=75)
        verify_browser()
        desk.click(tab_x(x, w, "hide"), y+1.5, .8)
        ask("restore " + browser, control("open", "activated"), "orb")
        verify_browser()
        check(desk.log().count(b"LINUX process app=app0 ") == 1, "Restore duplicated a process")
        ask("close " + browser, control("close", "window_closed"), "orb")
        # Closing Chrome's onboarding without accepting its terms exits
        # with 28. A real unmap and a clean bridge are still required.
        exit_line = "LINUX exit app=app0 code=" + ("28" if chrome else "0")
        serial.wait(exit_line, start, 40)
        serial.wait("LINUX unmapped app=app0 ", start, 10)
        start = serial.offset()
        ask("open " + browser, control("open", "opened"), "orb")
        verify_browser()
        ask("close " + browser, control("close", "window_closed"), "orb")
        serial.wait(exit_line, start, 40)
        serial.wait("LINUX unmapped app=app0 ", start, 10)
        check(b"LINUX disconnected app=app0" not in desk.log(), "Browser bridge dropped")
        check(desk.log().count(b"LINUX process app=app0 ") == 2 and
              desk.log().count(b"LINUX close app=app0 ") == 2, "Unexpected launch/close count")
        print("PASS", arch, "installed", title, "real Dock pagination, user click, MCP restore/open/close", flush=True)

        # A toolkit may signal its font chooser as a modal or as a second
        # toplevel. Neither gives the model an implicit choice of target.
        ask("open gtk", control("open", "opened", "gtk"), "orb")
        serial.wait("LINUX presented app=gtk", timeout=60)
        time.sleep(1.3)
        wc.capture(m, arch+"-gtk-host")
        start = serial.offset()
        m.click(455, 384)
        view, _ = desk.presented("gtk", start, timeout=18)
        time.sleep(.9)

        def ambiguous(cards, board, names, replies):
            rows = listed(board, "gtk")
            blocked = len(rows) == 1 and rows[0]["dialog"]
            wc.require(blocked or len(rows) == 2, "Missing native chooser or owning dialog")
            if not replies:
                return "linux_app", dict(action="close", app="gtk")
            wc.require(len(replies) == 1 and not replies[0].get("requested") and
                       replies[0].get("error") == ("user_dialog" if blocked else "ambiguous_window"),
                       "Ambiguous native action reached a client")
        ask("close gtk", ambiguous)
        check(b"LINUX close app=gtk " not in desk.log(), "Unexpected client close request")
        desk.keys("esc")
        serial.wait(f"LINUX unmapped app=gtk view={view} ", start, 15)
        ask("close the remaining gtk window", control("close", "window_closed", "gtk"))
        print("PASS", arch, "unresolved chooser blocked app close, user dismissed it, remaining target closed",
              flush=True)

    wc.check(arch, "WA", scenario=exercise, terminal=True, installed_browser=browser, expand=False)


def download(arch, *, wx=False, chrome=False):
    from download_test import Browser
    if chrome:
        suffix = linux_disk.ARCHES[arch]
        ref = linux_disk.NATIVE / f"google-chrome-stable_current_{suffix}.deb"
        check(ref.is_file() and linux_disk.digest(ref) == CHROME[arch],
              "A locally supplied copy of the approved Chrome version is required")
        url = ("https://dl.google.com/linux/chrome/deb/pool/main/g/google-chrome-stable/"
               f"google-chrome-stable_159.0.8154.112-1_{suffix}.deb")
    else:
        ref = fixture(arch, "netsurf-gtk")
        url = next(u for role, p, name, _, u in linux_disk.packages(arch, tests=True)
                   if role == "t" and name == "netsurf-gtk" and p == ref)
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as name:
        work = Path(name)
        disks = Machine(arch, True, work, linux=wx, public_download=True)
        disks.logs = disks.logs / ("via-orbit-chrome" if chrome else "via-orbit")
        disks.logs.mkdir(exist_ok=True, parents=True)
        with boot(disks, scratch, "download") as (_, m, s):
            desk = Browser(m, s, s.path.parent)
            s.wait("Orbit WPE started mode=WA", timeout=120)
            s.command("files status", "Files state=ready")
            s.command("ai status", "cloud=off key=missing")
            start = s.offset()
            desk.address(url)
            s.wait("Orbit submit id=1 op=navigate", start)
            try:
                desk.event("1 result=saved", start, timeout=520 if chrome else 140)
            finally:
                desk.keys("ctrl+j")
                desk.snap("download")
            check(url.encode() not in desk.log() and b"LINUX process app=" not in desk.log(),
                  "Unexpected URL disclosure or automatic execution")
        shutil.copyfile(ref, work/"expected.deb")
        disks.exercise("apps-web")
        with boot(disks, scratch, "install") as (_, m, s):
            desk = Session(m, s, s.path.parent)
            desk.downloads("F")
            desk.install(1, "downloaded")
            desk.launch("app0", wait=210)
            if chrome:
                desk.chrome_first_run()
            else:
                desk.browser(True)
        print("PASS", arch, disks.profile, "Orbit HTTPS to Files,", ref.stat().st_size,
              "bytes checked offline, install and run", flush=True)
