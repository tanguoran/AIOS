"""Compile a standalone Mandarin reader from pinned Ekho sources, in the builder."""
import hashlib
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile

from compile_guest import BUILD, CACHE, ZIG
from orbit_deps import ARCHIVE, fetch
from orbit_web import verify_dynamic

SOURCE = "https://downloads.sourceforge.net/project/e-guidedog/Ekho/9.0/ekho-9.0.tar.xz"
SHA = "fd8ef0c31c48142442a8d02c20cc5cf20ad4fc148ff7ea411ff82e865efa8c13"
UNITS = ("symbol_array zh_symbol_map zhy_symbol_map libekho libekho_impl audio english "
         "phonetic_symbol ekho_dict ssml word number").split()
DRIVER = Path(__file__).with_name("voice_mandarin.cpp")
DATA = ("pinyin.index", "pinyin.voice", "zh.dict")
LIBS = ("libsndfile.so.1", "libsonic.so.0", "libespeak-ng.so.1")


def in_memory_samples(work):
    """Read the packaged GSM clips without opening a shared writable directory."""
    path = work / "phonetic_symbol.cpp"
    src = path.read_text(encoding="utf-8")
    left = src.index("      string tmpFilePath = Audio::genTempFilename();")
    right = src.index("\n    }\n\n    size = mSize;", left)
    # The voice container is pinned and its clips are small. libsndfile must
    # see an individual seekable clip and readSndfile leaves its stream open.
    replacement = """
      if (!bytes || bytes > 128000) { size = 0; return nullptr; }
      std::string clip(bytes, 0);
      if (fread(clip.data(), 1, bytes, file) != bytes) { size = 0; return nullptr; }
      int fd = memfd_create("syllable", MFD_CLOEXEC);
      if (fd < 0) { size = 0; return nullptr; }
      if (write(fd, clip.data(), bytes) == static_cast<ssize_t>(bytes) && lseek(fd, 0, SEEK_SET) == 0) {
        SF_INFO info{};
        if (SNDFILE *sound = sf_open_fd(fd, SFM_READ, &info, 0)) {
          readSndfile(sound, info);
          sf_close(sound);
        }
      }
      close(fd);"""
    path.write_text("// AIOS 2026-12-29: anonymous sample decoding.\n#include <sys/mman.h>\n#include <unistd.h>\n"
                    + src[:left] + replacement + src[right:], encoding="utf-8")


def compile_reader(arch, work, headers, libs, lock):
    # Keep the GPL implementation and its dynamic dependencies separate from
    # the static AIOS processes. No upstream install scripts or server/CLI.
    options = ["-std=c++17", "-O2", "-s", "-fPIE", "-pie", "-ffunction-sections",
               "-Wl,--gc-sections", "-pthread", "-I", str(work), "-I", str(work / "utf8cpp")]
    env = os.environ.copy()
    if os.name == "nt":
        env["ZIG_GLOBAL_CACHE_DIR"] = str((CACHE / "zig-cache").resolve())
        compiler = [str(ZIG), "c++", "-target", arch+"-linux-gnu.2.39"]
    else:
        # Orbit's Lima builder is native Linux/ARM64.
        # Transitive dependencies belong to the pinned guest libraries.
        # Check their complete closure below instead of resolving them from Lima.
        compiler = ["g++", "-static-libstdc++", "-static-libgcc", "-Wl,--allow-shlib-undefined"]
    sig = hashlib.sha256(SHA.encode() + lock + DRIVER.read_bytes() + Path(__file__).read_bytes())
    sig.update(str(compiler).encode())
    sig.update(subprocess.check_output([*compiler[:1], "version" if os.name=="nt" else "-dumpversion"], env=env))
    target = work.parent / ("voice-zh-"+sig.hexdigest())
    if not target.exists():
        in_memory_samples(work)
        for name, data in headers.items():
            out = work / name
            out.parent.mkdir(exist_ok=True, parents=True)
            out.write_bytes(data)
        for name in LIBS:
            (work / name).write_bytes(libs[name])
        (work / "config.h").write_text('#define EKHO_DATA_PATH "/usr/share/aios/ekho-data"\n', encoding="ascii")
        exe = work / "voice-zh"
        args = [*compiler, *options, *(work / (unit+".cpp") for unit in UNITS), DRIVER,
                *(work / name for name in LIBS), "-o", exe]
        subprocess.run(args, env=env, check=True)
        verify_dynamic(arch, exe.read_bytes(), "libsndfile.so.")
        exe.replace(target)
    binary = target.read_bytes()
    deps = set(verify_dynamic(arch, binary, "libsndfile.so."))
    if not set(LIBS) <= deps or not deps <= libs.keys():
        raise ValueError(f"Incomplete Mandarin voice dependencies for {arch}: {deps-libs.keys()}")
    return binary


def build(arch, root, headers, libs, lock):
    archive = ARCHIVE / (SHA+".tar.xz")
    fetch(archive, SHA, SOURCE)
    parent = BUILD / arch / "mandarin"
    parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=parent) as directory:
        work = Path(directory)
        with tarfile.open(archive, mode="r|xz") as tar:
            for entry in tar:
                if not entry.isfile() or not entry.name.startswith("ekho-9.0/"):
                    continue
                name = entry.name[len("ekho-9.0/"):]
                base = name.rsplit("/", 1)[-1]
                if name == "src/"+base and (base.endswith(".h") or base in {s+".cpp" for s in UNITS}):
                    (work / base).write_bytes(tar.extractfile(entry).read())
                elif name in {"ekho-data/"+s for s in DATA}:
                    root.add("usr/share/aios/"+name, tar.extractfile(entry).read())
                elif name in ("COPYING", "ekho-data/pinyin/COPYING-mandarin-yali"):
                    root.add("usr/share/aios/ekho-data/"+base, tar.extractfile(entry).read())
        if not all("usr/share/aios/ekho-data/"+s in root.names for s in (*DATA, "COPYING", "COPYING-mandarin-yali")):
            raise ValueError("Incomplete Mandarin voice data")
        binary = compile_reader(arch, work, headers, libs, lock)
    root.add("usr/share/aios/ekho-data/SOURCE", SOURCE+"\nSHA256 "+SHA+
             "\nAIOS 2026-12-29: phonetic_symbol.cpp changed to decode in anonymous memory.\n"
             "See tools/cross/mandarin.py and tools/cross/voice_mandarin.cpp in the source tree.\n")
    return binary
