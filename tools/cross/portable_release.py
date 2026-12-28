"""Package the UEFI preview from blank, verified guest disks and a Git tree.

Never zip a whole output directory. Customer state and developer lab disks
are deliberately absent from every input list below.
"""
import argparse
import gzip
import hashlib
import io
import json
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import struct
import sys
import tempfile
import zipfile
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parent))
import portable
import portable_profile as profile
from portable_sources import OUT, digest
from setup import KERNELS, KIT
import vm

TAG = "v0.0.7-preview.1"
BASE = "AIOS-" + TAG
RELEASE = "https://github.com/tanguoran/AIOS/releases/tag/" + TAG
UTM = "AIOS-Preview.utm"
ARCHES = {"x86_64":"x86_64", "aarch64":"arm64"}
NOTICES = "THIRD-PARTY-NOTICES.zip"
DEMOS = ("AIOS-GIFs-ZH-EN.zip", "AIOS-MP4-ZH-EN.zip", "AIOS-Gallery.html")
DIST = [BASE+"-"+a+".zip" for a in ARCHES.values()]
SOURCES = ["Source-Alpine-and-Core.zip"] + [f"Source-Debian-{i:02}.zip" for i in range(1,5)]
ASSETS = DIST + list(DEMOS) + [KIT, NOTICES] + SOURCES


def intro(arch, disk):
    arm = arch == "aarch64"
    mac = """Apple Silicon Mac
  Move the extracted folder to a permanent location. Open AIOS-Preview.utm
  with UTM for macOS. Press Play. The bundle uses QEMU with virtualization.
  ARM64 UEFI and USB input were exercised in QEMU on Windows. The Mac
  import itself still needs confirmation on hardware.

""" if arm else ""
    zh = """Apple Silicon Mac 使用 UTM。先把整个解压目录移到长期存放的位置，
双击 AIOS-Preview.utm，点击运行。此包已在 Windows 的 ARM64 QEMU 验证，
仍待真机验证 Mac 的导入流程。
""" if arm else ""
    return f"""AIOS  /  {TAG}  /  {ARCHES[arch]}
The entire computer is a whiteboard.

{mac}Windows x64
  Install 64-bit QEMU for Windows with its UEFI firmware and GTK.
  Extract the whole ZIP. Double-click Start-AIOS.cmd. The launcher looks
  in Program Files\\qemu, then PATH. AIOS_QEMU_DIR overrides both.
  Intel and AMD PCs should use the x86_64 ZIP for native acceleration.

Bring your own VM
  Use a new VM with UEFI, Secure Boot off, 4 vCPUs, 4 GiB RAM and
  {"ARM64 virt" if arm else "x86-64 Q35"}. Attach this writable disk first as VirtIO Block.
  {disk}
  Use VirtIO GPU, RNG, keyboard and tablet (or USB 3 keyboard and tablet).
  Use VirtIO networking with DHCP and NAT. A single adapter serves Orbit
  and DeepSeek. The included profiles use separate adapters for Linux apps.
  No ISO, host key, extra kernel, initrd, data disk or install step is needed.

First minute
  The browser starts as an address bar. Use F1 for Orbit, F5 then 我的文件
  for My Files, Ctrl+Alt+T for Terminal and F7 for the Dock.
  The interface is primarily Chinese. Ctrl+Space switches EN / 中 / あ.
  To enable AI, choose DeepSeek API Key in the top bar or press F6.
  Type your personal key from https://platform.deepseek.com/api_keys
  and a separate 12–128 printable ASCII passphrase twice. Tab moves
  between fields. Ctrl+A clears a field. Host clipboard sharing is off.
  Select 加密保存并启用. Unlock after a restart or press Esc to work offline.
  Click the orb and try "Give me a calculator with buttons." Requests
  can incur charges. Lock with F6 > DeepSeek API Key > 锁定.
  Use the top-right power icon and wait for shutdown before making a copy.
  The same disk holds files, cards and an encrypted copy of your key.
  Passphrase protection covers the key only. Avoid live memory snapshots.
  Keep your disk private. Never extract an update over an existing VM.

中文  /  快速上手

{zh}Windows x64 请安装含 GTK 和 UEFI 固件的 QEMU，完整解压后双击 Start-AIOS.cmd。
手动导入请选择 UEFI、关闭安全启动，4 核、4 GiB 内存，磁盘用 VirtIO Block。
文件、卡片和加密密钥都保存在这块磁盘上。更新时解压到新文件夹。
F1 打开 Orbit，F5 → 我的文件，Ctrl+Alt+T 打开终端，F7 打开程序坞。
按 F6 或点击顶栏的 DeepSeek API Key，手输密钥，两次输入独立口令。
口令为 12 到 128 个可打印的英文字符、数字、空格或符号。请妥善保管。
点击“加密保存并启用”，下次开机输入口令解锁，Esc 可跳过。
点底部输入球，试试“帮我画一个有按键的计算器”。云端请求可能计费。
仅密钥加密，避免保存带内存的快照。右上角电源键正常关机后再备份。

MIT license for AIOS. See THIRD-PARTY-NOTICES.zip for other components.
Downloads, sources and checksums / 发布文件、源码与校验值
{RELEASE}
https://github.com/tanguoran/AIOS/blob/{TAG}/README.zh-CN.md
""".replace("\n", "\r\n").encode("utf-8-sig")


def safe_root(root):
    path = root.resolve(strict=True)
    if path != Path.cwd().resolve() and not path.is_relative_to(Path("build").resolve()):
        raise ValueError("Expected a local build or a separate checkout under build/")
    return path


def pack(path, contents):
    sums = {}
    with tempfile.TemporaryDirectory(dir=OUT) as folder:
        tmp = Path(folder) / path.name
        with zipfile.ZipFile(tmp, "x", zipfile.ZIP_DEFLATED, compresslevel=4) as z:
            for name, data in sorted(contents.items()):
                if ".." in Path(name).parts or Path(name).is_absolute() or "\\" in name:
                    raise ValueError(name)
                method = zipfile.ZIP_STORED if name.endswith((".gif",".zip",".apk")) else zipfile.ZIP_DEFLATED
                if isinstance(data, bytes):
                    z.writestr(name, data, compress_type=method, compresslevel=4)
                    sums[name] = hashlib.sha256(data).hexdigest()
                else:
                    if data.is_symlink() or not data.resolve().is_relative_to(Path.cwd().resolve()):
                        raise ValueError(data)
                    sums[name] = digest(data)
                    z.write(data, name, compress_type=method, compresslevel=4)
            z.writestr("SHA256SUMS", "".join(f"{v}  {n}\n" for n,v in sums.items()))
        with zipfile.ZipFile(tmp) as z:
            for n, sha in sums.items():
                with z.open(n) as fd:
                    if hashlib.file_digest(fd, "sha256").hexdigest()!=sha:
                        raise ValueError(n)
        if tmp.stat().st_size >= 2 << 30:
            raise ValueError("Asset too large for release")
        tmp.replace(path)
        print(path, path.stat().st_size, digest(path), flush=True)


def local(arch):
    """Export a personal copy without requiring release-only source archives."""
    source = portable.current(arch)
    destination = portable.OUT / source.stem
    if destination.exists() or destination.is_symlink():
        print("Already exported. Existing VM left intact:", destination, flush=True)
        return
    name = "AIOS-" + ARCHES[arch] + ".qcow2"
    disk = f"{UTM}/Data/{name}" if arch=="aarch64" else name
    dll = Path("build/cross") / vm.GTK_KEYBOARD
    if dll.is_symlink() or not dll.is_file():
        raise ValueError(vm.GTK_KEYBOARD)
    with tempfile.TemporaryDirectory(dir=portable.OUT) as tmp:
        folder = Path(tmp) / "vm"
        (folder/disk).parent.mkdir(parents=True)
        shutil.copyfile(source, folder/disk)
        if digest(folder/disk)!=digest(source):
            raise RuntimeError("Local disk copy changed")
        shutil.copyfile(dll, folder/dll.name)
        if arch=="aarch64":
            (folder/UTM/"config.plist").write_bytes(profile.utm(name))
            (folder/UTM/"Data/efi_vars.fd").write_bytes(portable.arm_vars())
        else:
            (folder/"AIOS-vars.fd").write_bytes(portable.x86_vars())
        (folder/"Start-AIOS.cmd").write_bytes(profile.windows(arch, disk.replace("/", "\\"), digest(dll)))
        (folder/"START-HERE.txt").write_bytes(intro(arch,disk))
        shutil.copyfile("LICENSE", folder/"LICENSE")
        notices = Path(".cache/win") / NOTICES
        if not notices.is_file():
            notices = OUT / NOTICES
        if notices.is_file() and not notices.is_symlink():
            shutil.copyfile(notices, folder/NOTICES)
        folder.rename(destination)
        print("Personal VM:", destination, flush=True)


def factory_disk(root, arch, disk, virtual_size):
    """Independent release check on the assembled disk, before compression."""
    mib = 1 << 20
    last = virtual_size//512 - 1
    # qemu-img exposes read-only ranges of the guest address space. Never
    # mount a release disk or read the contents of a developer's state folder.
    def region(offset, size):
        with tempfile.TemporaryDirectory(dir=OUT) as temp:
            raw = Path(temp) / "range"
            opts = (f"driver=raw,offset={offset},size={size},file.driver=qcow2,"
                    "file.file.driver=file,file.file.filename=" + str(disk.resolve()).replace(",",",,"))
            subprocess.run([portable.IMG, "convert", "--image-opts", "-O", "raw", opts, raw], check=True)
            data = raw.read_bytes()
            if len(data)!=size:
                raise ValueError("Short disk read")
            return data
    start = region(0, 2*mib)
    end = region(virtual_size-mib, mib)
    if start[450] != 0xee or start[510:512]!=b"\x55\xaa":
        raise ValueError("Missing GPT protective MBR")
    entries = start[1024:1024+128*128]
    if entries!=end[-33*512:-512]:
        raise ValueError("Backup partition map mismatch")
    for hdr, lba, table in ((start[512:1024],1,2), (end[-512:],last,last-32)):
        crc = zlib.crc32(hdr[:16]+bytes(4)+hdr[20:92])
        if (hdr[:8]!=b"EFI PART" or struct.unpack_from("<I",hdr,16)[0]!=crc or
                struct.unpack_from("<QQ",hdr,24)!=(lba,last if lba==1 else 1) or
                struct.unpack_from("<QIII",hdr,72)!=(table,128,128,zlib.crc32(entries))):
            raise ValueError("Bad GPT header or CRC")
    if start[512+56:512+72]!=end[-512+56:-512+72]:
        raise ValueError("Backup disk GUID mismatch")
    sizes = (128,32,1024,896,16384)
    names = ("AIOSBOOT","AIOSDATA","ORBITWEB","AIOSLINUX","AIOSFILES")
    offset = mib
    for n,(name, count) in enumerate(zip(names,sizes)):
        row = entries[128*n:128*n+128]
        if (row[56:].decode("utf-16le").rstrip("\0")!=name or
                struct.unpack_from("<QQ",row,32)!=(offset//512,(offset+count*mib)//512-1)):
            raise ValueError("Unexpected partition layout " + name)
        offset += count*mib
    if offset+mib!=virtual_size or any(entries[5*128:]):
        raise ValueError("Unexpected space or additional partition")
    fs = start[mib:]
    if (fs[71:90]!=b"AIOSBOOT   FAT32   " or fs[:512]!=fs[6*512:7*512] or
            fs[512:1024]!=fs[7*512:8*512]):
        raise ValueError("FAT32 boot record or backup missing")
    folder = root / "out/cross/orbit" / arch
    revision = (folder/"current.txt").read_text(encoding="ascii").strip()
    if not re.fullmatch(r"[a-f0-9]{64}", revision):
        raise ValueError("Invalid image generation")
    blank = gzip.decompress((folder/revision/"data-empty.img.gz").read_bytes())
    if len(blank)!=32*mib or b"AIOSK001" in blank or region(129*mib,32*mib)!=blank:
        raise ValueError("Object partition differs from the empty build template")
    sb = region(2081*mib,4096)[1024:]
    # Fresh mke2fs root + journal + the identity and private/fresh markers.
    # A normal session mounts this partition a second time, even without edits.
    allocated = int.from_bytes(sb[:4],"little") - int.from_bytes(sb[16:20],"little")
    if (sb[56:58]!=b"\x53\xef" or sb[120:130]!=b"AIOSFILES\0" or allocated!=15
            or int.from_bytes(sb[52:54],"little")!=1):
        raise ValueError("Unexpected file volume history")
    print("PASS", arch, "GPT, FAT32, empty object template and fresh file volume",flush=True)


def images(root, targets):
    portable.OUT = safe_root(root) / "out/portable"
    for arch in targets:
        arm = arch == "aarch64"
        source = portable.current(arch)
        name = "AIOS-" + ARCHES[arch] + ".qcow2"
        disk = f"{UTM}/Data/{name}" if arm else name
        dll = root / "build/cross" / vm.GTK_KEYBOARD
        if dll.is_symlink() or not dll.is_file():
            raise ValueError(vm.GTK_KEYBOARD)
        info = json.loads(subprocess.check_output([portable.IMG, "info", "--output=json", source]))
        if info["format"]!="qcow2" or any(info.get(k) for k in ("backing-filename", "snapshots", "encrypted")):
            raise RuntimeError("Only freshly built standalone QCOW2 disks can be distributed")
        subprocess.run([portable.IMG, "check", "-q", "-f", "qcow2", source],check=True)
        factory_disk(root, arch, source, info["virtual-size"])
        entries = {
            disk: source,
            vm.GTK_KEYBOARD: dll,
            "Start-AIOS.cmd": profile.windows(arch, disk.replace("/", "\\"), digest(dll)),
            "LICENSE": Path("LICENSE"),
            NOTICES: OUT / NOTICES,
            "START-HERE.txt": intro(arch, disk),
        }
        if arm:
            entries[UTM + "/config.plist"] = profile.utm(name)
            entries[UTM + "/Data/efi_vars.fd"] = portable.arm_vars()
        else:
            entries["AIOS-vars.fd"] = portable.x86_vars()
        path = OUT / f"{BASE}-{ARCHES[arch]}.zip"
        pack(path, entries)
        verify_image(path, arch, source)


def verify_image(path, arch, source=None):
    with zipfile.ZipFile(path) as z:
        arm = arch == "aarch64"
        name = "AIOS-" + ARCHES[arch] + ".qcow2"
        disk = f"{UTM}/Data/{name}" if arm else name
        extra = UTM + "/config.plist" if arm else "AIOS-vars.fd"
        expected = {disk, extra, vm.GTK_KEYBOARD, "Start-AIOS.cmd", "LICENSE", NOTICES, "START-HERE.txt", "SHA256SUMS"}
        if arm:
            expected.add(UTM + "/Data/efi_vars.fd")
        if len(z.infolist()) != len(expected) or set(z.namelist()) != expected:
            raise ValueError("Unexpected VM members")
        boot = z.read("Start-AIOS.cmd").decode("ascii")
        if any(t in boot for t in ("-kernel", "-append", "-initrd", "-chardev", "restrict=on", "fw_cfg")):
            raise ValueError("Unexpected host dependency")
        if boot.count("virtio-net-pci,netdev=")!=8 or disk.replace("/","\\") not in boot:
            raise ValueError("Bad launcher profile")
        if arm:
            if z.read(UTM + "/Data/efi_vars.fd") != portable.arm_vars():
                raise ValueError("Invalid ARM64 UEFI variables")
            config = plistlib.loads(z.read(extra))
            if (config["Backend"]!="QEMU" or not config["QEMU"]["UEFIBoot"]
                    or config["System"]["Architecture"]!="aarch64" or len(config["Drive"])!=1
                    or config["Drive"][0]["ImageName"]!=name or config["Drive"][0]["ReadOnly"]
                    or config["Drive"][0]["Interface"]!="VirtIO"
                    or config["Sharing"]["ClipboardSharing"] or len(config["Serial"])!=1):
                raise ValueError("Bad UTM settings")
        elif z.read(extra)!=portable.x86_vars():
            raise ValueError("Invalid UEFI variables")
        manifest = {line[66:]: line[:64] for line in z.read("SHA256SUMS").decode().splitlines()}
        if set(manifest)!=expected-{"SHA256SUMS"} or manifest[vm.GTK_KEYBOARD] not in boot:
            raise ValueError("Invalid disk manifest")
        if source and digest(source)!=manifest[disk]:
            raise ValueError("The disk changed during packaging")
        print(arch, disk, manifest[disk], flush=True)


def kit():
    # git archive contains only committed source, with no refs, history, local
    # configuration, app caches, credentials, VM images or host-side settings.
    if subprocess.check_output(["git","status","--porcelain"]):
        raise RuntimeError("Commit and review the release tree first")
    blob = subprocess.check_output(["git","archive","--format=zip","HEAD"])
    files = {}
    forbidden = re.compile(r"(^|/)(?:\.env(?:\.|$)|\.cache/|build/|out/|apikey(?:\.|$))|\.(?:dpapi|pem|key|textclipping|qcow2|img|vhdx|pfx)$",re.I)
    with zipfile.ZipFile(io.BytesIO(blob)) as source:
        for m in source.infolist():
            if m.is_dir():
                continue
            if forbidden.search(m.filename) or (m.external_attr>>16)&0o170000 == 0o120000:
                raise ValueError(m.filename)
            data = source.read(m)
            if re.search(rb"(?:sk-[A-Za-z0-9_-]{24,}|gh[pousr]_[A-Za-z0-9]{30,}|-----BEGIN (?:\w+ )?PRIVATE KEY-----)",data):
                raise ValueError("Review " + m.filename)
            if m.filename.lower().endswith(".cmd"):
                data = data.replace(b"\r\n",b"\n").replace(b"\n",b"\r\n")
            files["AIOS/"+m.filename]=data
    packages = json.loads(files["AIOS/tools/cross/packages.json"])
    for name in sorted(KERNELS):
        f = Path(".cache/win") / name
        if digest(f) != packages[name]:
            raise ValueError(name)
        files["AIOS/.cache/win/"+name] = f
    files["AIOS/.cache/win/"+NOTICES] = OUT / NOTICES
    files["REVISION"] = subprocess.check_output(["git","rev-parse","HEAD"])
    pack(OUT/KIT, files)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("action", choices=("images","kit","demos","checksums","verify"))
    cli.add_argument("--build", type=Path, default=Path("."))
    cli.add_argument("--arch", choices=(*ARCHES, "all"), default="all")
    args = cli.parse_args()
    targets = list(ARCHES) if args.arch=="all" else [args.arch]
    OUT.mkdir(exist_ok=True, parents=True)
    if args.action=="images":
        images(args.build,targets)
    elif args.action=="kit":
        kit()
    elif args.action=="demos":
        for name in DEMOS:
            src = Path("out/AIOS-Showcase") / name
            if src.is_symlink() or not src.is_file():
                raise ValueError(name)
            shutil.copyfile(src, OUT/name)
            print(name, digest(OUT/name))
    elif args.action=="checksums":
        (OUT/"SHA256SUMS").write_text("".join(f"{digest(OUT/n)}  {n}\n" for n in sorted(ASSETS)),
                                      encoding="ascii", newline="\n")
    else:
        sums = {line[66:]:line[:64] for line in (OUT/"SHA256SUMS").read_text().splitlines()}
        if set(sums) != set(ASSETS):
            raise ValueError("Unexpected releases in manifest")
        for n, sha in sums.items():
            file = OUT / n
            if file.is_symlink() or digest(file)!=sha or not 0 < file.stat().st_size < (2 << 30):
                raise ValueError(n)
            if n.endswith(".zip"):
                with zipfile.ZipFile(file) as z:
                    if z.testzip() is not None:
                        raise ValueError(n)
            print("OK", n, flush=True)
        portable.OUT = safe_root(args.build) / "out/portable"
        for a in targets:
            verify_image(OUT/f"{BASE}-{ARCHES[a]}.zip", a, portable.current(a))


if __name__ == "__main__":
    main()
