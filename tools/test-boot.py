"""Drive a real QEMU serial console. Never substitute a host shell."""
import os
from pathlib import Path
import re
import select
import subprocess
import time
import tempfile


LOG = Path("build/logs") / ("protocol-serial-" + os.getenv("ACCEL", "hvf") + ".log")
WELCOME = b"Welcome to AIOS v0.0.6\nAIOS > "
PROMPT = b"AIOS > "
BOOT = b"Linux version 6.18.7-aios"


class Console:
    def __init__(self, vm, log):
        self.vm = vm
        self.log = log
        self.pending = b""

    def send(self, data):
        self.vm.stdin.write(data)
        self.vm.stdin.flush()

    def expect(self, token, timeout=20):
        deadline = time.monotonic() + timeout
        while token not in self.pending:
            left = deadline - time.monotonic()
            if left <= 0 or not select.select([self.vm.stdout], [], [], left)[0]:
                raise TimeoutError(f"Missing {token!r}: {self.pending[-500:]!r}")
            raw = os.read(self.vm.stdout.fileno(), 8192)
            if not raw:
                raise RuntimeError(f"QEMU exited before {token!r}: {self.pending[-500:]!r}")
            self.log.write(raw)
            self.pending += raw.replace(b"\r", b"")
            if b"Kernel panic" in self.pending or b"Oops:" in self.pending:
                raise RuntimeError(f"Kernel failure. See {LOG}")
        before, _, self.pending = self.pending.partition(token)
        return before

    def boot(self):
        self.expect(BOOT, 60)
        self.expect(b"Run /init as init process", 60)
        self.expect(WELCOME)
        print("PASS Linux boot, /init, welcome and prompt", flush=True)

    def command(self, line, pattern):
        self.send(line + b"\n")
        output = self.expect(PROMPT)
        if not re.search(pattern, output):
            raise AssertionError(f"Unexpected response to {line!r}: {output!r}")
        print("PASS", "overlong input" if len(line) > 293 else line.decode(), flush=True)
        return output

    def status(self, subscribers=0, storage=b"ready"):
        match = re.search(
            rb"Shell PID: (\d+)\nOK \d+ pid=(\d+) uid=1000 subscribers=(\d+) storage=(\w+)",
            self.command(b"status", rb"Core: running\nKernel: Linux 6\.18\.7-aios\nArchitecture: aarch64\n"),
        )
        if not match or match[1] == match[2] or int(match[3]) != subscribers or match[4] != storage:
            raise AssertionError("Unexpected peer, PID, storage or subscription state")
        return match[1], match[2]

    def shutdown(self, reboot=False, mounted=True):
        self.send(b"reboot\n" if reboot else b"poweroff\n")
        self.expect(b"Rebooting..." if reboot else b"Powering off...")
        output = self.expect(b"Restarting system" if reboot else b"Power down")
        if PROMPT in output or b"Shutdown timed out" in output:
            raise AssertionError("Shell resumed input while shutting down")
        if mounted and not re.search(rb"EXT4-fs \(vda\): re-mounted [^\n]+ ro\.", output):
            raise AssertionError("Missing read-only remount before shutdown")
        if reboot:
            return
        if self.vm.wait(timeout=15) != 0:
            raise RuntimeError("QEMU exited with an error")
        print("PASS clean shutdown", flush=True)


def exercise(c):
    c.command(b"help", rb"Commands: help version status uptime clear reboot poweroff\n")
    c.command(b"version", rb"AIOS v0\.0\.6\n")
    shell, daemon = c.status()
    c.command(b"uptime", rb"Uptime: [0-9]+ s\n")
    c.command(b"clear", re.escape(b"\x1b[2J\x1b[H"))
    c.command(b"version; ls", rb"Unknown command\. Type 'help'\.")
    c.command(b"x" * 512, rb"Command too long\.")
    c.command(b"caps", rb"event.subscribe.*object.put.*admin.stats")
    c.command(b"admin", rb"ERR \d+ denied\n")
    c.command(b"get demo", rb"ERR \d+ not_found\n")
    c.command(b"watch", rb"OK \d+\n")
    c.status(1)
    c.command(b"put demo hello world", rb"EVENT (\d+) object.changed demo 1\nOK \1 demo 1\n")
    c.command(b"list", rb"OK \d+ demo\n")
    c.command(b"clear", re.escape(b"\x1b[2J\x1b[H"))
    c.command(b"get demo", rb"OK \d+ demo 1 hello world\n")
    c.command(b"unwatch", rb"OK \d+\n")
    value = "AIOS \u767d\u677f".encode()
    result = c.command(b"put demo " + value, rb"OK \d+ demo 2\n")
    if b"EVENT " in result:
        raise AssertionError("Received event after unsubscribe")
    c.command(b"watch", rb"OK \d+\n")
    c.send(b"\x04")
    if BOOT in c.expect(WELCOME):
        raise AssertionError("Unexpected reboot on EOF")
    new_shell, same_daemon = c.status()
    if shell == new_shell or daemon != same_daemon:
        raise AssertionError("PID 1 did not respawn only the Shell")
    print("PASS subscription reclaimed on disconnect", flush=True)
    c.shutdown(reboot=True)
    c.boot()
    c.status()
    c.command(b"get demo", rb"OK \d+ demo 2 " + value + b"\n")


def run(disk, log, action):
    with subprocess.Popen(
        ["tools/run.sh", "test", str(disk)], stdin=subprocess.PIPE,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, bufsize=0,
    ) as vm:
        try:
            console = Console(vm, log)
            console.boot()
            action(console)
            console.shutdown(mounted=disk != "none")
        finally:
            if vm.poll() is None:
                vm.kill()


def read_again(c):
    c.command(b"get demo", rb"OK \d+ demo 2 " + "AIOS \u767d\u677f\n".encode())
    print("PASS new QEMU process recovers committed revision", flush=True)


def missing_disk(c):
    c.status(storage=b"unavailable")
    c.command(b"watch", rb"OK \d+\n")
    if b"EVENT " in c.command(b"put demo temporary", rb"ERR \d+ storage\n"):
        raise AssertionError("Failed writes must not produce events")
    c.command(b"get demo", rb"ERR \d+ storage\n")


def main():
    LOG.parent.mkdir(parents=True, exist_ok=True)
    # Never use a developer's state, including when running tests repeatedly.
    with tempfile.TemporaryDirectory(dir="build") as tmp, LOG.open("wb", buffering=0) as log:
        disk = Path(tmp) / "test.img"
        run(disk, log, exercise)
        run(disk, log, read_again)
        run("none", log, missing_disk)
    print(f"PASS serial regression. Serial log: {LOG}")


if __name__ == "__main__":
    main()
