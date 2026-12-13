#!/usr/bin/env python3
"""Locate and compare the rule tables of Master of Orion II across builds (own code, Python 3 stdlib only).

CLI (run as `py -3 -I original/tools/ruletables.py ...`, game files are read from <root>/local and <root>/original):
    locate            address of every catalogued table in every build (data object offsets)
    diff [A B]        per table, the records/fields that differ (old -> new); default: the build chain
    live PORT         compare the tables in a running DOSBox instance (REST port) with the file (non-pointer fields)

Tables live in the data object of ORION2.EXE (found per build by an anchor pattern, since layouts and addresses move)
and in a few .LBX files. Only differing entries are printed; nothing is written. See docs/re/rule-tables.md.
"""
from __future__ import annotations

import argparse
import hashlib
import logging
import os
import struct
import sys
import urllib.request
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import exediff  # noqa: E402  (own LE parser: fixup sites are zeroed, so moved data bases do not matter)
import lbx  # noqa: E402

log = logging.getLogger("ruletables")

# build name -> (exe path, lbx folder), relative to the root that holds local/ and original/
BUILDS = {
    "1.1": ("local/editions/v1.1/ORION2.EXE", "local/editions/v1.1"),
    "1.30": ("local/editions/v1.30-de/ORION2.EXE", "local/editions/v1.30-de"),
    "1.31fr": ("local/editions/v1.31-fr/ORION2.EXE", "local/editions/v1.31-fr"),
    "1.31en": ("original/install/1.31-en/ORION2.EXE", "original/install/1.31-en"),
    "1.31de": ("original/editions/digital-a-de-installed/Orion2.exe", "original/editions/digital-a-de-installed"),
    "1.40b23": ("original/editions/digital-a-installed/Orion2.exe", "original/editions/digital-a-installed"),
}
CHAIN = [("1.1", "1.30"), ("1.30", "1.31fr"), ("1.31fr", "1.31en"), ("1.31fr", "1.31de"), ("1.31fr", "1.40b23")]
REF = "1.31fr"  # all table offsets below are data object offsets in this build


@dataclass
class Table:
    name: str
    base: int          # offset of record 0 in REF
    stride: int
    count: int
    fields: list       # (name, offset in record, struct code); offsets are REF layout
    anchor: tuple      # (record offset, length) of bytes identical in all builds, used to find the table
    shift: dict = field(default_factory=dict)  # build -> (from_offset, delta, stride): layout variant of that build


# Field offsets are record-relative in the 1.31 layout. 1.1 stores the weapon records 4 bytes shorter (one pointer
# slot less) and the hull names inline (15 bytes instead of an 8 byte pointer pair, hence 7 bytes longer records).
TABLES = [
    Table("tech_tier_cost", 0x5904, 23, 83,
          [("id", 4, "<H"), ("f6", 6, "<H"), ("f8", 8, "<H"), ("cost", 18, "<I"), ("level", 22, "<B")], (4, 19)),
    Table("tech_flags", 0x6079, 13, 212,
          [("id", 4, "<H"), ("f6", 6, "<H"), ("b8", 8, "<B"), ("w9", 9, "<H"), ("flag", 11, "<B"), ("b12", 12, "<B")],
          (4, 9)),
    Table("buildings", 0x6b3d, 19, 49,
          [("id", 4, "<H"), ("tech", 6, "<H"), ("cost", 8, "<I"), ("upkeep", 12, "<H"), ("f14", 14, "<H")], (4, 15)),
    Table("weapons", 0x7803, 28, 46,
          [("id", 8, "<H"), ("tech_idx", 10, "<H"), ("kind", 12, "<B"), ("sub", 13, "<B"), ("space", 14, "<H"),
           ("cost", 16, "<H"), ("f18", 18, "<H"), ("dmg_min", 20, "<H"), ("dmg_max", 22, "<H"), ("b24", 24, "<B"),
           ("b25", 25, "<B"), ("flags", 26, "<B"), ("b27", 27, "<B")], (8, 20), {"1.1": (8, -4, 24)}),
    Table("hulls", 0x8036, 36, 9,
          [("defence", 0, "<h"), ("f2", 2, "<H")] + [("r%d" % k, 12 + 2 * k, "<h") for k in range(12)],
          (12, 24), {"1.1": (12, 7, 43)}),
    Table("ai_ship_design", 0x92b0, 24, 48, [("c%d" % k, 2 * k, "<h") for k in range(12)], (0, 96)),
]


def load_data(root: Path, build: str) -> bytes:
    """Initialised part of the data object (fixup sites zeroed) of a build."""
    p = root / BUILDS[build][0]
    d = exediff.load(str(p))["img"][1]
    return bytes(d)


def rec_off(t: Table, build: str, base: int, i: int, off: int) -> int:
    sh = t.shift.get(build)
    if sh:
        frm, delta, stride = sh
        return base + i * stride + off + (delta if off >= frm else 0)
    return base + i * t.stride + off


def locate(t: Table, build: str, data: bytes, ref: bytes) -> int | None:
    a_off, a_len = t.anchor
    pat = ref[t.base + a_off + t.stride: t.base + a_off + t.stride + a_len] if t.name not in ("hulls", "ai_ship_design") \
        else ref[t.base + a_off: t.base + a_off + a_len]
    row = 1 if t.name not in ("hulls", "ai_ship_design") else 0
    hits, p = [], data.find(pat)
    while p >= 0:
        hits.append(p)
        p = data.find(pat, p + 1)
    if len(hits) != 1:
        log.warning("%s in %s: anchor found %d times", t.name, build, len(hits))
        return None
    sh = t.shift.get(build)
    stride = sh[2] if sh else t.stride
    delta = sh[1] if sh and a_off >= sh[0] else 0
    return hits[0] - (a_off + delta) - row * stride


def read(t: Table, build: str, data: bytes, base: int):
    out = []
    for i in range(t.count):
        r = {}
        for fname, off, code in t.fields:
            o = rec_off(t, build, base, i, off)
            if t.name == "hulls" and fname.startswith("r") and i >= 8:  # the last hull record has no stat block
                r[fname] = None
                continue
            r[fname] = struct.unpack_from(code, data, o)[0] if o + struct.calcsize(code) <= len(data) else None
        out.append(r)
    return out


def tables_for(root: Path, builds):
    ref = load_data(root, REF)
    res = {}
    for b in builds:
        data = ref if b == REF else load_data(root, b)
        res[b] = {}
        for t in TABLES:
            base = locate(t, b, data, ref)
            res[b][t.name] = (base, read(t, b, data, base) if base is not None else None)
    return res


def cmd_locate(a):
    root = Path(a.root)
    res = tables_for(root, list(BUILDS))
    print("table".ljust(16) + "".join(b.rjust(10) for b in BUILDS))
    for t in TABLES:
        print(t.name.ljust(16) + "".join(
            (hex(res[b][t.name][0]) if res[b][t.name][0] is not None else "-").rjust(10) for b in BUILDS))
    print("(data object offsets; VA = data object base + offset; base 0x160000 in 1.1, 0x170000 in 1.30/1.31, 0x178000 in 1.40b23)")


def diff_pair(t: Table, ra, rb):
    lines = []
    for i, (x, y) in enumerate(zip(ra, rb)):
        for fname, _, _ in t.fields:
            if x[fname] != y[fname]:
                lines.append("  record %d (id %s) %s: %s -> %s" % (i, y.get("id", x.get("id", i)), fname, x[fname], y[fname]))
    return lines


def cmd_diff(a):
    root = Path(a.root)
    pairs = [(a.a, a.b)] if a.a else CHAIN
    res = tables_for(root, sorted({b for p in pairs for b in p}))
    for x, y in pairs:
        print("== %s -> %s (EXE data object)" % (x, y))
        for t in TABLES:
            ra, rb = res[x][t.name][1], res[y][t.name][1]
            lines = diff_pair(t, ra, rb) if ra and rb else ["  (table not located)"]
            print(" %s: %s" % (t.name, "no difference" if not lines else "%d field(s) differ" % len(lines)))
            for ln in lines[: a.limit]:
                print(ln)
        print("== %s -> %s (LBX tables)" % (x, y))
        for line in lbx_diff(root, x, y):
            print(line)


# ---- LBX tables ---------------------------------------------------------------------------------------------
PICK_NAMES = ["Low Gravity", "High Gravity", "Aquatic", "Subterranean", "Large Home World", "Rich Home World",
              "Poor Home World", "Artifacts Home World", "Cybernetic", "Lithovore", "Repulsive", "Charismatic", "Uncreative", "Creative",
              "Tolerant", "Expert Traders", "Telepathic", "Lucky", "Omniscient", "Stealth Ships", "Trans Dimensional",
              "Warlord"]
STATS = ["Population Growth", "Food Production", "Industrial Production", "Scientific Research", "Tax",
         "Ship Defense", "Ship Offense", "Ground Combat", "Espionage"]


def lbx_entries(root: Path, build: str, name: str):
    folder = root / BUILDS[build][1]
    for f in folder.iterdir():
        if f.name.upper() == name:
            return lbx.parse_lbx(f.read_bytes(), name).entries
    raise FileNotFoundError(f"{name} in {folder}")


def pick_cost_label(i: int) -> str:
    if i < 27:
        return "%s level %d" % (STATS[i // 3], i % 3 + 1)
    if i < 31:
        return "government option %d" % (i - 26)
    if 31 <= i < 31 + len(PICK_NAMES):
        return PICK_NAMES[i - 31]
    return "unused slot %d" % i


def lbx_diff(root: Path, x: str, y: str):
    out = []
    ex, ey = lbx_entries(root, x, "RACESTUF.LBX"), lbx_entries(root, y, "RACESTUF.LBX")
    cost = lambda e: next(v for v in e if len(v) == 57)  # noqa: E731
    races = lambda e: next(v for v in e if len(v) == 407)  # noqa: E731
    cx, cy = cost(ex), cost(ey)
    for i in range(57):
        if cx[i] != cy[i]:
            out.append("  RACESTUF pick cost [%s]: %d -> %d" % (pick_cost_label(i), struct.unpack("b", cx[i:i+1])[0],
                                                                  struct.unpack("b", cy[i:i+1])[0]))
    rx, ry = races(ex), races(ey)
    for i in range(4, len(rx)):
        if rx[i] != ry[i]:
            rec, fld = divmod(i - 4, 31)
            out.append("  RACESTUF stock race %d, field %d: %d -> %d" % (rec, fld, rx[i], ry[i]))
    hx, hy = lbx_entries(root, x, "HERODATA.LBX")[0], lbx_entries(root, y, "HERODATA.LBX")[0]
    n, sz = struct.unpack_from("<HH", hx)
    for r in range(n):
        a_, b_ = hx[4 + r * sz: 4 + (r + 1) * sz], hy[4 + r * sz: 4 + (r + 1) * sz]
        name = a_[:15].split(b"\0")[0].decode("latin1")
        for j in range(sz):
            if a_[j] != b_[j] and not (a_[j] in (0x20, 0x0a, 0) and b_[j] in (0x20, 0x0a, 0)):
                out.append("  HERODATA leader %d (%s) byte +%d: %d -> %d" % (r, name, j, a_[j], b_[j]))
    for f in ("NDATA.LBX", "FIREPTS.LBX", "PLAYSPEC.LBX", "CUSTMSTR.LBX"):
        h = lambda b: hashlib.sha256(b"".join(lbx_entries(root, b, f))).hexdigest()[:8]  # noqa: E731
        if f == "CUSTMSTR.LBX" or f == "PLAYSPEC.LBX" or h(x) != h(y):
            same = h(x) == h(y)
            out.append("  %s: %s" % (f, "identical" if same else "DIFFERENT"))
    return out


# ---- live comparison ----------------------------------------------------------------------------------------
LINEAR_DELTA = 0x21e000  # data VA -> DOSBox linear address with this install (docs/re/rng.md)
DATA_VA = 0x170000


def cmd_live(a):
    root = Path(a.root)
    build = a.build
    ref = load_data(root, build)
    res = tables_for(root, [build])[build]
    bad = 0
    for t in TABLES:
        base, recs = res[t.name]
        if base is None:
            continue
        nbytes = t.count * t.stride
        url = "http://127.0.0.1:%d/api/v1/memory/%#x/%d" % (a.port, DATA_VA + base + LINEAR_DELTA, nbytes)
        live = urllib.request.urlopen(url, timeout=20).read()
        if len(live) != nbytes:  # REST may answer a hex dump instead of raw bytes
            live = bytes.fromhex("".join(w for ln in live.decode().splitlines() for w in ln.split()[1:17]
                                         if len(w) == 2 and all(c in "0123456789abcdef" for c in w)))
        # bytes that are zero in the file are pointer slots or run-time state that the game fills in: only the
        # non-zero file bytes (the rule values) must be identical in memory
        diffs = [i for i in range(nbytes) if ref[base + i] and live[i] != ref[base + i]]
        print("%s: %d of %d non-zero file bytes differ in memory" % (t.name, len(diffs), sum(1 for i in range(nbytes) if ref[base + i])))
        bad += bool(diffs)
        for i in diffs[:6]:
            print("   +%#x file %02x live %02x" % (i, ref[base + i], live[i]))
    return 1 if bad else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=os.environ.get("MOO2_REPO_ROOT", str(Path(__file__).resolve().parents[2])),
                    help="folder that holds local/ and original/ (default: MOO2_REPO_ROOT or this checkout)")
    ap.add_argument("-v", "--verbose", action="store_true")
    sub = ap.add_subparsers(dest="cmd", required=True)
    sub.add_parser("locate").set_defaults(fn=cmd_locate)
    p = sub.add_parser("diff")
    p.add_argument("a", nargs="?")
    p.add_argument("b", nargs="?")
    p.add_argument("--limit", type=int, default=200)
    p.set_defaults(fn=cmd_diff)
    p = sub.add_parser("live")
    p.add_argument("port", type=int)
    p.add_argument("--build", default="1.31en")
    p.set_defaults(fn=cmd_live)
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    return a.fn(a) or 0


if __name__ == "__main__":
    sys.exit(main())
