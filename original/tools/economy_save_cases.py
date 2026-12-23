# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated economy parity test (issue #96) from the player's own saves.

    py -3 -I original/tools/economy_save_cases.py --save-dir DIR --out local/tmp/economy-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the model (economy.py) runs the whole colony pass and then one turn
(generator state of the save, turn application with production, pass again). The case file lists, per stage, the bytes
of the colony and player tables that differ from the loaded save, the generator state and the effects:

    save NAME
    stage pass|turn
    rng N                             (turn only: the generator state after the turn)
    effect KIND COLONY VALUE
    d TABLE REC OFFSET VALUE          (table 0 = colonies, 4 = players)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/economy_save_parity_test.cpp reads it with OPENMOO2_ECONOMY_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import copy
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
from economy_unit_cases import effect  # noqa: E402

SEED_OFFSET = 0x257


def diff_lines(base: "E.Game", g: "E.Game") -> list[str]:
    """The bytes of colonies and players that changed, as case lines."""
    out = []
    for table, a, b in ((0, base.colonies, g.colonies), (4, base.players, g.players)):
        for i in range(a.count):
            ra, rb = a.record(i), b.record(i)
            if ra != rb:
                out += [f"d {table} {i} {o} {rb[o]}" for o in range(a.size) if ra[o] != rb[o]]
    return out


def case(path: Path) -> list[str] | None:
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    base = E.Game.from_save(data)
    g = copy.deepcopy(base)
    E.all_colony_calculations(g)
    lines = [f"save {path.name}", "stage pass"] + diff_lines(base, g)
    g = copy.deepcopy(base)
    E.all_colony_calculations(g)
    g.rng.seed(int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little"))
    for c in range(g.num_colonies):
        if g.colonies.i8(c, 0) != -1 and g.colonies.u8(c, 6) == 0:
            E.apply_colony_changes(g, c, True, False)
    E.all_colony_calculations(g)
    lines += ["stage turn", f"rng {g.rng.state}"]
    lines += [f"effect {k} {c} {v}" for k, c, v in (effect(e) for e in g.effects)] + diff_lines(base, g)
    return lines + ["end"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    n = 0
    with a.out.open("w", encoding="utf-8", newline="\n") as f:
        for path in sorted(a.save_dir.glob("*")):
            if not path.is_file():
                continue
            lines = case(path)
            if lines:
                f.write("\n".join(lines) + "\n")
                n += 1
    print(f"{n} saves -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
