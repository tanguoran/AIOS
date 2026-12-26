"""Run surface, document and binding assertions on diskless Linux."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

from compile_guest import BUILD, CACHE, MACHINES, ZIG
import guest_checks
from sqlite_guest import compile_sqlite


def test(arch):
    BUILD.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        tmp = Path(folder)
        binary = tmp / "test-surface"
        subprocess.run([ZIG, "c++", "-target", arch+"-linux-musl", "-static", "-O2",
                        "-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-UNDEBUG", "-DAIOS_ORBIT_TEST",
                        "-Isrc", "-Iorbit", "orbit/surface.cpp", "orbit/test-surface.cpp",
                        "-o", binary], check=True,
                       env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
        widget = tmp / "test-web-card"
        subprocess.run([ZIG, "c++", "-target", arch+"-linux-musl", "-static", "-O2",
                        "-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-UNDEBUG", "-DAIOS_WEB_CARDS",
                        "-fno-exceptions", "-fno-rtti", "-Isrc", "-I.cache/win/json-3.12.0/include",
                        "-I.cache/sqlite", "tools/test-web-card.cpp", "src/core.cpp", "src/store.cpp",
                        "src/personal_store.cpp", compile_sqlite(arch), "-o", widget], check=True,
                       env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
        catalog = tmp / "test-capabilities"
        subprocess.run([ZIG, "c++", "-target", arch+"-linux-musl", "-static", "-O2",
                        "-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-UNDEBUG",
                        "-fno-exceptions", "-fno-rtti", "-Isrc", "-Iorbit", "-I.cache/win/json-3.12.0/include",
                        "src/ai_tools.cpp", "src/protocol.cpp", "src/protocol_scenes.cpp", "orbit/controls.cpp",
                        "src/native_binding.cpp", "tools/test-capabilities.cpp", "-o", catalog], check=True,
                       env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
        # The first pass through Orbit must preserve non-browser turns,
        # including calculator inputs, without weakening address checks.
        intent = tmp / "test-orbit-intent"
        subprocess.run([ZIG, "c++", "-target", arch+"-linux-musl", "-static", "-O2",
                        "-std=c++17", "-Wall", "-Wextra", "-Wpedantic", "-UNDEBUG",
                        "-fno-exceptions", "-fno-rtti", "-Isrc", "-Iorbit", "-I.cache/win/json-3.12.0/include",
                        "orbit/intent.cpp", "orbit/controls.cpp", "src/native_binding.cpp", "orbit/test-intent.cpp",
                        "-o", intent], check=True,
                       env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
        log = guest_checks.run(arch, tmp, "surface", [binary, widget, catalog, intent])
        print("PASS", arch, "App Surface, WebView bindings, Core storage and MCP capabilities", log, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=(*MACHINES, "all"))
    target = parser.parse_args().arch
    for machine in MACHINES if target == "all" else (target,):
        test(machine)
