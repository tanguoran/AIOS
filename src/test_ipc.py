"""Test the stream protocol independently of the human-facing Shell."""
import os
from pathlib import Path
import socket
import stat
import subprocess
import sys
import tempfile
import time
import unittest


class Protocol(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=Path("/tmp").resolve())
        self.addCleanup(tmp.cleanup)
        self.address = str(Path(tmp.name) / "core.sock")
        self.args = [executable, "--host", self.address, Path(tmp.name) / "objects"]
        self.start()

    def start(self):
        self.process = subprocess.Popen(self.args)
        self.addCleanup(self.stop, self.process)
        for _ in range(150):
            if self.process.poll() is not None:
                self.fail("Core exited during startup")
            with socket.socket(socket.AF_UNIX) as probe:
                if not probe.connect_ex(self.address):
                    return
            time.sleep(0.02)
        self.fail("Core startup timed out")

    @staticmethod
    def stop(process):
        if process.poll() is None:
            process.terminate()
        process.wait(timeout=3)

    def client(self):
        sock = socket.socket(socket.AF_UNIX)
        self.addCleanup(sock.close)
        sock.settimeout(3)
        sock.connect(self.address)
        stream = sock.makefile("rb")
        self.addCleanup(stream.close)
        return sock, stream

    def test_peer_and_framing(self):
        self.assertEqual(stat.S_IMODE(os.stat(self.address).st_mode), 0o600)
        sock, replies = self.client()
        sock.sendall(b"1 system.sta")
        sock.sendall(b"tus\n2 admin.stats\n3 system.poweroff\n4 no.such.method\n")
        expected = f"OK 1 pid={self.process.pid} uid={os.geteuid()} subscribers=0 storage=ready\n"
        self.assertEqual(replies.readline(), expected.encode())
        for line in [b"ERR 2 denied\n", b"ERR 3 denied\n", b"ERR 4 unknown\n"]:
            self.assertEqual(replies.readline(), line)
        for invalid in (b"x" * 513, b"1 object.put a bad\0value", b"0 system.status",
                        b"2147483648 system.status", b"2 object.put x \xed\xa0\x80"):
            sock.sendall(invalid + b"\n5 object.list\n")
            self.assertEqual(replies.readline(), b"ERR 0 invalid\n")
            self.assertEqual(replies.readline(), b"OK 5\n")

    def test_fanout_and_cleanup(self):
        writer, result = self.client()
        watch, events = self.client()
        watch.sendall(b"6 event.subscribe\n7 event.subscribe\n")
        self.assertEqual(events.readline(), b"OK 6\n")
        self.assertEqual(events.readline(), b"OK 7\n")
        writer.sendall(b"8 object.put ../bad x\n9 object.put note hello world\n")
        self.assertEqual(result.readline(), b"ERR 8 invalid\n")
        self.assertEqual(result.readline(), b"OK 9 note 1\n")
        self.assertEqual(events.readline(), b"EVENT 9 object.changed note 1\n")
        watch.sendall(b"10 event.unsubscribe\n")
        self.assertEqual(events.readline(), b"OK 10\n")
        writer.sendall(b"11 object.put note changed\n")
        self.assertEqual(result.readline(), b"OK 11 note 2\n")
        watch.sendall(b"12 event.subscribe\n")
        self.assertEqual(events.readline(), b"OK 12\n")
        writer.sendall(b"13 system.status\n")
        self.assertIn(b"subscribers=1 ", result.readline())
        events.close()
        watch.close()
        for _ in range(40):
            writer.sendall(b"14 system.status\n")
            if b"subscribers=0 " in result.readline():
                return
            time.sleep(0.01)
        self.fail("Subscription survived disconnect")

    def test_restart_and_revision(self):
        sock, replies = self.client()
        value = "phase 2 \u767d\u677f".encode()
        sock.sendall(b"31 object.put project " + value + b"\n")
        self.assertEqual(replies.readline(), b"OK 31 project 1\n")
        self.process.kill()
        self.process.wait(timeout=3)
        self.start()
        sock, replies = self.client()
        sock.sendall(b"32 object.get project\n33 object.put project next\n")
        self.assertEqual(replies.readline(), b"OK 32 project 1 " + value + b"\n")
        self.assertEqual(replies.readline(), b"OK 33 project 2\n")

    def test_alarm_isolation_and_recovery(self):
        sock, replies = self.client()
        sock.sendall(b"1 capability.list\n2 clock.alarm.get\n3 object.put clock.alarm 1 5\n"
                     b"4 object.put weekday 1 5\n5 clock.alarm.get\n6 object.list\n")
        self.assertEqual(len(replies.readline().split()[2:]), 10)
        self.assertEqual(replies.readline(), b"OK 2 0 0 420\n")
        self.assertEqual(replies.readline(), b"ERR 3 denied\n")
        self.assertEqual(replies.readline(), b"OK 4 weekday 1\n")
        self.assertEqual(replies.readline(), b"OK 5 0 0 420\n")
        self.assertEqual(replies.readline(), b"OK 6 weekday\n")
        sock.sendall(b"7 event.subscribe\n8 clock.alarm.set 0 1 1439\n9 object.get weekday\n")
        self.assertEqual(replies.readline(), b"OK 7\n")
        # General object subscribers must not receive private alarm updates.
        self.assertEqual(replies.readline(), b"OK 8 1 1 1439\n")
        self.assertEqual(replies.readline(), b"OK 9 weekday 1 1 5\n")
        self.process.kill()
        self.process.wait(timeout=3)
        self.start()
        sock, replies = self.client()
        sock.sendall(b"10 clock.alarm.get\n")
        self.assertEqual(replies.readline(), b"OK 10 1 1 1439\n")

    def test_alarm_conditional_update(self):
        first, left = self.client()
        second, right = self.client()
        for sock, replies in ((first, left), (second, right)):
            sock.sendall(b"1 clock.alarm.get\n")
            self.assertEqual(replies.readline(), b"OK 1 0 0 420\n")
        first.sendall(b"2 clock.alarm.set 0 1 0\n")
        self.assertEqual(left.readline(), b"OK 2 1 1 0\n")
        second.sendall(b"3 clock.alarm.set 0 0 30\n4 clock.alarm.get\n")
        self.assertEqual(right.readline(), b"ERR 3 conflict\n")
        self.assertEqual(right.readline(), b"OK 4 1 1 0\n")
        first.sendall(b"2 clock.alarm.set 0 1 0\n5 clock.alarm.set 1 0 30\n")
        self.assertEqual(left.readline(), b"ERR 2 conflict\n")
        self.assertEqual(left.readline(), b"OK 5 2 0 30\n")

    def test_alarm_invalid_and_corrupt(self):
        sock, replies = self.client()
        for args in (b"", b"0 1", b"0 2 420", b"0 0 -1", b"0 1 1440", b"0 1 5 ",
                     b"0 1 42s", b"4294967296 1 0", b"0 1 420 confirmed"):
            sock.sendall(b"1 clock.alarm.set " + args + b"\n")
            self.assertEqual(replies.readline(), b"ERR 1 invalid\n")
        sock.sendall(b"2 clock.alarm.get extra\n3 clock.alarm.set 0 1 420\n")
        self.assertEqual(replies.readline(), b"ERR 2 invalid\n")
        self.assertEqual(replies.readline(), b"OK 3 1 1 420\n")
        record, = (self.args[-1] / "alarms").iterdir()
        record.write_bytes(b"truncated")
        sock.sendall(b"4 clock.alarm.get\n5 clock.alarm.set 1 0 0\n")
        self.assertEqual(replies.readline(), b"ERR 4 corrupt\n")
        self.assertEqual(replies.readline(), b"ERR 5 corrupt\n")
        self.assertEqual(record.read_bytes(), b"truncated")


if __name__ == "__main__":
    executable = Path(sys.argv.pop(1)).resolve()
    unittest.main()
