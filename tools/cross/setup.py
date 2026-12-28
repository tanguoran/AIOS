"""Install the Windows tools into this checkout only, without running installers."""
from concurrent.futures import ThreadPoolExecutor
import hashlib
import importlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tarfile
import zipfile
import tempfile
import threading

from compile_guest import CACHE

PYPI = "https://files.pythonhosted.org/packages/"
NOTO = "https://raw.githubusercontent.com/notofonts/noto-cjk/Sans2.004/"
TOOLS = {
    "zig.zip": ("e4f7e089a44d5ce34181853a90cdb8456e63c6640f5d44b844a117055326c375",
                PYPI + "9d/53/b15661c6f4442c0e1ec1223c17f7a47e5cc108cb171bbdadbc675479582d/ziglang-0.14.1-py3-none-win_amd64.whl"),
    "qemu.exe": ("43314f79211c787b33cbee2647fd7dadeb95d805643c34613279663177a1e64a",
                 "https://qemu.weilnetz.de/w64/2026/qemu-w64-setup-20261218.exe"),
    "json.tar.gz": ("4b92eb0c06d10683f7447ce9406cb97cd4b453be18d7279320f7b2f025c10187",
                    "https://codeload.github.com/nlohmann/json/tar.gz/refs/tags/v3.12.0"),
    "curl.tar.xz": ("8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5",
                    "https://curl.se/download/curl-8.23.0.tar.xz"),
    "NotoSansCJKsc-Regular.otf": ("2c76254f6fc379fddfce0a7e84fb5385bb135d3e399294f6eeb6680d0365b74b",
                                 NOTO + "Sans/OTF/SimplifiedChinese/NotoSansCJKsc-Regular.otf"),
    "OFL.txt": ("6a73f9541c2de74158c0e7cf6b0a58ef774f5a780bf191f2d7ec9cc53efe2bf2", NOTO + "LICENSE"),
    "ffmpeg.zip": ("02fa47c83703c37df6bfe4896aab339013f62bf02c5ebf2dce6da56af04ffc0a",
                   PYPI + "2c/c6/fa760e12a2483469e2bf5058c5faff664acf66cadb4df2ad6205b016a73d/imageio_ffmpeg-0.6.0-py3-none-win_amd64.whl"),
    "pillow.zip": ("ff3fe9eb621fbb9db4c4be33ab946f6bac5f98ab50ca8d3260503653656c961b",
                   PYPI + "ff/cd/73a79ecdc822076002eb24b5e1e4a530b0bb5310fcb6d239abbec877110b/pillow-13.0.0-cp312-cp312-win_amd64.whl"),
    "cmake.zip": ("f1ea1fe826355560e8976c3d5794d9357444209bc0e0d56676c71e6a571fd474",
                  PYPI + "84/4b/e433ab430c580ec8e3d54cb2ec5c7ea76ae0b1e6ef2c2998c854f21d7780/cmake-3.31.10-py3-none-win_amd64.whl"),
    "ninja.zip": ("fb8ee8719f8af47fed145cced4a85f0755dd55d45b2bddaf7431fa89803c5f3e",
                  PYPI + "29/45/c0adfbfb0b5895aa18cec400c535b4f7ff3e52536e0403602fc1a23f7de9/ninja-1.13.0-py3-none-win_amd64.whl"),
    "zstd.zip": ("ffef5a74088f1e09947aecf91011136665152e0b4b359c42be3373897fb39b01",
                 PYPI + "79/3b/fa54d9015f945330510cb5d0b0501e8253c127cca7ebe8ba46a965df18c5/zstandard-0.25.0-cp312-cp312-win_amd64.whl"),
}


# Alpine removes superseded kernels from its stable mirror. The release
# build kit carries the exact two APKs from packages.json, never a live disk.
KERNELS = {f"{a}/linux-virt-6.18.69-r0.apk" for a in ("x86_64", "aarch64")}
KIT = "AIOS-v0.0.7-preview.1-build-kit.zip"
KIT_URL = "https://github.com/tanguoran/AIOS/releases/download/v0.0.7-preview.1/" + KIT
kit_lock = threading.Lock()


def recover_kernel(name, expected, part):
    if name not in KERNELS:
        raise ValueError("Unexpected release fallback")
    with kit_lock:
        archive = CACHE / KIT
        if not archive.is_file():
            print("Using the pinned kernels from the preview build kit", flush=True)
            with tempfile.TemporaryDirectory(dir=CACHE) as tmp:
                incoming = Path(tmp) / "download"
                subprocess.run(["curl.exe", "--proto", "=https", "--proto-redir", "=https",
                                "-fsSL", "--retry", "3", "--connect-timeout", "20", "--max-time", "1800",
                                KIT_URL, "-o", incoming], check=True)
                incoming.replace(archive)
        # Read a single known member, never extract or run code from this ZIP.
        with zipfile.ZipFile(archive) as z:
            member = z.getinfo("AIOS/.cache/win/" + name)
            if member.file_size > 128 << 20:
                raise ValueError("Unexpected kernel size")
            data = z.read(member)
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f"Unexpected kernel checksum: {name}")
        part.write_bytes(data)


def fetch(item):
    name, (expected, url) = item
    dst = CACHE / name
    dst.parent.mkdir(parents=True, exist_ok=True)
    if not dst.is_file():
        print("GET", name, flush=True)
        part = dst.with_suffix(dst.suffix + ".part")
        cmd = ["curl.exe", "--proto", "=https", "--proto-redir", "=https",
               "-fsSL", "--retry", "3", "--connect-timeout", "20",
               "--max-time", "3600" if name == "qemu.exe" else "600", url, "-o", part]
        # The Windows QEMU installer is large. Preserve a partial download
        # between setup runs. A stale fragment never passes the SHA check.
        resume = name == "qemu.exe" and part.is_file() and part.stat().st_size > 0
        if resume and hashlib.sha256(part.read_bytes()).hexdigest() != expected:
            result = subprocess.run([*cmd, "--continue-at", "-"], stderr=subprocess.PIPE)
            if result.returncode or hashlib.sha256(part.read_bytes()).hexdigest() != expected:
                resume = False
        if not resume:
            result = subprocess.run(cmd, check=name not in KERNELS,
                                    stderr=subprocess.PIPE if name in KERNELS else None)
            if result.returncode:
                recover_kernel(name, expected, part)
        if hashlib.sha256(part.read_bytes()).hexdigest() != expected:
            raise ValueError(f"Download failed checksum: {name}")
        part.replace(dst)
    if hashlib.sha256(dst.read_bytes()).hexdigest() != expected:
        raise ValueError(f"Invalid cache entry: {dst}")


def setup():
    apk = json.loads(Path("tools/cross/packages.json").read_text())
    debug = json.loads(Path("tools/cross/gdb.json").read_text())
    files = dict(TOOLS)
    for name, sha in apk.items():
        files[name] = sha, "https://dl-cdn.alpinelinux.org/alpine/v3.23/main/" + name
    for name, sha in debug.items():
        files["debug/" + name] = sha, "https://repo.msys2.org/mingw/mingw64/" + name
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(fetch, files.items()))
    for name, folder in (("pillow", "site"), ("zstd", "site"), ("cmake", "cmake-tools"),
                         ("zig", ".")):
        with zipfile.ZipFile(CACHE / (name + ".zip")) as archive:
            archive.extractall(CACHE / folder)
    for name, target in (("ninja", "cmake-tools/bin/ninja.exe"),
                         ("ffmpeg", "ffmpeg-win-x86_64-v7.1.exe")):
        with zipfile.ZipFile(CACHE / (name + ".zip")) as archive:
            exe = next(p for p in archive.namelist() if p.endswith("/" + Path(target).name))
            (CACHE / target).parent.mkdir(parents=True, exist_ok=True)
            (CACHE / target).write_bytes(archive.read(exe))
    for name in ("json.tar.gz", "curl.tar.xz"):
        with tarfile.open(CACHE / name) as t:
            t.extractall(CACHE, members=[m for m in t if m.isfile() and
                         (name.startswith("curl") or m.name.startswith("json-3.12.0/include/"))],
                         filter="data")
    qemu = CACHE / "qemu"
    if not all((qemu / f"qemu-system-{a}.exe").exists() for a in ("aarch64", "x86_64")):
        import winreg
        seven = shutil.which("7z.exe")
        if not seven:
            try:
                with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\7-Zip") as key:
                    seven = Path(winreg.QueryValueEx(key, "Path")[0]) / "7z.exe"
            except OSError:
                seven = Path(os.environ["ProgramFiles"]) / "7-Zip/7z.exe"
        subprocess.run([seven, "x", "-y", CACHE / "qemu.exe", "-o" + str(qemu)], check=True)
    # Python caches a missing ..\site directory during first-run imports.
    # Discover the just-extracted wheels in this same setup process.
    importlib.invalidate_caches()
    import zstandard
    for name in debug:
        with (CACHE / "debug" / name).open("rb") as f:
            with zstandard.ZstdDecompressor().stream_reader(f) as stream:
                with tarfile.open(fileobj=stream, mode="r|") as t:
                    for m in t:
                        if m.isfile() and (m.name.startswith(("mingw64/bin/", "mingw64/share/gdb/"))
                                           or m.name.startswith("mingw64/lib/python") and "/test/" not in m.name):
                            t.extract(m, CACHE / "debug", filter="data")
    print("Windows cross tools ready", flush=True)


if __name__ == "__main__":
    setup()
