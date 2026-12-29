"""Compile AIOS C++ sources for Linux/musl from a native Windows host."""
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tarfile

CACHE = Path(".cache/win")
BUILD = Path("build/cross")
ZIG = CACHE / "ziglang/zig.exe"
MACHINES = {"x86_64": 62, "aarch64": 183}
PROGRAMS = {
    "aios-core": "main core server store personal_store",
    "aios-files": "file_volume home_agent file_home file_store file_bytes file_queries file_operations file_mutations file_transfer",
    "aios-shell": "shell",
    "aios-canvas": "canvas raster media display",
    "aios-protocol": ("protocol_main arrange_service local_key voice inference ai_tools conversation conversation_context conversation_mcp "
                      "protocol protocol_scenes protocol_ui folder_cards folder_jobs file_open personal_client raster display"),
}
LIBS = ("ssl", "crypto", "z")


def packages(arch):
    for name, digest in json.loads(Path("tools/cross/packages.json").read_text()).items():
        if name.startswith(arch + "/"):
            src = CACHE / name
            if hashlib.sha256(src.read_bytes()).hexdigest() != digest:
                raise ValueError(f"Checksum mismatch: {src}")
            yield src


def extract_libs(arch):
    root = BUILD / arch
    for apk in packages(arch):
        if "-static-" not in apk.name and "-dev-" not in apk.name:
            continue
        with tarfile.open(apk, ignore_zeros=True) as tar:
            for entry in tar:
                if entry.isfile() and (entry.name.startswith("usr/include/") or
                                       entry.name.endswith(".a")):
                    tar.extract(entry, root, filter="data")


def build_curl(arch):
    root = (BUILD / arch).resolve()
    prefix = (root / "usr").as_posix()
    tools = CACHE / "cmake-tools"
    cmake = tools / "cmake/data/bin/cmake.exe"
    ninja = (tools / "bin/ninja.exe").resolve().as_posix()
    zig = ZIG.resolve().as_posix()
    lib = root / "curl/lib/libcurl.a"
    rules = root / "archives.cmake"
    rules.write_text('set(CMAKE_C_ARCHIVE_CREATE "<CMAKE_AR> ar qc <TARGET> <OBJECTS>")\n'
                     'set(CMAKE_C_ARCHIVE_FINISH "<CMAKE_AR> ranlib <TARGET>")\n')
    settings = {
        "CMAKE_SYSTEM_NAME": "Linux", "CMAKE_SYSTEM_PROCESSOR": arch,
        "CMAKE_MAKE_PROGRAM": ninja, "CMAKE_BUILD_TYPE": "Release",
        "CMAKE_C_COMPILER": f"{zig};cc;-target;{arch}-linux-musl",
        "CMAKE_AR": zig, "CMAKE_USER_MAKE_RULES_OVERRIDE": rules.as_posix(),
        "CMAKE_FIND_ROOT_PATH": prefix, "CMAKE_FIND_ROOT_PATH_MODE_LIBRARY": "ONLY",
        "CMAKE_FIND_ROOT_PATH_MODE_INCLUDE": "ONLY",
        "OPENSSL_ROOT_DIR": prefix, "OPENSSL_USE_STATIC_LIBS": "ON",
        "ZLIB_ROOT": prefix, "CURL_CA_BUNDLE": "/etc/ssl/certs/ca-certificates.crt",
        "CURL_CA_PATH": "none", "CURL_USE_OPENSSL": "ON", "CURL_ZLIB": "ON",
        "CURL_USE_PKGCONFIG": "OFF", "BUILD_SHARED_LIBS": "OFF", "BUILD_STATIC_LIBS": "ON",
        "BUILD_TESTING": "OFF", "BUILD_CURL_EXE": "OFF", "BUILD_LIBCURL_DOCS": "OFF",
        "ENABLE_CURL_MANUAL": "OFF", "CURL_USE_LIBPSL": "OFF", "CURL_USE_LIBSSH2": "OFF",
        "CURL_DISABLE_COOKIES": "ON", "CURL_DISABLE_PROXY": "ON",
        "CURL_BROTLI": "OFF", "CURL_ZSTD": "OFF", "USE_NGHTTP2": "OFF",
    }
    for protocol in ("DICT FILE FTP GOPHER IMAP LDAP LDAPS MQTT POP3 IPFS RTSP "
                     "SMTP WEBSOCKETS TELNET TFTP").split():
        settings["CURL_DISABLE_" + protocol] = "ON"
    subprocess.run([cmake, "-S", CACHE / "curl-8.23.0", "-B", root / "curl", "-G", "Ninja",
                    *(f"-D{k}={v}" for k, v in settings.items())], check=True)
    subprocess.run([cmake, "--build", root / "curl", "-j", "10"], check=True)
    return lib


def verify_elf(arch, data):
    if (data[:6] != b"\x7fELF\x02\x01" or
            struct.unpack_from("<H", data, 18)[0] != MACHINES[arch]):
        raise ValueError(f"Expected ELF64 {arch}")
    start, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    headers = [struct.unpack_from("<IIQQQQQQ", data, start+i*size) for i in range(count)]
    kinds = {h[0] for h in headers}
    # Alpine's static PIE BusyBox has relocations but no interpreter or DT_NEEDED.
    needed = any(tag == 1 for h in headers if h[0] == 2
                 for tag, _ in struct.iter_unpack("<QQ", data[h[2]:h[2]+h[5]]))
    if 1 not in kinds or 3 in kinds or needed:
        raise ValueError("Expected statically linked program")


def compile_windows_keyboard():
    # Both Linux targets use the same x64 Windows QEMU distribution.
    import vm
    env = dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE / "zig-cache").resolve()))
    subprocess.run([ZIG, "cc", "-target", "x86_64-windows-gnu", "-std=c11", "-Os", "-s",
                    "-Wall", "-Wextra", "-Werror", "-shared",
                    Path(__file__).with_name("gtk_guest_keyboard.c"), "-limm32", "-luser32",
                    "-o", BUILD / vm.GTK_KEYBOARD], check=True, env=env)


def unit_flag(stamp):
    # Zig also caches the compiled object. Pass our complete source/header
    # fingerprint through that layer: a cache hit for an older class layout
    # can otherwise leave a caller allocating less than its constructor uses.
    return "-DAIOS_UNIT_FINGERPRINT=h" + stamp.hexdigest()


def compile_guest(arch):
    from sqlite_guest import compile_sqlite
    root = BUILD / arch
    root.mkdir(parents=True, exist_ok=True)
    os.environ["ZIG_GLOBAL_CACHE_DIR"] = str((CACHE / "zig-cache").resolve())
    extract_libs(arch)
    curl = build_curl(arch)
    sqlite = compile_sqlite(arch)
    base = [ZIG, "c++", "-target", f"{arch}-linux-musl", "-static", "-O2", "-g",
            "-std=c++17", "-fno-exceptions", "-fno-rtti", "-DNDEBUG", "-Isrc",
            "-I.cache/win/json-3.12.0/include", "-I.cache/win/curl-8.23.0/include", "-I.cache/sqlite"]
    # Include the C wire headers shared with the Wayland compositor. A new
    # packet must not be paired with a cached Canvas built for the old wire.
    inputs = sorted(Path("src").glob("*.hpp")) + sorted(Path("src").glob("*.h"))
    inputs.extend([Path(__file__), Path("tools/cross/packages.json"), Path("tools/cross/setup.py"),
                   Path("tools/sqlite_source.py")])
    common = hashlib.sha256(str(base).encode())
    for path in inputs:
        common.update(path.read_bytes())

    def compile_one(unit):
        src = Path("src") / f"{unit}.cpp"
        key = common.copy()
        key.update(src.read_bytes())
        obj = root / f"{unit}.o"
        stamp = obj.with_suffix(".hash")
        if not (obj.exists() and stamp.exists() and stamp.read_text() == key.hexdigest()):
            print(f"CXX {arch} {src}", flush=True)
            includes = ["-idirafter", root/"usr/include"] if unit in ("local_key","inference") else []
            subprocess.run([*base, *includes, unit_flag(key), "-c", src, "-o", obj], check=True)
            stamp.write_text(key.hexdigest())

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        list(pool.map(compile_one, sorted(set(" ".join(PROGRAMS.values()).split()))))
    for name, sources in PROGRAMS.items():
        objs = [root / f"{unit}.o" for unit in sources.split()]
        libs = [curl, *(root / "usr/lib" / f"lib{lib}.a" for lib in LIBS)] if name == "aios-protocol" else []
        if name in ("aios-core", "aios-files"):
            libs.append(sqlite)
        binary = root / name
        print("LINK", arch, name, flush=True)
        subprocess.run([*base, *objs, *libs, "-o", binary], check=True)
        verify_elf(arch, binary.read_bytes())
        subprocess.run([ZIG, "objcopy", "--strip-all", binary, binary.with_suffix(".stripped")],
                       check=True)


if __name__ == "__main__":
    for target in sys.argv[1:] or MACHINES:
        compile_guest(target)
