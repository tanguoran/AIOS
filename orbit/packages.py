"""Resolve an authenticated ARM64 Debian snapshot once, then reuse its hashes."""
from pathlib import Path
import hashlib
import subprocess
import sys
from urllib.parse import unquote


# Only the shared libraries used by the selected GStreamer plug-ins. Installing
# the entire Debian plug-in dependency tree would pull in GTK, JACK and more.
MEDIA = """
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad
    gstreamer1.0-alsa gstreamer1.0-gl libgstreamer-plugins-bad1.0-0
    libasound2-data libasound2t64 libgraphene-1.0-0 libde265-0
    libfaad2 libfaad3-0 libfaar0 libmpg123-0t64 libogg0 libopenh264-8
    libopus0 libvorbis0a libvorbisenc2 libvpx12
""".split()
MEDIA_TEST = ["gstreamer1.0-tools", "libvo-aacenc0"]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def resolve():
    import shlex
    empty = Path("empty")
    (empty / "partial").mkdir(parents=True, exist_ok=True)
    packages = {}
    for directory, requirements in [
        ("deb", "libwpewebkit-2.0-1 libegl-mesa0 libgl1-mesa-dri libegl1 libgles2 xkb-data fonts-dejavu-core libglib2.0-bin bubblewrap xdg-dbus-proxy"),
        ("dev", "libwpewebkit-2.0-dev libcurl4-openssl-dev nlohmann-json3-dev pkgconf"),
    ]:
        result = subprocess.check_output(["apt-get", "-c", str(Path("config").resolve()),
                                          "-o", f"Dir::Cache::archives={empty.resolve()}",
                                          "--print-uris", "-d", "-y", "install", *requirements.split()], text=True)
        for line in result.splitlines():
            if not line.startswith("'https://deb.debian.org/debian/pool/"):
                continue
            url, name, size, _ = shlex.split(line)
            path = Path(directory, name)
            if not path.exists():
                path = Path(directory, unquote(name))
            assert path.stat().st_size == int(size)
            sha = digest(path)
            group, old = packages.get(url, ("", sha))
            assert old == sha
            packages[url] = (group + ("r" if directory == "deb" else "d"), sha)
    assert len(packages) > 100
    for url, (group, sha) in sorted(packages.items()):
        print(group, sha, url)
    resolve_media()


def resolve_media():
    from email.parser import Parser
    # Read the authenticated index used for the corresponding runtime.
    for role, packages in [("m", MEDIA), ("t", MEDIA_TEST)]:
        records = subprocess.check_output([
            "apt-cache", "-c", str(Path("config").resolve()), "--no-all-versions",
            "show", *packages], text=True)
        found = {}
        for paragraph in records.strip().split("\n\n"):
            row = Parser().parsestr(paragraph)
            assert row["Architecture"] in ("all", "arm64")
            found[row["Package"]] = (row["SHA256"], row["Filename"])
        for name in sorted(packages):
            sha, path = found[name]
            print(role, sha, "https://deb.debian.org/debian/" + path)


def unpack(lock, roots):
    cache = Path("archive")
    cache.mkdir(exist_ok=True)
    for line in lock.read_text().splitlines():
        group, sha, url = line.split()
        if group not in ("r", "d", "rd", "m", "t") or not url.startswith("https://deb.debian.org/debian/pool/"):
            raise SystemExit("Invalid source")
        if not any(role in group for role in roots):
            continue
        dest = cache / (sha + ".deb")
        if not dest.exists():
            part = dest.with_suffix(".part")
            subprocess.run(["curl", "--fail", "--silent", "--show-error", "--location",
                            "--retry", "3", url, "-o", str(part)], check=True)
            if digest(part) != sha:
                raise SystemExit("Unexpected package digest: " + url)
            part.replace(dest)
        elif digest(dest) != sha:
            raise SystemExit("Unexpected package digest: " + url)
        for role, root in roots.items():
            if role in group:
                subprocess.run(["dpkg-deb", "-x", str(dest), root], check=True)


if __name__ == "__main__":
    lock = Path(__file__).with_name("packages.lock")
    if sys.argv[1:] == ["--resolve"]:
        resolve()
    elif sys.argv[1:] == ["--resolve-media"]:
        resolve_media()
    elif len(sys.argv) == 4 and sys.argv[1] == "--media":
        unpack(lock, {"m": sys.argv[2], "t": sys.argv[3]})
    elif len(sys.argv) == 1:
        unpack(lock, {"r": "runtime", "d": "sysroot"})
        for root in ("runtime", "sysroot"):
            link = Path(root, "lib")
            if not link.exists():
                link.symlink_to("usr/lib")
    else:
        raise SystemExit("Usage: packages.py [--resolve|--resolve-media|--media MEDIA TEST]")
