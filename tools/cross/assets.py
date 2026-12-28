"""Generate the same raster ABI as type-atlas.mm using open Noto fonts."""
import hashlib
import importlib.util
from pathlib import Path
import struct

from compile_guest import BUILD, CACHE


def atlas():
    from PIL import Image, ImageDraw, ImageFont
    chars = {chr(i) for i in range(32, 127)}
    module = importlib.util.spec_from_file_location("ime_data", Path("tools/ime_data.py"))
    ime = importlib.util.module_from_spec(module)
    module.loader.exec_module(ime)
    ime.compile_data(BUILD)
    chars.update(ime.coverage())
    files = [Path("tools/type-atlas.mm"), *Path("src").glob("*.cpp"),
             *Path("src").glob("*.hpp"), *Path("orbit").glob("*.cpp")]
    for path in files:
        chars.update(c for c in path.read_text(encoding="utf-8") if 127 < ord(c) <= 65535)
    font = ImageFont.truetype(str(CACHE / "NotoSansCJKsc-Regular.otf"), 48,
                              layout_engine=ImageFont.Layout.BASIC)
    dest = BUILD / "type.bin"
    key = hashlib.sha256(("".join(sorted(chars)) + Path(__file__).read_text()).encode()).hexdigest()
    stamp = dest.with_suffix(".hash")
    if dest.exists() and stamp.exists() and stamp.read_text() == key:
        return
    with dest.with_suffix(".tmp").open("wb") as f:
        for weight in range(2):
            for c in sorted(chars):
                mask = Image.new("L", (64, 64))
                ImageDraw.Draw(mask).text((6, 50), c, font=font, anchor="ls", fill=255,
                                          stroke_width=weight)
                f.write(struct.pack("<HHH", ord(c), weight, round(font.getlength(c)*64)))
                f.write(mask.tobytes())
    dest.with_suffix(".tmp").replace(dest)
    stamp.write_text(key)


def media():
    spec = importlib.util.spec_from_file_location("media", "tools/prepare-media.py")
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.OUTPUT = BUILD.resolve() / "media.bin"
    # The Windows x86 encoder produces different JPEG bytes than the ARM Mac build.
    mod.PACK_SHA = "d1e602404cef94a886c688b01ca6f38e03aaa2a453b3791b75451369e4e7235d"
    exe = CACHE / "ffmpeg-win-x86_64-v7.1.exe"
    mod.verify(exe, "2ce797a0f88d7f067180338fb227f7b1928ea727bd9a4d7a1d022f7c52af71a3")
    mod.find_encoder = lambda work: exe
    mod.prepare()


if __name__ == "__main__":
    BUILD.mkdir(parents=True, exist_ok=True)
    atlas()
    media()
