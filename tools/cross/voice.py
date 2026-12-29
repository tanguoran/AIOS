"""Pinned speech and ALSA executables for the isolated AIOS user interface."""
import posixpath
import struct
import concurrent.futures
from pathlib import Path

from compile_guest import MACHINES
from orbit_web import INTERPRETERS
from orbit_deps import ARCHES, ARCHIVE, fetch, records
from orbit_root import clean, data_tar, target


def lock_path(arch):
    return Path(__file__).with_name(f"voice-{ARCHES[arch]}.lock")


def download(arch):
    packages = list(records(arch, lock_path(arch)))
    ARCHIVE.mkdir(parents=True, exist_ok=True)
    with concurrent.futures.ThreadPoolExecutor(max_workers=6) as workers:
        for _ in workers.map(lambda pkg: fetch(ARCHIVE / (pkg[1] + ".deb"), *pkg[1:]), packages):
            pass
    return packages


BINDIR = "usr/lib/aios-voice/"
VOICES = {"cmn_dict", "ja_dict", "en_dict", "phondata", "phondata-manifest", "phontab",
          "phonindex", "intonations", "lang/sit/cmn", "lang/gmw/en", "lang/gmw/en-US", "lang/jpx/ja"}


def needed(arch, data):
    """Follow only ELF DT_NEEDED edges. No host execution or cache globs."""
    if data[:6] != b"\x7fELF\x02\x01" or struct.unpack_from("<HH", data, 16) != (3, MACHINES[arch]):
        raise ValueError("Invalid speech binary")
    offset, = struct.unpack_from("<Q", data, 32)
    size, count = struct.unpack_from("<HH", data, 54)
    segments = [struct.unpack_from("<IIQQQQQQ", data, offset + i*size) for i in range(count)]
    dyn = next(s for s in segments if s[0] == 2)
    entries = list(struct.iter_unpack("<QQ", data[dyn[2]:dyn[2]+dyn[5]]))
    table = dict(entries)[5]
    start = next(table+s[2]-s[3] for s in segments if s[0] == 1 and s[3] <= table < s[3]+s[5])
    for tag, off in entries:
        if tag == 1:
            name = data[start+off:data.index(0, start+off)].decode("ascii")
            if not name or "/" in name or "\\" in name:
                raise ValueError("Invalid speech dependency")
            yield name


def install(arch, root):
    # The renderer never links to these packages. No general-purpose shell,
    # synthesizer plugins, capture daemons or dynamically loaded user modules.
    files, links, notices, voices = {}, {}, {}, set()
    import mandarin
    headers = {}
    for role, sha, url in download(arch):
        with data_tar(ARCHIVE / (sha + ".deb")) as package:
            for entry in package:
                name = clean(entry.name)
                base = posixpath.basename(name)
                if role == "d" and entry.isfile() and name.startswith("usr/include/"):
                    headers[name.removeprefix("usr/include/")] = package.extractfile(entry).read()
                elif role != "d" and ((name.startswith("usr/lib/") and ".so" in base)
                                      or name in ("usr/bin/espeak-ng", "usr/bin/aplay")):
                    if entry.isfile():
                        files[base] = package.extractfile(entry).read()
                    elif entry.issym() or entry.islnk():
                        real = posixpath.basename(target(name, entry))
                        if real != base:
                            links[base] = real
                elif entry.isfile() and name.startswith("usr/lib/") and "/espeak-ng-data/" in name:
                    voice = name.split("/espeak-ng-data/", 1)[1]
                    if voice in VOICES:
                        root.add("usr/share/aios/espeak-ng-data/" + voice, package.extractfile(entry).read())
                        voices.add(voice)
                elif entry.isfile() and name == "usr/share/alsa/alsa.conf":
                    root.add(name, package.extractfile(entry).read())
                elif entry.isfile() and name.startswith("usr/share/doc/") and base == "copyright":
                    notices[url] = package.extractfile(entry).read()
    if voices != VOICES or "usr/share/alsa/alsa.conf" not in root.names:
        raise ValueError(f"Incomplete guest voice data for {arch}")
    loader = posixpath.basename(INTERPRETERS[arch])
    todo, done = {"espeak-ng", "aplay", loader}, set()
    libs = {}
    while todo:
        name = min(todo)
        todo.remove(name)
        key = name
        for _ in range(5):
            if key in files:
                break
            if key not in links:
                raise ValueError(f"Missing guest speech library {key}")
            key = links[key]
        data = files[key]
        libs[name] = data
        done.add(name)
        todo.update(set(needed(arch, data)) - done)
        root.add(BINDIR + name, data, 0o100755)
    lock = lock_path(arch).read_bytes().replace(b"\r\n", b"\n")
    root.add(BINDIR + "voice-zh", mandarin.build(arch, root, headers, libs, lock), 0o100755)
    root.add(BINDIR + "loader", loader, 0o120777)
    root.add(BINDIR + "arecord", "aplay", 0o120777)
    root.add("usr/share/aios/VOICE-NOTICES.txt",
             b"\n\n".join(k.encode("ascii")+b"\n"+v for k, v in sorted(notices.items())))
    root.add("usr/share/aios/voice.lock", lock)


if __name__ == "__main__":
    import argparse
    from image import Archive
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--arch", choices=tuple(ARCHES))
    parser.add_argument("--overlay", type=Path, help="Output prefix for a standalone initramfs layer")
    args = parser.parse_args()
    if args.overlay and not args.arch:
        parser.error("--overlay requires --arch")
    for arch in ([args.arch] if args.arch else ARCHES):
        root = Archive()
        install(arch, root)
        if args.overlay:
            args.overlay.with_suffix(".list").write_text("\n".join(sorted(root.names))+"\n", encoding="utf-8")
            root.write(args.overlay.with_suffix(".cpio.gz"))
        print(arch, len(root.data), "speech bytes", sorted(n.split("/")[-1] for n in root.names if n.startswith(BINDIR)))
