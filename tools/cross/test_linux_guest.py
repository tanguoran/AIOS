"""Windows launcher and image guards. Never use a working key, VM or real disk."""
from contextlib import ExitStack, redirect_stdout
import io
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

import deepseek
import dev
import image
import linux_guest
import vm
import wechat_profile


class LinuxProfiles(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(redirect_stdout(io.StringIO()))
        stack.enter_context(patch.multiple(vm, PROJECT=self.root, HERE=self.root, STANDALONE=False))
        stack.enter_context(patch.object(linux_guest, "artifacts", return_value=(
            self.root, self.root/"boot.gz", self.root/"linux, apps.img")))
        self.disk = stack.enter_context(patch.object(vm, "provision"))
        self.home = stack.enter_context(patch.object(wechat_profile, "provision"))
        self.enrolled = stack.enter_context(patch.object(deepseek, "enrolled", return_value=True))
        self.start = stack.enter_context(patch.object(deepseek, "start", return_value=0))
        self.qemu = stack.enter_context(patch.object(linux_guest.subprocess, "run"))
        self.qemu.return_value.returncode = 0

    def launch(self, arch, *flags):
        with patch("sys.argv", ["dev.py", "run-linux", arch, *flags]):
            self.assertEqual(dev.main(), 0)

    def test_offline_ignores_enrollment_and_never_mounts_profile(self):
        self.launch("x86_64")
        self.disk.assert_called_once_with("x86_64", vm.state_dir()/"linux-x86_64.img", root=self.root)
        args = self.qemu.call_args.args[0]
        self.assertEqual(args[args.index("-nic")+1], "none")
        self.assertNotIn("-chardev", args)
        self.assertNotIn("aios.wechat=online", args[-1])
        self.enrolled.assert_not_called()
        self.start.assert_not_called()
        self.home.assert_not_called()

    def test_online_disks_network_and_one_key_port_per_arch(self):
        for arch in vm.ARCHES:
            self.launch(arch, "--online")
            self.disk.assert_called_with(arch, vm.state_dir()/f"linux-online-{arch}.img", root=self.root)
            self.home.assert_called_with(vm.state_dir()/f"wechat-{arch}.qcow2")
            self.enrolled.assert_called_with(self.root)
            project, args = self.start.call_args.args
            self.assertEqual(project, self.root)
            self.assertEqual(args[args.index("-initrd")+1], self.root/"boot.gz")
            self.assertEqual(args.count("-chardev"), 1)
            self.assertEqual(args.count("-netdev"), 2)
            self.assertEqual(args.count("-drive"), 4)
            for option in ("aios.deepseek=1", "aios.net=1", "aios.orbit=WA", "aios.wechat=online"):
                self.assertEqual(args[-1].split().count(option), 1)
            machine = args[args.index("-machine")+1]
            self.assertEqual("whpx:tcg" in machine, arch == "x86_64" and vm.os.name == "nt")
            drives = [v for k, v in zip(args, args[1:]) if k == "-drive"]
            self.assertIn("id=web,format=raw,readonly=on", drives[1])
            self.assertIn("id=linux,format=raw,readonly=on", drives[2])
            self.assertTrue(drives[2].endswith("linux,, apps.img"))
            self.assertIn("id=wechat,format=qcow2", drives[3])
            self.assertTrue(drives[3].endswith(f"wechat-{arch}.qcow2"))
            self.assertFalse(any("hostfwd" in str(v) for v in args))
            self.qemu.assert_not_called()
        self.assertEqual(self.start.call_count, 2)

    def test_no_key_is_still_online_and_does_not_prompt(self):
        self.enrolled.return_value = False
        for extra in ([], ["--no-deepseek"]):
            self.launch("x86_64", "--online", "--tcg", *extra)
            args = self.qemu.call_args.args[0]
            self.assertIn("accel=tcg", args[args.index("-machine")+1])
            self.assertEqual(args.count("-netdev"), 2)
            self.assertNotIn("-chardev", args)
            self.assertNotIn("aios.deepseek", args[-1])
        self.enrolled.assert_called_once()
        self.start.assert_not_called()

    def test_no_mixed_mode_or_second_attachment(self):
        for mode in ("A", "W", "WB", "WA"):
            args = vm.command("x86_64", self.root/"state.img", orbit=mode, root=self.root)
            if mode == "WA":
                linux_guest.attach_online(args, self.root/"linux.img", self.root/"wechat.qcow2")
            with self.assertRaises(ValueError):
                linux_guest.attach_online(args, self.root/"linux.img", self.root/"wechat.qcow2")


class HelperBoot(unittest.TestCase):
    def test_retry_only_early_x86_timer_panic_and_only_once(self):
        panic = b"Kernel panic - not syncing: IO-APIC + timer doesn't work!\nsetup_IO_APIC+0xc65\n"
        for arch, output, calls in (
            ("x86_64", panic, 2), ("aarch64", panic, 1),
            ("x86_64", b"AIOS_HELPER_STARTED\n" + panic, 1),
            ("x86_64", b"Kernel panic - not syncing: device error", 1),
            ("x86_64", b"AIOS_HELPER_STARTED\nmkfs failed", 1),
        ):
            with self.subTest(arch=arch, output=output), tempfile.TemporaryDirectory() as folder, \
                    redirect_stdout(io.StringIO()), patch.object(image.subprocess, "run") as run:
                def simulate(args, **options):
                    options["stdout"].write(output)
                    return run.return_value

                run.side_effect = simulate
                log = Path(folder) / "guest.log"
                image.boot_helper(arch, [], Path(folder), log, 30)
                self.assertEqual(run.call_count, calls)
                self.assertEqual(log.read_bytes(), output)
                self.assertEqual(log.with_suffix(".preinit.log").exists(), calls == 2)


class HomeGuard(unittest.TestCase):
    def test_never_reformat_an_existing_file(self):
        with tempfile.TemporaryDirectory() as folder, patch.object(wechat_profile, "helper") as helper, \
                patch.object(wechat_profile.subprocess, "run") as create:
            path = Path(folder) / "home.qcow2"
            header = bytearray(104)
            struct.pack_into(">4sIQIIQI", header, 0, b"QFI\xfb", 3, 0, 0, 16, 64 << 30, 0)
            for offset, value in ((0, 0), (15, 1), (19, 4), (23, 12), (28, 1), (35, 1), (79, 2), (79, 4)):
                bad = bytearray(header)
                bad[offset] = value
                path.write_bytes(bad)
                with self.assertRaises(ValueError):
                    wechat_profile.provision(path)
                self.assertEqual(path.read_bytes(), bad)
            path.write_bytes(b"")
            with self.assertRaises(ValueError):
                wechat_profile.provision(path)
            self.assertEqual(path.stat().st_size, 0)
            helper.assert_not_called()
            create.assert_not_called()
