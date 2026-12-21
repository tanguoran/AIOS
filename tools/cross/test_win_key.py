"""Exercise the Windows key store with disposable credentials and local files."""
import getpass
import io
import os
from pathlib import Path
import secrets
import sys
import tempfile
import unittest
from unittest.mock import patch
import warnings

if __package__:
    from . import win_key
else:
    import win_key


@unittest.skipUnless(os.name == "nt", "Windows DPAPI and console input")
class WindowsKeyTests(unittest.TestCase):
    def setUp(self):
        build = Path(__file__).resolve().parents[2] / "build"
        build.mkdir(exist_ok=True)
        temporary = tempfile.TemporaryDirectory(dir=build)
        self.addCleanup(temporary.cleanup)
        self.path = Path(temporary.name) / "private" / "test.bin"
        self.key = b"sk-" + secrets.token_hex(24).encode()

    def test_protect_replace_forget(self):
        with self.assertRaises(FileNotFoundError):
            win_key.load(self.path)
        for key in (self.key, b"sk-" + b"x" * 253):
            win_key.save(self.path, key)
            self.assertNotIn(key, self.path.read_bytes())
            self.assertEqual(win_key.load(self.path), key)
            self.assertEqual(list(self.path.parent.iterdir()), [self.path])
        win_key.forget(self.path)
        win_key.forget(self.path)
        self.assertFalse(self.path.exists())

    def test_reject_corrupt_data_without_rewriting(self):
        win_key.save(self.path, self.key)
        blob = self.path.read_bytes()
        for data in (b"", b"x" * 4097, self.key, blob[:-1], blob[:-1] + bytes([blob[-1] ^ 1])):
            self.path.write_bytes(data)
            with self.assertRaises(ValueError) as failure:
                win_key.load(self.path)
            self.assertNotIn(self.key.decode(), str(failure.exception))
            self.assertEqual(data, self.path.read_bytes())

    def test_invalid_or_failed_update_keeps_previous_key(self):
        win_key.save(self.path, self.key)
        for invalid in (b"", b"sk-", b"other", self.key + b"\n", self.key + b" ",
                        self.key + b"\0", self.key + b"\xff", b"sk-" + b"x" * 254):
            with self.assertRaises(ValueError) as failure:
                win_key.save(self.path, invalid)
            self.assertNotIn(self.key.decode(), str(failure.exception))
        with patch.object(Path, "replace", side_effect=PermissionError):
            with self.assertRaises(PermissionError):
                win_key.save(self.path, b"sk-" + secrets.token_hex().encode())
        self.assertEqual(win_key.load(self.path), self.key)

    def test_reject_redirected_input(self):
        with patch.object(sys, "stdin", io.StringIO()), patch.object(getpass, "getpass") as read:
            with self.assertRaises(RuntimeError):
                win_key.prompt()
            read.assert_not_called()

    def test_hidden_prompt_and_cancel(self):
        def fallback(*args):
            warnings.warn("echo fallback", getpass.GetPassWarning)

        console = io.StringIO()
        with patch.multiple(sys, stdin=console, __stdin__=console), \
                patch.object(console, "isatty", return_value=True), \
                patch.object(getpass, "getpass") as read:
            read.return_value = self.key.decode()
            self.assertEqual(win_key.prompt(), self.key)
            read.return_value = ""
            with self.assertRaises(KeyboardInterrupt):
                win_key.prompt()
            read.side_effect = fallback
            with self.assertRaises(RuntimeError):
                win_key.prompt()


if __name__ == "__main__":
    unittest.main()
