"""Collect exact upstream sources for redistributing the portable disk.

Run from the repo root on the same locked, verified build inputs as portable.py.
Network downloads go only into the release cache. No package scripts are run.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import hashlib
import io
import json
import lzma
import os
from pathlib import Path
import re
import subprocess
import sys
import tarfile
import tempfile
from urllib.parse import quote
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
import orbit_deps as deb

BASE = Path("build/release7")
SNAP = "https://snapshot.debian.org/archive/debian/20261221T113000Z/"
SOURCE_SHA = "9aa810d1882bffa4b4e10ced1cb1ac95b71cbf6c80c0d358f3bcfbf4f9d796d4"
SOURCES = BASE / "sources"
ALPINE = Path(".cache/win")
OUT = Path("out/preview")


def digest(path, kind="sha256"):
    with path.open("rb") as f:
        return hashlib.file_digest(f, kind).hexdigest()


def fetch(dest, sha, urls, algorithm="sha256"):
    if dest.exists() and (not sha or digest(dest, algorithm) == sha):
        return
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as tmp:
        part = Path(tmp) / "payload"
        for url in urls:
            cmd = ["curl.exe", "-4", "--proto", "=https", "--proto-redir", "=https",
                   "-fsSL", "--connect-timeout", "20", "--max-time", "1200", "--retry", "2",
                   "-o", str(part), url]
            result = subprocess.run(cmd, capture_output=True)
            if result.returncode == 0 and (not sha or digest(part, algorithm) == sha):
                os.replace(part, dest)
                return
    raise RuntimeError(f"Could not verify {dest}")


def parallel(jobs, fn, workers=6):
    failures = []
    with ThreadPoolExecutor(max_workers=workers) as pool:
        futures = {pool.submit(fn, job): job for job in jobs}
        for n, future in enumerate(as_completed(futures), 1):
            try:
                future.result()
            except Exception as exc:
                failures.append(str(exc))
                print("ERROR", exc, flush=True)
            if n % 25 == 0 or n == len(futures):
                print(f"{n}/{len(futures)} ({len(failures)} incomplete)", flush=True)
    if failures:
        raise RuntimeError(f"{len(failures)} failed. Re-run to retry incomplete downloads.")


def binaries():
    for arch in deb.ARCHES:
        for flavor in ("orbit", "linux", "apps"):
            path = deb.HERE / f"{flavor}-{deb.ARCHES[arch]}.lock"
            for role, sha, url in deb.records(arch, path):
                if "r" in role or role == "m":
                    yield arch, flavor, sha, url


def control(path):
    with path.open("rb") as f:
        assert f.read(8) == b"!<arch>\n"
        while header := f.read(60):
            size = int(header[48:58])
            if header.startswith(b"control.tar"):
                with tarfile.open(fileobj=io.BytesIO(f.read(size))) as a:
                    body = a.extractfile(next(m for m in a if m.name in ("./control","control"))).read()
                return dict(re.findall(r"^(\S+): (.*)$", body.decode(), re.M))
            f.seek(size + size % 2, os.SEEK_CUR)
    raise ValueError(path)


def inventory():
    sources = set()
    pkgs = {}
    for arch, flavor, sha, url in binaries():
        if sha not in pkgs:
            path = deb.ARCHIVE / (sha + ".deb")
            if digest(path) != sha:
                raise ValueError(f"Package integrity error {url}")
            c = control(path)
            source = c.get("Source", c["Package"]).split()
            version = source[1].strip("()") if len(source) > 1 else c["Version"]
            key = source[0], version
            pkgs[sha] = key
            sources.add(key)
    return sources


def source_index():
    xz = BASE / "Sources.xz"
    fetch(xz, SOURCE_SHA, [SNAP + "dists/sid/main/source/Sources.xz"])
    need = inventory()
    paths = {}
    print(len(need), "distinct Debian source packages", flush=True)
    for chunk in lzma.decompress(xz.read_bytes()).split(b"\n\n"):
        if not chunk:
            continue
        name = chunk.split(b"\n", 1)[0][9:].decode("ascii")
        version = re.search(rb"^Version: (\S+)", chunk, re.M).group(1).decode()
        if (name,version) not in need:
            continue
        directory = re.search(rb"^Directory: (\S+)", chunk, re.M).group(1).decode("ascii")
        assert directory.startswith("pool/main/") and ".." not in directory
        lines = chunk.split(b"\nChecksums-Sha256:\n",1)[1].splitlines()
        for line in lines:
            if not line.startswith(b" "):
                break
            sha, size, filename = line.decode("ascii").split()
            assert re.fullmatch(r"[0-9a-f]{64}", sha) and Path(filename).name == filename
            paths[f"{directory}/{filename}"] = sha, int(size)
        need.remove((name,version))
    print("Missing", sorted(need), flush=True)
    print("Source size", sum(s for _,s in paths.values())//1048576, "MiB", flush=True)
    print("Largest", sorted(((s//1048576, p) for p,(_,s) in paths.items()), reverse=True)[:6], flush=True)
    (BASE / "debian.json").write_text(json.dumps(paths, indent=1), encoding="utf-8")
    if need:
        raise RuntimeError("Exact Debian sources missing from pinned archive")
    return paths


def download_debian():
    packages = source_index()
    def get(path):
        sha, n = packages[path]
        url = quote(path, safe="/+~")
        fetch(SOURCES / "debian" / path, sha, [deb.DEBIAN + url, SNAP + url])
    parallel(sorted(packages, key=lambda p: -packages[p][1]), get, 9)


APORTS = {
    "linux-lts": "65f556c363aef38b37fd925a20572b4153ad3d70",
    "busybox": "f6af83adcb64af9bf1f0cdb7f6955f17775e38d1",
    "ca-certificates": "ac857c298f6fd212498ce76bb87836d940cdba2d",
    "openssl": "ca300c84a591f8d66fcc58f99b6d72beb42b04c7",
    "zlib": "0436c6d655a04cbfd7987202a970f5aa7870a901",
    "musl": "fd05fc094264bce4fb76efc6c7f61ba4abfcb609",
}
PORT_HASHES = {
    "0436c6d655a04cbfd7987202a970f5aa7870a901":
        "7573e0e134e44eee1e0ccef669e6c84daedc4f44bb5ac5c0ee8ee99fbcc6225d",
    "65f556c363aef38b37fd925a20572b4153ad3d70":
        "aed54fb01df264840bacf98e7866fbdb072457a0cddbe528a08938ae0457b478",
    "ac857c298f6fd212498ce76bb87836d940cdba2d":
        "4c44b60c94e4b96cf1e0179f4f4dc90528c5ef7d1da4217d7164277234c614d2",
    "ca300c84a591f8d66fcc58f99b6d72beb42b04c7":
        "89db7501c845a77f533fa3020ee1c18e455dd9eaf9f194ad4c2c450cc7efbb51",
    "f6af83adcb64af9bf1f0cdb7f6955f17775e38d1":
        "4bb1e454aeacee59402c08bff8ea2da9fa0a9baad816833256da80b0018cdbb7",
    "fd05fc094264bce4fb76efc6c7f61ba4abfcb609":
        "31a5f7d33540a445e4d30c9b9e9d0a5e2559c2f6e8e4c6b288bba42cf0d27de7",
}
UPSTREAM = {
    "linux-6.18.tar.xz": "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-6.18.tar.xz",
    "patch-6.18.69.patch.xz": "https://cdn.kernel.org/pub/linux/kernel/v6.x/patch-6.18.69.xz",
    "busybox-1.37.0.tar.bz2": "https://busybox.net/downloads/busybox-1.37.0.tar.bz2",
    "ca-certificates-20261020.tar.bz2": "https://gitlab.alpinelinux.org/alpine/ca-certificates/-/archive/20261020/ca-certificates-20261020.tar.bz2",
    "openssl-3.5.10.tar.gz": "https://github.com/openssl/openssl/releases/download/openssl-3.5.10/openssl-3.5.10.tar.gz",
    "zlib-1.4.tar.gz": "https://zlib.net/fossils/zlib-1.4.tar.gz",
    "musl-1.2.5.tar.gz": "https://musl.libc.org/releases/musl-1.2.5.tar.gz",
}


def download_alpine():
    files = []
    def collect(pkg):
        rev = APORTS[pkg]
        archive = BASE / f"aports-{rev}.tar.gz"
        fetch(archive, PORT_HASHES[rev], ["https://codeload.github.com/alpinelinux/aports/tar.gz/" + rev])
        folder = SOURCES / "alpine" / pkg
        folder.mkdir(exist_ok=True, parents=True)
        prefix = f"aports-{rev}/main/{pkg}/"
        with tarfile.open(archive, mode="r|*") as tar:
            for member in tar:
                if not member.isfile() or not member.name.startswith(prefix):
                    continue
                name = member.name[len(prefix):]
                assert Path(name).name == name
                (folder/name).write_bytes(tar.extractfile(member).read())
                files.append(folder/name)
        (folder/"aports.commit").write_text(rev + "\n", encoding="ascii")
        files.append(folder/"aports.commit")
        recipe = (folder/"APKBUILD").read_text(encoding="utf-8")
        checks = re.findall(r"^([0-9a-f]{128})  (\S+)$", recipe, re.M)
        assert checks, pkg
        for sha, filename in checks:
            assert Path(filename).name == filename
            dest = folder/filename
            if not dest.exists():
                mirror = f"https://distfiles.alpinelinux.org/distfiles/v3.23/{filename}"
                fetch(dest, sha, [mirror, UPSTREAM[filename]], "sha512")
            files.append(dest)
            if digest(dest,"sha512") != sha:
                raise ValueError(f"Not the locked source: {filename}")
        print("Verified",pkg,len(checks),flush=True)
    parallel(APORTS, collect)
    return sorted(set(files))


NOTICE = """AIOS v0.0.7-preview.1

The AIOS project code is distributed under the MIT license. Copies of the
software, fonts, data and media listed here retain their respective terms.
There is no warranty. See the full notices and copyright holders in this archive.

This package includes Linux and BusyBox (GPLv2), and libraries under the GNU
Lesser General Public License. The kernel and BusyBox use the Alpine recipes.
WPE WebKit, GTK, VTE, wlroots and other Linux runtime components are from Debian.
Consult Debian-packages.tsv for exact binary versions, source versions and hashes.
The common license texts referenced by Debian packages are under common-licenses.
CA root data is supplied by Alpine ca-certificates, including Mozilla data
under MPL 2.0. SQLite is in the public domain. The project also includes
Noto Sans CJK, Rime Pinyin, Mozc dictionary data, cURL, nlohmann/json,
OpenSSL, zlib, stb_image and portions of Zig, LLVM and musl. The Windows
x86_64 package includes a blank edk2 variable store from QEMU v10.2.0.

Corresponding source, build scripts and license texts are available for
download alongside these binaries at no additional charge.
https://github.com/tanguoran/AIOS/releases/tag/v0.0.7-preview.1
Download AIOS-v0.0.7-preview.1-build-kit.zip, Source-Alpine-and-Core.zip
and every Source-Debian-*.zip. Extract the latter into a common directory.
The Debian source control files and their referenced source archives are
grouped together. Each Alpine folder has its APKBUILD and aports revision.
See docs/learning/58-uefi.md for the AIOS build and repackaging steps.
The software may be rebuilt with modified libraries. This preview uses
unsigned UEFI boot and does not require any vendor signing or activation key.
"""


def components():
    import setup
    inputs = {}
    for name in ("json.tar.gz", "curl.tar.xz", "NotoSansCJKsc-Regular.otf", "OFL.txt"):
        path = ALPINE / name
        if digest(path) != setup.TOOLS[name][0]:
            raise ValueError(name)
        inputs["Core/" + name] = path
    for line in Path("tools/ime-data.lock").read_text(encoding="ascii").splitlines():
        sha, name, _ = line.split()
        path = Path(".cache/input") / name
        if path.name != name or digest(path) != sha:
            raise ValueError("Unexpected IME input")
        inputs["Core/input/" + name] = path
    source = Path(".cache/sqlite/sqlite-amalgamation-3550000.zip")
    if digest(source, "sha3_256") != "d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214":
        raise ValueError("Unexpected SQLite archive")
    inputs["Core/" + source.name] = source
    if digest(ALPINE / "zig.zip") != setup.TOOLS["zig.zip"][0]:
        raise ValueError("Unexpected toolchain")
    with zipfile.ZipFile(ALPINE / "zig.zip") as z:
        for name in ("LICENSE", "lib/libcxx/LICENSE.TXT", "lib/libcxxabi/LICENSE.TXT",
                     "lib/libunwind/LICENSE.TXT", "lib/libc/musl/COPYRIGHT"):
            inputs["Core/Zig/" + name] = z.read("ziglang/" + name)
    import portable
    portable.x86_vars()
    inputs["Core/edk2-i386-vars.fd.bz2"] = ALPINE / "edk2-i386-vars.fd.bz2"
    return inputs


def archive(name, items):
    """Write only source files derived from pinned inputs, never a directory glob."""
    OUT.mkdir(exist_ok=True, parents=True)
    lines = []
    with tempfile.TemporaryDirectory(dir=OUT) as tmp:
        path = Path(tmp) / name
        with zipfile.ZipFile(path, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as z:
            for member, value in sorted(items.items()):
                if ".." in Path(member).parts or Path(member).is_absolute() or "\\" in member:
                    raise ValueError(member)
                if isinstance(value, Path):
                    if value.is_symlink() or not value.resolve().is_relative_to(Path.cwd().resolve()):
                        raise ValueError(value)
                    sha = digest(value)
                    method = (zipfile.ZIP_STORED if value.suffix in (".xz",".bz2",".gz",".zip",".zst")
                              else zipfile.ZIP_DEFLATED)
                    z.write(value, member, compress_type=method)
                else:
                    sha = hashlib.sha256(value).hexdigest()
                    z.writestr(member, value)
                lines.append(f"{sha}  {member}\n")
            z.writestr("SHA256SUMS", "".join(lines))
        with zipfile.ZipFile(path) as z:
            if z.testzip() is not None:
                raise RuntimeError(name)
        print(name, len(items), path.stat().st_size, flush=True)
        path.replace(OUT/name)


def licenses(alpine, inputs):
    import orbit_root as root
    items = {
        "README.txt": NOTICE.encode(),
        "AIOS-MIT.txt": Path("LICENSE"),
        "Media.md": Path("prototype/media/credits.md"),
        "Core/edk2.txt": ALPINE / "qemu/share/edk2-licenses.txt",
        "Core/stb_image.h": Path("src/stb_image.h"),
        "Core/ime-data.lock": Path("tools/ime-data.lock"),
    }
    def include(path, pattern, prefix):
        with tarfile.open(path, "r|*") as tar:
            for m in tar:
                if m.isfile() and re.fullmatch(pattern, m.name):
                    items[prefix + "/" + root.clean(m.name)] = tar.extractfile(m).read()
    for name, data in inputs.items():
        if ("LICENSE" in name or "COPYRIGHT" in name or name.endswith(("Mozc.README", "OFL.txt"))):
            items[name] = data
        if name.endswith(".tar.xz") or name.endswith(".tar.gz"):
            include(data, r"[^/]+/(?:COPYING|LICENSE)(?:\.\w+)?", "Core")
    for path in alpine:
        if path.name in UPSTREAM and ".tar." in path.name:
            include(path, r"[^/]+/(?:LICENSES/preferred/GPL-2.0|COPYING|COPYRIGHT|LICENSE(?:\.txt)?)", "Alpine")
    common = BASE / "base-files.deb"
    pool = "pool/main/b/base-files/base-files_14.2_amd64.deb"
    fetch(common, "74b9726f2f2eb9be66d886d48bd6841e57f53d1acae1a1acdc29877aa3e29dc6",
          [deb.DEBIAN + pool, SNAP + pool])
    with root.data_tar(common) as tar:
        for m in tar:
            name = root.clean(m.name)
            if m.isfile() and name.startswith("usr/share/common-licenses/"):
                items[name.removeprefix("usr/share/")] = tar.extractfile(m).read()
    rows = ["arch\truntime\tbinary\tversion\tsource\tversion\tsha256\turl\n"]
    todo = {}
    for arch, group, sha, url in binaries():
        path = deb.ARCHIVE / (sha + ".deb")
        c = control(path)
        source = c.get("Source", c["Package"]).split()
        version = source[1].strip("()") if len(source)>1 else c["Version"]
        rows.append("\t".join((arch, group, c["Package"], c["Version"], source[0], version, sha, url)) + "\n")
        todo[path] = source[0]
    def extract(path):
        with root.data_tar(path) as tar:
            for m in tar:
                name = root.clean(m.name)
                if m.isfile() and name.startswith("usr/share/doc/") and name.endswith("/copyright"):
                    content = tar.extractfile(m).read()
                    prefix = "Debian/" + todo[path] + "/"
                    key = prefix + name.removeprefix("usr/share/doc/")
                    if key in items and items[key] != content:
                        key += "-" + path.stem[:12]
                    items[key] = content
    parallel(todo, extract, 4)
    missing = set(todo.values()) - {k.split("/")[1] for k in items if k.startswith("Debian/")}
    if missing:
        raise ValueError("Missing Debian notices: " + repr(sorted(missing)))
    items["Debian-packages.tsv"] = "".join(rows).encode()
    for key in ("Core/json-3.12.0/LICENSE.MIT", "Core/curl-8.23.0/COPYING",
                "Alpine/linux-6.18/COPYING", "Alpine/busybox-1.37.0/LICENSE",
                "common-licenses/GPL-2", "common-licenses/LGPL-2.1"):
        if key not in items:
            raise ValueError("Missing notice " + key)
    archive("THIRD-PARTY-NOTICES.zip", items)


def bundle(only_notices=False):
    alpine = download_alpine()
    inputs = components()
    if not only_notices:
        pkgs = source_index()
        groups = {}
        for name, (sha, size) in sorted(pkgs.items()):
            path = SOURCES / "debian" / name
            if path.stat().st_size != size or digest(path) != sha:
                raise ValueError(name)
            groups.setdefault(path.parent, {})["debian/"+name] = path
        part, files, used = 1, {}, 0
        for group in groups.values():
            size = sum(p.stat().st_size for p in group.values())
            if files and used + size > (425 << 20):
                archive(f"Source-Debian-{part:02d}.zip", files)
                part, files, used = part+1, {}, 0
            files.update(group)
            used += size
        if files:
            archive(f"Source-Debian-{part:02d}.zip", files)
        files = {p.relative_to(SOURCES).as_posix():p for p in alpine}
        archive("Source-Alpine-and-Core.zip", {**inputs, **files, "README.txt": NOTICE.encode()})
    else:
        inventory()
    licenses(alpine, inputs)


if __name__ == "__main__":
    commands = {"index": source_index, "debian": download_debian, "alpine": download_alpine,
                "bundle": bundle, "notices": lambda: bundle(True)}
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=list(commands))
    commands[parser.parse_args().command]()
