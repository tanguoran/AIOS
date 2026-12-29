"""Verify the Windows Orbit launch choices without a real guest or credentials."""
from contextlib import ExitStack, redirect_stderr, redirect_stdout
import io
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import vm


class OrbitLauncher(unittest.TestCase):
    def setUp(self):
        stack = ExitStack()
        self.addCleanup(stack.close)
        self.root = Path(stack.enter_context(tempfile.TemporaryDirectory()))
        stack.enter_context(patch.multiple(vm, PROJECT=self.root, HERE=self.root, STANDALONE=False))
        stack.enter_context(patch.object(vm, "folder", return_value=self.root))
        self.verify = stack.enter_context(patch.object(vm, "verify", return_value=self.root))
        self.provision = stack.enter_context(patch.object(vm, "provision"))
        self.launch = stack.enter_context(patch.object(vm.subprocess, "call", return_value=0))
        self.deepseek = stack.enter_context(patch("deepseek.start", return_value=0))
        stack.enter_context(redirect_stdout(io.StringIO()))

    def install(self, arch):
        path = self.root / "out/cross/orbit" / arch / "current.txt"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("test")

    @patch("sys.platform", "win32")
    def test_only_assistant_profiles_offer_guest_capture(self):
        for arch in vm.ARCHES:
            for mode in vm.ORBIT_MODES:
                cmd = vm.command(arch, self.root / "objects.img", orbit=mode)
                voice = mode in ("WA","WB")
                self.assertEqual(cmd[cmd.index("-audiodev")+1], f"sdl,in.voices={int(voice)},id=sound")
                self.assertIn(f"virtio-sound-pci,audiodev=sound,streams={3 if voice else 1}", cmd)
            probe = vm.command(arch, self.root / "probe.img", orbit="A", test_port=12345)
            self.assertEqual(probe[probe.index("-audiodev")+1], "none,id=sound")

    def test_object_regressions_stay_separate_from_daily_launch(self):
        import dev
        for args, arch, profile in ((["all"], "all", "all"),
                                    (["aarch64", "--mode", "WB"], "aarch64", "WB")):
            self.launch.reset_mock()
            with patch("sys.argv", ["dev.py", "test-objects", *args]):
                self.assertEqual(dev.main(), 0)
            suites = [call.args[0][4:] for call in self.launch.call_args_list]
            self.assertEqual(suites, [
                ["tools/check-capabilities.py", "--check"],
                ["tools/cross/personal_test.py", arch],
                ["tools/cross/legacy_objects_test.py", arch],
                ["tools/cross/system_objects_test.py", arch, "--mode", profile, "--reboot"],
            ])
        self.verify.assert_not_called()
        self.provision.assert_not_called()
        self.deepseek.assert_not_called()

    def test_object_regressions_propagate_failure(self):
        import dev
        self.launch.side_effect = [0, 3]
        with patch("sys.argv", ["dev.py", "test-objects"]):
            self.assertEqual(dev.main(), 3)
        self.assertEqual(self.launch.call_count, 2)
        self.deepseek.assert_not_called()

    def test_launcher_fixture_stays_separate_from_online_and_daily_runs(self):
        import dev
        from unittest.mock import Mock
        module = Mock()
        synthetic = module.launcher
        with patch.dict("sys.modules", {"apps_test": module}):
            with patch("sys.argv", ["dev.py", "test-apps", "all", "--launcher"]):
                self.assertEqual(dev.main(), 0)
            self.assertEqual([c.args[0] for c in synthetic.call_args_list], list(vm.ARCHES))
            synthetic.reset_mock()
            with patch("sys.argv", ["dev.py", "test-apps", "all", "--launcher", "--chrome"]):
                self.assertEqual(dev.main(), 0)
            self.assertEqual([(c.args[0], c.kwargs["chrome"]) for c in synthetic.call_args_list],
                             [(arch, True) for arch in vm.ARCHES])
            synthetic.reset_mock()
            for option in ("--online", "--web", "--base"):
                with patch("sys.argv", ["dev.py", "test-apps", "--launcher", option]), \
                        redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as rejected:
                    dev.main()
                self.assertEqual(rejected.exception.code, 2)
            synthetic.assert_not_called()
        self.deepseek.assert_not_called()
        self.provision.assert_not_called()

    def test_mcp_checks_model_facing_schemas_in_temporary_guest(self):
        import dev
        with patch("sys.argv", ["dev.py", "test-mcp", "all"]):
            self.assertEqual(dev.main(), 0)
        calls = [call.args[0][4:] for call in self.launch.call_args_list]
        self.assertEqual(calls[:2], [
            ["tools/check-capabilities.py", "--check"],
            ["tools/cross/capability_probe.py", "all"],
        ])
        self.assertIn(["tools/cross/desktop_test.py", "all"], calls)
        self.assertIn(["tools/cross/mcp_test.py", "all", "--mode", "all"], calls)
        self.deepseek.assert_not_called()
        self.provision.assert_not_called()

    def test_service_regressions_include_bindings_and_settings(self):
        import dev
        with patch("sys.argv", ["dev.py", "test-services", "aarch64", "--mode", "WB"]):
            self.assertEqual(dev.main(), 0)
        calls = [call.args[0][4:] for call in self.launch.call_args_list]
        self.assertEqual(calls, [
            ["tools/check-capabilities.py", "--check"],
            ["tools/cross/local_services_test.py", "aarch64"],
            ["tools/cross/service_power_test.py", "aarch64"],
            *[["tools/cross/" + name + ".py", "aarch64", "--mode", "WB", "--reboot"]
              for name in ("service_cards_test", "service_ports_test", "keypad_test")],
            ["tools/cross/drawing_test.py", "aarch64", "--mode", "WB"],
            ["tools/cross/settings_test.py", "aarch64", "--mode", "WB", "--reboot"],
        ])
        self.deepseek.assert_not_called()
        self.provision.assert_not_called()

    def test_stale_capabilities_stop_builds_and_suites_before_guest_access(self):
        import dev
        self.launch.return_value = 1
        for action in ("test-capabilities", "build", "orbit-build", "release", "orbit-release",
                       "test-objects", "test-services", "test-mcp", "linux-build"):
            self.launch.reset_mock()
            with patch("sys.argv", ["dev.py", action]):
                self.assertEqual(dev.main(), 1)
            self.assertEqual(self.launch.call_count, 1)
            self.assertEqual(self.launch.call_args.args[0][4:], ["tools/check-capabilities.py", "--check"])
        self.deepseek.assert_not_called()
        self.provision.assert_not_called()
        self.verify.assert_not_called()

    def test_linux_lab_has_its_own_state_and_read_only_runtime(self):
        import dev
        import linux_guest
        for arch in vm.ARCHES:
            initrd = self.root / arch / "initrd.gz"
            volume = self.root / arch / "Linux, lab.img"
            with patch("sys.argv", ["dev.py", "run-linux", arch, "--resolution", "1920x1080"]), \
                 patch.object(linux_guest, "artifacts", return_value=(self.root, initrd, volume)), \
                 patch.object(linux_guest.subprocess, "run") as run:
                run.return_value.returncode = 0
                self.assertEqual(dev.main(), 0)
            self.provision.assert_called_with(arch, vm.state_dir() / f"linux-{arch}.img", root=self.root)
            args = run.call_args.args[0]
            self.assertEqual(args[args.index("-initrd")+1], initrd)
            self.assertEqual(args[args.index("-nic")+1], "none")
            self.assertNotIn("-chardev", args)
            self.assertNotIn("-netdev", args)
            self.assertIn("video=1920x1080-32", args[-1].split())
            self.assertIn("aios.orbit=A", args[-1].split())
            drives = [v for k, v in zip(args, args[1:]) if k == "-drive"]
            self.assertEqual(len(drives), 3)
            self.assertIn("id=web,format=raw,readonly=on,", drives[1])
            self.assertIn("id=linux,format=raw,readonly=on,", drives[2])
            self.assertTrue(drives[2].endswith("Linux,, lab.img"))
            self.deepseek.assert_not_called()

    def test_linux_runtime_rejects_other_profiles_and_network(self):
        import linux_guest
        for options in (dict(orbit=None), dict(orbit="B"), dict(orbit="WA"),
                        dict(orbit="A", network=True), dict(orbit="A", deepseek=True)):
            args = vm.command("x86_64", self.root / "state.img", root=self.root, **options)
            with self.assertRaises(ValueError):
                linux_guest.attach(args, self.root / "linux.img")
        for option in ("aios.deepseek=1", "aios.net=1", "aios.orbit=WA"):
            args = vm.command("x86_64", self.root / "state.img", root=self.root, orbit="A")
            args[-1] += " " + option
            with self.assertRaises(ValueError):
                linux_guest.attach(args, self.root / "linux.img")
        self.deepseek.assert_not_called()

    def test_ten_cards_use_disposable_offline_guest(self):
        import dev
        from types import SimpleNamespace
        cards = SimpleNamespace(RESOLUTION=(1600, 900),
                                build=lambda _, tmp: tmp / "cards.cpio.gz")
        for arch in vm.ARCHES:
            with patch("sys.argv", ["dev.py", "run-cards", arch]), \
                 patch.dict("sys.modules", cards_test=cards):
                self.assertEqual(dev.main(), 0)
            self.verify.assert_called_with(arch, orbit=True)
            disk = self.provision.call_args.args[1]
            args = self.launch.call_args.args[0]
            self.assertEqual(disk.parent, args[args.index("-initrd")+1].parent)
            self.assertFalse(disk.parent.exists())
            self.assertNotIn(vm.state_dir(), disk.parents)
            self.assertEqual(args[args.index("-nic")+1], "none")
            self.assertIn("aios.orbit=A", args[-1])
            self.assertNotIn("aios.deepseek", args[-1])
            self.assertIn("video=1600x900-32", args[-1])
            self.deepseek.assert_not_called()

    def test_interactive_resources_follow_selected_image(self):
        vm.state_dir().mkdir(parents=True)
        (vm.state_dir() / "resources.ini").write_text(
            "[base]\ncpus=4\nmemory_mib=4096\n[orbit]\ncpus=6\nmemory_mib=8192\n")
        for arch in vm.ARCHES:
            self.install(arch)
            for options, expected in (([], ("4", "4096")), (["--orbit", "W"], ("6", "8192"))):
                self.assertEqual(vm.run([arch, *options]), 0)
                cmd = self.launch.call_args.args[0]
                self.assertEqual((cmd[cmd.index("-smp")+1], cmd[cmd.index("-m")+1]), expected)
            if os.name == "nt":
                self.assertEqual(vm.run([arch, "--deepseek"]), 0)
                cmd = self.deepseek.call_args.args[1]
                self.assertEqual((cmd[cmd.index("-smp")+1], cmd[cmd.index("-m")+1]), ("6", "8192"))
            # Automated guests keep their original, smaller allocations.
            cmd = vm.command(arch, self.root / "test.img", orbit="C", test_port=12345)
            self.assertEqual((cmd[cmd.index("-smp")+1], cmd[cmd.index("-m")+1]), ("2", "3072"))

    def test_interactive_acceleration_and_explicit_software_mode(self):
        for arch in vm.ARCHES:
            self.install(arch)
            for flags in ([], ["--orbit", "W"], ["--debug"], ["--tcg"], ["--orbit", "WA", "--tcg"]):
                self.assertEqual(vm.run([arch, *flags]), 0)
                cmd = self.launch.call_args.args[0]
                fast = (os.name == "nt" and arch == "x86_64" and
                        "--debug" not in flags and "--tcg" not in flags)
                machine = cmd[cmd.index("-machine")+1]
                self.assertEqual(machine.split("accel=")[1], "whpx:tcg" if fast else "tcg")
            if os.name == "nt":
                self.assertEqual(vm.run([arch, "--deepseek"]), 0)
                cmd = self.deepseek.call_args.args[1]
                self.assertEqual("whpx:tcg" in cmd[cmd.index("-machine")+1], arch == "x86_64")

    def test_invalid_local_resources_preserve_defaults_and_file(self):
        vm.state_dir().mkdir(parents=True)
        path = vm.state_dir() / "resources.ini"
        for settings in ("cpus=0\nmemory_mib=2048", "cpus=4", "cpus=4\nmemory_mib=8G,foo=1"):
            path.write_text("[orbit]\n" + settings)
            before = path.read_bytes()
            with redirect_stderr(io.StringIO()):
                self.assertEqual(vm.saved_resources(True), vm.ORBIT_RESOURCES)
                self.assertEqual(vm.saved_resources(), vm.BASE_RESOURCES)
            self.assertEqual(path.read_bytes(), before)

    def test_profiles(self):
        disks = set()
        for arch in vm.ARCHES:
            self.install(arch)
            for mode in (*vm.ORBIT_MODES, "WA-scene"):
                with self.subTest(arch=arch, mode=mode):
                    args = [arch, "--orbit", mode.split("-")[0], "--resolution", "1920x1080"]
                    if mode.endswith("-scene"):
                        args.append("--scene")
                    self.assertEqual(vm.run(args), 0)
                    self.verify.assert_called_with(arch, orbit=True)
                    disk = self.provision.call_args.args[1]
                    self.assertNotIn(disk, disks)
                    disks.add(disk)
                    self.assertEqual(disk.parent.name, mode)
                    cmd = self.launch.call_args.args[0]
                    flags = cmd[-1].split()
                    self.assertIn("video=1920x1080-32", flags)
                    if os.name == "nt":
                        self.assertIn("aios.host_cursor=1", flags)
                        self.assertIn("virtio-blk-pci.ioeventfd=off", cmd)
                        self.assertEqual("virtio-net-pci.ioeventfd=off" in cmd, mode.startswith("W"))
                    self.assertEqual("aios.net=1" in flags, mode.startswith("W"))
                    self.assertEqual("aios.scene=1" in flags, mode.endswith("-scene"))
                    self.assertNotIn("-chardev", cmd)
                    streams = 3 if mode.removesuffix("-scene") in ("WA", "WB") else 1
                    self.assertIn(f"virtio-sound-pci,audiodev=sound,streams={streams}", cmd)
                    drives = [v for k, v in zip(cmd, cmd[1:]) if k == "-drive"]
                    self.assertEqual(len(drives), 2)
                    self.assertIn("id=objects", drives[0])
                    self.assertIn("id=web,format=raw,readonly=on,", drives[1])
        self.deepseek.assert_not_called()

    @unittest.skipUnless(os.name == "nt", "Windows launch")
    def test_enrolled_and_base_disks(self):
        for arch in vm.ARCHES:
            for install, force_base in ((False, False), (True, False), (True, True)):
                if install:
                    self.install(arch)
                options = [arch, "--deepseek"] + (["--base"] if force_base else [])
                self.assertEqual(vm.run(options), 0)
                cmd = self.deepseek.call_args.args[1]
                self.assertIn("aios.deepseek=1", cmd[-1].split())
                self.assertEqual("aios.orbit=WA" in cmd[-1].split(), install and not force_base)
                self.assertEqual(self.provision.call_args.args[1].parent.name,
                                 "WA" if install and not force_base else arch)
            self.assertEqual(vm.run([arch]), 0)
            self.assertNotIn("aios.net=1", self.launch.call_args.args[0][-1])

    def test_incompatible_flags(self):
        for options in (dict(orbit="C", deepseek=True), dict(orbit="W", deepseek=True),
                        dict(orbit="WA", debug=True, deepseek=True), dict(orbit="B", scene=True),
                        dict(orbit="WB", scene=True), dict(orbit="WA", mode="serial"),
                        dict(orbit="unknown"), dict(audio_file=Path("example.wav"))):
            with self.subTest(options=options), self.assertRaises(ValueError):
                vm.command("x86_64", self.root / "disk", **options)

    def test_standalone(self):
        (self.root / "arch.txt").write_text("aarch64\n")
        (self.root / "packages.lock").touch()
        with patch.object(vm, "STANDALONE", True):
            self.assertEqual(vm.run([]), 0)
            self.assertIn("aios.orbit=W", self.launch.call_args.args[0][-1].split())
            self.assertEqual(vm.run(["--orbit", "C"]), 0)
            self.assertNotIn("-netdev", self.launch.call_args.args[0])
        self.deepseek.assert_not_called()

    def test_scene_resolution_and_verified_generation(self):
        self.install("x86_64")
        options = ["--orbit", "WA", "--scene"]
        with patch.object(vm, "saved_resolution", return_value=(3840, 2160)), \
                patch.object(vm, "folder", side_effect=AssertionError("reread current.txt")):
            self.assertEqual(vm.run(options), 0)
            cmd = self.launch.call_args.args[0]
            self.assertIn("video=3840x2160-32", cmd[-1].split())
            self.assertEqual(cmd[cmd.index("-kernel") + 1], self.root / "Image")
            self.assertEqual(self.provision.call_args.kwargs["root"], self.root)
            self.assertEqual(vm.run([*options, "--resolution", "3440x1440"]), 0)
            self.assertIn("video=3440x1440-32",self.launch.call_args.args[0][-1].split())


if __name__ == "__main__":
    unittest.main()
