"""Opt-in WeChat login screen and Orbit HTTPS, with disposable disks only.

No real credentials, QR decoding, file export, model questions or account login.
"""
import asyncio
from pathlib import Path
import secrets
from unittest.mock import patch
import tempfile
import time

from dock_test import Lab, key, probe_image, region, until
from cloud_fixture import require
import file_disk
import linux_guest
import orbit_public_test as web
from orbit_test_vm import frame, guest
import vm
import wechat_profile


def login_pattern(desk, box):
    # Reject the empty, loading and offline forms. Look only for the density
    # of a two-dimensional black/white pattern in the center of the login
    # surface. The test never decodes or writes a login image to disk.
    x, y, w, h = box
    u = desk.u
    width, height = round(w*.64*u), round(h*.46*u)
    rgb = region(frame(desk.m), desk.m.width, round((x+.18*w)*u),
                 round((y+.27*h)*u), width, height)
    bw = rgb[::3].translate(bytes(1 if n < 75 else 0 for n in range(256)))
    dense_rows = sum(bw[i:i+width].count(b"\0\1") >= 8 for i in range(0, len(bw), width))
    dense_cols = sum(bw[i::width].count(b"\0\1") >= 8 for i in range(width))
    return (width*height*.12 < bw.count(1) < width*height*.7
            and dense_rows > height*.35 and dense_cols > width*.35)


def check_stop(serial):
    log = serial.path.read_bytes()
    start = log.index(b"Powering off...")
    unmount = log.index(b"LINUX profile unmounted app=wechat", start)
    require(b"LINUX profile stop timeout" not in log and b"EXT4-fs error" not in log
            and unmount < log.index(b"AIOS: object volume read-only", start), "Profile shutdown failed")
    require(b"evdev overrun" not in log and b"Kernel panic" not in log, "Guest input or shutdown fault")


async def key_port(arch, folder, root, boot, linux, *, desktop=False):
    """Boot the production key-port device topology with synthetic bytes only."""
    profile = "WA" if desktop else "linux-online"
    disk = file_disk.state_disk(folder / "key-test", arch, profile)
    vm.provision(arch, disk, root=root)
    file_disk.create(disk, arch, profile)
    args = vm.command(arch, disk, orbit="WA", root=root, cpus=4,
                      memory_mib=6144, accelerate=True, deepseek=True)
    if desktop:
        require(linux_guest.reuse(arch, root, args), "Daily WA did not reuse the Linux runtime")
    else:
        home = folder / "key-test.qcow2"
        wechat_profile.provision(home)
        args[args.index("-initrd")+1] = boot
        linux_guest.attach_online(args, linux, home)
        linux_guest.attach_apps(args)
    with file_disk.attached(args, disk, arch, profile):
        await run_key_port(arch, folder, args, profile)


async def run_key_port(arch, folder, args, profile):
    import deepseek
    # Keep QEMU's dedicated stdio channel for the *real* activation code.
    # The console is separate, connected only to this harness on localhost.
    ready = asyncio.get_running_loop().create_future()

    def accept(reader, writer):
        if ready.done():
            writer.close()
        else:
            ready.set_result((reader, writer))

    server = await asyncio.start_server(accept, "127.0.0.1", 0)
    async with server:
        args[args.index("-display")+1] = "none"
        args[args.index("-serial")+1] = f"tcp:127.0.0.1:{server.sockets[0].getsockname()[1]}"
        args[args.index("-audiodev")+1] = "none,id=sound"
        # Mirror the real network profile. With restricted SLIRP the guest
        # stays in net=connecting and correctly withholds the key port.
        proc = await asyncio.create_subprocess_exec(*args, stdin=asyncio.subprocess.PIPE,
                    stdout=asyncio.subprocess.PIPE, stderr=asyncio.subprocess.DEVNULL)
        try:
            reader, writer = await asyncio.wait_for(ready, 30)
            server.close()
            fake = b"sk-" + secrets.token_hex(24).encode()
            with patch.object(deepseek.win_key, "load", return_value=fake) as loader:
                await deepseek.activate(proc.stdout, proc.stdin, folder / "synthetic")
                loader.assert_called_once()
            transcript = bytearray(await asyncio.wait_for(reader.readuntil(b"AIOS > "), 30))

            async def command(line, until=b"AIOS > "):
                for value in line+b"\n":
                    writer.write(bytes([value]))
                    await writer.drain()
                    await asyncio.sleep(.025)
                data = await asyncio.wait_for(reader.readuntil(until), 35)
                transcript.extend(data)
                return data

            status = await command(b"ai status")
            require(b"cloud=on key=loaded model=deepseek-flash" in status
                    and b"turns=0" in status, "Missing key handshake or unexpected turn")
            await command(b"ai off")
            require(b"cloud=off key=missing" in await command(b"ai status"), "Credential not cleared")
            require(b"Files state=ready" in await command(b"files status"), "Missing paired volume")
            await command(b"poweroff", b"Powering off...")
            # Windows QEMU resets the console socket on exit. Read the
            # kernel shutdown marker instead of depending on a clean EOF.
            transcript.extend(await asyncio.wait_for(reader.readuntil(b"Power down"), 40))
            writer.close()
            require(await asyncio.wait_for(proc.wait(), 10) == 0 and fake not in transcript
                    and (b"LINUX profile unmounted app=wechat" in transcript) == (profile == "linux-online")
                    and b"LINUX ready app=terminal" in transcript and b"APPS installer ready" in transcript
                    and b"LINUX process app=" not in transcript
                    and b"AIOS: object volume read-only" in transcript, "Key-port shutdown failed")
        finally:
            if proc.returncode is None:
                proc.kill()
                await proc.wait()
    print("PASS", arch, profile, "synthetic key, Files, installer and terminal, no auto-launch, ai off", flush=True)


def test(arch):
    root, boot, linux = linux_guest.artifacts(arch)
    scratch = tempfile.TemporaryDirectory(dir="build")
    with scratch as tmp:
        folder = Path(tmp)
        asyncio.run(key_port(arch, folder, root, boot, linux, desktop=True))
        asyncio.run(key_port(arch, folder, root, boot, linux))
        objects = file_disk.state_disk(folder, arch, "linux-online")
        vm.provision(arch, objects, root=root)
        file_disk.create(objects, arch, "linux-online")
        probe = probe_image(arch, boot, folder, "profile")
        for turn in ("written", "restored"):
            with guest(arch, "WA", scratch=scratch, initrd=probe, linux_image=linux,
                       linux_online=True, apps_online=True, files="public-apps",
                       host_cursor=True, resources=(6, 8192),
                       accelerate=True, logs=folder / turn) as (_, monitor, serial):
                serial.wait("TEST GTK ephemeral offline", timeout=30)
                serial.wait("APPS installer ready", timeout=30)
                serial.wait(f"TEST independent network and home app=terminal {turn}", timeout=30)
                # Empty slots wait for an explicit launch without a compositor or HOME.
                require(b"TEST independent network and home app=app" not in serial.path.read_bytes(),
                        "An unused application slot started during boot")
                result = "written" if turn == "written" else "restored with application files"
                serial.wait("TEST WeChat independent network, profile " + result, timeout=15)
                desk = Lab(monitor, serial)
                web.check_off(serial)
                if turn == "written":
                    _, box = desk.wechat()
                    until(lambda: login_pattern(desk, box), "Missing online WeChat login pattern", 40)
                    print("PASS", arch, "Wayland WeChat login pattern (not decoded)", flush=True)
                    key(monitor, "f1")
                    time.sleep(1.2)
                    serial.command("ai orbit status", "window=visible")
                    web.visit(serial, monitor, 1, "example.org", 0, frame(monitor))
                    require(b"LINUX unmapped app=wechat" not in desk.log(), "Lost WeChat while browsing")
                    web.check_off(serial)
                else:
                    desk.quiet()
                    require(b"actions=0" in serial.command("ai orbit status", "AIOS > "),
                            "Orbit navigated automatically at reboot")
            check_stop(serial)
            if turn == "written":
                require(b"LINUX exit app=wechat code=0" in desk.log(), "Client failed to exit normally")
    print("PASS", arch, "isolated network, simultaneous HTTPS, unmount, cold reboot and stable home", flush=True)
