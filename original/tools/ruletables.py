#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Locate and compare the rule tables of Master of Orion II across builds (own code, Python 3 stdlib only).

CLI (run as `py -3 -I original/tools/ruletables.py ...`, game files are read from <root>/local and <root>/original):
    locate            address of every catalogued table in every build (data object offsets)
    diff [A B]        per table, the records/fields that differ (old -> new); default: the build chain
    dump NAME         records of one table / values of one constant block (--build B, --json)
    live PORT         compare the tables in a running DOSBox instance (REST port) with the file (non-pointer fields);
                      object bases per build from the LE header, placement checked by a probe; --also B2 says per
                      byte where two files differ which one the game holds

`--json` (locate, diff, dump) prints one JSON document on stdout instead of text; exit code 0 = ok, 1 = a live
comparison differs or a table was not found, 2 = unknown table or build name.

Tables live in the data object of ORION2.EXE (found per build by an anchor pattern, since layouts and addresses move)
and in a few .LBX files. Only differing entries are printed; nothing is written. See docs/re/rule-tables.md.
"""
from __future__ import annotations

import argparse
import hashlib
import json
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
    # community 1.50/1.51 add-on (build_patch150.py): its EXE next to the untouched 1.31 LBX files (docs/re/patch-150.md)
    "1.50": ("original/install/1.50-en/ORION150.EXE", "original/install/1.50-en"),
}
CHAIN = [("1.1", "1.30"), ("1.30", "1.31fr"), ("1.31fr", "1.31en"), ("1.31fr", "1.31de"), ("1.31fr", "1.40b23")]
REF = "1.31fr"  # all table offsets below are data object offsets in this build


@dataclass
class Table:
    """One rule table: where it lies in the reference build and the layout of a record."""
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
    # hull record i starts at 0x801e + 36 i (issue #41; before that the table was based 24 bytes later and its
    # stat block read as the next hull): +0 cost, +2 total space, +6/+8 hit points (equal copies), +24 class defence
    # modifier, +28..+35 two pointer slots (1.1: 15 byte name inline instead). Column names of issue #48 (own names,
    # roles read from the routines, see docs/re/rule-tables.md 2.1i): combat_scale, hit_zones, drive_zone,
    # armor_zone, strat_*, auto_hits
    Table("hulls", 0x801e, 36, 9,
          [("cost", 0, "<h"), ("space", 2, "<H"), ("combat_scale", 4, "<h"), ("hits_a", 6, "<h"), ("hits_b", 8, "<h"),
           ("hit_zones", 10, "<h"), ("drive_zone", 12, "<h"), ("armor_zone", 14, "<h"), ("strat_beams", 16, "<h"),
           ("strat_missiles", 18, "<h"), ("strat_specials", 20, "<h"), ("strat_bombs", 22, "<h"),
           ("defence", 24, "<h"), ("auto_hits", 26, "<H")],
          (0, 24), {"1.1": (28, 7, 43)}),
    Table("ai_ship_design", 0x92b0, 24, 48, [("c%d" % k, 2 * k, "<h") for k in range(12)], (0, 96)),
    # ship components (issue #27); record order of each table = name order in TECHNAME.LBX (record 0 = "none")
    Table("ship_specials", 0x6ee0, 47, 40,
          [("id", 4, "<H"), ("tech", 6, "<H")] + [("space%d" % k, 8 + 2 * k, "<h") for k in range(6)]
          + [("cost%d" % k, 20 + 2 * k, "<h") for k in range(6)] + [("group%d" % k, 32 + 2 * k, "<H") for k in range(5)]
          + [("effect_kind", 44, "<B"), ("effect_value", 45, "<B")], (4, 43)),
    Table("armor", 0x7638, 15, 7,
          [("id", 4, "<H"), ("tech", 6, "<H"), ("tier", 8, "<B"), ("rating", 9, "<B"), ("hits_pct", 10, "<h"),
           ("cost_pct", 12, "<h"), ("unused14", 14, "<B")], (4, 11)),
    Table("shields", 0x76a1, 59, 6,
          [("id", 4, "<H"), ("tech", 6, "<H")] + [("space%d" % k, 8 + 2 * k, "<h") for k in range(6)]
          + [("cost%d" % k, 20 + 2 * k, "<h") for k in range(6)] + [("level", 32, "<H"), ("unused58", 58, "<B")], (4, 55)),
    Table("weapon_mods", 0x7d13, 15, 15,
          [("id", 0, "<B"), ("group", 1, "<B"), ("pct_a", 2, "<h"), ("pct_b", 4, "<h"), ("f6", 6, "<B")], (0, 15)),
    Table("computers", 0x7dec, 22, 6,
          [("id", 4, "<H"), ("tech", 6, "<H")] + [("cost%d" % k, 8 + 2 * k, "<h") for k in range(6)] + [("attack_pct", 20, "<H")],
          (4, 18)),
    Table("engines", 0x7e70, 46, 7,
          [("id", 4, "<H"), ("tech", 6, "<H")] + [("speed_full%d" % k, 32 + k, "<B") for k in range(6)]
          + [("speed_empty%d" % k, 38 + k, "<B") for k in range(6)] + [("parsecs", 44, "<B")], (4, 42)),
    Table("ground_units", 0x7fb2, 12, 4, [("id", 4, "<H"), ("cost", 6, "<H"), ("unused8", 8, "<H"), ("unused10", 10, "<H")], (4, 8)),
    Table("fuel_cells", 0x7fe2, 10, 6, [("id", 4, "<H"), ("tech", 6, "<H"), ("range", 8, "<H")], (4, 6)),
]


@dataclass
class Const:
    """A small numeric block that is not an array of records: found by a unique byte pattern in the code object
    (Watcom puts constant tables between functions) or in the data object; fixup sites are zero in both."""
    name: str
    where: str      # "code" or "data"
    pattern: bytes  # unique bytes in that object
    pre: int        # the values start `pre` bytes before the pattern
    count: int
    code: str       # struct code of one value
    note: str


CONSTS = [
    Const("mineral_output", "code", bytes([1, 2, 3, 5, 8, 0x32, 0x19, 0, 0x19]), 0, 5, "<B",
          "output per worker by planet mineral class 0..4 (indexed with the class byte at planet record +0xa)"),
    Const("climate_pop_percent", "code", bytes([25] * 6 + [40, 60, 80, 100]), 0, 10, "<B",
          "max population percent by planet type 0..9 (toxic..gaia), read by the max-pop routine 0xe0a18"),
    Const("underground_pop", "code", bytes([2, 4, 6, 8, 10, 0, 0, 1, 2, 3, 25]), 0, 5, "<B",
          "hypothesis: extra max population by planet size with the Underground pick (equals the community number)"),
    Const("setting_table", "code", bytes([0, 10, 20, 40, 5, 8, 10, 15, 20, 2, 4, 6, 8, 10]), 1, 15, "<b",
          "15 s8 values; the first five are indexed by the difficulty setting 0..4 (global byte at data 0x21cb0 = Tutor..Impossible), added once per job group of every AI colony in the production routine 0xde280; 1.1: -5 first"),
    Const("climate_table_old", "code", bytes([10, 10, 10, 20, 40, 80, 80, 90, 100, 100]), 0, 10, "<B",
          "10 values by planet type, present in the code of 1.1 and 1.30 only (removed in 1.31: 'not located' there is expected)"),
    Const("planet_size_arrays", "data", bytes([1, 3, 7, 9, 10, 2, 4, 5, 7, 10, 2, 4, 6, 9, 12, 5, 10, 15, 20, 25]), 0, 20, "<B",
          "four u8 x5 arrays indexed by planet size tiny..huge; the last (+15..+19) is the max population base"),
    Const("climate_food", "data", bytes([0, 0, 0, 1, 1, 2, 2, 1, 2, 3, 0x40]), 0, 10, "<B",
          "food per farmer by planet type 0..9 (static; the ratios equal the community half-food values)"),
    Const("event_type_good", "data", bytes([1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1]), 0, 29, "<B",
          "per random-event type 0..28: 1 = good event (the only kind that occurs at the Tutor setting); live check = file"),
    Const("ai_race_roll", "data", bytes([3, 4, 4, 4, 4, 4, 4, 4, 5, 5, 1, 2, 2, 2, 2, 2, 2, 2, 3, 3, 1, 1, 0, 2, 2, 2, 2, 2, 2, 2]), 0, 140, "<B",
          "14 rows x 10 by race index (13 stock races + custom): the AI player byte +0x27 is the entry picked by a roll of 0..9 minus the difficulty"),
    Const("invader_fleet", "data", bytes([2, 5, 12, 30, 75, 0, 0, 0, 0]), 0, 27, "<B",
          "race 13 fleet tables, 3 x 9 u8 by ship size slot 0..8 (small..titan used): ship cost in resource points, "
          "maximum offensive ships, maximum defensive ships (issue #48; 1.1 had 6 instead of 4 as the first offensive maximum)"),
    Const("temper_relation", "data", struct.pack("<8h", -50, -20, -20, 0, 20, 30, -70, 0), 0, 8, "<h",
          "AI personality value (player byte +0x27) -> relation bias added in the AI diplomacy attitude sums (issue #48)"),
    Const("temper_threat", "data", struct.pack("<10h", 40, 30, 20, 5, 0, -10, 50, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: threat bias (issue #48)"),
    Const("temper_threat_cap", "data", struct.pack("<10h", 1, 2, 3, 3, 4, 5, 2, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: maximum number of tracked threats (issue #48)"),
    Const("temper_sneak_bias", "data", struct.pack("<10h", -10, -50, -30, -20, 0, 20, 0, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: sneak attack bias (issue #48)"),
    Const("temper_demand_bias", "data", struct.pack("<10h", 10, 50, 30, 0, -50, -20, -40, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: demand bias (issue #48)"),
    Const("temper_expand_pct", "data", struct.pack("<10h", 80, 100, 80, 70, 90, 30, 90, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: chance percent for the expansion decision (issue #48)"),
    Const("temper_losing_pct", "data", struct.pack("<10h", 60, 100, 70, 50, 30, 0, 100, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: chance percent for the losing-ground decision (issue #48)"),
    Const("temper_peace_turns", "data", struct.pack("<10h", 5, 10, 20, 5, 50, 40, 5, 0, 0, 0), 0, 10, "<h",
          "by AI personality value: how long a peace treaty is honoured, in turns (issue #48)"),
    Const("temper_break_peace_pct", "data", struct.pack("<8h", 7, 10, 1, 1, 0, 0, 5, 0), 0, 8, "<h",
          "by AI personality value: chance percent per check to break a peace treaty (issue #48)"),
    Const("galaxy_gen_weights", "data", bytes([64, 5, 3, 2, 3, 2, 9, 4, 3, 0, 5, 0]), 0, 12, "<B",
          "12 weights of the galaxy generator (equal to the community list of generator weights)"),
]


def load_data(root: Path, build: str) -> bytes:
    """Initialised part of the data object (fixup sites zeroed) of a build."""
    p = root / BUILDS[build][0]
    d = exediff.load(str(p))["img"][1]
    return bytes(d)


def rec_off(t: Table, build: str, base: int, i: int, off: int) -> int:
    """File position of one field, including the builds where a record grew."""
    sh = t.shift.get(build)
    if sh:
        frm, delta, stride = sh
        return base + i * stride + off + (delta if off >= frm else 0)
    return base + i * t.stride + off


def locate(t: Table, build: str, data: bytes, ref: bytes) -> int | None:
    """Finds the table in another build by a pattern from the reference build; None when not found."""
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
    """The records of a table as dicts."""
    out = []
    for i in range(t.count):
        r = {}
        for fname, off, code in t.fields:
            o = rec_off(t, build, base, i, off)
            r[fname] = struct.unpack_from(code, data, o)[0] if o + struct.calcsize(code) <= len(data) else None
        out.append(r)
    return out


def load_code(root: Path, build: str) -> bytes:
    """Code object of a build (fixup sites zeroed); constant tables of the compiler sit between the functions."""
    return bytes(exediff.load(str(root / BUILDS[build][0]))["img"][0])


def find_const(c: Const, build: str, obj: bytes) -> int | None:
    """Object offset of the first value of constant block `c`, or None when the pattern is missing/not unique."""
    hits, p = [], obj.find(c.pattern)
    while p >= 0:
        hits.append(p)
        p = obj.find(c.pattern, p + 1)
    if len(hits) != 1:
        log.warning("%s in %s: pattern found %d times", c.name, build, len(hits))
        return None
    return hits[0] - c.pre


def read_const(c: Const, obj: bytes, off: int) -> list:
    """The values of a single block."""
    size = struct.calcsize(c.code)
    return [struct.unpack_from(c.code, obj, off + k * size)[0] for k in range(c.count)]


def tables_for(root: Path, builds):
    """Positions and values of every table in every build."""
    ref = load_data(root, REF)
    res = {}
    for b in builds:
        data = ref if b == REF else load_data(root, b)
        res[b] = {}
        for t in TABLES:
            base = locate(t, b, data, ref)
            res[b][t.name] = (base, read(t, b, data, base) if base is not None else None)
    return res


def consts_for(root: Path, builds):
    """build -> const name -> (object offset, values) ; the code object offset + 0x10000 is the VA."""
    res = {}
    for b in builds:
        objs = {"code": load_code(root, b), "data": load_data(root, b)}
        res[b] = {}
        for c in CONSTS:
            off = find_const(c, b, objs[c.where])
            res[b][c.name] = (off, read_const(c, objs[c.where], off) if off is not None else None)
    return res


def cmd_locate(a):
    """locate: where each table lies in each build."""
    root = Path(a.root)
    res = tables_for(root, list(BUILDS))
    cres = consts_for(root, list(BUILDS))
    if a.json:
        out = {"tables": {t.name: {"stride": t.stride, "count": t.count,
                                   "offset": {b: res[b][t.name][0] for b in BUILDS}} for t in TABLES},
               "constants": {c.name: {"where": c.where, "count": c.count, "note": c.note,
                                      "offset": {b: cres[b][c.name][0] for b in BUILDS}} for c in CONSTS}}
        print(json.dumps(out, indent=1))
        return 0
    print("table".ljust(20) + "".join(b.rjust(10) for b in BUILDS))
    for t in TABLES:
        print(t.name.ljust(20) + "".join(
            (hex(res[b][t.name][0]) if res[b][t.name][0] is not None else "-").rjust(10) for b in BUILDS))
    for c in CONSTS:
        print((c.name + " (" + c.where + ")").ljust(20) + "".join(
            (hex(cres[b][c.name][0]) if cres[b][c.name][0] is not None else "-").rjust(10) for b in BUILDS))
    print("(data object offsets; VA = data object base + offset; base 0x160000 in 1.1, 0x170000 in 1.30/1.31, 0x178000 in 1.40b23;")
    print(" code object offsets: VA = 0x10000 + offset)")
    return 0


def diff_pair(t: Table, ra, rb):
    """Lines for the fields that differ between two builds."""
    lines = []
    for i, (x, y) in enumerate(zip(ra, rb)):
        for fname, _, _ in t.fields:
            if x[fname] != y[fname]:
                lines.append("  record %d (id %s) %s: %s -> %s" % (i, y.get("id", x.get("id", i)), fname, x[fname], y[fname]))
    return lines


def diff_const(c: Const, va, vb):
    """The same for one block of values."""
    if va is None and vb is None:
        return []
    if va is None or vb is None:
        return ["  (block not located)"]
    return ["  value %d: %s -> %s" % (k, x, y) for k, (x, y) in enumerate(zip(va, vb)) if x != y]


def cmd_diff(a):
    """diff: what changed between builds."""
    root = Path(a.root)
    pairs = [(a.a, a.b)] if a.a else CHAIN
    for b in {b for p in pairs for b in p}:
        if b not in BUILDS:
            print("unknown build %r; known: %s" % (b, ", ".join(BUILDS)), file=sys.stderr)
            return 2
    res = tables_for(root, sorted({b for p in pairs for b in p}))
    cres = consts_for(root, sorted({b for p in pairs for b in p}))
    js = []
    for x, y in pairs:
        if not a.json:
            print("== %s -> %s (EXE data object)" % (x, y))
        entry = {"from": x, "to": y, "tables": {}, "constants": {}}
        for t in TABLES:
            ra, rb = res[x][t.name][1], res[y][t.name][1]
            lines = diff_pair(t, ra, rb) if ra and rb else ["  (table not located)"]
            entry["tables"][t.name] = [ln.strip() for ln in lines]
            if not a.json:
                print(" %s: %s" % (t.name, "no difference" if not lines else "%d field(s) differ" % len(lines)))
                for ln in lines[: a.limit]:
                    print(ln)
        for c in CONSTS:
            lines = diff_const(c, cres[x][c.name][1], cres[y][c.name][1])
            entry["constants"][c.name] = [ln.strip() for ln in lines]
            if not a.json:
                print(" %s (%s block): %s" % (c.name, c.where, "no difference" if not lines else "%d value(s) differ" % len(lines)))
                for ln in lines[: a.limit]:
                    print(ln)
        entry["lbx"] = [ln.strip() for ln in lbx_diff(root, x, y)]
        if not a.json:
            print("== %s -> %s (LBX tables)" % (x, y))
            for line in lbx_diff(root, x, y):
                print(line)
        js.append(entry)
    if a.json:
        print(json.dumps(js, indent=1))
    return 0


def cmd_dump(a):
    """dump: the records of one build."""
    root = Path(a.root)
    if a.build not in BUILDS:
        print("unknown build %r; known: %s" % (a.build, ", ".join(BUILDS)), file=sys.stderr)
        return 2
    t = next((t for t in TABLES if t.name == a.name), None)
    c = next((c for c in CONSTS if c.name == a.name), None)
    if t is None and c is None:
        print("unknown table %r; known: %s" % (a.name, ", ".join([t.name for t in TABLES] + [c.name for c in CONSTS])),
              file=sys.stderr)
        return 2
    if t is not None:
        base, recs = tables_for(root, [a.build])[a.build][t.name]
        if base is None:
            print("table %s not found in build %s" % (t.name, a.build), file=sys.stderr)
            return 1
        if a.json:
            print(json.dumps({"table": t.name, "build": a.build, "offset": base, "stride": t.stride, "count": t.count,
                              "records": recs}, indent=1))
        else:
            print("%s in %s: data offset %#x, %d records x %d bytes" % (t.name, a.build, base, t.count, t.stride))
            for i, r in enumerate(recs):
                print(i, " ".join("%s=%s" % kv for kv in r.items()))
    else:
        off, vals = consts_for(root, [a.build])[a.build][c.name]
        if off is None:
            print("block %s not found in build %s" % (c.name, a.build), file=sys.stderr)
            return 1
        if a.json:
            print(json.dumps({"constant": c.name, "build": a.build, "object": c.where, "offset": off, "values": vals,
                              "note": c.note}, indent=1))
        else:
            print("%s in %s: %s object offset %#x: %s\n  %s" % (c.name, a.build, c.where, off, vals, c.note))
    return 0


# ---- LBX tables ---------------------------------------------------------------------------------------------
PICK_NAMES = ["Light gravity", "Heavy gravity", "Water-dweller", "Underground", "Big home", "Rich home",
              "Poor home", "Relic home", "Machine-body", "Rock-eater", "Diplomacy-malus", "Diplomacy-bonus", "Random-research", "Free-research",
              "Pollution-proof", "Trade-master", "Mind-reader", "Event-luck", "All-seeing", "Ship-cloak", "Dimension-shift",
              "War-leader"]
STATS = ["Population Growth", "Food Production", "Industrial Production", "Scientific Research", "Tax",
         "Ship Defense", "Ship Offense", "Ground Combat", "Espionage"]


def lbx_entries(root: Path, build: str, name: str):
    """Entries of one archive of a build."""
    folder = root / BUILDS[build][1]
    for f in folder.iterdir():
        if f.name.upper() == name:
            return lbx.parse_lbx(f.read_bytes(), name).entries
    raise FileNotFoundError(f"{name} in {folder}")


def pick_cost_label(i: int) -> str:
    """What a number of the race pick cost table stands for."""
    if i < 27:
        return "%s level %d" % (STATS[i // 3], i % 3 + 1)
    if i < 31:
        return "government option %d" % (i - 26)
    if 31 <= i < 31 + len(PICK_NAMES):
        return PICK_NAMES[i - 31]
    return "unused slot %d" % i


def lbx_diff(root: Path, x: str, y: str):
    """Differences of the race data between two builds."""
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
# VA -> DOSBox linear address measured with the 1.31 install (docs/re/rng.md): data +0x21e000, code +0x224000. Other
# builds have other object bases (1.40b23/1.50: data object at 0x178000), so `live` reads the bases from the build's
# LE object table and checks the placement with a probe; when the probe misses, it searches a window for it.
LINEAR_DELTA = 0x21e000
CODE_LINEAR_DELTA = 0x224000
PROBE_WINDOW = 0x200000  # bytes searched on each side of the expected place when the probe misses


def object_bases(root: Path, build: str) -> tuple:
    """(code object base, data object base) of a build, read from its LE object table."""
    objs = exediff.load(str(root / BUILDS[build][0]))["objs"]
    return objs[0]["base"], objs[1]["base"]


def rest_memory(port: int, linear: int, n: int) -> bytes:
    """Reads memory of the running game over the REST API."""
    url = "http://127.0.0.1:%d/api/v1/memory/%#x/%d" % (port, linear, n)
    live = urllib.request.urlopen(url, timeout=60).read()
    if len(live) != n:  # REST may answer a hex dump instead of raw bytes
        live = bytes.fromhex("".join(w for ln in live.decode().splitlines() for w in ln.split()[1:17]
                                     if len(w) == 2 and all(c in "0123456789abcdef" for c in w)))
    if len(live) != n:
        raise SystemExit("REST memory read at %#x: got %d of %d bytes (port %d)" % (linear, len(live), n, port))
    return live


def probe(obj: bytes, length: int = 64) -> int:
    """Offset of the first `length` bytes of `obj` without a zero byte (zeros may be fixup sites or run-time state)."""
    run = 0
    for i, b in enumerate(obj):
        run = run + 1 if b else 0
        if run == length:
            return i - length + 1
    raise ValueError("object has no %d-byte run without zeros" % length)


def find_linear(port: int, obj: bytes, expect: int, read=rest_memory) -> int:
    """Linear address of the object start in DOSBox memory: `expect` when the probe bytes are there, else the place
    where the probe is found in a window around it (raises when it is missing or found twice)."""
    p = probe(obj)
    pat = obj[p:p + 64]
    if read(port, expect + p, 64) == pat:
        return expect
    lo = max(0, expect - PROBE_WINDOW)
    win = read(port, lo, 2 * PROBE_WINDOW)
    hits, i = [], win.find(pat)
    while i >= 0:
        hits.append(i)
        i = win.find(pat, i + 1)
    if len(hits) != 1:
        raise SystemExit("object probe found %d times around linear %#x (expected exactly once): wrong build or "
                         "the game is not running" % (len(hits), expect))
    log.info("object found at linear %#x instead of %#x", lo + hits[0] - p, expect)
    return lo + hits[0] - p


def live_table_report(t: Table, fa: bytes, live: bytes, fb: bytes | None = None) -> tuple:
    """(lines, number of differing non-zero file bytes) for one table: live bytes vs file A (only bytes that are
    non-zero in the file: zeros are pointer slots or run-time state); with file B, every byte where the two files
    differ is classified as live = A, live = B or neither (zeros included, since a value may change to 0)."""
    n = len(live)
    diffs = [i for i in range(n) if fa[i] and live[i] != fa[i]]
    lines = ["%s: %d of %d non-zero file bytes differ in memory" % (t.name, len(diffs), sum(1 for i in range(n) if fa[i]))]
    lines += ["   +%#x (record %d +%d) file %02x live %02x" % (i, i // t.stride, i % t.stride, fa[i], live[i])
              for i in diffs[:6]]
    if fb is not None:
        ab = [i for i in range(n) if fa[i] != fb[i]]
        if ab:
            cnt = {"A": 0, "B": 0, "other": 0}
            for i in ab:
                cnt["A" if live[i] == fa[i] else "B" if live[i] == fb[i] else "other"] += 1
            lines.append("   %d bytes differ between the two files: live = first build %d, = second build %d, "
                         "neither %d" % (len(ab), cnt["A"], cnt["B"], cnt["other"]))
    return lines, len(diffs)


def cmd_live(a):
    """live: compares a table with the running game's memory."""
    root = Path(a.root)
    build = a.build
    for b in [build] + ([a.also] if a.also else []):
        if b not in BUILDS:
            print("unknown build %r; known: %s" % (b, ", ".join(BUILDS)), file=sys.stderr)
            return 2
    code_va, data_va = object_bases(root, build)
    ref, code = load_data(root, build), load_code(root, build)
    other = load_data(root, a.also) if a.also else None
    res = tables_for(root, [build] + ([a.also] if a.also else []))
    data_lin = find_linear(a.port, ref, data_va + LINEAR_DELTA)
    code_lin = find_linear(a.port, code, code_va + CODE_LINEAR_DELTA)
    print("%s: data object VA %#x at linear %#x, code object VA %#x at linear %#x"
          % (build, data_va, data_lin, code_va, code_lin))
    bad = 0
    for t in TABLES:
        base, recs = res[build][t.name]
        if base is None:
            continue
        nbytes = t.count * t.stride
        live = rest_memory(a.port, data_lin + base, nbytes)
        fb = None
        if other is not None and res[a.also][t.name][0] is not None:
            ob = res[a.also][t.name][0]
            fb = other[ob:ob + nbytes]
        lines, nd = live_table_report(t, ref[base:base + nbytes], live, fb)
        print("\n".join(lines))
        bad += bool(nd)
    cres = consts_for(root, [build])[build]
    for c in CONSTS:
        off, vals = cres[c.name]
        if off is None:
            continue
        n = c.count * struct.calcsize(c.code)
        live = rest_memory(a.port, (code_lin if c.where == "code" else data_lin) + off, n)
        same = read_const(c, live, 0) == vals
        print("%s (%s block): %s" % (c.name, c.where, "identical in memory" if same else "DIFFERS %s vs %s" % (read_const(c, live, 0), vals)))
        bad += not same
    return 1 if bad else 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--root", default=os.environ.get("MOO2_REPO_ROOT", str(Path(__file__).resolve().parents[2])),
                    help="folder that holds local/ and original/ (default: MOO2_REPO_ROOT or this checkout)")
    ap.add_argument("-v", "--verbose", action="store_true")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("locate")
    p.add_argument("--json", action="store_true")
    p.set_defaults(fn=cmd_locate)
    p = sub.add_parser("diff")
    p.add_argument("a", nargs="?")
    p.add_argument("b", nargs="?")
    p.add_argument("--limit", type=int, default=200)
    p.add_argument("--json", action="store_true")
    p.set_defaults(fn=cmd_diff)
    p = sub.add_parser("dump", help="records of one table or values of one constant block")
    p.add_argument("name")
    p.add_argument("--build", default="1.31en")
    p.add_argument("--json", action="store_true")
    p.set_defaults(fn=cmd_dump)
    p = sub.add_parser("live", help="compare the tables in a running DOSBox (REST port) with the file of --build")
    p.add_argument("port", type=int)
    p.add_argument("--build", default="1.31en")
    p.add_argument("--also", metavar="BUILD", help="second build: say for every byte where the two files differ "
                   "which one the running game holds (e.g. --build 1.50 --also 1.40b23)")
    p.set_defaults(fn=cmd_live)
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    return a.fn(a) or 0


if __name__ == "__main__":
    sys.exit(main())
