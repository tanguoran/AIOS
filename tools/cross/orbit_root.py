"""Read locked Debian archives without depending on dpkg, WSL or NTFS symlinks."""
import argparse
import hashlib
import io
import os
from pathlib import Path, PurePosixPath
import posixpath
import shutil
import tarfile
import tempfile

from orbit_deps import CACHE as BASE, ARCHES, records, digest, ARCHIVE


def packages(arch, roles, partial=False):
    missing = []
    for role, sha, url in records(arch):
        if not set(roles).intersection(role):
            continue
        path = ARCHIVE / (sha + ".deb")
        if not path.is_file():
            missing.append(url.rsplit("/", 1)[1])
            continue
        if digest(path) != sha:
            raise ValueError(f"Corrupt Debian archive: {path}")
        yield role, path, url.rsplit("/", 1)[1].split("_")[0]
    if missing and not partial:
        raise FileNotFoundError(f"Missing {len(missing)} Orbit packages including {missing[:3]}")


def data_tar(path):
    with path.open("rb") as f:
        if f.read(8) != b"!<arch>\n":
            raise ValueError(f"Invalid Debian archive: {path}")
        while header := f.read(60):
            if len(header) != 60 or header[-2:] != b"\x60\n":
                raise ValueError(f"Bad ar header: {path}")
            name = header[:16].strip().rstrip(b"/")
            size = int(header[48:58])
            if name.startswith(b"data.tar"):
                raw = io.BytesIO(f.read(size))
                if name.endswith(b".zst"):
                    import zstandard
                    raw = zstandard.ZstdDecompressor().stream_reader(raw)
                return tarfile.open(fileobj=raw, mode="r|*", bufsize=262144)
            f.seek(size + size % 2, os.SEEK_CUR)
    raise ValueError(f"No data.tar in {path}")


def clean(name):
    path = PurePosixPath(name)
    if path.is_absolute() or ".." in path.parts:
        raise ValueError(f"Unsafe package member {name!r}")
    return path.as_posix()


def target(name, member):
    parent = posixpath.dirname(name) if member.issym() else ""
    return posixpath.normpath(posixpath.join("/", parent, member.linkname)).lstrip("/")


def sysroot(arch, partial=False):
    """Materialize only C headers and libraries. Linux links become regular files."""
    cache = BASE / arch
    root = cache / "sysroot"
    root.mkdir(parents=True, exist_ok=True)
    selected = list(packages(arch, "d", partial))
    stamp = cache / "sysroot.txt"
    key = hashlib.sha256((Path(__file__).read_text() + str(selected)).encode()).hexdigest()
    if stamp.exists() and stamp.read_text() == key:
        return root
    with tempfile.TemporaryDirectory(dir=cache) as tmp:
        count = install_headers(root, arch, selected, Path(tmp) / "part")
    stamp.write_text(key)
    print("SYSROOT", arch, len(selected), "packages", count, "files", flush=True)
    return root


def install_headers(root, arch, selected, staged):
    links = {}
    files = set()
    prefix = f"usr/lib/{arch}-linux-gnu/"
    for _, path, _ in selected:
        with data_tar(path) as archive:
            for m in archive:
                name = clean(m.name)
                if (not name.startswith(("usr/include/", "usr/share/pkgconfig/", prefix)) or
                        m.isdir() or ":" in name or "\\" in name or Path(name).is_reserved()):
                    continue
                if name.startswith(prefix) and not (
                        ".so" in name or name.endswith((".o", ".a", ".h", ".pc"))):
                    continue
                if m.issym() or m.islnk():
                    links[name] = target(name, m)
                elif m.isfile():
                    dest = root / name
                    dest.parent.mkdir(parents=True, exist_ok=True)
                    # Do not follow a link left by a prior partial extraction.
                    with staged.open("wb") as f:
                        shutil.copyfileobj(archive.extractfile(m), f)
                    staged.replace(dest)
                    files.add(name)
    for name, other in links.items():
        for _ in range(12):
            if other not in links:
                break
            other = links[other]
        if other in files and name not in files:
            dest = root / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            try:
                os.link(root / other, staged)
            except OSError:
                shutil.copyfile(root / other, staged)
            staged.replace(dest)
    return len(files)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["sysroot"])
    parser.add_argument("arch", choices=ARCHES)
    parser.add_argument("--partial", action="store_true")
    args = parser.parse_args()
    sysroot(args.arch, args.partial)
