"""Run a disposable Orbit guest with QMP, a serial transcript and no credentials."""
from contextlib import contextmanager, nullcontext
from pathlib import Path
import socket
import os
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
          linux_online=False, files=None, apps_online=False, terminal_fixture=None,
          synthetic_audio=False):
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
        if files is not None:
            import file_disk
            if scratch is None:
                raise ValueError("File-card tests require a fresh temporary directory")
            profile = ("linux-online" if linux_online else "linux" if linux_image is not None
                       and not apps_online else mode or "base")
            disk = file_disk.state_disk(Path(scratch.name), arch, profile)
        vm.provision(arch, disk, root=root)
        listener.bind(("127.0.0.1", 0))
        listener.listen(1)
        listener.settimeout(30)
        args = vm.command(arch, disk, orbit=mode, scene=scene, audio_file=audio_file,
                          network=mode is None and initrd is not None,
                          resolution=resolution, test_port=listener.getsockname()[1], root=root,
                          accelerate=accelerate, cpus=resources[0] if resources else None,
                          memory_mib=resources[1] if resources else None)
        if terminal_fixture is not None:
            # The mock endpoint uses ordinary WA NAT. Linux clients have
            # no NIC. Only the optional fresh synthetic catalog is allowed.
            if (mode != "WA" or initrd is None or files not in (None, "mock-apps") or scratch is None or linux_online
                    or apps_online or linux_image is not None or "-chardev" in args or args.count("-netdev") != 1
                    or args[args.index("-netdev")+1] != "user,id=nat,ipv6=off"):
                raise ValueError("Expected isolated WA fixture with temporary home")
            volume = str(terminal_fixture.resolve()).replace(",", ",,")
            args[-2:-2] = ["-drive", "if=none,id=linux,format=raw,readonly=on,file=" + volume,
                           "-device", "virtio-blk-pci,drive=linux"]
        if apps_online and (linux_image is None or initrd is None or mode != "WA" or files != "public-apps"
                            or scratch is None or "-chardev" in args or "-net" in args or "-nic" in args
                            or args.count("-netdev") != 1 or args[args.index("-netdev")+1] != "user,id=nat,ipv6=off"):
            raise ValueError("Use only keyless WA with an isolated temporary file volume for networked app tests")
        if linux_online:
            if linux_image is None or initrd is None or mode != "WA":
                raise ValueError("Use a dedicated WA Linux initramfs for networked tests")
            from linux_guest import attach_online
            import wechat_profile
            home = disk.with_suffix(".test.qcow2")
            wechat_profile.provision(home)
            attach_online(args, linux_image, home)
            if apps_online:
                from linux_guest import attach_apps
                attach_apps(args)
        elif apps_online:
            from linux_guest import attach_apps
            attach_apps(args, linux_image)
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
        # File-card tests stay disconnected. The separate, opt-in public
        # download check may only attach a freshly paired temporary disk
        # to a production WA guest without a key port or test-site overlay.
        volumes = nullcontext()
        if files is not None:
            if files == "mock-media":
                if (mode not in (None, "WA") or initrd is None or args.count("-netdev")!=1 or "-chardev" in args
                        or args[args.index("-netdev")+1] != "user,id=nat,ipv6=off"
                        or linux_online or apps_online or linux_image or terminal_fixture or expand):
                    raise ValueError("Media tests require a temporary single-network base or WA fixture")
            elif files == "mock-apps":
                if terminal_fixture is None or args.count("-netdev") != 1:
                    raise ValueError("Expected a mock-only WA guest and offline Linux fixture")
            elif files == "public-apps":
                if not apps_online or args.count("-netdev") != (9 if linux_online else 8):
                    raise ValueError("Expected a keyless WA application test")
            elif files == "public-download":
                if (mode != "WA" or "-chardev" in args or "-net" in args or "-nic" in args
                        or args.count("-netdev") != (2 if linux_online else 1)
                        or args[args.index("-netdev")+1] != "user,id=nat,ipv6=off"
                        or (not linux_online and initrd is not None)):
                    raise ValueError("Expected a keyless WA download test")
            elif (files not in ("paired", "read-only", "absent", "replaced")
                    or "-netdev" in args or "-chardev" in args or args[args.index("-nic")+1] != "none"):
                raise ValueError("File tests require temporary storage and a disconnected guest")
            if files == "replaced":
                other = Path(scratch.name) / "substitute.img"
                vm.provision(arch, other, root=root)
                file_disk.create(other, arch, profile)
                volumes = file_disk.attached(args, other, arch, profile)
            elif files == "read-only":
                volume, uuid = file_disk.verify(disk, arch, profile)
                file_disk.append_drive(args, volume, uuid, read_only=True)
                volumes = file_disk.lease(disk)
            elif files != "absent":
                file_disk.verify(disk, arch, profile)
                volumes = file_disk.attached(args, disk, arch, profile)
        env = None
        if synthetic_audio:
            # Exercise the real virtio/ALSA path. SDL's disk driver never
            # falls through to a physical microphone or host speakers.
            if (mode not in (None, "WA") or initrd is None or audio_file or scratch is None
                    or "-chardev" in args or args.count("-netdev") != 1 or linux_online or apps_online):
                raise ValueError("Expected a private base or WA audio test")
            audio = args.index("-audiodev")+1
            if args[audio] != "none,id=sound":
                raise ValueError("Unexpected test sound backend")
            source = (Path(scratch.name)/"mic.raw").resolve()
            output = (Path(scratch.name)/"speaker.raw").resolve()
            env = dict(os.environ, SDL_AUDIODRIVER="disk", SDL_AUDIO_DRIVER="disk",
                       SDL_DISKAUDIOFILEIN=str(source), SDL_DISKAUDIOFILE=str(output),
                       SDL_AUDIO_DISK_INPUT_FILE=str(source), SDL_AUDIO_DISK_OUTPUT_FILE=str(output))
            args[audio] = ("sdl,id=sound,in.voices=1,in.frequency=48000,in.format=s16,in.channels=2,"
                           "out.frequency=48000,out.format=s16,out.channels=2")
        with volumes, path.open("wb") as log, subprocess.Popen(
                args, stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, bufsize=0, env=env) as process:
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
