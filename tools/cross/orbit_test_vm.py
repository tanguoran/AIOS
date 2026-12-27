"""Run a disposable Orbit guest with QMP, a serial transcript and no credentials."""
from contextlib import contextmanager
from pathlib import Path
import socket
import subprocess
import tempfile
import time

from smoke import canvas
import vm


def frame(monitor):
    """Capture RGB samples in memory only, with no screenshot on disk."""
    import _winapi as win
    import secrets
    name = r"\\.\pipe\aios-orbit-" + secrets.token_hex(16)
    width, height = monitor.width, monitor.height
    capacity = ((width * 3 + 3) & ~3) * height + 128
    flags = win.PIPE_ACCESS_INBOUND | win.FILE_FLAG_FIRST_PIPE_INSTANCE
    pipe = win.CreateNamedPipe(name, flags, 8, 1, 0, capacity, 0, 0)  # PIPE_REJECT_REMOTE_CLIENTS
    try:
        monitor.execute("screendump", filename=name)
        raw, _ = win.ReadFile(pipe, capacity)
    finally:
        win.CloseHandle(pipe)
    return monitor.pixels(raw)


class Serial:
    def __init__(self, process, path):
        self.process = process
        self.path = path

    def offset(self):
        return self.path.stat().st_size

    def wait(self, expected, start=0, timeout=90):
        if isinstance(expected, str):
            expected = expected.encode()
        canvas.expect(self.process, expected, start, timeout)
        return self.path.read_bytes()[start:].replace(b"\r", b"")

    def command(self, line, expected, timeout=45):
        if isinstance(line, str):
            line = line.encode()
        start = self.offset()
        # Windows pipes can overrun the guest's emulated UART on a burst.
        for byte in line.rstrip(b"\r\n") + b"\n":
            self.process.stdin.write(bytes([byte]))
            time.sleep(.025)
        return self.wait(expected, start, timeout)


@contextmanager
def guest(arch, mode, *, initrd=None, audio_file=None, scene=False,
          logs=None, resolution=vm.DEFAULT_RESOLUTION, accelerate=False, resources=None,
          host_cursor=False, staged=False, scratch=None, expand=False, linux_image=None,
          linux_online=False):
    # None runs the actual base image, without a WPE volume or app process.
    root = vm.verify(arch, orbit=mode is not None)
    tag = f"orbit-{arch}-{mode}" + ("-scene" if scene else "") if mode else f"base-{arch}"
    directory = Path(logs) if logs else Path("build/logs") / tag
    directory.mkdir(parents=True, exist_ok=True)
    path = directory / "orbit-serial.log"
    with tempfile.TemporaryDirectory(dir="build") as tmp, socket.socket() as listener:
        # For a clean reboot, a test may retain its *temporary* object volume
        # across two guests. Never accept a path to an existing user's disk.
        if scratch is not None and not isinstance(scratch, tempfile.TemporaryDirectory):
            raise TypeError("Expected a disposable test directory")
        disk = (Path(scratch.name) / f"{arch}-{mode}-test.img" if scratch is not None
                else Path(tmp) / "objects.img")
        vm.provision(arch, disk, root=root)
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(30)
        args = vm.command(arch, disk, orbit=mode, scene=scene, audio_file=audio_file,
                          network=mode is None and initrd is not None,
                          resolution=resolution, test_port=listener.getsockname()[1], root=root,
                          accelerate=accelerate, cpus=resources[0] if resources else None,
                          memory_mib=resources[1] if resources else None)
        if linux_online:
            if linux_image is None or initrd is None or mode != "WA":
                raise ValueError("Use a dedicated WA Linux initramfs for networked tests")
            from linux_guest import attach_online
            import wechat_profile
            profile = disk.with_suffix(".test.qcow2")
            wechat_profile.provision(profile)
            attach_online(args, linux_image, profile)
        elif linux_image is not None:
            from linux_guest import attach
            if mode != "A" or initrd is None:
                raise ValueError("Use a dedicated offline Linux initramfs")
            attach(args, linux_image)
        if staged:
            args[-1] += " aios.canvas_policy=staged"
        if host_cursor:
            args[-1] += " aios.host_cursor=1"
        if initrd is not None:
            args[args.index("-initrd") + 1] = initrd
        with path.open("wb") as log, subprocess.Popen(
                args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0) as process:
            # The existing Canvas QMP/serial helpers share per-run output paths.
            old = canvas.LOGS, canvas.SERIAL
            canvas.LOGS, canvas.SERIAL = directory, path
            try:
                conn, _ = listener.accept()
                with conn, conn.makefile("rwb") as pipe:
                    conn.settimeout(30)
                    monitor = canvas.Monitor(pipe, resolution=resolution)
                    serial = Serial(process, path)
                    serial.wait("AIOS > ")
                    serial.wait(f"Protocol ready {vm.size_text(resolution)} uid=1000", timeout=150)
                    if expand and mode and not scene:
                        # Tests that exercise a full browser must open it
                        # explicitly, through the ordinary user shortcut.
                        serial.command("ai orbit status", "window=collapsed")
                        monitor.key("f1")
                        deadline = time.monotonic() + 20
                        while b"window=visible" not in serial.command("ai orbit status", "AIOS > "):
                            if time.monotonic() >= deadline:
                                raise RuntimeError("F1 failed to expand the address strip")
                    yield process, monitor, serial
                    serial.command("poweroff", "Powering off...")
                    if process.wait(timeout=45) or b"Power down" not in path.read_bytes():
                        raise RuntimeError(f"Orbit shutdown failed. See {path}")
                    if b"AIOS: object volume read-only" not in path.read_bytes():
                        raise RuntimeError(f"Object volume still writable on shutdown. See {path}")
            finally:
                canvas.LOGS, canvas.SERIAL = old
                if process.poll() is None:
                    process.kill()
