"""Fetch the pinned SQLite C amalgamation shared by base and Orbit Core builds."""
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

VERSION = "3550000"
ARCHIVE = f"sqlite-amalgamation-{VERSION}"
URL = f"https://www.sqlite.org/2026/{ARCHIVE}.zip"
# SHA3-256 published with the amalgamation at https://www.sqlite.org/download.html.
DIGEST = "d1ae05ff834bde94ce8d795034d3727ea12fae09711b96703539ba580b824214"


def unpack(root):
    root = Path(root)
    root.mkdir(parents=True, exist_ok=True)
    path = root / (ARCHIVE + ".zip")
    with tempfile.TemporaryDirectory(dir=root) as tmp:
        archive = path
        if not path.is_file():
            archive = Path(tmp) / path.name
            subprocess.run([shutil.which("curl") or "curl", "--proto", "=https", "-fsSL",
                            "--connect-timeout", "15", "--max-time", "180", "--retry", "2",
                            "-o", str(archive), URL], check=True)
        if hashlib.sha3_256(archive.read_bytes()).hexdigest() != DIGEST:
            raise ValueError("SQLite source digest mismatch")
        if archive != path:
            archive.replace(path)
        with zipfile.ZipFile(path) as bundle:
            for name in ("sqlite3.h", "sqlite3.c"):
                payload = bundle.read(ARCHIVE + "/" + name)
                target = root / name
                if not target.exists() or target.read_bytes() != payload:
                    stage = Path(tmp) / name
                    stage.write_bytes(payload)
                    stage.replace(target)
    return root


if __name__ == "__main__":
    import sys
    unpack(sys.argv[1])
