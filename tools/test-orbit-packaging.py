"""Exercise Orbit packages in a temporary tree without UTM or secrets."""
from contextlib import redirect_stdout
import copy
import importlib.util
import io
import os
from pathlib import Path
import plistlib
import tempfile
import unittest
from unittest.mock import patch

import data_disk


spec = importlib.util.spec_from_file_location("orbit_packager", Path(__file__).with_name("utm-orbit.py"))
orbit = importlib.util.module_from_spec(spec)
spec.loader.exec_module(orbit)


def fake_disk(path):
    # Only the extent and header used in the package validation are needed.
    with path.open("xb") as disk:
        disk.truncate(data_disk.SIZE)
        disk.seek(1080)
        disk.write(b"\x53\xef")


class Packages(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(tmp.name)
        orbit.BUILD.mkdir(parents=True)
        entries = []
        for name in orbit.BOOT:
            image = orbit.BUILD / name
            image.write_bytes(name.encode("ascii"))
            entries.append(f"{orbit.digest(image)}  {name}\n")
        (orbit.BUILD / "SHA256SUMS").write_text("".join(entries), encoding="ascii")
        for change in (patch.object(orbit, "WEB_SIZE", len(b"web.img")),
                       patch.object(orbit, "provision", fake_disk),
                       patch.object(orbit.subprocess, "run", side_effect=AssertionError("No UTM calls"))):
            change.start()
            self.addCleanup(change.stop)

    def test_system_audio_and_isolated_manual_browser(self):
        with redirect_stdout(io.StringIO()):
            for mode, scene in (("W", False), ("WA", True)):
                media = orbit.Guest(mode, scene=scene, media=True)
                original = orbit.Guest(mode, scene=scene)
                self.assertNotEqual(media.path, original.path)
                media.package()
                media.checked()
                cfg = plistlib.loads(media.config.read_bytes())
                if scene:
                    self.assertEqual(cfg["Sound"], [{"Hardware":"intel-hda"}])
                    self.assertNotIn("coreaudio", str(media.args))
                    cfg["QEMU"]["AdditionalArguments"] = media.output_only
                    cfg["Sound"] = []
                    media.config.write_bytes(plistlib.dumps(cfg))
                    media.checked()
                    media.package()
                    self.assertEqual(cfg, plistlib.loads(media.config.read_bytes()))
                else:
                    self.assertIn("-device hda-output,audiodev=orbitout", media.args)
                    self.assertEqual(cfg["Sound"], [])
                self.assertNotIn("hda-output", " ".join(original.args))
            with self.assertRaises(ValueError):
                orbit.Guest("W", preview=True, media=True)

    def test_daily_upgrade_preserves_identity_and_disk(self):
        with redirect_stdout(io.StringIO()):
            daily = orbit.Guest("WA", scene=True, media=True)
            self.assertEqual(daily.title, "AIOS")
            self.assertEqual(daily.path, Path("out/AIOS-OrbitMediaA.utm"))
            daily.package()
            original = daily.checked()
            disk = daily.data / "objects.img"
            before = disk.stat()
            vm = plistlib.loads(daily.config.read_bytes())
            vm["Information"]["Name"] = "AIOS Orbit Media A"
            daily.config.write_bytes(plistlib.dumps(vm))
            existing = orbit.Guest("WA", scene=True, media=True)
            existing.package()
            self.assertEqual(existing.checked(), original)
            self.assertEqual(existing.title, "AIOS Orbit Media A")
            self.assertTrue(os.path.samestat(before, disk.stat()))
            vm["Information"]["Name"] = "AIOS Cloud"
            daily.config.write_bytes(plistlib.dumps(vm))
            with self.assertRaises(SystemExit):
                existing.checked()

    def test_independent_scene(self):
        with redirect_stdout(io.StringIO()):
            scene = orbit.Guest("WA", scene=True)
            legacy = orbit.Guest("WA")
            scene.package()
            legacy.package()
            self.assertEqual(scene.title, "AIOS Orbit Canvas A")
            self.assertEqual(scene.path, Path("out/AIOS-OrbitCanvasA.utm"))
            self.assertNotEqual(legacy.checked(), scene.checked())
            self.assertFalse(os.path.samefile(legacy.data / "objects.img", scene.data / "objects.img"))
            self.assertEqual(scene.ports, 2)
            self.assertIn(" aios.orbit=WA aios.scene=1", scene.args[0])
            self.assertNotIn("aios.scene=", legacy.args[0])
            for mode in set(orbit.MODES) - {"WA"}:
                with self.assertRaises(ValueError):
                    orbit.Guest(mode, scene=True)
            vm = plistlib.loads(scene.config.read_bytes())
            vm["QEMU"]["AdditionalArguments"] = legacy.args
            scene.config.write_bytes(plistlib.dumps(vm))
            with self.assertRaises(SystemExit):
                scene.checked()

    def test_identity_and_repackage(self):
        identities, disks = set(), set()
        labels = {"A": "A", "B": "B", "C": "C", "W": "Web", "WA": "Web A", "WB": "Web B"}
        self.assertEqual(set(labels), set(orbit.MODES))
        for mode, label in labels.items():
            with self.subTest(mode=mode), redirect_stdout(io.StringIO()):
                guest = orbit.Guest(mode)
                self.assertEqual(guest.title, "AIOS Orbit " + label)
                self.assertEqual(guest.path, Path("out/AIOS-Orbit" + label.replace(" ", "") + ".utm"))
                guest.package()
                identity = guest.checked()
                disk = guest.data / "objects.img"
                inode = disk.stat().st_ino
                vm = plistlib.loads(guest.config.read_bytes())
                self.assertIn(f' aios.orbit={mode}"', vm["QEMU"]["AdditionalArguments"][0])
                self.assertEqual(len(vm["Serial"]), 1 if mode == "W" else 2)
                guest.package()
                self.assertEqual(guest.checked(), identity)
                self.assertEqual(disk.stat().st_ino, inode)
                identities.add(identity)
                disks.add(inode)
        self.assertEqual(len(identities), len(labels))
        self.assertEqual(len(disks), len(labels))

    def test_orbit_question_uses_guest_tty_limit(self):
        guest = orbit.Guest("WA")
        with patch.object(guest, "port") as port, patch.object(orbit.canvas, "shell_line") as relay:
            for prefix in ("ask ", "ai json ", "ai verify-recovery "):
                line = prefix + "问" + "x" * (4094 - 3 - len(prefix))
                guest.console(line)
                self.assertEqual(relay.call_args.args[1], line)
                with self.assertRaises(SystemExit):
                    guest.console(line + "x")
            with self.assertRaises(SystemExit):
                guest.console("ai model " + "x" * 294)
            self.assertEqual(port.call_count, 3)
            self.assertEqual(relay.call_count, 3)

    def test_public_isolation_and_credential_route(self):
        for mode in ("W", "WA", "WB"):
            with self.subTest(mode=mode), redirect_stdout(io.StringIO()):
                guest = orbit.Guest(mode)
                guest.package()
                vm = plistlib.loads(guest.config.read_bytes())
                for field, value in (("IsolateFromHost", False), ("PortForward", [{"Port": 80}])):
                    wrong = copy.deepcopy(vm)
                    wrong["Network"][0][field] = value
                    guest.config.write_bytes(plistlib.dumps(wrong))
                    with self.assertRaises(SystemExit):
                        guest.checked()
                guest.config.write_bytes(plistlib.dumps(vm))
                with patch.object(guest, "port") as port, patch.object(orbit.auth, "exchange") as exchange:
                    for line in ("ai key", "ai on"):
                        with self.assertRaises(SystemExit):
                            guest.console(line)
                    if mode == "W":
                        with self.assertRaises(SystemExit):
                            guest.connect(check_only=True)
                        port.assert_not_called()
                    else:
                        guest.connect(check_only=True)
                        port.assert_called_once_with(key=True)
                        exchange.assert_called_once_with(port.return_value.__enter__.return_value,
                                                         b"AIOS-HELLO\n", b"AIOS-READY\n")


if __name__ == "__main__":
    unittest.main()
