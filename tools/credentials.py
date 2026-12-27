"""Read a runtime-only API credential without invoking clipboard or shell commands."""
import os
from pathlib import Path
import plistlib
import re
import stat


PROJECT = Path(__file__).resolve().parents[1]


def require_external(source):
    """Check the resolved location, but keep the original path for O_NOFOLLOW."""
    try:
        inside = source.resolve().is_relative_to(PROJECT)
    except (OSError, RuntimeError, ValueError):
        raise SystemExit("Cannot resolve the private AIOS key path.") from None
    if inside:
        raise SystemExit("Keep the AIOS key outside the project, e.g. ~/.config/aios/deepseek.key.")


def key_path():
    path = os.environ.get("AIOS_KEY_FILE")
    source = Path(path) if path else Path.home() / ".config/aios/deepseek.key"
    require_external(source)
    if not source.exists():
        raise SystemExit("Provide a private AIOS_KEY_FILE or ~/.config/aios/deepseek.key.")
    return source


def read_key():
    source = key_path()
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
