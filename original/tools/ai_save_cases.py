# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated AI planner parity test (issue #140) from the player's own saves.

    py -3 -I original/tools/ai_save_cases.py --save-dir DIR --out local/tmp/ai-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the models run on the loaded state: the data pass, the empire needs
(ship strengths are invented per save, a fixed seed) and the whole AI planner of one turn (colony pass, data pass,
every AI empire highest first: collect, queue clearing, freighter top-up, buying, jobs and the colony building choice,
generator state of the save). Lines of the case file:

    save NAME
    stars N
    strengths HEX                     (u16 per ship and empire)
    data HEX                          (the data pass tables, layout of tests/sim/ai_test.cpp)
    needs HEX                         (the needs table)
    rng-needs N
    plan                              (changed bytes after the pass and the planner)
    rng N
    d TABLE REC OFFSET VALUE          (0 colonies, 2 stars, 4 players, 6 ships)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. A save whose model run
raises (damaged tables) or hits the model's loop guard is listed on stderr and skipped. The test
tests/sim/ai_save_parity_test.cpp reads it with OPENMOO2_AI_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import copy
import random
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_colonies as AC  # noqa: E402
import ai_data as AD  # noqa: E402
import ai_needs as AN  # noqa: E402
import economy as E  # noqa: E402

SEED_OFFSET = 0x257
TRIGGER = (0xFFDA, 0xFFFD, 0xFFFE, 0xFFFF)
_CALLS = [0]
_ORIG_RECALC = AC.Ai.recalc


def _guarded_recalc(self, c: int) -> None:
    """Stops a model loop that does not end."""
    _CALLS[0] += 1
    if _CALLS[0] > 200_000:
        raise RuntimeError("model loop guard")
    _ORIG_RECALC(self, c)


AC.Ai.recalc = _guarded_recalc


def diff_lines(base: "E.Game", g: "E.Game") -> list[str]:
    """The bytes that changed, as case lines."""
    out = []
    for table, a, b in ((0, base.colonies, g.colonies), (2, base.stars, g.stars), (4, base.players, g.players),
                        (6, base.ships, g.ships)):
        for i in range(a.count):
            ra, rb = a.record(i), b.record(i)
            if ra != rb:
                out += [f"d {table} {i} {o} {rb[o]}" for o in range(a.size) if ra[o] != rb[o]]
    return out


def tables_hex(g: "E.Game", d: "AD.AiDataTables") -> str:
    """The AI data tables of this state as hex."""
    ns, ncol, npl = g.num_stars, g.num_colonies, g.num_players
    return b"".join(bytes(x) for x in (d.colony_info[:ncol * 7], d.star_info[:ns * AD.STAR_INFO_STRIDE],
                                       d.player_info[:npl * AD.INFO_STRIDE], d.enroute_ships[:ns * 80],
                                       d.enroute_human[:ns * 10], d.star_range[:ns], d.star_range_ext[:ns])).hex()


def case(path: Path) -> list[str] | None:
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    base = E.Game.from_save(data)
    seed = int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little")
    lines = [f"save {path.name}", f"stars {base.num_stars}"]
    # data pass and needs on the loaded state (no colony pass: the oracle runs them on the tables as loaded)
    g = copy.deepcopy(base)
    d = AD.compute(g)
    rnd = random.Random(zlib.crc32(path.name.encode()))
    strengths = b"".join(rnd.choice([0, 3, 90, 600, 4000, rnd.randrange(65536)]).to_bytes(2, "little")
                         for _ in range(g.num_ships * 8))
    g.rng.seed(seed)
    nm = AN.compute_empire_needs(g, AN.AiInfo(d.player_info), strengths)
    lines += [f"strengths {strengths.hex()}", f"data {tables_hex(g, d)}", f"needs {bytes(nm.m).hex()}",
              f"rng-needs {g.rng.state}"]
    # the planner of one turn
    g = copy.deepcopy(base)
    E.all_colony_calculations(g)
    g.rng.seed(seed)
    d = AD.compute(g)
    for p in range(g.num_players - 1, -1, -1):
        if not g.is_ai(p):
            continue
        ai = AC.Ai(g, p)
        ai.priority = {c: d.colony_info[c * 7 + 5] for c in range(g.num_colonies)}
        ai.collect()
        ai.before_jobs()

        def colony_step(a, entry, _g=g, _d=d):
            c = entry.c
            if _g.colonies.u8(c, 6) == 0 and _g.colonies.u8(c, 0x0A) != 0 and _g.colonies.u16(c, 0x115) in TRIGGER:
                B.choose_colony_building(_g, _d, c, lambda cc, b: B.can_build(_g, cc, b))

        ai.jobs(building_hooks=(lambda a: None, colony_step))
    lines += ["plan", f"rng {g.rng.state}"] + diff_lines(base, g)
    return lines + ["end"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    n = skipped = 0
    with a.out.open("w", encoding="utf-8", newline="\n") as f:
        for path in sorted(a.save_dir.glob("*")):
            if not path.is_file():
                continue
            _CALLS[0] = 0
            try:
                lines = case(path)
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
