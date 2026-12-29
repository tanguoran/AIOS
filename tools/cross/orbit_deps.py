"""Fetch the Debian Orbit libraries for either Windows cross-build target."""
import argparse
import concurrent.futures
import hashlib
import lzma
import os
from pathlib import Path
import re
import subprocess
import tempfile
from urllib.parse import unquote

HERE = Path(__file__).resolve().parent
CACHE = HERE.parents[1] / ".cache/win/orbit"
ARCHIVE = CACHE / "archive"
DEBIAN = "https://deb.debian.org/debian/"
ARCHES = {"x86_64": "amd64", "aarch64": "arm64"}
# SHA256 entries for main/binary-*/Packages.xz from the official HTTPS
# dists/sid/InRelease dated 2026-12-21 08:10:44 UTC. The release digest was
# 2f16be046c048cb8e8f96bf2738e3ba2dcbf3a2dfe9e47c430fd77537f4e3684.
INDEX = {
    "amd64": "1fa1636825ca3ea17b13c742387aac1622b19247ad354cdf97acba1e06699afb",
    "arm64": "5adae364d4efba7049e603b0b12f5e379beffe4cfc59cddc0f731de3964d6456",
}


def lock_path(arch):
    return HERE / f"orbit-{ARCHES[arch]}.lock"


def records(arch, source=None):
    source = source or lock_path(arch)
    for line in source.read_text(encoding="ascii").splitlines():
        role, sha, url = line.split()
        path = url.removeprefix(DEBIAN)
        if (role not in ("r", "d", "rd", "m", "t") or not re.fullmatch("[0-9a-f]{64}", sha)
                or not url.startswith(DEBIAN) or not path.startswith("pool/main/")
                or not path.endswith((f"_{ARCHES[arch]}.deb", "_all.deb"))):
            raise ValueError(f"Invalid line in {source}")
        yield role, sha, url


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def fetch(dest, sha, url):
    if dest.is_file():
        if digest(dest) != sha:
            raise ValueError(f"Corrupt archive {dest}")
        return
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        part = Path(tmp) / "download.part"
        # Debian sid rotates older packages out of the live mirror. Retry
        # the same locked package in the snapshot used to generate the index.
        urls = [url]
        if url.startswith(DEBIAN + "pool/main/"):
            urls.append("https://snapshot.debian.org/archive/debian/20261221T113000Z/" +
                        url.removeprefix(DEBIAN))
        for i, source in enumerate(urls):
            cmd = ["curl.exe" if os.name == "nt" else "curl", "-4", "--proto", "=https", "--proto-redir", "=https",
                   "-fsSL", "--retry", "2", "--connect-timeout", "12",
                   "--max-time", "240", "-o", str(part), source]
            if not subprocess.run(cmd, check=i+1 == len(urls),
                                  stderr=subprocess.PIPE if i+1 < len(urls) else None).returncode:
                break
        if digest(part) != sha:
            raise ValueError(f"Unexpected SHA-256 for {url}")
        part.replace(dest)


def check_index(arch):
    """Reconstruct both roles and checksums using the original Mac package set."""
    target = ARCHES[arch]
    index = CACHE / f"sid-{target}.xz"
    CACHE.mkdir(parents=True, exist_ok=True)
    sha = INDEX[target]
    fetch(index, sha, f"{DEBIAN}dists/sid/main/binary-{target}/by-hash/SHA256/{sha}")
    roles = {}
    for line in (HERE.parents[1] / "orbit/packages.lock").read_text(encoding="ascii").splitlines():
        role, _, url = line.split()
        roles[unquote(url.rsplit("/", 1)[1]).split("_")[0]] = role
    roles.update({"fonts-noto-cjk": "r", "libstdc++-16-dev": "d", "libgcc-16-dev": "d"})
    if target == "amd64":
        roles.update({"libdrm-intel1": "rd", "libpciaccess0": "rd"})
    entries = set()
    with lzma.open(index, "rb") as packages:
        for block in packages.read().split(b"\n\n"):
            name = block.partition(b"\n")[0].removeprefix(b"Package: ").decode("ascii")
            if name not in roles:
                continue
            fields = dict(line.split(b": ", 1) for line in block.splitlines()
                          if line.startswith((b"Filename: ", b"SHA256: ")))
            # The same package can have several versions in one sid index.
            entries.add((fields[b"SHA256"].decode("ascii"), DEBIAN + fields[b"Filename"].decode("ascii")))
    count = len(roles)
    for role, sha, url in records(arch):
        name = url.rsplit("/", 1)[1].split("_")[0]
        if roles.pop(name, None) != role or (sha, url) not in entries:
            raise ValueError(f"Incorrect role or Debian {target} index mismatch for {name}")
    if roles:
        raise ValueError(f"Missing packages in {target} lock: {sorted(roles)}")
    print(f"Verified {count} {target} entries against Debian sid", flush=True)


def download(architectures, jobs=12):
    ARCHIVE.mkdir(parents=True, exist_ok=True)
    if isinstance(architectures, str):
        architectures = [architectures]
    files = {sha: url for arch in architectures for group, sha, url in records(arch)}
    failed = []
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
        tasks = {pool.submit(fetch, ARCHIVE / (sha + ".deb"), sha, url): url
                 for sha, url in files.items()}
        for num, task in enumerate(concurrent.futures.as_completed(tasks), 1):
            try:
                task.result()
            except (ValueError, OSError, subprocess.CalledProcessError) as error:
                print(f"Failed {tasks[task]}: {error}", flush=True)
                failed.append(tasks[task])
            if num % 25 == 0 or num == len(tasks):
                print(f"Orbit packages verified {num - len(failed)}/{len(tasks)}", flush=True)
    if failed:
        raise RuntimeError(f"Failed to verify {len(failed)} package(s)")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("arch", choices=[*ARCHES, "all"], default="all", nargs="?")
    parser.add_argument("--jobs", type=int, default=12)
    parser.add_argument("--check-index", action="store_true",
                        help="Verify both roles and Debian index hashes before downloading")
    args = parser.parse_args()
    architectures = ARCHES if args.arch == "all" else [args.arch]
    if args.check_index:
        for arch in architectures:
            check_index(arch)
    download(architectures, args.jobs)
