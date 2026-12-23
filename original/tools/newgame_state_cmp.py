#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Region-wise byte comparison of two 208,000-byte 1.31 saves: a save the original wrote right after a new game and the
state the remake built for the same settings (issue #182, docs/re/new-game-state.md).

    py -3 -I original/tools/newgame_state_cmp.py ORIGINAL.GAM MINE.GAM [--json] [--region NAME] [--detail NAME[:INDEX]]

Per region (header, colonies, planets, stars, leaders, players, ships, tail) it lists how many bytes differ, in how many
records and the offsets inside the record with the number of records that differ there; `--detail` prints the byte values
of one record. The data of both files is only read. No game data is stored here, only offsets and own names.
Exit codes: 0 = identical, 1 = differences, 2 = usage or file error.
"""
from __future__ import annotations

import argparse
import json
import sys
from collections import defaultdict
from pathlib import Path

EXPECTED_SIZE = 208000

# name, start, record size, record count
REGIONS = (
    ("header", 0, 0x25D, 1),
    ("colony", 0x25D, 0x169, 250),
    ("planet", 0x162E9, 0x11, 360),
    ("star", 0x17AD3, 0x71, 72),
    ("leader", 0x19A9B, 59, 67),
    ("player", 0x1AA0E, 0xEA9, 8),
    ("ship", 0x21F58, 0x81, 500),
    ("tail", 0x31B4C, 1, 0x32C80 - 0x31B4C),
)
COUNTS = (("planet_count", 0x162E7), ("star_count", 0x17AD1), ("player_count", 0x1AA0C), ("ship_count", 0x21F56))


def ranges(offsets) -> list[tuple[int, int]]:
    """Merges sorted offsets into inclusive (first, last) runs."""
    out: list[list[int]] = []
    for o in sorted(offsets):
        if out and o == out[-1][1] + 1:
            out[-1][1] = o
        else:
            out.append([o, o])
    return [(a, b) for a, b in out]


def compare(a: bytes, b: bytes) -> dict:
    """Differences of two saves per region: {region: {bytes, records, offsets: {offset: [record index, ...]}}}."""
    result: dict = {"regions": {}, "counts": {}}
    n = min(len(a), len(b))
    for name, start, size, count in REGIONS:
        per_offset: dict[int, list[int]] = defaultdict(list)
        for i in range(count):
            base = start + i * size
            for o in range(size):
                if base + o < n and a[base + o] != b[base + o]:
                    per_offset[o].append(i)
        records = {i for v in per_offset.values() for i in v}
        result["regions"][name] = {
            "bytes": sum(len(v) for v in per_offset.values()),
            "records": len(records),
            "of": count,
            "offsets": {o: v for o, v in sorted(per_offset.items())},
        }
    for name, off in COUNTS:
        if a[off:off + 2] != b[off:off + 2]:
            result["counts"][name] = [int.from_bytes(a[off:off + 2], "little"), int.from_bytes(b[off:off + 2], "little")]
    result["total"] = sum(r["bytes"] for r in result["regions"].values())
    return result


def text(res: dict, only: list[str]) -> str:
    """The result as text, region by region."""
    lines = []
    for name, r in res["regions"].items():
        if only and name not in only:
            continue
        lines.append(f"{name}: {r['bytes']} differing bytes in {r['records']} of {r['of']} records")
        offs = r["offsets"]
        if name == "tail":
            start = dict((n, s) for n, s, _, _ in REGIONS)["tail"]
            runs = " ".join(f"{start + x:x}-{start + y:x}" for x, y in ranges(offs.get(0, [])))
        else:
            runs = " ".join(
                (f"{x:x}-{y:x}" if x != y else f"{x:x}") + f"({len(offs[x])})" for x, y in ranges(offs))
        if runs:
            lines.append("    " + runs)
    for name, (x, y) in res["counts"].items():
        lines.append(f"count {name}: original {x}, mine {y}")
    lines.append(f"total differing bytes: {res['total']}")
    return "\n".join(lines)


def detail(a: bytes, b: bytes, spec: str) -> str:
    """The differing fields of one record ("region:index")."""
    name, _, index = spec.partition(":")
    for rname, start, size, count in REGIONS:
        if rname == name:
            i = int(index or 0)
            if not 0 <= i < count:
                raise SystemExit(f"error: {name} has records 0..{count - 1}, not {i}")
            base = start + i * size
            return "\n".join(
                f"{name}[{i}]+{o:#x}: original {a[base + o]:02x} mine {b[base + o]:02x}"
                for o in range(size) if a[base + o] != b[base + o])
    raise SystemExit(f"error: unknown region '{name}' (one of {', '.join(r[0] for r in REGIONS)})")


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("original")
    ap.add_argument("mine")
    ap.add_argument("--json", action="store_true", help="print the result as JSON")
    ap.add_argument("--region", action="append", default=[], help="only this region (repeatable)")
    ap.add_argument("--detail", action="append", default=[], metavar="REGION[:INDEX]", help="byte values of one record")
    args = ap.parse_args(argv)
    try:
        a = Path(args.original).read_bytes()
        b = Path(args.mine).read_bytes()
    except OSError as e:
        print(f"error: {e}", file=sys.stderr)
        return 2
    for name, data in (("original", a), ("mine", b)):
        if len(data) != EXPECTED_SIZE:
            print(f"warning: {name} has {len(data)} bytes, a 1.31 save has {EXPECTED_SIZE}", file=sys.stderr)
    res = compare(a, b)
    if args.json:
        print(json.dumps(res, indent=1))
    else:
        print(text(res, args.region))
        for d in args.detail:
            print(detail(a, b, d))
    return 1 if res["total"] or res["counts"] else 0


if __name__ == "__main__":
    sys.exit(main())
