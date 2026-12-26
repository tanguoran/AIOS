"""Rebuild Core's local, read-only time-zone table from the locked Debian tzdata.

No system TZ search path, network, or locale is involved. Only a maintainer
updating tzdata needs the .deb. The committed table works on base and Orbit.
"""
import argparse
from bisect import bisect_right
from datetime import datetime, timezone
from io import BytesIO
from pathlib import Path
import re
from zoneinfo import ZoneInfo

from orbit_root import ARCHIVE, clean, data_tar, digest, records, target

OUT = Path(__file__).resolve().parents[2] / "src" / "zone_table.hpp"
PREFIX = "usr/share/zoneinfo/"
END = int(datetime(2101, 1, 1, tzinfo=timezone.utc).timestamp())


def read_zones():
    _, sha, url = next(row for row in records("x86_64") if "/tzdata_" in row[2])
    path = ARCHIVE / (sha + ".deb")
    if digest(path) != sha:
        raise ValueError("tzdata checksum")
    zones, links = {}, {}
    with data_tar(path) as package:
        for entry in package:
            name = clean(entry.name)
            if not name.startswith(PREFIX) or entry.isdir():
                continue
            if entry.issym() or entry.islnk():
                links[name] = target(name, entry)
            elif entry.isfile():
                raw = package.extractfile(entry).read()
                if raw.startswith(b"TZif"):
                    zones[name] = raw
    for name, other in links.items():
        for _ in range(12):
            if other not in links:
                break
            other = links[other]
        if other in zones:
            zones[name] = zones[other]
    return url.split("/")[-1], sha, {
        name[len(PREFIX):]: raw for name, raw in zones.items()
        if not name[len(PREFIX):].startswith(("right/", "posix/", "localtime", "posixrules"))
    }


def transitions(raw):
    # Read explicit transition times, including historical one-off changes.
    # Use the stdlib interpreter for the recurring POSIX footer after the
    # last transition. Those rules have two seasonal transitions per year.
    from zoneinfo._common import load_data
    _, times, *_ = load_data(BytesIO(raw))
    zone = ZoneInfo.from_file(BytesIO(raw))

    def offset(t):
        return int(datetime.fromtimestamp(t, zone).utcoffset().total_seconds())

    changes = [(0, offset(0))]
    for t in times:
        if 0 < t < END and offset(t) != changes[-1][1]:
            changes.append((t, offset(t)))
    cursor = max(0, times[-1] if times else 0)
    while cursor < END - 1:
        hi = min(END - 1, cursor + 7 * 86400)
        if offset(hi) != changes[-1][1]:
            lo = cursor
            while lo + 1 < hi:
                mid = (lo + hi) // 2
                if offset(mid) == changes[-1][1]:
                    lo = mid
                else:
                    hi = mid
            changes.append((hi, offset(hi)))
        cursor = hi
    return tuple(changes)


def header():
    version, sha, zones = read_zones()
    rules, offsets, flat, names = {}, {}, [], []
    for name, raw in sorted(zones.items()):
        if raw not in rules:
            rules[raw] = transitions(raw)
        table = rules[raw]
        if table not in offsets:
            offsets[table] = len(flat)
            flat.extend(table)
        names.append(f'    {{"{name}",{offsets[table]},{len(table)}}},')
    assert len(flat) < 65536 and max(t for t, _ in flat) < 2**32
    print(version, len(names), "names,", len(offsets), "rules,", len(flat), "changes")
    lines = ["#pragma once", "// Generated with tools/cross/zone_data.py. IANA time zone data, public domain.",
             f"// {version} SHA256 {sha}", "#include <cstdint>", "namespace aios::civil::data {",
             "struct Change { uint32_t utc; int32_t offset; };",
             "struct Zone { const char* name; uint16_t index, count; };",
             "inline constexpr Change changes[]={"]
    for i in range(0, len(flat), 6):
        lines.append("    " + "".join(f"{{{t}u,{d}}}," for t, d in flat[i:i+6]))
    lines.extend(["};", "inline constexpr Zone zones[]={", *names, "};", "} // namespace aios::civil::data", ""])
    return "\n".join(lines)


def verify_offsets(source):
    """Check the emitted C++ index, aliases and offset changes against TZif."""
    _, _, originals = read_zones()
    flat = [(int(t), int(d)) for t, d in re.findall(r"{(\d+)u,(-?\d+)}", source)]
    index = re.findall(r'{"([^"]+)",(\d+),(\d+)}', source)
    if [name for name, _, _ in index] != sorted(originals):
        raise ValueError("Missing or unsorted time zone names")
    months = [int(datetime(y, m, 1, tzinfo=timezone.utc).timestamp())
              for y in range(1971, 2101) for m in range(1, 13)]
    samples = set(months) | {t - 1 for t in months[::12]}
    checked = 0
    for name, start, count in index:
        rules = flat[int(start):int(start) + int(count)]
        utc = [t for t, _ in rules]
        if len(utc) != int(count) or not utc or utc[0] != 0 or utc != sorted(set(utc)):
            raise ValueError("Invalid transition index for " + name)
        zone = ZoneInfo.from_file(BytesIO(originals[name]))
        edges = {t + delta for t in utc[1:] for delta in (-1, 0, 1)}
        for instant in samples | edges:
            expected = int(datetime.fromtimestamp(instant, zone).utcoffset().total_seconds())
            if rules[bisect_right(utc, instant) - 1][1] != expected:
                raise ValueError(f"Offset mismatch for {name} at {instant}")
            checked += 1
    print("PASS", checked, "offset checks against TZif")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true")
    if parser.parse_args().check:
        source = OUT.read_text(encoding="utf-8")
        if source != header():
            raise SystemExit("stale zone table")
        verify_offsets(source)
    else:
        OUT.write_text(header(), encoding="utf-8", newline="\n")
