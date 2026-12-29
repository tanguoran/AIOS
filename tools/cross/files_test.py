"""Exercise real images and Core file operations. Only temporary offline guests."""
from contextlib import contextmanager
from pathlib import Path
import os
import shutil
import stat
import subprocess
import tempfile
import time

import file_disk
import image
import vm
from compile_guest import BUILD, CACHE, ZIG, verify_elf
from orbit_test_vm import Serial, canvas


def check(ok, message):
    if not ok:
        raise RuntimeError(message)


def compile_client(arch, directory):
    binary = directory / "file-client"
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    subprocess.run([ZIG, "c++", "-target", f"{arch}-linux-musl", "-static", "-O1", "-s",
                    "-std=c++17", "-fno-rtti", "-fno-exceptions", "-Wall", "-Wextra",
                    "-Isrc", "-I.cache/win/json-3.12.0/include",
                    "tools/cross/file_client.cpp", "src/folder_jobs.cpp", "-o", binary], check=True, env=env)
    data = binary.read_bytes()
    verify_elf(arch, data)
    return data


class Machine:
    def __init__(self, arch, orbit, directory, linux=False, *, public_download=False):
        self.arch = arch
        self.orbit = orbit or linux
        self.linux_volume = None
        if linux:
            import linux_guest
            self.root, self.initrd, self.linux_volume = linux_guest.artifacts(arch)
        else:
            self.root = vm.verify(arch, orbit=orbit)
            self.initrd = self.root / "rootfs.cpio.gz"
        check("usr/bin/aios-files" in (self.root / "rootfs.list").read_text(encoding="utf-8"),
              "Missing production file worker")
        self.work = directory
        self.client = compile_client(arch, directory)
        self.profile = "linux" if linux else "A" if orbit else "base"
        if public_download:
            check(self.orbit, "Downloads require Orbit")
            self.profile = "linux-online" if linux else "WA"
        self.objects = file_disk.state_disk(directory, arch, self.profile)
        self.logs = Path("build/logs") / f"files-{arch}-{self.profile}"
        self.logs.mkdir(parents=True, exist_ok=True)
        vm.provision(arch, self.objects, root=self.root)
        self.volume, self.uuid = file_disk.create(self.objects, arch, self.profile)
        check(file_disk.create(self.objects, arch, self.profile) == (self.volume, self.uuid),
              "A second init must preserve the existing disk")
        with file_disk.lease(self.objects):
            try:
                with file_disk.lease(self.objects):
                    raise AssertionError("Unexpected second writer")
            except RuntimeError:
                pass
        print("PASS", arch, "fresh sparse image, stable pairing and exclusive writer", flush=True)

    @contextmanager
    def drives(self, cmd, media):
        if media not in ("rw", "ro", "recovery"):
            with file_disk.lease(self.objects):
                yield
            return
        previous = stat.S_IMODE(self.volume.stat().st_mode)
        if media != "rw":
            check(self.volume.resolve().is_relative_to(self.work.resolve()), "Expected a temporary volume")
            self.volume.chmod(0o400)
        try:
            with file_disk.attached(cmd, self.objects, self.arch, self.profile):
                selected = [v for v in cmd if str(v).startswith("if=none,id=files,")]
                check(len(selected)==1 and ("readonly=on" in selected[0]) == (media!="rw"),
                      "Launcher did not preserve the file volume mode")
                yield
        finally:
            if media != "rw":
                self.volume.chmod(previous)

    @contextmanager
    def boot(self, label, *, initrd=None, media="rw", crash=False):
        path = self.logs / (label+".log")
        # test_port selects headless serial and silent audio. No QMP needed.
        cmd = vm.command(self.arch,self.objects,root=self.root,test_port=1,
                         orbit="A" if self.orbit else None,cpus=2,memory_mib=3072 if self.orbit else 1024)
        index = cmd.index("-qmp")
        del cmd[index:index+2]
        cmd[cmd.index("-initrd")+1] = initrd or self.initrd
        if self.linux_volume is not None:
            import linux_guest
            linux_guest.attach(cmd, self.linux_volume)
            if label == "fifth":
                # Exercise the online profile's drive order without its NICs,
                # account or app session. The spare home must be byte-identical
                # after boot. Only use the temporary formatter's new image.
                import wechat_profile
                from orbit_deps import digest
                home = self.work / "spare-home.qcow2"
                wechat_profile.provision(home)
                before = digest(home)
                device = str(home.resolve()).replace(",", ",,")
                cmd[-2:-2] = ["-drive", "if=none,id=wechat,format=qcow2,file=" + device,
                              "-device", "virtio-blk-pci,drive=wechat"]
        check("-netdev" not in cmd and "-chardev" not in cmd and cmd[cmd.index("-nic")+1] == "none",
              "File tests require a disconnected VM")
        if media=="missing":
            cmd[-1] += " aios.files="+self.uuid
        elif media not in ("absent", "rw", "ro", "recovery"):
            file_disk.append_drive(cmd,self.volume,self.uuid)
            if media == "wrong":
                # Same serial prefix, different expected ext4 UUID.
                cmd[-1] = cmd[-1][:-1]+("1" if self.uuid[-1]=="0" else "0")
            if media=="duplicate":
                extra = self.work / "duplicate.img"
                vm.provision(self.arch,extra,root=self.root)
                cmd[-2:-2] = ["-drive","if=none,id=extra,readonly=on,format=raw,file=" +
                              str(extra.resolve()).replace(",",",,"),
                              "-device","virtio-blk-pci,drive=extra,serial=AIOSF"+self.uuid[:15]]
            if media=="orphan":
                index = cmd.index("-drive")
                check(not self.orbit and cmd[index+3]=="virtio-blk-pci,drive=objects",
                      "The absent object test requires just the base disk and a file volume")
                del cmd[index:index+4]
        print("BOOT", self.arch, self.profile, label, flush=True)
        old = canvas.SERIAL
        canvas.SERIAL = path
        with self.drives(cmd, media), path.open("wb") as log:
            with subprocess.Popen(cmd, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT,
                                  bufsize=0) as process:
                try:
                    serial = Serial(process,path)
                    serial.wait("AIOS > ", timeout=90)
                    if initrd is None:
                        serial.wait("Protocol ready ", timeout=120)
                        serial.wait("CP frame written", timeout=120)
                    yield serial
                    if crash:
                        process.kill()
                        process.wait(timeout=30)
                    else:
                        serial.command("poweroff","Powering off...")
                        check(not process.wait(timeout=50),f"Shutdown failed, see {path}")
                        report = path.read_bytes()
                        check(b"Power down" in report, f"Missing shutdown, see {path}")
                        if label == "fifth":
                            check(b"[vdd] 134217728 " in report and b"[vde] 33554432 " in report,
                                  "Unexpected drive order with five disks")
                            check(digest(home) == before, "Offline spare home changed")
                            print("CHECK", self.arch, "vdd unchanged, files on vde", flush=True)
                        if media=="orphan":
                            check(b"AIOS: refusing file volume as object disk" in report and
                                  b"AIOS: object volume read-only" not in report, "File disk mistaken for object disk")
                        else:
                            check(b"AIOS: object volume read-only" in report, f"Object shutdown missing, see {path}")
                        if media in ("rw","ro"):
                            check(b"AIOS: file volume read-only" in report,f"Files shutdown missing, see {path}")
                finally:
                    canvas.SERIAL = old
                    if process.poll() is None:
                        process.kill()

    def normal(self, label="daily", media="rw"):
        with self.boot(label,media=media) as serial:
            answer = serial.command("status","storage=unavailable" if media=="orphan" else "storage=ready")
            check(b"Architecture: "+self.arch.encode() in answer, "Wrong kernel architecture")
            answer = serial.command("files status","AIOS > ")
            target = {"rw":"ready schema=1","ro":"read_only schema=1","absent":"offline reason=no_volume",
                      "missing":"offline reason=no_device", "duplicate":"offline reason=ambiguous_device",
                      "orphan":"offline reason=no_volume",
                      "recovery":"offline reason=recovery_required",
                      "wrong":"offline reason=wrong_volume"}[media]
            check(("Files state="+target).encode() in answer, f"File health check: {answer[-200:]!r}")
            if label=="daily":
                serial.command("put filetest isolated","AIOS > ")
            elif media!="orphan":
                serial.command("get filetest","filetest 1 isolated")
            check(b"system.files" not in serial.command("caps","AIOS > "), "Sensitive file IPC in shell")
            print("PASS", self.arch, self.profile, target, "ordinary image", flush=True)

    def driver_image(self, phase):
        # Only this private overlay replaces the display binary. The server,
        # worker, shell, mount code and kernel all come from the verified image.
        script = "#!/bin/sh\nset -e\n/test-foreign foreign\n"
        if phase in ("restart","future","missing-db"):
            script += f"""pid=$(/bin/busybox pidof aios-files)
test -n "$pid"
kill -KILL "$pid"
/bin/busybox sleep 2
/usr/bin/aios-protocol {phase}
new=$(/bin/busybox pidof aios-files)
test -n "$new"
test "$new" != "$pid"
if [ "{phase}" = "missing-db" ]; then
    test ! -e /files/private/catalog.sqlite3
    test -s /files/private/test-original.sqlite3
fi
echo FILES_RESTARTED
"""
        elif phase == "paused":
            script += """pid=$(/bin/busybox pidof aios-files)
test -n "$pid"
kill -STOP "$pid"
/usr/bin/aios-protocol paused &
client=$!
/bin/busybox sleep 1
kill -0 "$client"
echo FILES_PAUSED
/bin/busybox sleep 4
kill -CONT "$pid"
echo FILES_RESUMED
wait "$client"
"""
        else:
            script += f"exec /usr/bin/aios-protocol {phase}\n"
        overlay = image.Archive()
        if phase in ("apps-seed","apps-previews"):
            for path in sorted(self.work.glob("test-0*")):
                if path.is_file() and path.suffix in (".deb", ".png", ".txt", ".jpg", ".bin", ".pdf"):
                    overlay.add(path.name, path.read_bytes(), 0o100444)
        if phase=="apps-web":
            overlay.add("test-expected.deb", (self.work / "expected.deb").read_bytes(), 0o100444)
        if phase=="downloads-public":
            # This is a separate disconnected readback boot. The online
            # browser's guest never has access to these expected bytes.
            overlay.add("test-expected.zip", (self.work / "expected.zip").read_bytes(), 0o100444)
        overlay.add("test-foreign", self.client, 0o100755)
        overlay.add("usr/bin/aios-protocol", self.client, 0o100755)
        overlay.add("test-driver", script, 0o100755)
        overlay.add("etc/aios-display", "#!/bin/sh\n/bin/sh /test-driver || echo FILES_DRIVER_FAILED\n",
                    0o100755)
        addition = self.work / "extra.gz"
        overlay.write(addition)
        initrd = self.work / "test-initrd.gz"
        with initrd.open("wb") as out:
            for part in (self.initrd, addition):
                with part.open("rb") as src:
                    shutil.copyfileobj(src, out)
        return initrd

    def exercise(self, phase):
        initrd = self.driver_image(phase)
        media = "ro" if phase == "read-only" else "rw"
        crash = phase in ("partial", "lost")
        with self.boot(phase, initrd=initrd, media=media, crash=crash) as serial:
            if phase == "paused":
                serial.wait("FILES_PAUSED", timeout=30)
                check(b"FILES_RESUMED" not in serial.command("status","storage=ready",timeout=2),
                      "A stalled disk blocked the Core status request")
            success = ("FILES TEST OK " + phase).encode()
            deadline = time.monotonic() + (1800 if phase in ("apps-seed","apps-web") else 480 if phase in ("expiry", "upload", "download", "folders-pages") else 90)
            while True:
                log = serial.path.read_bytes().replace(b"\r", b"")
                if (b"FILES TEST FAILED" in log or b"FILES_DRIVER_FAILED" in log or
                        serial.process.poll() is not None or time.monotonic() > deadline):
                    raise RuntimeError(f"Failed {phase}, see {serial.path}: {log[-600:]!r}")
                restarted = phase not in ("restart","future","missing-db") or b"FILES_RESTARTED" in log
                if success in log and restarted:
                    break
                time.sleep(0.5 if phase=="expiry" else 0.04)
            check(b"FILES same-uid foreign client denied OK" in log, "Missing unauthorized peer check")
            check(all(pattern.encode() not in log for pattern in ("相机固件", "第一版", "测量.md", "合成正文")),
                  "Private filename or content in serial log")
            print("PASS", self.arch, self.profile, phase, flush=True)


def test(arch, orbit=False, linux=False, extra=None):
    with tempfile.TemporaryDirectory(dir=BUILD) as temp:
        m=Machine(arch, orbit, Path(temp), linux)
        if extra:
            for phase in extra:
                m.exercise(phase)
            return
        m.normal()
        m.normal("cold")
        if linux:
            m.normal("fifth")
        m.normal("readonly","ro")
        m.normal("no-files","absent")
        m.normal("missing","missing")
        m.normal("ambiguous","duplicate")
        m.normal("wrong","wrong")
        if not m.orbit:
            m.normal("orphan","orphan")
        for phase in ("create","read-only","pressure","partial","lost","audit","paused","restart","damage",
                      "future","missing-db"):
            m.exercise(phase)
            if phase=="partial":
                m.normal("dirty-read-only","recovery")
