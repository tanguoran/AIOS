"""Native end-to-end tests of the Shell process and its IPC connection to Core."""

import os
from pathlib import Path
import platform
import select
import socket
import subprocess
import sys
import tempfile
import time
import unittest


PROMPT = b"AIOS > "
WELCOME = b"Welcome to AIOS v0.0.6\n" + PROMPT
VERSION = b"AIOS v0.0.6\n" + PROMPT


def stop(process):
    if process.poll() is None:
        process.kill()
    process.wait(timeout=3)
    for stream in (process.stdout, process.stdin):
        if stream:
            stream.close()


class ShellTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=Path("/tmp").resolve())
        self.addCleanup(tmp.cleanup)
        self.base = Path(tmp.name)
        self.path = self.base / "core.sock"
        self.argv = [shell, "--host", self.path]

    def start_core(self):
        process = subprocess.Popen([core, "--host", self.path, self.base / "objects"])
        self.addCleanup(stop, process)
        return process

    def interact(self, data):
        result = subprocess.run(self.argv, input=data, capture_output=True, check=True, timeout=6)
        self.assertEqual(result.stderr, b"")
        self.assertTrue(result.stdout.startswith(WELCOME), result.stdout)
        return result.stdout[len(WELCOME):]

    def start_client(self):
        client = subprocess.Popen(self.argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE, bufsize=0)
        self.addCleanup(stop, client)
        self.assertEqual(self.read_prompt(client), WELCOME)
        return client

    def read_prompt(self, client):
        deadline = time.monotonic() + 6
        data = b""
        while not data.endswith(PROMPT):
            remaining = deadline - time.monotonic()
            self.assertGreater(remaining, 0, data)
            self.assertTrue(select.select([client.stdout], [], [], remaining)[0], data)
            chunk = os.read(client.stdout.fileno(), 4096)
            self.assertTrue(chunk, data)
            data += chunk
        return data

    def test_local_commands(self):
        self.assertEqual(
            self.interact(b"help\n \tversion  \r\nclear\n\n"),
            b"Commands: help version status uptime clear reboot poweroff\n"
            b"          caps | put KEY VALUE | get KEY | list | watch | unwatch | admin\n"
            + PROMPT + VERSION + b"\x1b[2J\x1b[H" + PROMPT * 2,
        )
        self.assertRegex(self.interact(b"uptime\n"), rb"^Uptime: [0-9]+ s\nAIOS > $")
        for line in (b"sh", b"version; ls", b"poweroff\x00x", b"\xff"):
            with self.subTest(line=line):
                self.assertEqual(
                    self.interact(line + b"\nversion\n"),
                    b"Unknown command. Type 'help'.\n" + PROMPT + VERSION,
                )

    def test_bounds_and_eof(self):
        for length in (294, 1024 * 1024):
            self.assertEqual(
                self.interact(b"poweroff".ljust(length) + b"\nversion\n"),
                b"Command too long.\n" + PROMPT + VERSION,
            )
        self.assertEqual(self.interact(b"poweroff"), b"")
        self.start_core()
        key = b"k" * 32
        value = b"x" * 256
        self.assertEqual(
            self.interact(b"put " + key + b" " + value + b"\nget " + key + b"\n"),
            b"OK 1 " + key + b" 1\n" + PROMPT + b"OK 2 " + key + b" 1 " + value + b"\n" + PROMPT,
        )
        for value in (b"x\x00y", b"\x1b[2J", b"\xff"):
            self.assertEqual(self.interact(b"put k " + value + b"\n"), b"Expected printable UTF-8.\n" + PROMPT)

    def test_ask_stays_local_and_preserves_core_requests(self):
        self.start_core()
        unavailable = b"Canvas questions unavailable.\n" + PROMPT
        self.assertEqual(
            self.interact(b"watch\nask poweroff\nask put secret text\nlist\nunwatch\n"),
            b"OK 1\n" + PROMPT + unavailable * 2 + b"OK 2\n" + PROMPT + b"OK 3\n" + PROMPT,
        )
        self.assertEqual(self.interact(b"ask   \n"), b"Usage: ask TEXT\n" + PROMPT)
        text = "\u767d".encode() * 85
        self.assertEqual(self.interact(b"ask " + text + b"?\n"), unavailable)
        self.assertEqual(self.interact(b"ask " + text + b"??\n"), b"Question too long.\n" + PROMPT)
        for value in (b"hi\x00x", b"hi\x1b[2J", b"\xff"):
            self.assertEqual(self.interact(b"ask " + value + b"\n"), b"Expected printable UTF-8.\n" + PROMPT)

    def test_process_and_permissions(self):
        daemon = self.start_core()
        client = self.start_client()
        client.stdin.write(b"status\n")
        expected = (
            f"Core: running\nKernel: {platform.system()} {platform.release()}\n"
            f"Architecture: {platform.machine()}\nShell PID: {client.pid}\n"
            f"OK 1 pid={daemon.pid} uid={os.geteuid()} subscribers=0 storage=ready\n"
        ).encode()
        self.assertEqual(self.read_prompt(client), expected + PROMPT)
        capabilities = self.interact(b"caps\n")
        for name in (b"object.put", b"event.subscribe", b"system.status"):
            self.assertIn(name, capabilities.split())
        self.assertEqual(
            self.interact(b"admin\nreboot\npoweroff\n"),
            b"".join(f"ERR {i} denied\n".encode() + PROMPT for i in (1, 2, 3)),
        )

    def test_inline_events(self):
        self.start_core()
        self.assertEqual(
            self.interact("watch\nput demo \u4f60\u597d AIOS\nget demo\nlist\nunwatch\nput demo next\n".encode()),
            "OK 1\nAIOS > EVENT 2 object.changed demo 1\nOK 2 demo 1\nAIOS > "
            "OK 3 demo 1 \u4f60\u597d AIOS\nAIOS > OK 4 demo\nAIOS > OK 5\nAIOS > OK 6 demo 2\nAIOS > ".encode(),
        )

    def test_idle_events_and_reconnect(self):
        daemon = self.start_core()
        observer = self.start_client()
        observer.stdin.write(b"watch\n")
        self.assertEqual(self.read_prompt(observer), b"OK 1\n" + PROMPT)
        self.assertEqual(self.interact(b"put demo shared\n"), b"OK 1 demo 1\n" + PROMPT)
        self.assertEqual(self.read_prompt(observer), b"\nEVENT 1 object.changed demo 1\n" + PROMPT)
        daemon.terminate()
        daemon.wait(timeout=3)
        self.assertIn(b"Subscriptions lost.", self.read_prompt(observer))
        observer.stdin.write(b"get demo\n")
        self.start_core()
        self.assertEqual(self.read_prompt(observer), b"OK 2 demo 1 shared\n" + PROMPT)
        observer.stdin.write(b"status\n")
        self.assertIn(b"subscribers=0", self.read_prompt(observer))

    def test_multichunk_list_reply(self):
        self.start_core()
        keys = [f"key{i:029d}".encode() for i in range(64)]
        writes = b"".join(b"put " + key + b" x\n" for key in keys)
        result = self.interact(writes + b"list\n")
        self.assertTrue(result.endswith(b"OK 65 " + b" ".join(keys) + b"\n" + PROMPT))

    def test_reject_unmatched_or_unsafe_reply(self):
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
            listener.bind(str(self.path))
            listener.listen(1)
            listener.settimeout(3)
            client = self.start_client()
            for request_id, reply in [(1, b"OK 11\n"), (2, b"OK 2 \x1b[2J\n")]:
                client.stdin.write(b"list\n")
                with listener.accept()[0] as peer:
                    peer.settimeout(3)
                    with peer.makefile("rb") as stream:
                        self.assertEqual(stream.readline(), f"{request_id} object.list\n".encode())
                        peer.sendall(reply)
                        data = self.read_prompt(client)
                        self.assertIn(b"Outcome unknown.", data)
                        self.assertNotIn(reply, data)

    def test_timeout_does_not_replay_put(self):
        # A silent peer simulates a committed write with a missing reply.
        with socket.socket(socket.AF_UNIX, socket.SOCK_STREAM) as listener:
            listener.bind(str(self.path))
            listener.listen(2)
            listener.settimeout(3)
            client = self.start_client()
            client.stdin.write(b"put sample once\n")
            with listener.accept()[0] as peer:
                peer.settimeout(3)
                with peer.makefile("rb") as stream:
                    self.assertEqual(stream.readline(), b"1 object.put sample once\n")
                    self.assertIn(b"Outcome unknown.", self.read_prompt(client))
                    self.assertEqual(stream.read(), b"")
            self.assertFalse(select.select([listener], [], [], 0)[0])
            client.stdin.write(b"version\n")
            self.assertEqual(self.read_prompt(client), VERSION)


if __name__ == "__main__":
    core = Path(sys.argv.pop(1)).resolve()
    shell = Path(sys.argv.pop(1)).resolve()
    unittest.main()
