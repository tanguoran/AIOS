"""Build Orbit's dynamic WPE client on Windows with Zig's Linux/glibc target."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

from compile_guest import BUILD, CACHE, MACHINES, ZIG


INTERPRETERS = {
    "x86_64": "/lib64/ld-linux-x86-64.so.2",
    "aarch64": "/lib/ld-linux-aarch64.so.1",
}


def verify_dynamic(arch, data, required):
    """Require a Linux PIE with runtime sonames, never paths into the host cache."""
    if (data[:6] != b"\x7fELF\x02\x01" or
            struct.unpack_from("<HH", data, 16) != (3, MACHINES[arch])):
        raise ValueError(f"Expected 64-bit {arch} PIE")
    start, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    headers = [struct.unpack_from("<IIQQQQQQ", data, start + i*size) for i in range(count)]

    def segment(kind):
        for h in headers:
            if h[0] == kind:
                return data[h[2]:h[2]+h[5]]
        raise ValueError(f"Missing ELF program header {kind}")

    if segment(3) != INTERPRETERS[arch].encode() + b"\0":
        raise ValueError(f"Unexpected ELF interpreter for {arch}")
    dynamic = list(struct.iter_unpack("<QQ", segment(2)))
    if any(tag in (15, 29) for tag, _ in dynamic):
        raise ValueError("Dynamic guest program must use the guest's library search path")
    addr = dict(dynamic)[5]  # DT_STRTAB holds a virtual address.
    offset = next(h[2] + addr - h[3] for h in headers
                  if h[0] == 1 and h[3] <= addr < h[3] + h[5])
    needed = [data[offset+s:].split(b"\0", 1)[0].decode("ascii")
              for tag, s in dynamic if tag == 1]
    if ("libc.so.6" not in needed or not any(n.startswith(required) for n in needed)
            or any("/" in n or "\\" in n for n in needed)):
        raise ValueError(f"Unexpected dynamic guest dependencies: {needed}")
    return needed


def verify_web(arch, data):
    return verify_dynamic(arch, data, "libWPEWebKit-2.0.so.")


def compile_wpe(arch, name, sources, *, fixtures=False):
    if arch not in INTERPRETERS:
        raise ValueError(f"Unsupported Orbit architecture: {arch}")
    target = f"{arch}-linux-gnu"
    usr = CACHE / "orbit" / arch / "sysroot/usr"
    lib = usr / "lib" / target
    include = usr / "include"
    # Mirror wpe-webkit-2.0 and wpe-platform-headless-2.0 from the locked
    # Debian packages. No Linux pkgconf executable is run on the Windows host.
    headers = [include / "wpe-webkit-2.0", include / "wpe-webkit-2.0/wpe-platform",
               include / "wpe-1.0", include / "libsoup-3.0", include / "glib-2.0",
               lib / "glib-2.0/include"]
    libraries = ["WPEWebKit-2.0", "soup-3.0", "wpe-1.0", "gio-2.0", "gobject-2.0", "glib-2.0"]
    for path in [*headers, *(lib / f"lib{name}.so" for name in libraries)]:
        if not path.exists():
            raise FileNotFoundError(f"Incomplete Orbit sysroot: {path}")
    out = BUILD / arch / ("cards" if fixtures else "orbit")
    out.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    # WPE exposes a C ABI. Keep Zig's libc++ inside the executable, using
    # Debian shared libraries for WebKit and GLib and Zig's glibc import stubs.
    args = [ZIG, "c++", "-target", target + ".2.39", "-std=c++17", "-O2", "-s",
            "-fPIE", "-pie", "-fno-exceptions", "-fno-rtti", "-Wall", "-Wextra",
            "-Wpedantic", "-DAIOS_ORBIT", "-DWPE_ENABLE_XKB=1", "-Isrc", "-Iorbit",
            "-I.cache/win/json-3.12.0/include", "-pthread"]
    if fixtures:
        args.append("-DAIOS_CARDS")
    for path in headers:
        args.extend(["-isystem", path])
    args.extend(["-idirafter", include, "-idirafter", include / target,
                 *sources, "orbit/surface.cpp",
                 "-Wl,--allow-shlib-undefined", "-L", lib, *("-l" + n for n in libraries)])
    binary = out / name
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        staged = Path(tmp) / binary.name
        print("CXX", arch, binary.name, flush=True)
        subprocess.run([*args, "-o", staged], env=env, check=True)
        needed = verify_web(arch, staged.read_bytes())
        staged.replace(binary)
    print("ELF", arch, INTERPRETERS[arch], *needed, flush=True)
    return binary


def compile_web(arch):
    compile_wpe(arch, "cards-runtime", ("orbit/cards-runtime.cpp",))
    return compile_wpe(arch, "web-runtime", ("orbit/runtime.cpp", "orbit/engine.cpp"))


if __name__ == "__main__":
    for target_arch in sys.argv[1:] or INTERPRETERS:
        compile_web(target_arch)
