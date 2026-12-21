"""Exercise the private QEMU port using disposable data and a random test value."""
import argparse
import asyncio
from contextlib import suppress
from pathlib import Path
import secrets
import tempfile

import deepseek
import vm
import win_key


async def exercise(arch, directory, orbit=None):
    root = vm.verify(arch, orbit=bool(orbit))
    disk = directory / "test.img"
    vm.provision(arch, disk, root=root)
    path = directory / "test.dpapi"
    # Exercise the full accepted length, including fragmented pipe writes.
    key = b"sk-" + secrets.token_hex(127)[:253].encode()
    win_key.save(path, key)

    connected = asyncio.get_running_loop().create_future()

    def accept(reader, writer):
        if connected.done():
            writer.close()
        else:
            connected.set_result((reader, writer))

    # Only the ordinary console goes to the ephemeral test socket. Key I/O
    # uses the same isolated stdin/stdout pipes as the interactive launcher.
    server = await asyncio.start_server(accept, "127.0.0.1", 0)
    async with server:
        port = server.sockets[0].getsockname()[1]
        args = vm.command(arch, disk, deepseek=True, orbit=orbit, resolution=(1920, 1080),
                          root=root, accelerate=True)
        if orbit:
            args[args.index("-audiodev") + 1] = "none,id=sound"
        args[args.index("-display") + 1] = "none"
        args[args.index("-serial") + 1] = f"tcp:127.0.0.1:{port}"
        guest = await asyncio.create_subprocess_exec(
            *args, stdin=asyncio.subprocess.PIPE, stdout=asyncio.subprocess.PIPE,
            stderr=asyncio.subprocess.PIPE, limit=256)
        try:
            reader, writer = await asyncio.wait_for(connected, 12)
            server.close()

            async def send(line):
                for byte in (line + "\n").encode():
                    writer.write(bytes([byte]))
                    await writer.drain()
                    await asyncio.sleep(.035)

            async def expect(token):
                data = await asyncio.wait_for(reader.readuntil(token), 35)
                if key in data:
                    raise RuntimeError("Test value leaked into the console")
                return data

            await deepseek.activate(guest.stdout, guest.stdin, path)
            print("PASS", arch, "private channel acknowledged", flush=True)
            await send("ai status")
            reply = await expect(b"model=deepseek-flash endpoint=https://api.deepseek.com ")
            if b"net=ready" not in reply or b"cloud=on key=loaded" not in reply:
                raise RuntimeError("Unexpected session state")
            if orbit:
                await send("ai orbit status")
                await expect(f"Orbit mode={orbit[-1]} ".encode())
                await expect(b"actions=0")
                print("PASS", arch, orbit, "no automatic navigation", flush=True)
            await send("ai off")
            await expect(b"Cloud off. Key and history cleared.")
            await asyncio.sleep(.6)
            await send("ai status")
            await expect(b"cloud=off key=missing")
            await send("poweroff")
            await expect(b"Powering off...")
            code = await asyncio.wait_for(guest.wait(), 25)
            diagnostics = await guest.stderr.read()
            if key in diagnostics:
                raise RuntimeError("Test value leaked into diagnostics")
            if code:
                raise RuntimeError(f"QEMU failed after poweroff (exit {code:#x})")
            writer.close()
            # On Windows QEMU can reset the serial TCP socket at clean exit.
            with suppress(ConnectionResetError):
                await writer.wait_closed()
            print("PASS", arch, "network, Flash, key cleared, shutdown", flush=True)
        finally:
            if guest.returncode is None:
                guest.terminate()
                await guest.wait()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("targets", nargs="*")
    parser.add_argument("--orbit", choices=("A", "B", "WA", "WB"))
    args = parser.parse_args()
    for target in args.targets or vm.ARCHES:
        if target not in vm.ARCHES:
            parser.error("Unsupported architecture")
        with tempfile.TemporaryDirectory(dir="build") as tmp:
            asyncio.run(exercise(target, Path(tmp), args.orbit))
