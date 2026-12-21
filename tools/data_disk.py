"""Provision a VM's private ext4 disk once. Never replace an existing disk."""
import gzip
import hashlib
import os
from pathlib import Path
import stat
import sys
import tempfile

IMAGES = Path("out/images")
SIZE = 32 * 1024 * 1024


def verified(name):
    hashes = {filename: digest for digest, filename in
              (line.split() for line in (IMAGES / "SHA256SUMS").read_text().splitlines())}
    content = (IMAGES / name).read_bytes()
    if hashlib.sha256(content).hexdigest() != hashes[name]:
        raise SystemExit(f"Checksum mismatch: {name}")
    return content


def check_disk(path):
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or info.st_size != SIZE:
        raise SystemExit(f"Unexpected disk at {path}. Left untouched.")


def provision(path):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not os.path.lexists(path):
        raw = gzip.decompress(verified("data-empty.img.gz"))
        if len(raw) != SIZE or raw[1080:1082] != b"\x53\xef":
            raise SystemExit("Invalid ext4 template")
        with tempfile.NamedTemporaryFile(dir=path.parent) as tmp:
            tmp.write(raw)
            tmp.flush()
            os.fsync(tmp.fileno())
            # Publish a complete disk with no overwrite, even on concurrent launches.
            try:
                os.link(tmp.name, path)
            except FileExistsError:
                pass
    check_disk(path)


if __name__ == "__main__":
    provision(Path(sys.argv[1]))
