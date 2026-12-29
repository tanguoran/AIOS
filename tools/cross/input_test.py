"""Physical QMP input -> real guest pixels. No provider requests or user disks.

'guest' creates a fresh volume. The empty notebook and a mixed-language
submission use only a local model fixture. Text comes from the virtual keyboard.
"""
import os
from pathlib import Path
import tempfile
import time

from dock_test import Lab, gtk_bounds, key as sendkeys, region, until
from input_latency import key
from orbit_test_vm import frame, guest
from cloud_fixture import require
import vm


class Seat:
    def __init__(self, monitor):
        self.m = monitor
        self.m.move(16, 16)

    def burst(self, *chords):
        events = []
        for chord in chords:
            codes = chord.split("+")
            events.extend(key(c, True) for c in codes)
            events.extend(key(c, False) for c in reversed(codes))
        self.m.execute("input-send-event", events=events)

    def held(self, modifier, *codes):
        """One real modifier press spanning multiple physical keys."""
        events = [key(modifier, True)]
        for code in codes:
            events.extend((key(code, True), key(code, False)))
        events.append(key(modifier, False))
        self.m.execute("input-send-event", events=events)

    def press(self, *keys):
        for chord in keys:
            self.burst(chord)
            time.sleep(.07)

    def type(self, text):
        for c in text:
            self.press("spc" if c == " " else c)

    def pixels(self, box):
        return region(frame(self.m), self.m.width, *box)

    def settled(self, box):
        time.sleep(.38)
        data = self.pixels(box)
        for _ in range(25):
            time.sleep(.14)
            current = self.pixels(box)
            if current == data:
                return current
            data = current
        raise RuntimeError("Input pixels are not stable")

    def prompt(self):
        # Never save a screenshot. Compare the ink mask in the central
        # editor, independent of the translucent background, orb and pointer.
        rgb = self.pixels((543, 742, 157, 36))
        return bytes(1 if v < 125 else 0 for v in rgb[1::3])

    def open(self):
        self.m.click(640, 760)
        self.m.move(16, 16)
        time.sleep(.32)

    def mixed(self):
        self.type("abc")
        self.press("ctrl+spc")
        self.type("nihao ")
        self.press("ctrl+spc")
        self.type("nihongo ")
        self.press("ret", "ctrl+spc")

    def expected(self, tail=""):
        self.open()
        blank = self.prompt()
        self.mixed()
        self.type(tail)
        time.sleep(.52)
        result = self.prompt()
        require(sum(result) > 110 and result != blank, "Mixed input did not paint")
        self.press("esc")
        time.sleep(.28)
        return result

    def from_client(self, expected, label, append=""):
        self.press("ctrl+a")
        # Change focus immediately. Copy is asynchronous and the client
        # must be allowed to return just that one selection after blur.
        self.burst("ctrl+c")
        self.open()
        self.press("ctrl+v")
        # The translucent editor over a dark window can change a handful of
        # antialiased edge samples. Compare all glyphs at their exact positions.
        def matches():
            actual = self.prompt()
            return len(actual) == len(expected) and sum(a != b for a,b in zip(actual, expected)) <= 6
        until(matches, label+" sent the wrong selection")
        if append:
            self.type(append)
            self.press("ctrl+a", "ctrl+c")
        self.press("esc")
        time.sleep(.4)


def base(arch, tmp):
    with guest(arch, None, logs=tmp/"base", host_cursor=True, accelerate=True) as (_, m, serial):
        seat = Seat(m)
        press = seat.press
        indicator = (232, 5, 48, 38)
        english = seat.settled(indicator)
        press("slash")
        time.sleep(.33)
        blank = seat.prompt()
        press("ctrl+v")
        time.sleep(.2)
        require(blank == seat.prompt(), "Fresh guest clipboard is not empty")
        press("caps_lock", "a", "caps_lock", "kp_1", "kp_2")
        time.sleep(.4)
        number = seat.prompt()
        require(number != blank, "No keypad input")
        press("ctrl+a", "shift+a", "1", "2")
        until(lambda: seat.prompt() == number, "Lock keys and keypad differ from A12")
        press("ctrl+a", "backspace")
        press("ctrl+spc")
        chinese = seat.settled(indicator)
        require(chinese != english, "Language did not change")
        seat.type("shi")
        candidates = (513, 675, 720, 43)
        first = seat.settled(candidates)
        press("pgdn")
        second = seat.settled(candidates)
        require(first != second, "Missing candidate page")
        press("pgup")
        until(lambda: seat.pixels(candidates) == first, "Candidate page did not return")
        press("esc")
        time.sleep(.28)
        require(seat.prompt() == blank, "Escape submitted or dismissed the editor")
        seat.type("nihao ")
        time.sleep(.35)
        word = seat.prompt()
        require(word != blank and sum(word)>50, "Chinese glyphs missing")
        press("ctrl+a", "ctrl+x")
        until(lambda: seat.prompt() == blank, "Ctrl+X failed")
        press("ctrl+v")
        until(lambda: seat.prompt() == word, "Cut and paste failed")
        press("ctrl+z")
        until(lambda: seat.prompt() == blank, "Undo failed")
        press("ctrl+shift+z")
        until(lambda: seat.prompt() == word, "Redo failed")
        press("home", "shift+right", "delete")
        time.sleep(.36)
        partial = seat.prompt()
        require(partial not in (word, blank), "Shift-selection deleted the wrong range")
        press("ctrl+a", "backspace")
        seat.type("nihao")
        time.sleep(.36)
        m.click(560, 696)  # first candidate above the empty prompt
        m.move(16, 16)
        until(lambda: seat.prompt() == word, "Candidate click changed target")
        press("ctrl+spc")
        japanese = seat.settled(indicator)
        require(japanese not in (english, chinese), "Japanese missing")
        seat.type("nihongo ")
        press("ret")
        time.sleep(.38)
        mixed = seat.prompt()
        require(mixed not in (word, blank), "Japanese conversion failed or submitted the prompt")
        m.click(256, 24)
        m.move(16, 16)
        until(lambda: seat.pixels(indicator) == english, "Top bar did not cycle back to English")
        press("ctrl+a", "ctrl+insert", "shift+delete")
        until(lambda: seat.prompt() == blank, "Shift+Delete did not cut the selection")
        press("shift+insert")
        until(lambda: seat.prompt() == mixed, "Shift+Insert did not restore the selection")
        press("ctrl+a", "ctrl+c", "shift+ret")
        seat.type("line")
        time.sleep(.35)
        require(seat.prompt() not in (blank, mixed), "Multiline editing failed")
        press("esc", "f5", "ctrl+v")
        search = (412, 112, 342, 32)
        result = seat.settled(search)
        press("ctrl+a", "backspace")
        require(seat.settled(search) != result, "No pasted query")
        press("ctrl+spc")
        seat.type("nihao ")
        press("ctrl+spc")
        seat.type("nihongo ")
        press("ret", "ctrl+spc")
        until(lambda: seat.pixels(search) == result, "Search pasted text differs from typed text")
        press("esc")
        serial.command("ai status", "cloud=off key=missing")
        print("PASS", arch, "Canvas, EN/中文/日本語, preedit, paging, pointer, selection, history, search", flush=True)


def browser(arch, tmp, mode):
    from orbit_test import orbit
    with guest(arch, mode, logs=tmp/mode, accelerate=True, resources=(4, 4096),
               host_cursor=True) as (_, m, serial):
        seat = Seat(m)
        serial.command("ai orbit status", "window=collapsed")
        expected = seat.expected()
        # A single click must take the focus from an unfinished preedit.
        # Neither the canceled composition nor its key-up may cross to Orbit.
        seat.open()
        seat.press("ctrl+spc")
        seat.type("zhong")
        time.sleep(.3)
        m.click(138, 72)
        time.sleep(.25)
        seat.press("ctrl+spc", "ctrl+spc")
        seat.mixed()
        seat.from_client(expected, mode+" address strip")
        m.click(138, 72)
        seat.press("ctrl+a")
        orbit.type_address(m, "127.0.0.1:8777/")
        require(b"Orbit submit" not in serial.path.read_bytes(), "Selection triggered navigation")
        seat.press("ret")
        until(lambda: orbit.page_visible(frame(m)), "No offline document", timeout=65)
        m.click(152, 598)
        time.sleep(.42)
        seat.press("caps_lock", "shift+a", "caps_lock")
        seat.type("bc")
        seat.press("ctrl+spc")
        seat.type("nihao ")
        seat.press("ctrl+spc")
        seat.type("nihongo ")
        seat.press("ret", "ctrl+spc")
        time.sleep(.4)
        # Overwrite the clipboard via the full browser's address control,
        # exercising the extra client relay in standalone mode C.
        seat.press("ctrl+l", "ctrl+c")
        time.sleep(.32)
        m.click(152, 598)
        time.sleep(.33)
        seat.from_client(expected, mode+" web content")
        # Put a different value on the clipboard, then send both chords
        # together, before the asynchronous selection reply can return.
        seat.open()
        seat.type("older")
        seat.press("ctrl+a", "ctrl+c", "esc")
        time.sleep(.35)
        m.click(152, 598)
        time.sleep(.35)
        seat.press("ctrl+a")
        seat.burst("ctrl+x", "ctrl+v")
        time.sleep(.65)
        seat.from_client(expected, mode+" WebKit paste")
        require(serial.path.read_bytes().count(b"Orbit submit")==1, "Repeated browser action")
        print("PASS", arch, mode, "Orbit strip, trusted controls and WebKit input", flush=True)


def card(arch):
    import system_objects_test as so
    import web_cards_test as wc
    openssl = vm.PROJECT / ".cache/win/debug/mingw64/bin"
    if (openssl/"openssl.exe").is_file():
        os.environ["PATH"] = str(openssl) + os.pathsep + os.environ["PATH"]

    def scenario(ask, run, m, serial):
        def create(cards, board, names, replies):
            if not replies:
                return so.write(dict(so.make("Notebook", so.NOTE, so.CSS, 30), data=[
                    dict(kind="memo", id="m", value=""), dict(kind="check", id="a", value="Review"),
                    dict(kind="check", id="Extra", value="Follow up")]))
            require(replies[-1].get("verified"), "WebView did not commit")
        ask("create a blank memo", create)
        def at(rev):
            return so.wait(run, m, lambda d:len(d["cards"])==1 and d["cards"][0][11]==rev,
                           "Unexpected number of Core edits")["cards"][0]
        box = at(1)[3]
        x, y = box[0]*8+68, box[1]*8+72
        seat = Seat(m)
        expected = seat.expected()
        extended = seat.expected("k")
        m.click(x, y)
        time.sleep(.35)
        seat.press("ctrl+spc")
        seat.type("nihao")
        require(wc.state(run)["cards"][0][11]==1, "Preedit wrote business data")
        seat.press("esc", "ctrl+spc", "ctrl+spc")
        seat.mixed()
        at(6)
        seat.from_client(expected, "WebView")
        m.click(x, y)
        seat.press("ctrl+a", "ctrl+x")
        at(7)
        seat.press("ctrl+v")
        at(8)
        seat.from_client(expected, "Restored WebView")
        # Use a stale sentinel, then go directly from a bound memo to
        # Orbit's local editor and back. No model turn or browser action.
        seat.open()
        seat.type("older")
        seat.press("ctrl+a", "ctrl+c", "esc")
        time.sleep(.35)
        m.click(x, y)
        time.sleep(.35)
        seat.press("ctrl+a")
        seat.burst("ctrl+c")
        m.click(138, 72)
        time.sleep(.25)
        seat.press("ctrl+a", "ctrl+v")
        time.sleep(.6)
        seat.press("end", "k", "ctrl+a")
        seat.burst("ctrl+c")
        m.click(x, y)
        time.sleep(.35)
        seat.press("ctrl+a", "ctrl+v")
        at(9)
        seat.from_client(extended, "WebView to Orbit and back")
        require(b"Orbit submit" not in serial.path.read_bytes(), "Clipboard triggered navigation")
        print("PASS", arch, "WebView -> Orbit -> WebView, one Core write, no navigation", flush=True)
        # Check the full prompt going to a *local* TLS fixture. Its handler
        # already checks equality with the expected request on every call.
        seat.open()
        seat.press("shift+v")
        seat.type("erified")
        seat.press("dot")
        time.sleep(.42)
        reply = seat.prompt()
        seat.press("esc")
        time.sleep(.3)
        requests = []
        def answer(cards, board, names, replies):
            requests.append(True)
        def compose():
            m.move(16, 16)
            time.sleep(.32)
            seat.mixed()
            until(lambda: seat.prompt()==expected, "Composed prompt changed during conversion")
            require(not requests, "IME Enter submitted prematurely")
        ask("abc你好日本語", answer, gesture="orb", type_text=compose)
        require(len(requests)==1, "Wrong number of submitted prompts")
        time.sleep(.4)
        m.click(752, 760)
        time.sleep(.4)
        seat.press("ctrl+c", "esc")
        seat.open()
        seat.press("ctrl+v")
        until(lambda: seat.prompt()==reply, "Reading mode did not copy the whole reply")
        seat.press("esc")
        print("PASS", arch, "one explicit mixed prompt and copy from expanded answer", flush=True)
        require("你好日本語".encode() not in serial.path.read_bytes(), "Raw input in logs")
        print("PASS", arch, "WebView and Core edits, no preedit write", flush=True)

        # Compare the entire pasted line with physical input in the native
        # editor. No submission: @ and punctuation are not navigation requests.
        digits = ("1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "minus", "equal")
        symbols = ("bracket_left", "bracket_right", "backslash", "semicolon", "apostrophe",
                   "grave_accent", "comma", "dot", "slash")
        def type_symbols():
            seat.held("shift", *digits)
            seat.held("shift_r", *symbols)
            seat.press("a", "ctrl+spc")
            # A shifted digit must not choose candidate 2. Mix physical
            # punctuation and full-width commits in one evdev burst.
            seat.burst("n", "i", "h", "a", "o", "shift+2")
            seat.burst(*("shift+"+c for c in symbols))
            seat.press("ctrl+spc")
            seat.held("shift_r", *symbols)
            seat.press("ctrl+spc")
        def ink():
            # The orb and send button animate. Only sample the text band.
            data = seat.pixels((316, 742, 517, 36))
            return bytes(g < 125 for g in data[1::3])
        seat.open()
        type_symbols()
        time.sleep(.45)
        reference = ink()
        require(sum(reference)>550, "Shift reference did not paint")
        seat.press("esc")
        time.sleep(.35)
        m.click(x, y)
        time.sleep(.32)
        seat.press("ctrl+a")
        type_symbols()
        # 21 shifted keys, lowercase a, a single 你好@ commit and two
        # nine-symbol rows. Neither modifiers nor preedit may write.
        at(9 + len(digits) + len(symbols)*3 + 2)
        seat.burst("ctrl+a", "ctrl+c")
        seat.open()
        seat.press("ctrl+v")
        until(lambda: ink()==reference, "Memo Shift keys or punctuation out of order")
        seat.press("esc")
        time.sleep(.32)
        require(b'!@#$%^&*()_+' not in serial.path.read_bytes(), "Raw symbols in logs")
        require(b"Orbit submit" not in serial.path.read_bytes(), "Symbols triggered navigation")
        print("PASS", arch, "Memo left/right Shift, all 21 symbols, mixed punctuation in order", flush=True)
    wc.check(arch, "WA", scenario=scenario, expand=False)


def wayland(arch, tmp):
    import linux_guest
    _, init, disk = linux_guest.artifacts(arch)
    with guest(arch, "A", initrd=init, linux_image=disk, logs=tmp/"linux",
               accelerate=True, resources=(4, 4096), host_cursor=True) as (_, m, serial):
        lab = Lab(m, serial)
        seat = Seat(m)
        expected = seat.expected()
        extended = seat.expected("ky")
        sendkeys(m, "f7", "ret", "down", "down", "ret")
        lab.presented("gtk")
        # The title controls float above the centre of the native surface.
        # Anchor the entry to its actual frame, including after a resize.
        until(lambda: gtk_bounds(m), "GTK frame not visible", 45)
        time.sleep(.65)
        def focus():
            left, _ = until(lambda: gtk_bounds(m), "GTK frame not visible")
            m.click(left+175, lab.lattice.top+139)
            time.sleep(.45)
        focus()
        seat.press("ctrl+a")
        # A cold GTK client can queue Ctrl+A and abc while handling a v3
        # commit immediately. Send all three languages in one QMP batch so
        # a misplaced first commit cannot hide behind human typing delays.
        seat.burst("a", "b", "c", "ctrl+spc", *"nihao", "spc",
                   "ctrl+spc", *"nihongo", "spc", "ret", "ctrl+spc")
        time.sleep(.8)
        seat.from_client(expected, "GTK", append="k")
        focus()
        seat.press("ctrl+a", "backspace")
        def gtk_entry():
            bounds = gtk_bounds(m)
            if not bounds:
                return None
            rgb = seat.pixels((bounds[0]+5, lab.lattice.top+130, 180, 20))
            # White glyphs on the blue selection also have no dark ink.
            # Distinguish this intermediate frame from a completed deletion.
            selected = sum(b > r+80 for r,b in zip(rgb[::3],rgb[2::3])) > 120
            if selected:
                return "selected"
            ink = sum(g<105 for g in rgb[1::3])
            return "empty" if ink<40 else "text" if ink>95 else None
        until(lambda: gtk_entry()=="empty", "GTK did not clear")
        seat.press("ctrl+v")
        until(lambda: gtk_entry()=="text", "GTK failed to paste")
        # Both editors append a different suffix. The previous contents of
        # either clipboard cannot make this round-trip pass.
        seat.press("end", "y")
        time.sleep(.35)
        seat.from_client(extended, "GTK pasted text")
        # Build 16 KiB using ordinary selection/append gestures. A byte
        # beyond the limit turns the prompt border red, and backspace
        # must clear it. No submission, clipboard or text logging.
        def overflow():
            g = lab.lattice
            cx, y = g.point(g.width//2, g.height-9)
            top = seat.pixels((cx-85, y-1, 170, 3))
            return sum(r > g+25 and r > b+25 for r, g, b in
                       zip(top[::3], top[1::3], top[2::3])) > 100

        def full_prompt(source):
            seat.press("end", "q")
            until(overflow, "Less than 16 KiB from " + source)
            seat.press("backspace")
            until(lambda: not overflow(), "Prompt didn't recover after backspace")

        seat.open()
        seat.press("ctrl+a", *"abcdefgh")
        for _ in range(11):
            seat.press("ctrl+a", "ctrl+c", "end", "ctrl+v")
        full_prompt("orb")
        seat.press("h")
        time.sleep(.45)
        pattern = seat.prompt()
        seat.press("ctrl+a", "ctrl+c", "esc")
        time.sleep(.4)
        focus()
        seat.press("ctrl+a", "backspace")
        until(lambda: gtk_entry()=="empty", "GTK still has its old selection")
        seat.press("ctrl+v")
        # Changing focus earlier would revoke the pending paste before
        # the app requested the text on slower, emulated architectures.
        until(lambda: gtk_entry()=="text", "GTK did not render the large paste")
        # Replace the local clipboard so a stale copy cannot pass, then
        # read the text the Wayland client actually received.
        seat.open()
        seat.press("ctrl+a", "x", "ctrl+a", "ctrl+c", "esc")
        time.sleep(.4)
        focus()
        seat.press("ctrl+a")
        until(lambda: gtk_entry()=="selected", "GTK did not select the pasted text")
        seat.press("ctrl+c")
        time.sleep(.65)
        seat.open()
        seat.press("ctrl+a", "ctrl+v")
        until(lambda: sum(a!=b for a,b in zip(pattern, seat.prompt())) <= 6,
              "No matching GTK text in the empty prompt")
        full_prompt("Wayland GTK")
        seat.press("esc")
        time.sleep(.4)
        print("PASS", arch, "16 KiB orb -> GTK -> orb and exact overflow boundary", flush=True)
        # Refocus the Linux window. Traverse to the Orbit strip and back.
        focus()
        time.sleep(.35)
        start = serial.offset()
        seat.press("alt+tab")
        serial.wait("kind=3 accepted=1", start, timeout=10)
        start = serial.offset()
        seat.press("alt+shift+tab")
        serial.wait("kind=5 accepted=1", start, timeout=10)
        require(b"LINUX process app=wechat" not in serial.path.read_bytes(), "Unexpected login client")
        print("PASS", arch, "Wayland GTK input and cross-application paste", flush=True)


def wechat(arch, tmp):
    import linux_guest
    _, init, disk = linux_guest.artifacts(arch)
    with guest(arch, "A", initrd=init, linux_image=disk, logs=tmp/"wechat",
               accelerate=True, resources=(4, 6144), host_cursor=True) as (_, m, serial):
        lab = Lab(m, serial)
        seat = Seat(m)
        expected = seat.expected()
        extended = seat.expected("k")
        _, box = lab.wechat()
        # Exercise a real Qt field without signing in, saving a proxy, using
        # the network, or ever recording the login page.
        lab.proxy(box)
        lab.client(box, .855, .365)
        # The Qt settings window can re-center when it gains or loses
        # focus. Find the enabled switch again before each interaction.
        left, top, width, height = lab.lattice.rect(*box)
        def locate():
            y = top + height//8
            rgb = seat.pixels((left+round(width*.84), y, 1, height//2))
            rows = [y+i//3 for i in range(0, len(rgb), 3)
                    if rgb[i]<20 and rgb[i+1]>150 and rgb[i+2]<155]
            if len(rows)>8:
                return (rows[0]+rows[-1])//2+99
        def focus():
            time.sleep(.5)
            y = until(locate, "Proxy options did not expand")
            x = left+60
            m.click(x, y)
            time.sleep(.35)
            return (x-20, y-10, 102, 21)
        area = focus()
        blank = seat.pixels(area)
        seat.mixed()
        time.sleep(.4)
        require(sum(a != b for a,b in zip(blank, seat.pixels(area))) > 240, "No WeChat text")
        seat.from_client(expected, "WeChat field", append="k")
        area = focus()
        seat.press("ctrl+a", "backspace")
        time.sleep(.35)
        before = seat.pixels(area)
        seat.press("ctrl+v")
        until(lambda: sum(a != b for a,b in zip(before, seat.pixels(area))) > 240, "WeChat paste failed")
        seat.from_client(extended, "WeChat pasted text")
        require("你好日本語".encode() not in serial.path.read_bytes(), "Raw input in Linux logs")
        print("PASS", arch, "WeChat offline field, composition and cross-application paste", flush=True)


def test(arch, *, linux=False):
    with tempfile.TemporaryDirectory(dir="build") as folder:
        tmp = Path(folder)
        base(arch, tmp)
        for mode in ("A", "C"):
            browser(arch, tmp, mode)
        card(arch)
        if linux:
            wayland(arch, tmp)
            wechat(arch, tmp)
