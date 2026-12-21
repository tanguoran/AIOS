#!/usr/bin/env python3
"""Assemble the offline JPEG pack. See docs/learning/native-media.md."""

import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import zipfile
import zlib


ROOT = Path(__file__).resolve().parents[1]
MEDIA = ROOT / "prototype/media"
OUTPUT = ROOT / "build/native-assets/media.bin"
PHOTOS = (
    ("everest-manzato.jpg", "e50e9c326ab39d8cb94c994e580c8752fb9a9cb1b67d12a4422937cbb5510e28"),
    ("yulong-chu.jpg", "c95675daaec895f8b8131dedaa5fbba18b7473095398d5dd99b86d5444f2e7a9"),
    ("matterhorn-kling.jpg", "f79d6ee6cc7690cdcebcedc5fcf3633efacfbaf9b94f3c2b312ebb516a48bb3f"),
)
MOVIE = MEDIA / "motion.mp4"
MOVIE_SHA = "3b3cfe7227fdf05dc012c476d9b6d41fab9df8da4130e4a898e4c38da81d9335"
# nothings/stb f0569113c93ad095470c54bf34a17b36646bbbb5, stb_image v2.30.
STB_SHA = "594c2fe35d49488b4382dbfaec8f98366defca819d916ac95becf3e75f4200b3"
FFMPEG = "ffmpeg-macos-aarch64-v7.1"
FFMPEG_SHA = "6d175a4743ca50256e89a8cdd731100f9cee33bd79aeea46894d209410dc6617"
WHEEL_SHA = "b1ae3173414b5fc5f538a726c4e48ea97edc0d2cdc11f103afee655c463fa742"
PACK_SHA = "4900d92f879143346c90e8f6bf653866ee29b6b316cffbec7ca22dfd788bbc59"


def digest(path):
    h = hashlib.sha256()
    with path.open("rb") as f:
        for block in iter(lambda: f.read(1024 * 1024), b""):
            h.update(block)
    return h.hexdigest()


def verify(path, expected):
    actual = digest(path)
    if actual != expected:
        raise ValueError(f"{path}: expected SHA-256 {expected}, got {actual}")


def find_encoder(work):
    binary = ROOT / "build/motion" / FFMPEG
    if not binary.is_file():
        wheel = next((p for p in (ROOT / ".cache/ffmpeg.whl", ROOT / "build/motion/ffmpeg.whl")
                      if p.is_file()), None)
        if not wheel:
            raise ValueError(f"Missing {binary} or .cache/ffmpeg.whl. See docs/learning/native-media.md")
        verify(wheel, WHEEL_SHA)
        with zipfile.ZipFile(wheel) as archive:
            binary = work / FFMPEG
            binary.write_bytes(archive.read("imageio_ffmpeg/binaries/" + FFMPEG))
            binary.chmod(0o700)
    verify(binary, FFMPEG_SHA)
    return binary


def frames(encoder):
    # Convert the source's limited-range BT.709 matrix to the JPEG decoder's
    # full-range BT.601 matrix. Do not resample the time axis or spatial grid.
    result = subprocess.run([
        str(encoder), "-nostdin", "-loglevel", "error", "-i", str(MOVIE),
        "-an", "-vf", "scale=in_color_matrix=bt709:out_color_matrix=bt601:in_range=tv:out_range=pc",
        "-c:v", "mjpeg", "-threads:v", "1", "-pix_fmt", "yuvj420p", "-q:v", "6",
        "-fps_mode", "passthrough", "-f", "mjpeg", "-",
    ], stdout=subprocess.PIPE, check=True)
    # Only split our pinned encoder's output. This is not a general JPEG parser.
    chunks = result.stdout.split(b"\xff\xd9")
    if len(chunks) != 201 or chunks[-1]:
        raise ValueError(f"Expected 200 complete 1280x720 frames, found {len(chunks) - 1}")
    for chunk in chunks[:-1]:
        yield chunk + b"\xff\xd9"


def write_entry(f, jpeg):
    if not jpeg.startswith(b"\xff\xd8") or not jpeg.endswith(b"\xff\xd9"):
        raise ValueError("Invalid JPEG boundary")
    f.write(struct.pack("<II", len(jpeg), zlib.crc32(jpeg)))
    f.write(jpeg)


def prepare():
    verify(ROOT / "src/stb_image.h", STB_SHA)
    for name, expected in PHOTOS:
        verify(MEDIA / name, expected)
    verify(MOVIE, MOVIE_SHA)
    if OUTPUT.is_symlink():
        raise ValueError(f"Refusing symlink at {OUTPUT}")
    if OUTPUT.is_file() and digest(OUTPUT) == PACK_SHA:
        print(f"Using cached {OUTPUT} ({OUTPUT.stat().st_size} bytes)")
        return

    OUTPUT.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUTPUT.parent) as work:
        encoder = find_encoder(Path(work))
        pack = Path(work) / OUTPUT.name
        with pack.open("wb") as f:
            f.write(b"AIOSMJ01")
            for name, _ in PHOTOS:
                write_entry(f, (MEDIA / name).read_bytes())
            for jpeg in frames(encoder):
                write_entry(f, jpeg)
        verify(pack, PACK_SHA)
        pack.chmod(0o644)
        os.replace(pack, OUTPUT)
    print(f"Built {OUTPUT} ({OUTPUT.stat().st_size} bytes, SHA-256 {PACK_SHA})")


if __name__ == "__main__":
    try:
        prepare()
    except (OSError, ValueError, KeyError, zipfile.BadZipFile, subprocess.CalledProcessError) as error:
        raise SystemExit(f"Media preparation failed: {error}") from None
