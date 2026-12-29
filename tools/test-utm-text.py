"""Exercise the text relay offline using a private Unix socket pair."""
from contextlib import redirect_stdout
import importlib.util
import io
import os
from pathlib import Path
import select
import socket
import unittest
from unittest.mock import patch


spec = importlib.util.spec_from_file_location("utm_canvas02", Path(__file__).with_name("utm-canvas02.py"))
relay = importlib.util.module_from_spec(spec)
spec.loader.exec_module(relay)


class QuestionTest(unittest.TestCase):
    def test_argument_byte_limit(self):
        # A non-ASCII sample distinguishes byte limits from character counts
        # and verifies that the transport does not inflate Unicode text.
        text = "问" * 21842 + "??"
        packet = relay.encode_arguments({"q": text})
        self.assertEqual(len(packet), 65536)
        self.assertEqual(packet, ('{"q":"' + text + '"}').encode("utf-8"))
        with self.assertRaises(SystemExit):
            relay.encode_arguments({"q": text + "?"})

    def test_timeout_bounds(self):
        for value in (500, 90000, 120000, 180000, 300000):
            self.assertEqual(relay.timeout_line(value), f"ai timeout {value}")
        for value in (-1, 499, 300001):
            with self.assertRaises(SystemExit):
                relay.timeout_line(value)

    def test_utf8_byte_limit(self):
        question = "问" * 1363 + "?"
        self.assertEqual(len(question.encode("utf-8")), 4090)
        self.assertEqual(relay.question_line(question), "ask " + question)
        with self.assertRaises(SystemExit):
            relay.question_line(question + "?")

    def test_single_printable_line(self):
        for value in ("", "   ", "前\n后", "前\r后", "问\r\n", "问\x00", "问\t答"):
            with self.subTest(value=value), self.assertRaises(SystemExit):
                relay.question_line(value)

    def test_recovery_command_is_explicit(self):
        text = "问" * 1358 + "?"
        command = "ai verify-recovery " + text
        self.assertEqual(relay.question_line(text, verify_recovery=True), command)
        for invalid in ("", text + "?", "问\nai off"):
            with self.assertRaises(SystemExit):
                relay.question_line(invalid, verify_recovery=True)
        self.assertEqual(relay.question_line("ai verify-recovery test"), "ask ai verify-recovery test")


class RelayTest(unittest.TestCase):
    def setUp(self):
        self.host, self.guest = socket.socketpair()
        self.addCleanup(self.host.close)
        self.addCleanup(self.guest.close)
        self.line = relay.question_line("今天  为什么下雨？")
        self.expected = "ask 今天  为什么下雨？\n".encode("utf-8")
        # Poll the real sockets without waiting for the production deadline.
        poll = select.select
        fast = patch.object(relay.select, "select", lambda r, w, x, timeout: poll(r, w, x, 0))
        fast.start()
        self.addCleanup(fast.stop)

    def check_wire(self, expected):
        self.host.shutdown(socket.SHUT_WR)
        with self.guest.makefile("rb") as stream:
            self.assertEqual(stream.read(), expected)

    def test_fragmented_utf8_echo_and_final_prompt(self):
        self.guest.sendall((self.line + "\r\n空气湿润。\r\nAI done. tools=0\r\nAIOS > ").encode("utf-8"))
        output = io.StringIO()
        # One byte per read splits both multibyte characters and the prompt.
        read = os.read
        with patch.object(relay.os, "read", lambda fd, size: read(fd, 1)), \
                patch.object(relay.os, "write", wraps=os.write) as write, redirect_stdout(output):
            relay.shell_line(self.host.fileno(), self.line)
            write.assert_called_once_with(self.host.fileno(), self.expected)
        self.check_wire(self.expected)
        self.assertEqual(output.getvalue(), "空气湿润。\nAI done. tools=0\n")

    def test_timeout_without_replay(self):
        self.guest.sendall(b"Partial answer\r\nAIOS >")
        with self.assertRaises(SystemExit):
            relay.shell_line(self.host.fileno(), self.line)
        self.check_wire(self.expected)

    def test_recovery_timeout_without_replay(self):
        line = relay.question_line("test", verify_recovery=True)
        self.guest.sendall(b"[canvas_apply committed]")
        with patch.object(relay.time, "monotonic", side_effect=(0, 136, 616)), self.assertRaises(SystemExit):
            relay.shell_line(self.host.fileno(), line)
        # The receipt is consumed after the old deadline, before the new one.
        self.assertFalse(select.select([self.host], [], [], 0)[0])
        self.check_wire(b"ai verify-recovery test\n")

    def test_short_write_without_replay(self):
        write = os.write
        with patch.object(relay.os, "write", side_effect=lambda fd, data: write(fd, data[:5])) as attempt:
            with self.assertRaises(SystemExit):
                relay.shell_line(self.host.fileno(), self.line)
            attempt.assert_called_once_with(self.host.fileno(), self.expected)
        self.check_wire(self.expected[:5])

    def test_eof_without_replay(self):
        self.guest.sendall(b"Partial answer\r\n")
        self.guest.shutdown(socket.SHUT_WR)
        with self.assertRaises(SystemExit):
            relay.shell_line(self.host.fileno(), self.line)
        self.check_wire(self.expected)


if __name__ == "__main__":
    unittest.main()
