"""Debug AIOS at its own C++ entry point through the QEMU system GDB stub."""
from contextlib import ExitStack
from pathlib import Path
import subprocess
import tempfile
import time

from compile_guest import BUILD, CACHE, PROGRAMS
import vm

GDB = CACHE / "debug/mingw64/bin/gdb-multiarch.exe"


def debug(arch, program="aios-core", check=False, resolution=vm.DEFAULT_RESOLUTION):
    if program not in PROGRAMS:
        raise ValueError(program)
    root = vm.verify(arch)
    binary = BUILD / arch / program
    if not binary.exists():
        raise FileNotFoundError(f"Build {arch} before debugging")
    with tempfile.TemporaryDirectory(dir="build") as tmp, ExitStack() as resources:
        disk = Path(tmp) / "objects.img"
        vm.provision(arch, disk, root=root)
        cpus, memory_mib = vm.BASE_RESOURCES if check else vm.saved_resources()
        args = vm.command(arch, disk, mode="1" if program == "aios-canvas" else "canvas02",
                          debug=True, resolution=resolution, guest_cursor=check,
                          cpus=cpus, memory_mib=memory_mib, root=root)
        entry = "main"
        if program == "aios-files":
            import file_disk
            file_disk.create(disk, arch, "base")
            resources.enter_context(file_disk.attached(args, disk, arch, "base"))
            # Skip the short-lived --mount helper. Break in the actual
            # unprivileged worker before opening its new local catalog.
            entry = "aios::files::FileStore::initialize"
        if check:
            args[args.index("-display")+1] = "none"
            args[args.index("-serial")+1] = "null"
        gdb = [GDB, "-nx", "-q", binary, "-ex", "set pagination off",
               "-ex", "set tcp auto-retry on", "-ex", "set tcp connect-timeout 10",
               "-ex", "target remote 127.0.0.1:1234", "-ex", "hbreak "+entry, "-ex", "continue"]
        print(f"Debugging {program} in {arch} with a disposable disk", flush=True)
        with subprocess.Popen(args, env=vm.guest_environment(args)) as guest:
            try:
                time.sleep(1)
                if guest.poll() is not None:
                    raise RuntimeError("QEMU startup failed, check localhost port 1234")
                if check:
                    log = subprocess.run([*gdb, "-batch", "-ex", "bt", "-ex", "detach"],
                                         stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=55)
                    print(log.stdout.decode(errors="replace"))
                    if log.returncode or ("Breakpoint 1, "+entry).encode() not in log.stdout:
                        raise RuntimeError("Did not stop at "+entry)
                else:
                    subprocess.run(gdb, check=True)
            finally:
                if guest.poll() is None:
                    guest.terminate()


if __name__ == "__main__":
    for a in vm.ARCHES:
        debug(a, check=True)
