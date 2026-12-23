# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Rule tables of the research system (issue #121): writer and reader of data/rules/classic-1.31/research.rules.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\research_rules.py write [--exe PATH] [--out FILE]
    py -3 -I original\tools\research_rules.py check [FILE]

`write` reads the numeric tables of the 1.31 EXE (through the emulator image, like oracle/check_research.py) and writes
them as our own rule file: numbers only, own names, no texts. `check` reads the file and prints the model's view of it.
`load()` is what the parity-case generators use, so the Python model and the C++ port run on the same numbers.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import research as R  # noqa: E402

DEFAULT_FILE = Path(__file__).resolve().parents[2] / "data" / "rules" / "classic-1.31" / "research.rules"
ADDR_FIELDS, ADDR_APPS, ADDR_KIND, ADDR_TIER = 0x175904, 0x176079, 0x175196, 0x17B60C
CHAIN_START = R.CHAIN_START[1:]   # column 1..8
COLUMN_ORDER = R.COLUMN_ORDER

HEADER = """\
# Research rule values, Classic = official 1.31 (docs/re/research.md; format: docs/tools/rule-tables.md).
# Numbers only. Own names. Written by original/tools/research_rules.py from the 1.31 build; the tech tree itself
# (which technology sits in which field) is structure of the data, not of the code, so it is a table here.
# A field is one research slot (ids 0..82), an app one concrete technology (ids 0..211); texts never appear.
# Version differences: the field and app tables are equal in 1.30 and 1.31 (ruletables.py diff 1.30 1.31fr); 1.1 differs
# from 1.30 in a few entries (diff 1.1 1.30: one field entry and the flag of five apps), a later overlay set.
openmoo2-rules 1
ruleset classic-1.31
"""


def _rows(values, width):
    return "\n".join("  " + " ".join(str(v) for v in values[i:i + width]) for i in range(0, len(values), width))


def render(fields, apps, kinds, tiers) -> str:
    """Text of research.rules."""
    out = [HEADER]
    out.append("# row = field id 0..82; columns = research cost in RP, next field of the chain, tier (the AI reads it)\n"
               "# fields 0x4B..0x52 (75..82) are the repeatable fields that end every chain\n"
               f"table research.field 83 3\n{_rows([x for r in fields for x in r], 3)}\n")
    out.append("# row = app id 0..211; columns = its field (-1 = never researchable, 0 = start tech), flag (1 = also\n"
               "# available when Tactical Combat is off), kind of the technology 0..41 (the AI weighs by it)\n"
               f"table research.app 212 3\n{_rows([x for r in apps for x in r], 3)}\n")
    out.append("# row = technology kind 0..41; columns = base weight of the AI, stacking flag (1 = no \"better than what\n"
               "# I have\" scaling)\n"
               f"table research.kind 42 2\n{_rows([x for r in kinds for x in r], 2)}\n")
    out.append("# columns = tier 0..22: weight of the tier in the AI value\n"
               f"table research.tier_factor 1 23\n{_rows(list(tiers), 23)}\n")
    out.append("# columns = research branch 1..8 (column of the choice dialog): first field of its chain\n"
               f"table research.column_chain_start 1 8\n  {' '.join(map(str, CHAIN_START))}\n")
    out.append("# columns = position on the screen 1..8: the branch shown there\n"
               f"table research.column_order 1 8\n  {' '.join(map(str, COLUMN_ORDER))}\n")
    out.append("# extra cost of a repeatable field per completion so far\n"
               f"value research.hyper_step {R.HYPER_STEP}\n")
    return "\n".join(out)


def write(exe: str, out: Path) -> None:
    """Reads the research tables from the EXE and writes the rules file."""
    from oracle.emu import Oracle   # needs the unicorn package (local/tools/oracle-venv)
    o = Oracle.from_exe(exe)
    cost, flags = o.read(ADDR_FIELDS, 83 * 23), o.read(ADDR_APPS, 212 * 13)
    fields = [(struct.unpack_from("<I", cost, i * 23 + 18)[0], struct.unpack_from("<H", cost, i * 23 + 8)[0],
               cost[i * 23 + 22]) for i in range(83)]
    apps = [(R.s16(struct.unpack_from("<H", flags, i * 13 + 6)[0]), flags[i * 13 + 11], flags[i * 13 + 9])
            for i in range(212)]
    kw = o.read(ADDR_KIND, 42 * 2)
    kinds = list(zip(kw[0::2], kw[1::2]))
    tiers = struct.unpack("<23I", o.read(ADDR_TIER, 23 * 4))
    out.write_text(render(fields, apps, kinds, tiers), encoding="utf-8", newline="\n")


def parse(text: str) -> dict:
    """Tiny reader of the rule format: name -> list of rows (a `value` is [[v]])."""
    tables, cur = {}, None
    for line in text.splitlines():
        line = line.split("#", 1)[0].strip()
        if not line or line.startswith(("openmoo2-rules", "ruleset", "extends")):
            continue
        w = line.split()
        if w[0] == "table":
            cur = (w[1], int(w[2]), int(w[3]))
            tables[w[1]] = []
        elif w[0] == "value":
            tables[w[1]] = [[int(w[2])]]
            cur = None
        elif cur is not None:
            tables[cur[0]].append([int(x) for x in w])
            if len(tables[cur[0]][-1]) != cur[2]:
                raise ValueError(f"{cur[0]}: row has {len(tables[cur[0]][-1])} values, expected {cur[2]}")
    return tables


def load(path: Path = DEFAULT_FILE):
    """(Tables, AiTables) for the model from a research.rules file."""
    t = parse(Path(path).read_text(encoding="utf-8"))
    fields, apps, kinds = t["research.field"], t["research.app"], t["research.kind"]
    cost_rows = [dict(cost=c, f8=n, level=lv) for c, n, lv in fields]
    flag_rows = [dict(f6=f & 0xFFFF, flag=fl, w9=k) for f, fl, k in apps]
    tables = R.Tables.from_rows(cost_rows, flag_rows)
    ai = R.AiTables(tuple(k[0] for k in kinds), tuple(k[1] for k in kinds), tuple(t["research.tier_factor"][0]))
    return tables, ai


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("write")
    w.add_argument("--exe", default=str(Path("original/install/1.31-en/ORION2.EXE")))
    w.add_argument("--out", type=Path, default=DEFAULT_FILE)
    c = sub.add_parser("check")
    c.add_argument("file", nargs="?", type=Path, default=DEFAULT_FILE)
    a = ap.parse_args(argv)
    if a.cmd == "write":
        write(a.exe, a.out)
        print(f"-> {a.out}")
        return 0
    t, ai = load(a.file)
    print(f"{len(t.cost)} fields, {len(t.app_field)} apps, {len(ai.kind_weight)} kinds, {len(ai.tier_factor)} tiers")
    return 0


if __name__ == "__main__":
    sys.exit(main())
