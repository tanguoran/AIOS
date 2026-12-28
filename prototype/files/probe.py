"""Windows-only feasibility check. No physical disk, app image or network."""
import gzip
import os
from pathlib import Path
import subprocess
import sys
import tarfile
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools/cross"))
from compile_guest import BUILD, CACHE, ZIG, packages
import guest_checks


def probe(arch):
    package = next(p for p in packages(arch) if p.name.startswith("linux-virt-"))
    with tarfile.open(package, ignore_zeros=True) as kernel:
        driver = next(entry for entry in kernel if entry.name.endswith("/fs/fuse/fuse.ko.gz"))
        module = gzip.decompress(kernel.extractfile(driver).read())
    print(arch, package.name, driver.name, flush=True)
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        tmp = Path(folder)
        binary = tmp / "test-file-projection"
        subprocess.run([ZIG, "cc", "-static", "-target", f"{arch}-linux-musl", "-std=c11",
                        "-Wall", "-Wextra", "-Werror", "-Os", "-s", "-o", binary,
                        Path(__file__).with_name("projection.c")], env=env, check=True)
        catalog = tmp / "test-file-catalog"
        subprocess.run([ZIG, "c++", "-static", "-target", f"{arch}-linux-musl", "-std=c++17",
                        "-Isrc", "-I.cache/win/json-3.12.0/include", "-fno-exceptions", "-fno-rtti",
                        "-O1", "-UNDEBUG", "-s", "-o", catalog, Path(__file__).with_name("catalog.cpp")],
                       env=env, check=True)
        files = {"test-fuse.ko": module, "test-file-tools.json": Path(__file__).with_name("tools.json").read_bytes()}
        log = guest_checks.run(arch, tmp, "files", [binary, catalog], files)
        for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
            if line.startswith(("FILES ", "AIOS_FILES_")):
                print(arch, line)


if __name__ == "__main__":
    if os.name != "nt" or Path.cwd() != ROOT:
        raise SystemExit("Run in the repository root with the Windows cross toolchain.")
    BUILD.mkdir(exist_ok=True, parents=True)
    for target in ("x86_64", "aarch64"):
        probe(target)
