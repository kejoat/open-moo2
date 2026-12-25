# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Rule tables of diplomacy and espionage (issue #128): writer and reader of data/rules/classic-1.31/diplomacy.rules and
espionage.rules.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\diplomacy_rules.py write [--exe PATH]
    py -3 -I original\tools\diplomacy_rules.py check

`write` reads the numeric tables of the 1.31 EXE through the emulator image (like oracle/check_diplomacy_talk.py) and
writes our own rule files: numbers only, own names, no texts. `load()` is what the parity-case generators use, so the
Python models and the C++ port run on the same numbers.
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import diplomacy as D  # noqa: E402

RULES_DIR = Path(__file__).resolve().parents[2] / "data" / "rules" / "classic-1.31"
DIP_FILE = RULES_DIR / "diplomacy.rules"
ESP_FILE = RULES_DIR / "espionage.rules"
# columns of diplomacy.personality, rows = personality value 0..7 (6 = the provoked value, 7 unused)
PERS_COLUMNS = ("relation bias", "threat bias", "tracked threats", "offer chance percent",
                "ask despite bond percent", "ask bias", "bond turns unit", "react to treaty end percent")
ADDR = dict(relation=0x178CCC, threat=0x178CDC, cap=0x178CF0, offer=0x178D54, brk=0x179070, ask=0x179080,
            bond=0x17905C, end=0x178DB8, attitude=0x178ED4)
WISH_START = (-3, -2, 0, 0, 2, 5)          # code immediates of the new-game set-up (personality 0..5)
# espionage code immediates: (tech id, value) added to both skill values; defence added by the government 0..7
TECH_BONUS = ((43, 10), (114, 10), (147, 10), (173, 10), (182, 5))
GOV_DEFENCE = (0, 0, 10, 15, -10, -10, 15, 15)

HEADER_DIP = """\
# Diplomacy rule values, Classic = official 1.31 (docs/re/diplomacy.md; format: docs/tools/rule-tables.md).
# Numbers only. Own names. Written by original/tools/diplomacy_rules.py from the 1.31 build; the builds 1.30 and 1.31
# have equal tables (ruletables.py diff). A personality value 0..5 is the AI's personality byte, 6 stands in for 4 while
# the pair is "provoked", 7 is unused (0).
openmoo2-rules 1
ruleset classic-1.31
"""
HEADER_ESP = """\
# Espionage rule values, Classic = official 1.31 (docs/re/espionage.md; format: docs/tools/rule-tables.md).
# Numbers only. Own names. These are small constants of the original's code, gathered here as tables.
openmoo2-rules 1
ruleset classic-1.31
"""


def _rows(values, width):
    return "\n".join("  " + " ".join(str(v) for v in values[i:i + width]) for i in range(0, len(values), width))


def render_dip(pers, attitude) -> str:
    """Text of diplomacy.rules."""
    flat = [x for r in pers for x in r]
    return "\n".join([
        HEADER_DIP,
        "# row = personality value 0..7; columns = " + ", ".join(PERS_COLUMNS),
        f"table diplomacy.personality 8 {len(PERS_COLUMNS)}\n{_rows(flat, len(PERS_COLUMNS))}\n",
        "# row = race of the holder 0..13, column = race of the other empire 0..13: start attitude (stored as a byte)\n"
        f"table diplomacy.race_attitude 14 14\n{_rows(list(attitude), 14)}\n",
        "# columns = personality 0..5: start value of the wish pressure factor between an AI and a human\n"
        f"table diplomacy.wish_start 1 6\n  {' '.join(map(str, WISH_START))}\n"])


def render_esp() -> str:
    """Text of espionage.rules."""
    return "\n".join([
        HEADER_ESP,
        "# rows = technology id and value; each known technology adds the value to both skill values of an empire\n"
        f"table espionage.tech_bonus {len(TECH_BONUS)} 2\n{_rows([x for r in TECH_BONUS for x in r], 2)}\n",
        "# columns = government 0..7: added to the defence value\n"
        f"table espionage.gov_defence 1 8\n  {' '.join(map(str, GOV_DEFENCE))}\n"])


def write(exe: str) -> None:
    """Reads the tables from the EXE and writes both rule files."""
    from oracle.emu import Oracle   # needs the unicorn package (local/tools/oracle-venv)
    o = Oracle.from_exe(exe)

    def rd(addr, n=8):
        return struct.unpack(f"<{n}h", o.read(addr, 2 * n))
    cols = [rd(ADDR["relation"]), rd(ADDR["threat"]), rd(ADDR["cap"]), rd(ADDR["offer"]), rd(ADDR["brk"]),
            rd(ADDR["ask"]), rd(ADDR["bond"]), rd(ADDR["end"])]
    pers = [[c[i] for c in cols] for i in range(8)]
    att = struct.unpack("<196h", o.read(ADDR["attitude"], 392))
    DIP_FILE.write_text(render_dip(pers, att), encoding="utf-8", newline="\n")
    ESP_FILE.write_text(render_esp(), encoding="utf-8", newline="\n")


def parse(text: str) -> dict:
    """The tables of a rules file by name."""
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


def load(path: Path = DIP_FILE) -> D.Tables:
    """The diplomacy `Tables` of the model from a diplomacy.rules file (tier_rank is filled by the caller)."""
    t = parse(Path(path).read_text(encoding="utf-8"))
    p = t["diplomacy.personality"]
    col = lambda i: tuple(r[i] for r in p)   # noqa: E731
    return D.Tables(race_attitude=tuple(x for r in t["diplomacy.race_attitude"] for x in r), temper_relation=col(0),
                    bond_turns=col(6), reward_pct=(0,) * 10, threat_bias=col(1), offer_chance=col(3), threat_cap=col(2),
                    break_peace_pct=col(4), ask_bias=col(5), treaty_end_pct=col(7))


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("write")
    w.add_argument("--exe", default=str(Path("original/install/1.31-en/ORION2.EXE")))
    sub.add_parser("check")
    a = ap.parse_args(argv)
    if a.cmd == "write":
        write(a.exe)
        print(f"-> {DIP_FILE}, {ESP_FILE}")
        return 0
    t = load()
    print(t.temper_relation, t.bond_turns, t.offer_chance, len(t.race_attitude))
    return 0


if __name__ == "__main__":
    sys.exit(main())
