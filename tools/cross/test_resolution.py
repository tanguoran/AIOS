"""Resolution parsing, VM arguments and local preferences without starting QEMU."""
from contextlib import ExitStack, redirect_stderr, redirect_stdout
import hashlib
import os
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

if __package__:
    from . import vm
else:
    import vm


class ResolutionParser(unittest.TestCase):
    def test_default_and_bounds(self):
        self.assertEqual(vm.DEFAULT_RESOLUTION, (1280, 800))
        for text, expected in (("800x600", (800, 600)), ("3840X2160", (3840, 2160)),
                               (" 1600 × 900 ", (1600, 900)), ("1920 x 1080", (1920, 1080))):
            with self.subTest(text=text):
                self.assertEqual(vm.parse_resolution(text), expected)

    def test_invalid_values(self):
        for text in ("", "x800", "1280x", "1280:800", "1280.5x800", "-1280x800",
                     "799x800", "3841x800", "1280x599", "1280x2161", "1280x800-32",
                     "1280x800,edid=off", "1280x800 aios.net=1"):
            with self.subTest(text=text), self.assertRaises(ValueError):
                vm.parse_resolution(text)


class ResolutionLauncher(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        # Keep atomic settings replacements on the project volume on Windows.
        sandbox = tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent)
        self.root = Path(stack.enter_context(sandbox))
        stack.enter_context(patch.multiple(vm, PROJECT=self.root, HERE=self.root,
                                           STANDALONE=False))
        self.verify = stack.enter_context(patch.object(vm, "verify", return_value=self.root))
        self.provision = stack.enter_context(patch.object(vm, "provision"))
        stack.enter_context(patch.object(vm, "folder", return_value=self.root))
        self.launch = stack.enter_context(patch.object(vm.subprocess, "call", return_value=0))
        stack.enter_context(redirect_stdout(io.StringIO()))
        stack.enter_context(redirect_stderr(io.StringIO()))

    def assert_display(self, args, expected):
        kernel = args[args.index("-append") + 1].split()
        video = [item for item in kernel if item.startswith("video=")]
        gpu = [value for key, value in zip(args, args[1:])
               if key == "-device" and value.startswith("virtio-gpu-pci")]
        if expected is None:
            self.assertEqual(video, [])
            self.assertEqual(gpu, [])
            return
        width, height = expected
        self.assertEqual(video, [f"video={width}x{height}-32"])
        self.assertEqual(len(gpu), 1)
        self.assertIn(f"xres={width}", gpu[0].split(","))
        self.assertIn(f"yres={height}", gpu[0].split(","))

    def check_run(self, argv, expected):
        self.launch.reset_mock()
        self.assertEqual(vm.run(argv), 0)
        self.launch.assert_called_once()
        self.assert_display(self.launch.call_args.args[0], expected)

    def test_device_matches_kernel(self):
        for arch in vm.ARCHES:
            for mode in ("canvas02", "protocol", "1", "serial"):
                with self.subTest(arch=arch, mode=mode):
                    args = vm.command(arch, self.root / "objects.img", mode=mode,
                                      resolution=(1920, 1080))
                    self.assert_display(args, None if mode == "serial" else (1920, 1080))

    def test_host_cursor_is_paired_with_windows_gtk(self):
        for arch in vm.ARCHES:
            for options in ({}, {"mode": "protocol"}, {"mode": "1"}, {"mode": "serial"},
                            {"guest_cursor": True}, {"test_port": 12345}):
                with self.subTest(arch=arch, options=options):
                    args = vm.command(arch, self.root / "objects.img", **options)
                    native = vm.os.name == "nt" and options in ({}, {"mode": "protocol"})
                    kernel = args[args.index("-append") + 1].split()
                    self.assertEqual("aios.host_cursor=1" in kernel, native)
                    display = args[args.index("-display") + 1]
                    self.assertEqual("show-cursor=on" in display.split(","), native)
        self.check_run(["--guest-cursor"], vm.DEFAULT_RESOLUTION)
        self.assertNotIn("aios.host_cursor=1", self.launch.call_args.args[0][-1])

    @unittest.skipUnless(os.name == "nt", "Windows QEMU GTK")
    def test_keyboard_module_is_private_to_the_verified_graphical_guest(self):
        module = self.root / vm.GTK_KEYBOARD
        module.write_bytes(b"fixture")
        digest = hashlib.sha256(module.read_bytes()).hexdigest()
        sums = self.root / "SHA256SUMS"
        sums.write_text(f"{digest}  {vm.GTK_KEYBOARD}\n")
        with patch.dict(os.environ, GTK3_MODULES="host-only"):
            for arch in vm.ARCHES:
                for options in ({}, {"orbit": "WA", "deepseek": True}, {"guest_cursor": True},
                                {"mode": "serial"}, {"test_port": 12345}):
                    args = vm.command(arch, self.root / "test.img", root=self.root, **options)
                    env = vm.guest_environment(args)
                    if options.get("mode") == "serial" or "test_port" in options:
                        self.assertIsNone(env)
                    else:
                        self.assertEqual(env["GTK3_MODULES"], str(module.resolve()))
                    self.assertEqual(os.environ["GTK3_MODULES"], "host-only")
                    self.assertNotIn(str(module), [str(a) for a in args])
            args = vm.command("x86_64", self.root / "test.img", root=self.root)
            module.write_bytes(b"changed")
            with self.assertRaises(ValueError):
                vm.guest_environment(args)
            module.unlink()
            with self.assertRaisesRegex(ValueError, "Missing AIOS GTK"):
                vm.guest_environment(args)
            sums.write_text("")  # Older images do not bundle the module.
            self.assertIsNone(vm.guest_environment(args))

    def test_default_save_override_reset(self):
        self.check_run([], (1280, 800))
        self.launch.reset_mock()
        self.provision.reset_mock()
        vm.run(["resolution", "1920x1080"])
        self.launch.assert_not_called()
        self.provision.assert_not_called()
        self.check_run([], (1920, 1080))
        self.check_run(["aarch64", "--resolution", "1600x900"], (1600, 900))
        self.check_run(["aarch64"], (1920, 1080))
        with patch.object(vm, "saved_resolution", side_effect=AssertionError("serial read")):
            self.check_run(["--mode", "serial"], None)
        self.check_run([], (1920, 1080))
        self.launch.reset_mock()
        vm.run(["resolution", "reset"])
        self.launch.assert_not_called()
        self.assertFalse(vm.resolution_path().exists())
        self.check_run([], (1280, 800))

    def test_invalid_values_do_not_boot_or_change_preference(self):
        vm.run(["resolution", "1600x900"])
        for argv in (["--resolution", "1920x599"], ["resolution", "1920x1080,foo=1"],
                     ["--mode", "serial", "--resolution", "1600x900"]):
            with self.subTest(argv=argv):
                with self.assertRaises(SystemExit) as error:
                    vm.run(argv)
                self.assertNotEqual(error.exception.code, 0)
                self.launch.assert_not_called()
                self.provision.assert_not_called()
        self.check_run([], (1600, 900))

    def test_corrupted_settings_fall_back_without_rewriting(self):
        path = vm.resolution_path()
        path.parent.mkdir(parents=True)
        data = b"1280x800 aios.net=1"
        path.write_bytes(data)
        self.check_run([], (1280, 800))
        self.assertEqual(path.read_bytes(), data)

    def test_interactive_selection(self):
        for replies, expected in ((["1"], vm.PRESETS[0]), (["bad", "1920 × 1080"], (1920, 1080)),
                                  ([""], (1920, 1080)), (["0"], (1280, 800))):
            with self.subTest(replies=replies), patch("builtins.input", side_effect=replies):
                self.assertEqual(vm.run(["resolution", "choose"]), 0)
                self.assertEqual(vm.saved_resolution(), expected)
        self.launch.assert_not_called()
        self.provision.assert_not_called()

    def test_extracted_archive_uses_local_settings(self):
        vm.run(["resolution", "1920x1080"])
        archive = self.root / "archive"
        archive.mkdir()
        (archive / "arch.txt").write_text("aarch64\n")
        with patch.multiple(vm, HERE=archive, PROJECT=archive, STANDALONE=True):
            self.check_run([], (1280, 800))
            self.verify.assert_called_once_with("aarch64")
            vm.run(["resolution", "2560x1440"])
            self.check_run([], (2560, 1440))
            vm.run(["resolution", "reset"])
            self.check_run([], (1280, 800))
        self.check_run([], (1920, 1080))


if __name__ == "__main__":
    unittest.main()
