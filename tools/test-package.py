"""Exercise UTM packaging in a scratch project without opening a registered VM."""
import os
from pathlib import Path
import plistlib
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import credentials
from data_disk import SIZE


class CredentialPaths(unittest.TestCase):
    """All fixtures belong to a temporary home. Never consult the real profile."""

    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.home = Path(directory.name).resolve()
        self.checkout = self.home / "checkout"
        self.checkout.mkdir()
        self.personal = self.home / ".config/aios/deepseek.key"
        self.personal.parent.mkdir(parents=True)
        for change in (patch.object(credentials, "PROJECT", self.checkout),
                       patch.object(Path, "home", return_value=self.home),
                       patch.dict(os.environ, {"AIOS_KEY_FILE": ""})):
            change.start()
            self.addCleanup(change.stop)

    def test_no_legacy_fallback(self):
        self.addCleanup(os.chdir, Path.cwd())
        os.chdir(self.checkout)
        for name in ("apikey.textClipping", "apikey.key", "apikey"):
            Path(name).write_text("fixture")
        with self.assertRaisesRegex(SystemExit, "Provide a private"):
            credentials.read_key()
        self.personal.write_text("fixture")
        self.assertEqual(credentials.key_path(), self.personal)

    def test_explicit_path_must_be_external(self):
        self.personal.write_text("fixture")
        alternate = self.home / "personal.key"
        os.environ["AIOS_KEY_FILE"] = str(alternate)
        with self.assertRaisesRegex(SystemExit, "Provide a private"):
            credentials.key_path()
        alternate.write_text("fixture")
        self.assertEqual(credentials.key_path(), alternate)
        local = self.checkout / "local.key"
        local.write_text("fixture")
        os.environ["AIOS_KEY_FILE"] = str(self.checkout / ".." / "checkout" / local.name)
        with self.assertRaisesRegex(SystemExit, "outside the project"):
            credentials.read_key()

    @unittest.skipUnless(os.name == "posix", "POSIX key ownership and file permissions")
    def test_external_key_permissions_and_links(self):
        self.personal.write_text("fixture\n")
        self.personal.chmod(0o600)
        self.assertEqual(credentials.read_key(), b"fixture")
        self.personal.chmod(0o644)
        with self.assertRaises(SystemExit):
            credentials.read_key()
        self.personal.chmod(0o600)
        link = self.home / "link"
        link.symlink_to(self.personal)
        os.environ["AIOS_KEY_FILE"] = str(link)
        with self.assertRaises(SystemExit):
            credentials.read_key()


class Upgrade(unittest.TestCase):
    def test_private_disk(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            images = root / "out/images"
            images.mkdir(parents=True)
            for name in ("Image", "rootfs.cpio.gz", "data-empty.img.gz", "SHA256SUMS"):
                shutil.copyfile(Path("out/images") / name, images / name)

            # Keep a previous release beside the target in this disposable project.
            legacy = root / "out/AIOS-Canvas.utm"
            (legacy / "Data").mkdir(parents=True)
            old_files = ("config.plist", "Data/Image", "Data/rootfs.cpio.gz", "Data/objects.img")
            for name in old_files:
                (legacy / name).write_bytes(b"legacy")

            command = [sys.executable, Path(__file__).with_name("package-utm.py").resolve()]
            offline = root / "out/AIOS-Protocol.utm"
            subprocess.run(command + ["--offline"], cwd=root, check=True, capture_output=True)
            previous = plistlib.loads((offline / "config.plist").read_bytes())
            self.assertEqual(previous["Information"]["Name"], "AIOS Canvas Protocol")
            self.assertEqual(previous["Network"], [])
            self.assertFalse(previous["QEMU"]["RNGDevice"])
            self.assertNotIn("aios.net=", str(previous["QEMU"]["AdditionalArguments"]))
            (offline / "Data/Image").write_bytes(b"offline kernel")
            preserved = {name: (offline / name).read_bytes() for name in old_files}
            result = subprocess.run(command + ["--offline"], cwd=root, capture_output=True)
            self.assertNotEqual(result.returncode, 0)

            subprocess.run(command, cwd=root, check=True, capture_output=True)
            bundle = root / "out/AIOS-Cloud.utm"
            data = bundle / "Data"
            config = (bundle / "config.plist").read_bytes()
            vm = plistlib.loads(config)
            self.assertEqual(vm["Information"]["Name"], "AIOS Cloud")
            self.assertNotEqual(vm["Information"]["UUID"], previous["Information"]["UUID"])
            self.assertEqual(vm["System"]["Architecture"], "aarch64")
            self.assertEqual(vm["Display"][0]["Hardware"], "virtio-gpu-pci")
            self.assertTrue(vm["QEMU"]["RNGDevice"])
            self.assertEqual([p["Mode"] for p in vm["Serial"]], ["Terminal", "Ptty"])
            self.assertFalse(vm["QEMU"]["DebugLog"])
            self.assertNotIn(b"fw_cfg", config)
            self.assertNotIn(b"deepseek.key", config)
            nic, = vm["Network"]
            self.assertEqual(nic["Mode"], "Shared")
            self.assertEqual(nic["Hardware"], "virtio-net-pci")
            self.assertRegex(nic["MacAddress"], r"^02(:[0-9A-F]{2}){5}$")
            self.assertTrue(nic["IsolateFromHost"])
            self.assertEqual(nic["PortForward"], [])
            args = shlex.split(vm["QEMU"]["AdditionalArguments"][0])
            self.assertEqual(args[0], "-append")
            self.assertEqual([a for a in args[1].split() if a.startswith("aios.net=")], ["aios.net=1"])
            modes = [arg for arg in args[1].split() if arg.startswith("aios.canvas=")]
            self.assertEqual(modes, ["aios.canvas=protocol"])
            drives = vm["Drive"]
            self.assertEqual([d["ImageName"] for d in drives if not d["ReadOnly"]], ["objects.img"])
            disk = data / "objects.img"
            self.assertEqual(disk.stat().st_size, SIZE)
            # Place a sentinel in the unused boot sector of this disposable disk.
            with disk.open("r+b") as f:
                f.write(b"keep existing disk")
            before = disk.read_bytes()
            (data / "Image").write_bytes(b"old kernel")
            subprocess.run(command, cwd=root, check=True, capture_output=True)
            self.assertEqual((bundle / "config.plist").read_bytes(), config)
            self.assertEqual(disk.read_bytes(), before)
            for name in ("Image", "rootfs.cpio.gz"):
                self.assertEqual((data / name).read_bytes(), (images / name).read_bytes())

            disk.rename(data / "backup.img")
            result = subprocess.run(command, cwd=root, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"missing its data disk", result.stderr)
            self.assertFalse(disk.exists())
            disk.write_bytes(b"short")
            result = subprocess.run(command, cwd=root, capture_output=True)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn(b"Unexpected disk", result.stderr)
            self.assertEqual(disk.read_bytes(), b"short")
            for name in old_files:
                self.assertEqual((legacy / name).read_bytes(), b"legacy")
                self.assertEqual((offline / name).read_bytes(), preserved[name])

    def test_cloud_arguments(self):
        with tempfile.TemporaryDirectory() as tmp:
            home = Path(tmp)
            root = home / "checkout"
            tools = root / "tools"
            tools.mkdir(parents=True)
            command = tools / "run-cloud.sh"
            shutil.copy(Path(__file__).with_name(command.name), command)
            shutil.copy(Path(__file__).with_name("credentials.py"), tools)
            (tools / "data_disk.py").write_text("import sys; assert sys.argv[1] == 'out/state/cloud.img'\n")
            # An inert substitute checks argv and the inherited descriptor. No VM or network.
            stub = root / ".cache/qemu/bin/qemu-system-aarch64"
            stub.parent.mkdir(parents=True)
            stub.write_text("""#!/bin/bash
printf '%s\\n' "$@"
if [[ " $* " == *" -fw_cfg "* ]]; then
    [[ "$(cat /dev/fd/9)" == "dummy-secret" ]] || exit 1
fi
""")
            stub.chmod(0o700)
            env = {"HOME": str(home), "PATH": os.environ["PATH"], "AIOS_DISPLAY": "none"}

            def launch(success):
                result = subprocess.run([command], cwd=root, env=env, capture_output=True)
                self.assertNotIn(b"dummy-secret", result.stdout + result.stderr)
                self.assertEqual(result.returncode == 0, success)
                return result.stdout.decode().splitlines()

            args = launch(True)
            self.assertNotIn("-fw_cfg", args)
            self.assertIn("aios.net=1", args[args.index("-append") + 1].split())
            self.assertIn("virtio-net-pci,netdev=nat,romfile=", args)
            self.assertIn("virtio-rng-pci", args)
            self.assertIn("stdio", args)
            self.assertNotIn("hostfwd", str(args))
            key = home / ".config/aios/deepseek.key"
            key.parent.mkdir(parents=True)
            key.write_text("dummy-secret\n")
            key.chmod(0o644)
            launch(False)
            key.chmod(0o600)
            self.assertIn("name=opt/aios/key,file=/dev/fd/9", launch(True))
            env["AIOS_KEY_FILE"] = str(key)
            self.assertIn("name=opt/aios/key,file=/dev/fd/9", launch(True))
            local = root / "apikey"
            local.write_text("dummy-secret\n")
            local.chmod(0o600)
            env["AIOS_KEY_FILE"] = str(local)
            launch(False)
            env["AIOS_KEY_FILE"] = str(home / "alternate.key")
            launch(False)
            Path(env["AIOS_KEY_FILE"]).symlink_to(key)
            launch(False)


if __name__ == "__main__":
    unittest.main()
