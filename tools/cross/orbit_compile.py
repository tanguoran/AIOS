"""Build Orbit's static Linux/musl programs separately from the base guests.

Run AIOS.cmd build for the target first. Web Runtime uses a separate glibc
sysroot and WPE WebKit, so it is deliberately not linked by this module.
"""
import concurrent.futures
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from compile_guest import BUILD, CACHE, LIBS, MACHINES, PROGRAMS as BASE, ZIG, verify_elf


def units(folder, names):
    return tuple(f"{folder}/{name}" for name in names.split())


# Mirror orbit/Build.mk. Retain the directory to distinguish both main.cpp files.
BROWSER = (units("src", "native_binding native_input native_paint") +
           units("orbit", "browser controls surface session"))
PROGRAMS = {
    "aios-protocol": (units("src", BASE["aios-protocol"]) + BROWSER
                      + units("orbit", "bridge intent host")),
    "aios-core": units("src", BASE["aios-core"]),
    "orbit": BROWSER + ("src/raster", "orbit/main"),
    "orbit-launch": ("orbit/launch",),
    "orbit-site": ("orbit/site",),
    "orbit-egress": ("orbit/egress",),
}


def compile_orbit(arch):
    if arch not in MACHINES:
        raise ValueError(f"Unsupported Orbit architecture: {arch}")
    base = BUILD / arch
    libs = [base / "curl/lib/libcurl.a", *(base / "usr/lib" / f"lib{lib}.a" for lib in LIBS)]
    if not all(lib.is_file() for lib in libs):
        raise FileNotFoundError(f"Build the base libraries first: AIOS.cmd build {arch}")
    root = base / "orbit"
    for folder in ("src", "orbit"):
        (root / "obj" / folder).mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    cxx = [ZIG, "c++", "-target", f"{arch}-linux-musl", "-static", "-O2", "-g",
           "-std=c++17", "-fno-exceptions", "-fno-rtti", "-DNDEBUG", "-DAIOS_ORBIT",
           "-Isrc", "-Iorbit", "-I.cache/win/json-3.12.0/include", "-I.cache/win/curl-8.23.0/include"]
    flags = hashlib.sha256(str(cxx).encode())
    dependencies = [Path(__file__), Path("tools/cross/compile_guest.py"),
                    Path("tools/cross/packages.json"), Path("tools/cross/setup.py")]
    for folder in ("src", "orbit"):
        dependencies.extend(sorted(Path(folder).glob("*.hpp")))
        dependencies.extend(sorted(Path(folder).glob("*.h")))
    for path in dependencies:
        flags.update(path.read_bytes())

    def obj(unit):
        return root / "obj" / f"{unit}.o"

    def compile_one(unit):
        src = Path(f"{unit}.cpp")
        key = flags.copy()
        key.update(src.read_bytes())
        target = obj(unit)
        stamp = target.with_suffix(".hash")
        if target.is_file() and stamp.is_file() and stamp.read_text() == key.hexdigest():
            return
        print("CXX", arch, src, flush=True)
        staged = target.with_suffix(".tmp.o")
        subprocess.run([*cxx, "-c", src, "-o", staged], check=True, env=env)
        staged.replace(target)
        stamp.write_text(key.hexdigest())

    sources = sorted({unit for program in PROGRAMS.values() for unit in program})
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(compile_one, sources))
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        for name, program in PROGRAMS.items():
            binary = Path(tmp) / name
            stripped = binary.with_suffix(".stripped")
            link = [*libs, "-pthread"] if name == "aios-protocol" else []
            print("LINK", arch, name, flush=True)
            subprocess.run([*cxx, *map(obj, program), *link, "-o", binary], check=True, env=env)
            subprocess.run([ZIG, "objcopy", "--strip-all", binary, stripped], check=True, env=env)
            for file in (binary, stripped):
                verify_elf(arch, file.read_bytes())
        for name in PROGRAMS:
            for suffix in ("", ".stripped"):
                (Path(tmp) / (name + suffix)).replace(root / (name + suffix))
    return root


if __name__ == "__main__":
    for target in sys.argv[1:] or MACHINES:
        compile_orbit(target)
