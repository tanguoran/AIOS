"""Protect a DeepSeek credential for the current Windows user with DPAPI."""
import ctypes
from ctypes import wintypes
import getpass
import os
from pathlib import Path
import re
import stat
import sys
import tempfile
import warnings


_MAX_BLOB = 4096
_UI_FORBIDDEN = 1


class _Blob(ctypes.Structure):
    _fields_ = (("size", wintypes.DWORD), ("data", ctypes.c_void_p))


def _dpapi(data, *, protect):
    if os.name != "nt":
        raise RuntimeError("Saving or loading this credential requires Windows.")
    crypt = ctypes.WinDLL("crypt32")
    operation = crypt.CryptProtectData if protect else crypt.CryptUnprotectData
    ptr = ctypes.POINTER(_Blob)
    operation.argtypes = (ptr, ctypes.c_void_p, ptr, ctypes.c_void_p, ctypes.c_void_p,
                          wintypes.DWORD, ptr)
    operation.restype = wintypes.BOOL
    free = ctypes.WinDLL("kernel32").LocalFree
    free.argtypes = (ctypes.c_void_p,)
    free.restype = ctypes.c_void_p

    # Application-specific entropy separates these blobs from other DPAPI files.
    scope = ctypes.create_string_buffer(b"AIOS/DeepSeek/v1")
    entropy = _Blob(len(scope) - 1, ctypes.addressof(scope))
    buffer = ctypes.create_string_buffer(data)
    source = _Blob(len(data), ctypes.addressof(buffer))
    result = _Blob()
    try:
        # Omitting CRYPTPROTECT_LOCAL_MACHINE restricts this to the user context.
        if not operation(ctypes.byref(source), None, ctypes.byref(entropy), None, None,
                         _UI_FORBIDDEN, ctypes.byref(result)):
            if protect:
                raise RuntimeError("Windows could not protect the API key.")
            raise ValueError("The saved API key is damaged or belongs to another Windows user.")
        return ctypes.string_at(result.data, result.size)
    finally:
        ctypes.memset(source.data, 0, source.size)
        if result.data:
            ctypes.memset(result.data, 0, result.size)
            free(result.data)


def _validate(key):
    if not isinstance(key, bytes) or not re.fullmatch(rb"sk-[!-~]{1,253}", key):
        raise ValueError("请输入以 sk- 开头、无空格或换行的 DeepSeek API Key。")
    return key


def prompt() -> bytes:
    """Read from a real console only. Empty input and Ctrl+C cancel setup."""
    if (os.name != "nt" or sys.stdin is None or sys.stdin is not sys.__stdin__
            or not sys.stdin.isatty()):
        raise RuntimeError("请在 Windows 终端中录入 API Key，不支持重定向输入。")
    with warnings.catch_warnings():
        # Never let getpass fall back to an echoed read.
        warnings.simplefilter("error", getpass.GetPassWarning)
        try:
            value = getpass.getpass("请输入 DeepSeek API Key（隐藏输入，直接回车取消）> ")
        except getpass.GetPassWarning:
            raise RuntimeError("无法隐藏输入，已取消录入。") from None
    if not value:
        raise KeyboardInterrupt
    return _validate(value.encode("utf-8"))


def save(path, key: bytes) -> None:
    """Encrypt before opening any file. Keep a previous credential on failure."""
    protected = _dpapi(_validate(key), protect=True)
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=path.parent) as temporary:
        staged = Path(temporary) / "credential.bin"
        staged.write_bytes(protected)
        staged.replace(path)


def load(path) -> bytes:
    path = Path(path)
    info = path.lstat()
    if not stat.S_ISREG(info.st_mode) or not 0 < info.st_size <= _MAX_BLOB:
        raise ValueError("Invalid saved API key file.")
    with path.open("rb") as stream:
        protected = stream.read(_MAX_BLOB + 1)
    if len(protected) != info.st_size:
        raise ValueError("Saved API key changed during loading.")
    return _validate(_dpapi(protected, protect=False))


def forget(path) -> None:
    Path(path).unlink(missing_ok=True)
