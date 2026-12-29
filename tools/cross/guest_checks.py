"""Compile the shared C++ assertions and boot diskless Linux guests on Windows."""
from pathlib import Path
import subprocess
import sys
import tempfile

from compile_guest import BUILD, verify_elf
from image import QEMU, base, boot_helper


def run(arch, tmp, suite, binaries, files=None, *, memory=768, timeout=120):
    """Use only test binaries and explicit inputs. No NIC, object volume or key."""
    root, init = base(arch, tmp, seed=True)
    for name, data in (files or {}).items():
        root.add(name, data)
    cases = []
    init += "mount -t proc proc /proc\ncd /\nfailed=0\n"
    for binary in binaries:
        name = binary.name
        if not name.replace("-", "").replace("_", "").isalnum():
            raise ValueError("Unexpected guest test name")
        payload = binary.read_bytes()
        verify_elf(arch, payload)
        root.add(name, payload, 0o100755)
        cases.append(name)
        init += f"echo RUN {name}\nif /{name}; then echo OK {name}; else failed=1; fi\n"
    marker = f"AIOS_{suite.upper()}_OK"
    init += f'if [ "$failed" = 0 ]; then echo {marker}; fi\npoweroff -f\n'
    root.add("init", init, 0o100755)
    root.write(tmp / "init.gz")

    arm = arch == "aarch64"
    console = "ttyAMA0" if arm else "ttyS0"
    log = BUILD / f"{suite}-{arch}.log"
    args = [(QEMU / f"qemu-system-{arch}.exe").resolve(), "-L", (QEMU / "share").resolve(),
            "-nodefaults", "-nic", "none", "-display", "none", "-serial", "stdio",
            "-machine", "virt" if arm else "q35", "-accel", "tcg", "-cpu", "max",
            "-m", str(memory), "-no-reboot", "-kernel", "Image", "-initrd", "init.gz",
            "-append", f"console={console} rdinit=/init loglevel=4 panic=1"]
    proc = boot_helper(arch, args, tmp, log, timeout)
    lines = log.read_bytes().splitlines()
    failed = [name for name in cases if f"OK {name}".encode() not in lines]
    if proc.returncode or marker.encode() not in lines or failed:
        raise RuntimeError(f"{suite} {arch} failed or incomplete: {failed}. See {log}")
    return log


# These are the existing Makefile and src/Makefile test sources. Compile
# without the production feature defines and with assertions enabled.
_PROTOCOL = ("src/protocol", "src/protocol_scenes")
_UI = (*_PROTOCOL, "src/protocol_ui", "src/raster")
_CASES = {
    "src/test_store": ("src/store",),
    "src/test_protocol": ("src/protocol",),
    "src/test_scenes": _PROTOCOL,
    "tools/test-mcp": (),
    "tools/test-context": (),
    "tools/test-input": ("src/native_input",),
    "tools/test-native-binding": ("src/native_binding", "src/native_input", "src/native_paint", "src/raster"),
    "tools/test-planning": (),
    "tools/test-agent": (),
    "tools/test-inference": (),
    "tools/test-voice": ("src/voice",),
    "tools/test-prefab": (),
    "tools/test-result": _UI,
    "tools/test-ai-tools": (*_PROTOCOL, "src/ai_tools"),
    "tools/test-protocol-render": _UI,
    "tools/test-composition": (*_UI, "src/ai_tools"),
    "tools/test-assist": (*_UI, "src/ai_tools"),
    "tools/test-window-manager": (),
    "orbit/test-scene": ("orbit/controls", "src/native_binding"),
    "tools/test-board-motion": _UI,
    "tools/test-board-controls": _UI,
}


def shared(arch):
    from orbit_compile import toolchain

    env, flags, libs = toolchain(arch)
    cxx = [arg for arg in flags if arg not in ("-DAIOS_WEB_CARDS", "-DAIOS_ORBIT", "-DNDEBUG", "-g", "-O2")]
    cxx.extend(["-UNDEBUG", "-O1"])
    with tempfile.TemporaryDirectory(dir=BUILD) as folder:
        tmp = Path(folder)
        objects = {}

        def compile_unit(unit):
            if unit not in objects:
                obj = tmp / (Path(unit).name + ".o")
                includes = ["-idirafter", BUILD / arch / "usr/include"] if unit == "tools/test-inference" else []
                subprocess.run([*cxx, *includes, "-c", unit + ".cpp", "-o", obj], env=env, check=True)
                objects[unit] = obj
            return objects[unit]

        programs = []
        for name, deps in _CASES.items():
            binary = tmp / Path(name).name
            print("CXX", arch, name, flush=True)
            link = [*libs, "-pthread"] if name == "tools/test-inference" else []
            sources = [compile_unit(unit) for unit in (name, *deps)]
            subprocess.run([*cxx, "-s", *sources, *link, "-o", binary], env=env, check=True)
            programs.append(binary)
        files = {path: Path(path).read_text(encoding="utf-8")
                 for path in ("tools/analog.json", "docs/canvas-0.2-runtime.md")}
        files["build/native-assets/type.bin"] = (BUILD / "type.bin").read_bytes()
        files["ime.bin"] = (BUILD / "ime.bin").read_bytes()
        files["out/host/dial.json"] = subprocess.check_output(
            [sys.executable, "-B", "-X", "utf8", "tools/compose-dial.py"])
        log = run(arch, tmp, "shared", programs, files, memory=1536, timeout=300)
        print("PASS", arch, len(programs), "shared C++ tests", log, flush=True)
