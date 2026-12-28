"""Real user home, legacy catalog and per-view dotfiles on temporary disks."""
from pathlib import Path
import tempfile
import time

from apps_test import Session, boot
from dock_test import tab_x, until
from files_test import Machine, check
from orbit_test_vm import frame, guest


def profiles(arch):
    """Use both daily hardware layouts. No keys, prompts or external requests."""
    import file_disk
    import linux_guest
    import vm
    root, initrd, volume = linux_guest.artifacts(arch)
    for profile in ("WA", "linux-online"):
        print("BOOT", arch, profile, "home", flush=True)
        scratch = tempfile.TemporaryDirectory(dir="build")
        with scratch as tmp:
            disk = file_disk.state_disk(Path(tmp), arch, profile)
            vm.provision(arch, disk, root=root)
            file_disk.create(disk, arch, profile)
            logs = Path("build/logs") / f"home-profile-{arch}-{profile}"
            with guest(arch, "WA", initrd=initrd, linux_image=volume, linux_online=profile == "linux-online",
                       apps_online=True, files="public-apps", scratch=scratch, logs=logs,
                       resolution=(1600, 800), resources=(4, 6144)) as (_, m, s):
                d = Session(m, s, logs)
                try:
                    s.wait("APPS installer ready", timeout=70)
                    s.command("ai status", "cloud=off key=missing")
                    check(b"Files state=ready" in s.command("files status", "AIOS > "), "Missing home volume")
                    d.keys("f5", wait=.7)
                    d.click(71, 16, .7)
                    d.rows("DDDD")
                    d.keys("ctrl+alt+t")
                    _, (x, y, w, _) = d.presented("terminal")
                    time.sleep(1)
                    d.drag(tab_x(x, w, "drag"), y+1.5, 82-x, 15-y)
                    d.key_text("cd ")
                    d.keys("shift+grave_accent", "ret")
                    for command in ("pwd", "echo hello > hello.txt", "ls -1"):
                        d.key_text(command)
                        d.keys("ret")
                    d.rows("FDDDD", timeout=18)
                    d.snap("home")
                    d.key_text("exit")
                    d.keys("ret")
                    s.wait("LINUX exit app=terminal code=0", timeout=45)
                    d.click(15, 43, .05)
                    d.click(15, 43, .6)
                    until(lambda: d.crop(125, 80, 15, 5).count(d.primary) > 1500, "No file preview")
                    d.snap("text")
                    d.keys("esc", wait=.5)
                    d.rows("FDDDD")
                    check(b"turns=0" in s.command("ai status", "AIOS > "), "Unexpected cloud request")
                    check(b"hello.txt" not in d.log(), "Home filename in serial")
                except Exception:
                    d.snap("failure")
                    raise
        print("PASS", arch, profile, "Bash created a file, Files refreshed and previewed it", flush=True)


def shell(d):
    start = d.serial.path.stat().st_size
    d.keys("ctrl+alt+t")
    d.serial.wait("LINUX presented app=terminal", start, 65)
    until(lambda: frame(d.m).count(bytes.fromhex("101928")) > 95000, "Missing VTE", 20)
    time.sleep(1.1)
    # Only real keyboard input. A true-colour swatch is a positive assertion
    # from bash, not a serial backdoor or a scan of a screenshot for text.
    commands = (
        "cd ~",
        "test $(pwd) = /home/app && test $(id -u) = 1012",
        "test -d fromui && test -f fromcard.txt",
        "test -f .config/hidden-result.txt && test ! -d /files/private",
        # 下载 is two characters, not six bytes in a working UTF-8 shell.
        r"folder=$'\344\270\213\350\275\275'",
        "test ${#folder} = 2",
        "test $(cat $folder/report.txt) = shell",
        "test $(cat $folder/'report (2).txt') = archived",
        "mv fromui 00-both && rm fromcard.txt && echo created > 00-shell.txt",
        r"printf '\033[48;2;55;181;104m               \033[0m\n'",
    )
    special = {"~": "shift+grave_accent", "{": "shift+bracket_left", "}": "shift+bracket_right",
               "#": "shift+3"}
    for ch in " && ".join(commands):
        if ch in special:
            d.seat.press(special[ch])
        else:
            d.key_text(ch)
    d.keys("ret")
    try:
        until(lambda: frame(d.m).count(bytes.fromhex("37b568")) > 1000, "Bash HOME probe failed", 22)
    finally:
        d.snap("bash")
    d.key_text("exit")
    d.keys("ret")
    d.serial.wait("LINUX exit app=terminal code=0", start, 35)


def interact(d):
    d.serial.wait("APPS installer ready", timeout=60)
    d.keys("f5", wait=.65)
    d.click(51, 16, .65)
    d.rows("DDDD")
    d.snap("root")
    d.keys("ctrl+h")
    d.rows("DDFDD")
    d.snap("dotfiles")
    d.click(56, 31.7)
    d.snap("visibility")
    d.click(29, 71.3, .48)
    d.rows("DDDD")
    d.keys("ctrl+shift+n")
    d.write("fromui")
    d.rows("DDDDD")
    d.keys("ctrl+n")
    d.write("fromcard.txt")
    d.rows("FDDDD")
    d.click(55, 19, .8)
    d.rows("FDDDD", 80)
    shell(d)
    for x in (0, 80):
        d.rows("DFDDD", x, timeout=18)
    d.snap("two-cards")
    d.click(15, 49, .055)
    d.click(15, 49, .4)
    until(lambda: d.crop(105, 80, 15, 5).count(d.primary)>1500, "Missing terminal file preview")
    d.snap("preview")
    d.keys("esc")
    d.rows("DFDDD")
    d.click(15, 43)
    d.keys("ctrl+h")
    d.rows("DD", count=2)
    d.rows("DFDDD", 80)
    d.quiet()


def test(arch):
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        disks = Machine(arch, True, Path(tmp), linux=True)
        disks.logs = Path("build/logs") / ("home-" + arch)
        disks.logs.mkdir(exist_ok=True, parents=True)
        # The ordinary Orbit image has a catalog-only worker. Only after the
        # two independent stores exist do we switch to the Linux initramfs.
        linux = disks.initrd
        disks.initrd = disks.root / "rootfs.cpio.gz"
        disks.exercise("home-legacy")
        disks.exercise("home-posix")
        disks.initrd = linux
        disks.exercise("home-import")
        for label in ("desktop", "restart"):
            with boot(disks, scratch, label) as (_, monitor, serial):
                d = Session(monitor, serial, serial.path.parent)
                try:
                    if label == "desktop":
                        interact(d)
                    else:
                        d.rows("DFDDD")
                        d.rows("DFDDD", 80)
                        d.snap("restored")
                    check(all(t not in d.log() for t in (b"fromcard", b"00-shell", b"report.txt",
                          b"hidden-result", b"archived")), "Home content leaked to serial")
                except Exception:
                    d.snap("failure")
                    raise
        disks.exercise("home-final")
        print("PASS", arch, "Bash ~, merge, stable IDs/history, hidden toggle, bidirectional sync, restart", flush=True)
