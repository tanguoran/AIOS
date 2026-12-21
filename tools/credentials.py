"""Read a runtime-only API credential without invoking clipboard or shell commands."""
import os
from pathlib import Path
import plistlib
import re
import stat


def read_key():
    path = os.environ.get("AIOS_KEY_FILE")
    if path:
        choices = (Path(path),)
    else:
        choices = (Path.home() / ".config/aios/deepseek.key",
                   Path("apikey.textClipping"), Path("apikey.key"), Path("apikey"))
    source = next((p for p in choices if p.exists()), None)
    if source is None:
        raise SystemExit("Provide a private AIOS_KEY_FILE or ~/.config/aios/deepseek.key.")
    try:
        fd = os.open(source, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
        with os.fdopen(fd, "rb") as handle:
            info = os.fstat(handle.fileno())
            if (not stat.S_ISREG(info.st_mode) or info.st_uid != os.getuid()
                    or stat.S_IMODE(info.st_mode) != 0o600 or not 0 < info.st_size <= 8192):
                raise ValueError()
            data = handle.read(8193)
            if source.suffix == ".textClipping":
                data = plistlib.loads(data)["UTI-Data"]["public.utf8-plain-text"]
                if isinstance(data, str):
                    data = data.encode("ascii")
            key = data.strip()
            if not re.fullmatch(rb"[!-~]{1,256}", key):
                raise ValueError()
            return key
    except Exception:
        raise SystemExit("Expected a private 0600 plain key or macOS UTF-8 text clipping.") from None
