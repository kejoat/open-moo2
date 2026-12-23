# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated fleet data pass test (issue #192) from the player's own saves.

    py -3 -I original/tools/ai_fleet_data_cases.py --save-dir DIR --out local/tmp/ai-fleet-data-cases.txt
        [--variants N --variant-dir DIR2]

With `--variants` every save also gets N random variations (those of oracle/check_ai_fleet_data.py plus Tactical Combat
on / off), written as NAME.vK.GAM into DIR2 (point MOO2_SAVE_DIR of the test there; the originals are copied too;
the variations need the oracle venv, local\tools\oracle-venv\Scripts\python.exe).

For every 1.31 save (208,000 bytes) in DIR the model of the whole AI data pass (`ai_fleet_data.data_pass`, without the
surrender hand-over, which the C++ data pass does not model yet) runs on the loaded state with the generator state of
the save. Lines of the case file:

    save NAME
    stars N
    planets N
    count N                           (warship list length)
    t NAME FILL OFFSET:HEX ...        (one data pass table: bytes other than FILL as runs)
    rng N
    d TABLE REC OFFSET VALUE          (changed bytes; 0 colonies, 2 stars, 4 players, 6 ships)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/ai_fleet_data_test.cpp reads it with OPENMOO2_AI_FLEET_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import copy
import random
import shutil
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleet_data as FD  # noqa: E402
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import combat_rules  # noqa: E402
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
from ai_save_cases import SEED_OFFSET, diff_lines  # noqa: E402

TACTICAL_OFF = 0x106            # save byte: Tactical Combat off
COUNT_PLANETS = 0x162E7
# the tables the C++ port fills (AiFleetData); the strength table itself is Ai::strengths()
TABLES = ("strength_neb", "bomb", "colony_worth", "star_value", "star_threat", "turns", "stop_cache", "ship_turns",
          "ship_turns2", "reach", "at_star", "visible", "ship_list", "fleet", "tech", "refit_list", "refit_gain")


def runs(t: bytes, fill: int) -> list[str]:
    """Run-length text of a table: only the parts that differ from the fill byte."""
    out, i, n = [], 0, len(t)
    while i < n:
        if t[i] == fill:
            i += 1
            continue
        j = i
        while j < n and t[j] != fill:
            j += 1
        out.append(f"{i}:{t[i:j].hex()}")
        i = j
    return out


def case(path: Path, rules, crew, ground) -> list[str] | None:
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    base = E.Game.from_save(data)
    g = copy.deepcopy(base)
    g.rng.seed(int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little"))
    n_planets = struct.unpack_from("<H", data, COUNT_PLANETS)[0]
    pw = PW.PowerWorld(g, rules, crew, data[TACTICAL_OFF])
    f = AF.Fleets(g, AF.FleetData(), pw, difficulty=g.difficulty, num_planets=n_planets)
    FD.data_pass(f, may_surrender=lambda s, p, other: False, ground_rules=ground)
    lines = [f"save {path.name}", f"stars {g.num_stars}", f"planets {n_planets}", f"count {f.fd.ship_list_count}"]
    for name in TABLES:
        fill = 0xFF if name in ("turns", "stop_cache", "ship_turns", "ship_turns2", "fleet") else 0
        lines.append(" ".join([f"t {name} {fill}"] + runs(bytes(f.fd.t[name]), fill)))
    lines.append(f"rng {g.rng.state}")
    return lines + diff_lines(base, g) + ["end"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--variants", type=int, default=0)
    ap.add_argument("--variant-dir", type=Path)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    if a.variants and a.variant_dir is None:
        ap.error("--variants needs --variant-dir")
    rules = S.read_rules()
    crew = [list(r) for r in combat_rules.parse_tables()["combat.crew"]]
    ground = combat_rules.read_rules()[1]
    n = skipped = 0
    paths = [p for p in sorted(a.save_dir.glob("*")) if p.is_file()]
    if a.variants:
        from oracle.check_ai_fleet_data import mutate_data
        rng = random.Random(a.seed)
        a.variant_dir.mkdir(parents=True, exist_ok=True)
        extra = []
        for path in paths:
            data = path.read_bytes()
            if len(data) != E.SAVE_SIZE:
                continue
            shutil.copyfile(path, a.variant_dir / path.name)
            extra.append(a.variant_dir / path.name)
            for k in range(a.variants):
                b = bytearray(mutate_data(data, rng))
                b[TACTICAL_OFF] = rng.choice((0, 1))
                out = a.variant_dir / f"{path.stem}.v{k}{path.suffix}"
                out.write_bytes(bytes(b))
                extra.append(out)
        paths = extra
    with a.out.open("w", encoding="utf-8", newline="\n") as f:
        for path in paths:
            try:
                lines = case(path, rules, crew, ground)
            except (IndexError, ValueError, ZeroDivisionError, KeyError, OverflowError, RuntimeError) as exc:
                print(f"skipped {path.name}: {type(exc).__name__}: {exc}", file=sys.stderr)
                skipped += 1
                continue
            if lines:
                f.write("\n".join(lines) + "\n")
                n += 1
    print(f"{n} saves -> {a.out} ({skipped} skipped)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
