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

from compile_guest import BUILD, CACHE, LIBS, MACHINES, PROGRAMS as BASE, ZIG, unit_flag, verify_elf


def units(folder, names):
    return tuple(f"{folder}/{name}" for name in names.split())


# Mirror orbit/Build.mk. Retain the directory to distinguish both main.cpp files.
BROWSER = (units("src", "native_binding native_input native_paint") +
           units("orbit", "browser controls surface session"))
PROGRAMS = {
    "aios-protocol": (units("src", BASE["aios-protocol"]) + BROWSER
                      + ("src/linux_host",) + units("orbit", "bridge intent host downloads card_manager card_services")),
    "aios-core": units("src", BASE["aios-core"]),
    "orbit": BROWSER + ("src/raster", "orbit/main"),
    "orbit-launch": ("orbit/launch",),
    "orbit-site": ("orbit/site",),
    "orbit-egress": ("orbit/egress",),
}


CARD_OVERLAY = ("aios-protocol", "orbit-launch")


def toolchain(arch):
    if arch not in MACHINES:
        raise ValueError(f"Unsupported Orbit architecture: {arch}")
    base = BUILD / arch
    libs = [base / "curl/lib/libcurl.a", *(base / "usr/lib" / f"lib{lib}.a" for lib in LIBS)]
    if not all(lib.is_file() for lib in libs):
        raise FileNotFoundError(f"Build the base libraries first: AIOS.cmd build {arch}")
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    cxx = [ZIG, "c++", "-target", f"{arch}-linux-musl", "-static", "-O2", "-g",
           "-std=c++17", "-fno-exceptions", "-fno-rtti", "-DNDEBUG", "-DAIOS_ORBIT", "-DAIOS_WEB_CARDS",
           "-Isrc", "-Iorbit", "-I.cache/win/json-3.12.0/include", "-I.cache/win/curl-8.23.0/include",
           "-I.cache/sqlite"]
    return env, cxx, libs


def compile_orbit(arch, *, cards=False, check_only=False):
    env, cxx, libs = toolchain(arch)
    base = BUILD / arch
    # Only the disposable card test includes fixtures and test controls.
    # Keep its object files and binaries out of both daily build trees.
    programs = {name: PROGRAMS[name] for name in CARD_OVERLAY} if cards else PROGRAMS
    root = base / ("cards" if cards else "orbit")
    if not check_only:
        for folder in ("src", "orbit"):
            (root / "obj" / folder).mkdir(parents=True, exist_ok=True)
    if not cards and not check_only:
        from sqlite_guest import compile_sqlite
        sqlite = compile_sqlite(arch)
    if cards:
        cxx.append("-DAIOS_CARDS")
    flags = hashlib.sha256(str(cxx).encode())
    dependencies = [Path(__file__), Path("tools/cross/compile_guest.py"),
                    Path("tools/cross/packages.json"), Path("tools/cross/setup.py"), Path("tools/sqlite_source.py")]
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
        if check_only:
            raise RuntimeError(f"Stale Orbit objects ({src}). Run AIOS.cmd orbit-build {arch} before injecting faults.")
        print("CXX", arch, src, flush=True)
        staged = target.with_suffix(".tmp.o")
        includes = ["-idirafter", BUILD/arch/"usr/include"] if unit in ("src/local_key","src/inference") else []
        subprocess.run([*cxx, *includes, unit_flag(key), "-c", src, "-o", staged], check=True, env=env)
        staged.replace(target)
        stamp.write_text(key.hexdigest())

    sources = sorted({unit for program in programs.values() for unit in program})
    if check_only:
        for unit in sources:
            compile_one(unit)
        return root
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(compile_one, sources))
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        for name, program in programs.items():
            binary = Path(tmp) / name
            stripped = binary.with_suffix(".stripped")
            link = [*libs, "-pthread"] if name == "aios-protocol" else []
            if name == "aios-core":
                link.append(sqlite)
            print("LINK", arch, name, flush=True)
            subprocess.run([*cxx, *map(obj, program), *link, "-o", binary], check=True, env=env)
            subprocess.run([ZIG, "objcopy", "--strip-all", binary, stripped], check=True, env=env)
            for file in (binary, stripped):
                verify_elf(arch, file.read_bytes())
        for name in programs:
            for suffix in ("", ".stripped"):
                (Path(tmp) / (name + suffix)).replace(root / (name + suffix))
    return root


if __name__ == "__main__":
    for target in sys.argv[1:] or MACHINES:
        compile_orbit(target)
