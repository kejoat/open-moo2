# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Parity of the C++ save reader with the Python reference original/tools/turncmp/savecmp.py (issue #50).

  py -3 -I parity_check.py TOOL_EXE SAVECMP_PY SAVE_DIR

For every *.GAM below SAVE_DIR: (1) savecmp's diff against an all-zero file lists every named field that is non-zero
in the save, with its value as savecmp decodes it; (2) the same for every pair of saves (before/after values). Each
value must equal the field in `openmoo2-tool --json save dump FILE --all`. Exit 0 = all equal (and at least one field
compared), 1 = mismatch, 2 = usage/tool error. Needs the player's own saves; nothing is written."""
import importlib.util
import json
import subprocess
import sys
from pathlib import Path


def load_savecmp(path):
    """Imports the Python reference from its path."""
    spec = importlib.util.spec_from_file_location("savecmp", path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules["savecmp"] = mod  # dataclasses looks the module up by name
    spec.loader.exec_module(mod)
    return mod


def cpp_dump(tool, path):
    """The C++ tool's JSON dump of a save."""
    r = subprocess.run([tool, "--json", "save", "dump", str(path), "--all"], capture_output=True, text=True, encoding="utf-8")
    if r.returncode != 0:
        print(f"tool failed on {path}: {r.stdout} {r.stderr}", file=sys.stderr)
        sys.exit(2)
    return json.loads(r.stdout)["data"]


def lookup(dump, region, index, field):
    """The value of one field in that dump."""
    if region in ("planet_count", "star_count", "player_count", "ship_count", "report_count"):
        return dump[region]
    if region == "header":
        return dump["header"][field]
    return dump[region][index][field]


def check(dump, diff, side, label, stats):
    """Compares one side of the reference's differences with the dump."""
    for reg in diff["regions"]:
        for el in reg["elements"]:
            for f in el["fields"]:
                expected = f[side]
                got = lookup(dump, reg["name"], el["index"], f["field"])
                stats["compared"] += 1
                if got != expected:
                    stats["bad"] += 1
                    if stats["bad"] <= 20:
                        print(f"MISMATCH {label} {reg['name']}[{el['index']}].{f['field']}: "
                              f"python {expected!r} C++ {got!r}", file=sys.stderr)


def main(argv):
    """Returns 0 on parity, 1 on differences, 2 on a usage or tool error."""
    if len(argv) != 4:
        print(__doc__, file=sys.stderr)
        return 2
    tool, savecmp_path, save_dir = argv[1:]
    sc = load_savecmp(savecmp_path)
    files = sorted(p for p in Path(save_dir).rglob("*") if p.suffix.lower() == ".gam")
    if not files:
        print(f"no .GAM files below {save_dir}", file=sys.stderr)
        return 2
    stats = {"compared": 0, "bad": 0}
    dumps = {}
    for p in files:
        dumps[p] = cpp_dump(tool, p)
        data = p.read_bytes()
        diff = sc.diff_saves(data, bytes(len(data)))
        check(dumps[p], diff, "before", p.name + " vs zeros", stats)
    pairs = 0
    for a, b in zip(files, files[1:]):
        da, db = a.read_bytes(), b.read_bytes()
        if len(da) != len(db):
            continue
        diff = sc.diff_saves(da, db)
        check(dumps[a], diff, "before", f"{a.name}->{b.name}", stats)
        check(dumps[b], diff, "after", f"{a.name}->{b.name}", stats)
        pairs += 1
    print(f"parity: {len(files)} saves, {pairs} pairs, {stats['compared']} field values compared, "
          f"{stats['bad']} mismatches")
    return 0 if stats["bad"] == 0 and stats["compared"] > 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
