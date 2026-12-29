"""WPE to Core on paired disposable disks. No API key and no user volumes."""
from contextlib import contextmanager
import hashlib
import importlib.util
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from compile_guest import CACHE, ZIG, verify_elf
from dock_test import until
from files_test import Machine, check
from folder_test import Board
from image import Archive
from input_latency import key
from orbit_test_vm import guest, frame
import file_disk
import vm


def site(arch, scratch, source):
    # Keep both the test site and every negative case out of shipping images.
    path = Path(scratch.name)
    web = path / "site"
    subprocess.run([ZIG, "c++", "-target", arch+"-linux-musl", "-static", "-O2", "-s",
                    "-std=c++17", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra",
                    "tools/cross/download_site.cpp", "-o", web], check=True,
                   env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
    data = web.read_bytes()
    verify_elf(arch, data)
    addition = Archive()
    addition.add("usr/bin/orbit-site", data, 0o100755)
    addition.write(path/"site.gz")
    target = path/"loopback.gz"
    with target.open("wb") as file:
        for part in (source,path/"site.gz"):
            file.write(b"\0" * (-file.tell() % 4))
            with part.open("rb") as src:
                shutil.copyfileobj(src, file)
    return target


class Browser(Board):
    def address(self, value, first=True):
        if first:
            self.m.click(138,72)
        else:
            self.keys("ctrl+l")
        table = {"/":"slash", ".":"dot", ":":"shift+semicolon", "-":"minus","_":"shift+minus"}
        self.keys(*(table.get(c,c) for c in value), wait=.18)
        self.keys("ret",wait=.25)

    def link(self, col, row=0, shift=False):
        off=self.serial.offset()
        try:
            if shift:
                self.m.execute("input-send-event",events=[key("shift",True)])
            self.m.click(self.cx+col*180,self.cy+row*64)
        finally:
            if shift:
                self.m.execute("input-send-event",events=[key("shift",False)])
        return off

    def loaded(self):
        # Locate the true SHM buttons. Standalone C and external A/B have
        # different page offsets. No DOM commands or browser automation.
        def locate():
            rgb=frame(self.m)
            for y in range(110,430):
                line=rgb[y*1280*3:(y+1)*1280*3]
                x=line.find(bytes.fromhex("315eee")*130)
                if x>=0 and line.count(bytes.fromhex("315eee"))>400:
                    self.cx,self.cy=x//3+75,y+21
                    return True
            return False
        until(locate,"Fixture is not on screen",55)
        time.sleep(.75)
        self.snap("page")
        check(b"Orbit download id=" not in self.log(),"A page initiated a download without input")
        check(b"result=policy" not in self.log(),"An unsolicited download reported a navigation failure")
        print("PASS fixture and no automatic downloads",self.cx,self.cy,flush=True)

    def event(self, value, start, timeout=20):
        self.serial.wait("Orbit download id="+value,start,timeout=timeout)
        time.sleep(.25)

    def toggle(self, enabled):
        # White knob on the right for "ask each time", left for direct.
        def knob():
            x, y = (self.area[0]-84)//2, (self.area[1]-74)//2
            return self.crop(x+(75.65 if enabled else 72.45), y+14, 1.5, 2).count(b"\xff\xff\xff")>100
        until(knob, "Wrong position of the ask-each-time switch", 6)

    def saved_dot(self, visible):
        def matches():
            # The grid-aligned 117 VU browser starts at (3,12), with
            # the downloads indicator just right of the control center.
            green=self.crop(102,12.65,2,1.7).count(bytes.fromhex("128375"))
            return green>8 if visible else green==0
        until(matches,"Saved marker was missing or reappeared without a new save",6)

    def private(self):
        for s in (b"orbit-sample", b"notes.txt", b"automatic.bin", b"custom.bin",
                  b"partial.bin", b"slow.bin", b"Notes: Orbit", b"127.0.0.1:8777/buffers"):
            check(s not in self.log(), "Download data in the serial log")
        check(b"turns=0" in self.serial.command("ai status", "AIOS > "), "Unexpected AI request")


@contextmanager
def board(arch, mode, scratch, initrd, label, media="paired",linux_image=None):
    directory=Path("build/logs")/f"downloads-{arch}-{mode}"/label
    opts=dict(scratch=scratch,files=media,logs=directory,initrd=initrd,linux_image=linux_image,
              host_cursor=True,resources=(4,4096),resolution=(1280,800))
    print("BOOT",arch,mode,label,flush=True)
    with guest(arch,mode,**opts) as (_,m,s):
        d=Browser(m,s,directory)
        try:
            health={"absent":"offline","read-only":"read_only"}.get(media,"ready")
            check(b"Files state="+health.encode() in s.command("files status","AIOS > "),"Wrong initial volume state")
            s.command("ai status","cloud=off key=missing")
            s.wait("Orbit WPE started",timeout=120)
            yield d
        except Exception:
            d.snap("failure")
            raise
    if media=="paired":
        check(b"AIOS: file volume read-only" in d.log(),"Missing graceful file volume shutdown")
        check(b"download shutdown incomplete" not in d.log(),"Download staging still in use at shutdown")


def smoke(arch,mode,image):
    scratch=tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        root=vm.verify(arch,orbit=True)
        disk=file_disk.state_disk(Path(tmp),arch,mode)
        vm.provision(arch,disk,root=root)
        file_disk.create(disk,arch,mode)
        with board(arch,mode,scratch,image,"smoke") as d:
            d.address("127.0.0.1:8777/")
            d.loaded()
            d.event("1 result=saved",d.link(0))
            d.keys("ctrl+j")
            d.toggle(False)
            d.snap("panel")
            d.keys("esc")
            off=d.link(0,shift=True)
            d.event("2 picker",off)
            d.keys("esc")
            d.event("2 result=cancelled",off)
            d.event("3 result=saved",d.link(1))
            off=d.link(0,1)
            d.event("4 receiving",off)
            d.click(116.5,14.5)
            d.serial.wait("Orbit closed",off)
            d.event("4 result=failed",off)
            check(b"4 result=saved" not in d.log()[off:],"A truncated download was committed")
            d.private()


def interrupted(d):
    """Keep a real network response in flight while BusyBox shuts down."""
    d.address("127.0.0.1:8777/slow")
    d.event("1 receiving",0)
    time.sleep(.7)
    check(b"result=saved" not in d.log(),"Slow transfer ended too soon")


def use_browser(d):
    d.address("127.0.0.1:8777/")
    d.loaded()
    d.event("1 result=saved",d.link(0))
    d.event("2 result=saved",d.link(0))
    d.event("3 result=saved",d.link(2))
    d.event("4 result=saved",d.link(1))
    d.saved_dot(True)
    d.click(101.5,14.5)  # System frame, outside the WebView
    d.toggle(False)
    d.snap("history")
    d.keys("esc")
    off=d.link(0,shift=True)
    d.event("5 picker",off)
    d.click(63,25.7,.55)
    d.snap("folders")
    d.click(52,48.3,.55)
    d.keys("ctrl+a","slash","ret")
    check(b"5 receiving" not in d.log()[off:],"Invalid filename accepted")
    d.keys("ctrl+a")
    d.write("custom.bin",submit=False)
    d.snap("save-as")
    d.click(110,81)
    d.event("5 result=saved",off)
    off=d.link(0,1)
    d.event("6 receiving",off)
    d.keys("ctrl+j")
    d.snap("progress")
    d.click(110,39)
    d.event("6 result=cancelled",off)
    d.keys("esc")
    d.event("7 result=failed",d.link(1,1))
    d.event("8 result=saved",d.link(2,1))
    d.keys("ctrl+j")
    d.click(112,28)
    d.toggle(True)
    front=d.ink(50,35,42,8)
    d.keys("pgdn")
    check(front!=d.ink(50,35,42,8),"History did not advance")
    d.keys("pgup")
    check(front==d.ink(50,35,42,8),"Could not return to newest downloads")
    d.snap("results")
    d.keys("esc")
    off=d.link(0)
    d.event("9 picker",off)
    d.keys("esc")
    d.event("9 result=cancelled",off)
    off=d.link(1)
    d.event("10 picker",off)
    d.click(49,25.7,.55)
    d.click(52,48.3,.55)
    d.click(111,25.7)
    d.write("exports")
    d.snap("nested")
    d.keys("ret")
    d.event("10 result=saved",off)
    d.keys("ctrl+j","pgdn")
    d.click(110,49.4,.7)  # item #5 on the second page
    d.rows("FD",42)
    d.snap("location")
    off=d.link(0,2)
    d.event("11 picker",off)
    d.snap("unicode")
    d.keys("ret")
    d.event("11 result=saved",off)
    d.keys("ctrl+j")
    d.click(52,81,.65)
    until(lambda: d.crop(0,14,159,72).count(bytes.fromhex("657edc"))>1400,
          "Open Downloads did not display the file rows",10)
    d.saved_dot(False)
    d.snap("download-folder")
    # A slow response should keep running with no visible browser. The already
    # open folder must refresh without another click, and restoring the window
    # must neither replay the GET nor lose the completion indicator.
    # This second folder cascades one grid cell from (42,15) to
    # (45,18). Check the digit as well as the adjacent count label.
    def count_label():
        return d.ink(45+2.5,18+61,3.5,3.25)
    before=count_label()
    check(sum(before)>10,"Missing folder count before the background download")
    off=d.link(0,1)
    d.event("12 picker",off)
    d.keys("ret")
    d.event("12 receiving",off)
    d.keys("f2",wait=.65)
    def state():
        return d.serial.command("ai orbit status","AIOS > ").split()
    check(b"window=hidden" in state(),"Orbit did not minimize")
    check(b"12 result=saved" not in d.log()[off:],"Transfer already finished before minimize")
    until(lambda: count_label()==before,"Folder was not visible behind Orbit",8)
    d.event("12 result=saved",off,timeout=100)
    until(lambda: count_label()!=before and sum(count_label())>10,
          "Already-open Downloads did not refresh",10)
    check(b"window=hidden" in state(),"The download stole focus")
    d.snap("background")
    d.keys("f1",wait=.65)
    check(b"window=visible" in state(),"Orbit did not restore")
    d.saved_dot(True)
    check(b"13 receiving" not in d.log()[off:] and b"Orbit submit" not in d.log()[off:],
          "Restoring Orbit replayed the download")
    print("PASS background transfer, live folder update and restore",flush=True)
    d.private()


def test(arch,linux=False):
    scratch=tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        disks=Machine(arch,True,Path(tmp),linux)
        label="linux" if linux else "orbit"
        disks.logs=Path("build/logs")/f"downloads-{arch}-A"/(label+"-core")
        disks.logs.mkdir(parents=True,exist_ok=True)
        image=site(arch,scratch,disks.initrd)
        def boot(name,media="paired"):
            return board(arch,"A",scratch,image,label+"-"+name,media,disks.linux_volume)
        with boot("in-flight") as d:
            interrupted(d)
        disks.exercise("downloads-empty")
        with boot("main") as d:
            use_browser(d)
        with boot("reboot") as d:
            d.address("127.0.0.1:8777/buffers")
            d.event("1 picker",0)
            d.snap("ask-after-reboot")
            d.keys("esc")
            d.event("1 result=cancelled",0)
            d.private()
        disks.exercise("downloads-audit")
        disks.exercise("downloads-core")
        if not linux:
            disks.exercise("downloads-move")
            with boot("fallback") as d:
                d.address("127.0.0.1:8777/buffers")
                d.event("1 picker",0)
                d.snap("choose-instead")
                d.keys("ret")
                d.event("1 result=saved",0)
                d.private()
            disks.exercise("downloads-fallback")
            for media in ("absent","read-only"):
                with boot(media,media) as d:
                    d.address("127.0.0.1:8777/buffers")
                    d.event("1 result=failed",0)
                    d.keys("ctrl+j")
                    d.snap("unavailable")
                    d.keys("esc")
                    d.private()
            for mode in ("B","C"):
                smoke(arch,mode,image)
        print("PASS",arch,label,"Orbit downloads, chooser, preference and disk contents",flush=True)


def public(arch,linux=False):
    """Opt-in only. Type a real URL into an unmodified, empty WA guest.

    Verify after shutdown with the file client in a different, offline boot.
    No test HTTP proxy, custom CA, navigation injection or cloud channel.
    """
    spec=importlib.util.spec_from_file_location("sqlite_source","tools/sqlite_source.py")
    source=importlib.util.module_from_spec(spec)
    spec.loader.exec_module(source)
    reference=(CACHE.parent / "sqlite" / (source.ARCHIVE+".zip")).read_bytes()
    check(hashlib.sha3_256(reference).hexdigest()==source.DIGEST,"Invalid pinned reference")
    scratch=tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        disks=Machine(arch,True,Path(tmp),linux,public_download=True)
        directory=Path("build/logs")/f"downloads-{arch}-WA"/disks.profile
        disks.logs=directory
        options=dict(logs=directory,files="public-download",scratch=scratch,
                     linux_online=linux,linux_image=disks.linux_volume,
                     initrd=disks.initrd if linux else None,
                     host_cursor=True,resources=(4,4096),resolution=(1280,800))
        print("BOOT",arch,disks.profile,"public HTTPS download",flush=True)
        with guest(arch,"WA",**options) as (_,m,s):
            d=Browser(m,s,directory)
            try:
                s.wait("Orbit WPE started mode=WA",timeout=120)
                s.command("files status","Files state=ready")
                ready=s.command("ai status","cloud=off key=missing")
                check(b"net=ready" in ready,"Guest network is not ready")
                start=s.offset()
                d.address(source.URL)
                s.wait("Orbit submit id=1 op=navigate",start)
                d.event("1 result=saved",start,timeout=150)
                d.keys("ctrl+j")
                d.toggle(False)
                d.snap("public")
                d.keys("esc")
                d.private()
                check(not any(p in d.log() for p in (b"sqlite.org", b"sqlite-amalgamation-", b"key=loaded",
                                                       b"cloud=on")), "Public URL or credential in console log")
            except Exception:
                d.snap("failure")
                raise
        check(b"AIOS: file volume read-only" in d.log(),"Missing graceful shutdown")
        check(b"download shutdown incomplete" not in d.log(),"Failed to drain the download spool")
        (Path(tmp)/"expected.zip").write_bytes(reference)
        disks.exercise("downloads-public")
        print("PASS",arch,disks.profile,"HTTPS, all",len(reference),"bytes match pinned archive",flush=True)
