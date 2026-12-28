"""Host-side pairing and launch policy. Uses only synthetic headers and paths."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import stat
import struct
import tempfile
import unittest
from unittest.mock import patch

import file_disk
import linux_guest
import vm


class PairingTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.objects = file_disk.state_disk(self.root, "x86_64", "base")
        self.objects.parent.mkdir(parents=True)
        with self.objects.open("xb") as out:
            out.truncate(32 << 20)
        self.folder = file_disk.folder(self.objects)
        self.folder.mkdir()
        self.uuid = "0123456789abcdef" * 2
        self.binding = self.folder / "pair.json"
        self.record = dict(file_disk.identity(self.objects, "x86_64", "base"), uuid=self.uuid)
        self.binding.write_text(json.dumps(self.record), encoding="ascii")
        self.lease = self.folder / "lease"
        self.lease.write_bytes(b"0")
        self.image = self.folder / "volume.qcow2"
        self.header = struct.pack(">4sIQIIQI", b"QFI\xfb", 3, 0, 0, 16, 16 << 30, 0).ljust(104, b"\0")
        self.image.write_bytes(self.header)

    def test_identity_and_exclusivity(self):
        self.assertEqual(file_disk.verify(self.objects, "x86_64", "base"), (self.image, self.uuid))
        for arch, profile in (("aarch64", "base"), ("x86_64", "WA")):
            with self.assertRaises(ValueError):
                file_disk.verify(self.objects, arch, profile)
        with file_disk.lease(self.objects):
            with self.assertRaises(RuntimeError):
                with file_disk.lease(self.objects):
                    self.fail("Concurrent writer")
        with file_disk.lease(self.objects):
            pass

    def test_missing_object_never_recreated(self):
        missing = self.root / "objects.img"
        file_disk.folder(missing).mkdir()
        with self.assertRaisesRegex(ValueError, "missing"):
            vm.provision("x86_64", missing, root=self.root)
        self.assertFalse(missing.exists())
        # Record a distinct same-sized object disk in the old binding.
        with missing.open("xb") as new:
            new.truncate(32 << 20)
        old = dict(file_disk.identity(missing,"x86_64","base"), uuid=self.uuid)
        self.binding.write_text(json.dumps(old), encoding="ascii")
        with self.assertRaisesRegex(ValueError, "another"):
            file_disk.verify(self.objects, "x86_64", "base")
        self.assertEqual(self.image.read_bytes(), self.header)

    def test_damaged_pair_never_formats_or_attaches(self):
        with patch("file_disk.subprocess.run", side_effect=AssertionError("unexpected formatter")):
            for invalid in (b"x", b"{}", b"0" * 1025):
                self.binding.write_bytes(invalid)
                with self.assertRaises(ValueError):
                    file_disk.create(self.objects, "x86_64", "base")
                args = ["-append", "test"]
                with redirect_stdout(io.StringIO()), file_disk.attached(args,self.objects,"x86_64","base"):
                    self.assertEqual(args, ["-append", "test"])
                self.assertEqual(self.image.read_bytes(), self.header)
        self.binding.write_text(json.dumps(self.record), encoding="ascii")
        self.lease.write_bytes(b"")
        with self.assertRaises(ValueError):
            file_disk.verify(self.objects, "x86_64", "base")

    def test_invalid_or_external_image(self):
        for offset, value in ((0,0), (7,2), (15,8), (19,5), (23,12), (31,1), (35,2), (79,4)):
            with self.subTest(offset=offset):
                header = bytearray(self.header)
                header[offset] = value
                self.image.write_bytes(header)
                with self.assertRaises(ValueError):
                    file_disk.validate_image(self.image)
        self.image.write_bytes(self.header[:100])
        with self.assertRaises(ValueError):
            file_disk.validate_image(self.image)

    def test_profile_paths_are_unique(self):
        targets = {file_disk.state_disk(self.root,arch,profile)
                   for arch in vm.ARCHES for profile in file_disk.PROFILES}
        self.assertEqual(len(targets), len(vm.ARCHES)*len(file_disk.PROFILES))
        self.assertIn(self.root/"aarch64/orbit/WA/objects.img", targets)
        self.assertIn(self.root/"linux-online-x86_64.img", targets)

    def test_readonly_file_volume(self):
        original = stat.S_IMODE(self.image.stat().st_mode)
        try:
            self.image.chmod(0o400)
            args = ["-append", "test"]
            with file_disk.attached(args, self.objects, "x86_64", "base"):
                self.assertIn("readonly=on", args[args.index("-drive")+1])
            self.assertEqual(self.image.read_bytes(), self.header)
        finally:
            self.image.chmod(original)

    def test_linux_order_no_online_boot(self):
        for arch in vm.ARCHES:
            for online in (False,True):
                args = vm.command(arch,self.objects,root=self.root,orbit="WA" if online else "A",
                                  network=online,test_port=1)
                linux = self.root / "linux.img"
                original = ["objects", "web", "linux"]
                if online:
                    linux_guest.attach_online(args,linux,self.root/"wechat.qcow2")
                    original.append("wechat")
                else:
                    linux_guest.attach(args,linux)
                network = [args[i+1] for i,k in enumerate(args) if k=="-netdev"]
                file_disk.append_drive(args,self.image,self.uuid)
                drives = [s.split("drive=")[1].split(",")[0] for s in args
                          if str(s).startswith("virtio-blk-pci,drive=")]
                self.assertEqual(drives,original+["files"])
                self.assertEqual(network,[args[i+1] for i,k in enumerate(args) if k=="-netdev"])
                self.assertEqual(args[-1].split()[-1],"aios.files="+self.uuid)
                with self.assertRaises(ValueError):
                    file_disk.append_drive(args,self.image,self.uuid)


if __name__ == "__main__":
    unittest.main()
