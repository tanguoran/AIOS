"""Offline tests of the daily launcher. Never read a real credential or invoke UTM."""
from contextlib import redirect_stdout
import fcntl
import io
import os
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import MagicMock, call, patch

import ai_start as start


class LauncherTests(unittest.TestCase):
    def setUp(self):
        self.guest = MagicMock()
        self.guest.path = Path("out/AIOS-OrbitMediaA.utm")
        self.guest.title = "AIOS"
        self.guest.checked.return_value = "UUID"
        self.addCleanup(os.chdir, Path.cwd())
        self.output = redirect_stdout(io.StringIO())
        self.output.__enter__()
        self.addCleanup(self.output.__exit__, None, None, None)

    def test_fixed_target_and_check_only(self):
        with patch.object(start, "Guest", return_value=self.guest) as constructor, \
                patch.object(Path, "is_dir", return_value=True), \
                patch.object(sys, "argv", ["ai.command", "--check"]), \
                patch.object(start, "control") as control:
            start.main()
        constructor.assert_called_once_with("WA", scene=True, media=True)
        self.guest.connect.assert_called_once_with(True)
        control.assert_not_called()

    def test_double_click_exclusion(self):
        with Path(start.__file__).open("rb") as held, patch.object(start, "launch") as launch, \
                patch.object(sys, "argv", ["ai.command"]):
            fcntl.flock(held, fcntl.LOCK_EX | fcntl.LOCK_NB)
            start.main()
            launch.assert_not_called()

    def test_register_once_then_wait_for_boot(self):
        with patch.object(start, "control", side_effect=[
                "unregistered", "unregistered", "starting", "starting", "started"]) as control, \
                patch("subprocess.run") as register, patch("time.sleep"):
            start.ensure_started(self.guest, "UUID")
        register.assert_called_once_with(
            ["/usr/bin/open", "-a", "UTM", str(self.guest.path.resolve())], check=True, timeout=15)
        self.assertEqual([item.args[2] for item in control.call_args_list],
                         [True, True, True, False, False])

    def test_fail_closed(self):
        for state in ("mismatch", "stopping", "paused", "unknown", "stopped"):
            with patch.object(start, "control", return_value=state), \
                    patch.object(Path, "is_dir", return_value=True), self.assertRaises(SystemExit):
                start.launch(self.guest, False)
        self.guest.connect.assert_not_called()

    def test_initial_start_and_repeat(self):
        with patch.object(Path, "is_dir", return_value=True), \
                patch.object(start, "control", side_effect=["starting", "started", "started"]), \
                patch("time.sleep"), patch.object(start, "wait_for_canvas"), \
                patch.object(start, "session_status", side_effect=[
                    (False, False), (True, True), (True, True)]):
            start.launch(self.guest, False)
            start.launch(self.guest, False)
        self.guest.connect.assert_called_once_with(False)

    def test_only_hello_may_retry(self):
        with patch.object(start.ORBIT["auth"], "exchange", side_effect=[SystemExit(), None]) as hello, \
                patch("time.sleep"):
            start.wait_for_canvas(self.guest)
        fd = self.guest.port.return_value.__enter__.return_value
        self.assertEqual(hello.call_args_list, [call(fd, b"AIOS-HELLO\n", b"AIOS-READY\n")] * 2)
        with patch.object(Path, "is_dir", return_value=True), patch.object(start, "ensure_started"), \
                patch.object(start, "wait_for_canvas"), \
                patch.object(start, "session_status", return_value=(False, True)), \
                self.assertRaises(SystemExit):
            self.guest.connect.side_effect = SystemExit("no acknowledgement")
            start.launch(self.guest, False)
        self.guest.connect.assert_called_once_with(False)

    def test_unambiguous_status_only(self):
        reply = (b"ai status\r\nnet=ready ip=10.0.2.15 cloud=off key=missing "
                 b"model=deepseek-flash endpoint=https://api.deepseek.com timeout_ms=90000\r\n")
        with patch.object(start.ORBIT["canvas"], "shell_reply") as receive:
            receive.return_value = reply
            self.assertEqual(start.session_status(self.guest), (False, True))
            receive.return_value = reply.replace(b"off key=missing", b"on key=loaded")
            self.assertEqual(start.session_status(self.guest), (True, True))
            for invalid in (b"Busy.", reply * 2, reply.replace(b"missing", b"clearing"),
                            reply.replace(b"missing", b"loaded"), reply + b" turn=active"):
                receive.return_value = invalid
                with self.assertRaises(SystemExit):
                    start.session_status(self.guest)

    def test_executable_from_another_directory(self):
        result = subprocess.run([start.ROOT / "ai.command", "--help"], cwd=start.ROOT.parent,
                                check=True, text=True, capture_output=True)
        self.assertIn("--check", result.stdout)


if __name__ == "__main__":
    unittest.main()
