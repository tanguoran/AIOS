"""Compile the pinned SQLite source for the guest Core. Never use a host or WPE library."""
import hashlib
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile

from compile_guest import BUILD, CACHE, MACHINES, ZIG


def compile_sqlite(arch):
    if arch not in MACHINES:
        raise ValueError("Invalid architecture")
    script = Path("tools/sqlite_source.py")
    spec = importlib.util.spec_from_file_location("sqlite_source", script)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    src = module.unpack(CACHE.parent / "sqlite")
    dest = BUILD / arch / "sqlite"
    dest.mkdir(exist_ok=True, parents=True)
    obj = dest / "sqlite3.o"
    stamp = dest / "sqlite3.hash"
    flags = [str(ZIG), "cc", "-target", arch + "-linux-musl", "-std=c11", "-Os",
             "-DNDEBUG", "-DSQLITE_THREADSAFE=0", "-DSQLITE_OMIT_LOAD_EXTENSION",
             "-DSQLITE_TEMP_STORE=3", "-DSQLITE_DQS=0", "-DSQLITE_DEFAULT_MEMSTATUS=0"]
    key = hashlib.sha256((str(flags) + module.DIGEST).encode()).hexdigest()
    if not obj.is_file() or not stamp.is_file() or stamp.read_text() != key:
        with tempfile.TemporaryDirectory(dir=dest) as tmp:
            tmp_obj = Path(tmp) / obj.name
            print("CC", arch, "SQLite", module.VERSION, flush=True)
            subprocess.run([*flags, "-c", src / "sqlite3.c", "-o", tmp_obj], check=True,
                           env=dict(os.environ, ZIG_GLOBAL_CACHE_DIR=str((CACHE/"zig-cache").resolve())))
            tmp_obj.replace(obj)
            stamp.write_text(key)
    return obj
