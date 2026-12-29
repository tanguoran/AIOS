"""Fast host checks for removable-media layouts and the end-user profiles."""
import hashlib
import plistlib
import struct
from pathlib import Path
import tempfile
import unittest
from zlib import crc32

import portable_profile as profile
import uefi_disk as uefi


class BootMedia(unittest.TestCase):
    def test_partition_boundaries_and_recovery_table(self):
        sizes = [v*uefi.MIB for v in (128,32,1024,896,16384)]
        first, tail = uefi.gpt(sizes)
        last = (len(first)+sum(sizes)+len(tail))//512-1
        self.assertEqual(first[510:512], b"\x55\xaa")
        self.assertEqual(first[450],0xee)
        entries = first[1024:1024+16384]
        self.assertEqual(entries,tail[-33*512:-512])
        for h, index, backup in ((first[512:1024],1,last),(tail[-512:],last,1)):
            self.assertEqual(h[:8],b"EFI PART")
            self.assertEqual(struct.unpack_from("<QQ",h,24),(index,backup))
            self.assertEqual(struct.unpack_from("<I",h,16)[0],crc32(h[:16]+bytes(4)+h[20:92]))
            self.assertEqual(struct.unpack_from("<I",h,88)[0],crc32(entries))
        disk_sector = 2048
        for n,size in enumerate(sizes):
            addr = n*128
            start,end,flags=struct.unpack_from("<QQQ",entries,addr+32)
            self.assertEqual(start,disk_sector)
            self.assertEqual((end-start+1)*512,size)
            self.assertEqual(bool(flags & (1 << 60)),n in (2,3))
            self.assertEqual(entries[addr+56:addr+128].decode("utf-16le").rstrip("\0"),uefi.LABELS[n])
            disk_sector = end+1
        self.assertEqual(disk_sector+2048,last+1)
        for invalid in (sizes[1:], sizes[:-1]+[0], sizes[:-1]+[513]):
            with self.assertRaises(ValueError):
                uefi.gpt(invalid)

    def test_fat_copies_boot_names_and_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            for arch,short in (("x86_64",b"BOOTX64 EFI"),("aarch64",b"BOOTAA64EFI")):
                target = Path(tmp)/arch
                loader, kernel, ramfs = b"MZefi", b"MZ"+bytes(601), b"initrd"
                uefi.esp(target,arch,loader,kernel,ramfs)
                self.assertEqual(target.stat().st_size,uefi.ESP_BYTES)
                with target.open("rb") as disk:
                    def read(at,n=512):
                        disk.seek(at*512)
                        return disk.read(n)
                    boot = read(0)
                    self.assertEqual(boot[71:90],b"AIOSBOOT   FAT32   ")
                    self.assertEqual(boot,read(6))
                    self.assertEqual(read(1),read(7))
                    fat_sectors = struct.unpack_from("<I",boot,36)[0]
                    self.assertEqual(read(32,fat_sectors*512),read(32+fat_sectors,fat_sectors*512))
                    root = 32+2*fat_sectors
                    for row,idx,name,expected in ((0,2,b"LINUX   EFI",kernel),
                                                   (0,3,b"INITRD     ",ramfs),
                                                   (2,2,short,loader)):
                        entry = read(root+row)[idx*32:idx*32+32]
                        self.assertEqual(entry[:11],name)
                        cluster,size=struct.unpack_from("<HI",entry,26)
                        self.assertEqual(read(root+cluster-2,size),expected)
            for arch, first, second in (("x86_64",b"",b"MZ"),("aarch64",b"MZ",b"bad"),
                                        ("arm",b"MZ",b"MZ")):
                with self.assertRaises(ValueError):
                    uefi.esp(Path(tmp)/"invalid",arch,first,second,b"initrd")


class Profiles(unittest.TestCase):
    def test_utm_is_one_new_writable_disk(self):
        a,b = (plistlib.loads(profile.utm("AIOS-arm64.qcow2")) for _ in range(2))
        self.assertNotEqual(a["Information"]["UUID"],b["Information"]["UUID"])
        self.assertTrue(a["QEMU"]["UEFIBoot"])
        self.assertEqual(a["System"]["Architecture"],"aarch64")
        self.assertFalse(a["Sharing"]["ClipboardSharing"])
        self.assertEqual(a["Sharing"]["DirectoryShareMode"],"None")
        self.assertEqual(len(a["Drive"]),1)
        self.assertFalse(a["Drive"][0]["ReadOnly"])
        self.assertEqual(a["Drive"][0]["Interface"],"VirtIO")
        self.assertEqual(len(a["Serial"]),1)
        self.assertEqual(a["Sound"], [{"Hardware":"virtio-sound-pci"}])
        self.assertNotIn("coreaudio",str(a["QEMU"]["AdditionalArguments"]))
        self.assertEqual(len(list(profile.app_nics())),14)
        for extra in a["QEMU"]["AdditionalArguments"]:
            self.assertTrue(extra.startswith(("-netdev ","-device ","-audiodev ")))

    def test_windows_entry_uses_only_bundled_disk(self):
        checksum=hashlib.sha256(b"keyboard").hexdigest()
        for arch in ("x86_64","aarch64"):
            cmd=profile.windows(arch,"system.qcow2",checksum).decode("ascii")
            self.assertIn(checksum,cmd)
            self.assertIn("file=system.qcow2",cmd)
            self.assertEqual(cmd.count("virtio-net-pci,netdev="),8)
            self.assertEqual(cmd.count("virtio-blk-pci,drive="),1)
            self.assertIn('-audiodev "sdl,in.voices=1,id=sound"',cmd)
            self.assertIn('virtio-sound-pci,audiodev=sound,streams=3',cmd)
            for token in ("-kernel","-initrd","-append","-chardev","restrict=on","python","dpapi"):
                self.assertNotIn(token,cmd)
            opts=list(profile.qemu(arch,"tcg","sample,copy.qcow2","loader.fd","vars.fd",apps=False,test=True))
            self.assertIn(("-audiodev","none,id=sound"),opts)
            self.assertEqual(sum(k=="-netdev" for k,v in opts),1)
            self.assertTrue(any("file=sample,,copy.qcow2" in v for k,v in opts))
        self.assertTrue(all("restrict=on" in s for f,s in profile.app_nics(True) if f=="-netdev"))


if __name__ == "__main__":
    unittest.main()
