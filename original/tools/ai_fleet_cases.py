# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated C++ test of the fleet planner's colony ship and attack parts (#192).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\ai_fleet_cases.py SAVE.GAM ... --out FILE [-n 60]

Per case a random variation of a save as in `oracle/check_ai_fleet_colony.py` / `check_ai_fleet_attack.py`, the
original's AI data pass run in the routine oracle (the fleet planner's input tables; the data pass is not modelled
yet), then the verified models (`ai_fleet_colony.py`, `ai_fleet_attack.py`) on that state. Stages: `dispatch` (the
colonisable list, the claimed planets and the colony ship dispatch), `attack` (attack missions of one kind) and
`target` (one fleet with a target structure). Lines (tables as nonzero spans `OFFSET:HEX`):

    case STAGE EMPIRE DIFFICULTY TACTICAL_OFF SEED KIND X STAR
    counts SHIPS COLONIES PLAYERS STARS PLANETS SHIP_LIST_COUNT
    t NAME SPANS...                 (game tables before: colony planet star leader player ship)
    d NAME SPANS...                 (data pass tables: strength strength_neb bomb reach ship_list fleet info star_info
                                     range range_ext base_worth worth monsters target)
    x NAME SPANS...                 (after: the six game tables, fleet, marks, target)
    out RNG LIST_COUNT
    end

The file holds values derived from the player's saves and EXE: keep it under local/, never commit it. The test
tests/sim/ai_fleet_parity_test.cpp reads it with OPENMOO2_FLEET_CASES=<file>.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ai_fleet_attack as FA  # noqa: E402
import ai_fleet_colony as FC  # noqa: E402
import ai_fleets as AF  # noqa: E402
import economy as E  # noqa: E402
from oracle import check_ai_fleet_attack as CA  # noqa: E402
from oracle import check_ai_fleet_colony as CC  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402

TABLES = ("colony", "planet", "star", "leader", "player", "ship")
DATA = ("strength", "strength_neb", "bomb", "reach", "ship_list", "fleet", "info", "star_info", "range", "range_ext")


def spans(b: bytes) -> str:
    """Nonzero runs as OFFSET:HEX (runs of up to 8 zero bytes stay inside a run)."""
    out, i, n = [], 0, len(b)
    while i < n:
        if b[i] == 0:
            i += 1
            continue
        j, zeros = i, 0
        while j < n and zeros <= 8:
            zeros = zeros + 1 if b[j] == 0 else 0
            j += 1
        j -= zeros
        out.append(f"{i}:{b[i:j].hex()}")
        i = j
    return " ".join(out) if out else "-"


def tables(g: "E.Game") -> dict:
    """The raw tables of the game by name."""
    return {"colony": g.colonies.data, "planet": g.planets.data, "star": g.stars.data, "leader": g.leaders.data,
            "player": g.players.data, "ship": g.ships.data}


def write_case(out, stage: str, f: "AF.Fleets", p: int, tac: int, seed: int, kind: int, x: int, star: int,
               target: bytes | None, run) -> None:
    """Writes one case: the state before and what the model did with it."""
    g = f.g
    out.write(f"case {stage} {p} {f.difficulty} {tac} {seed} {kind} {x} {star}\n")
    out.write(f"counts {g.num_ships} {g.num_colonies} {g.num_players} {g.num_stars} {f.num_planets} "
              f"{f.fd.ship_list_count}\n")
    for name, data in tables(g).items():
        out.write(f"t {name} {spans(bytes(data))}\n")
    for name in DATA:
        out.write(f"d {name} {spans(bytes(f.fd[name]))}\n")
    out.write(f"d base_worth {spans(f.base_worth)}\nd worth {spans(f.worth)}\nd monsters {spans(bytes(f.monster_at))}\n")
    out.write(f"d target {spans(target) if target is not None else '-'}\n")
    tgt = bytearray(target) if target is not None else None
    run(tgt)
    for name, data in tables(g).items():
        out.write(f"x {name} {spans(bytes(data))}\n")
    out.write(f"x fleet {spans(bytes(f.fd['fleet']))}\nx marks {spans(bytes(f.star_marks))}\n")
    out.write(f"x target {spans(bytes(tgt)) if tgt is not None else '-'}\n")
    out.write(f"out {g.rng.state} {len(f.colonisable)}\nend\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("saves", nargs="+")
    ap.add_argument("--out", required=True)
    ap.add_argument("-n", type=int, default=60)
    ap.add_argument("--seed", type=int, default=11)
    ap.add_argument("--exe", default=None)
    a = ap.parse_args()
    saves = [Path(s).read_bytes() for s in a.saves]
    env = CC.make_env(a.exe or default_exe(), saves)
    o = env.o
    mem = {"list": o.alloc(6 * 400), "marks": o.alloc(AF.STAR_SLOTS * 10), "monsters": o.alloc(AF.STAR_SLOTS)}
    rng = random.Random(a.seed)
    written = 0
    with open(a.out, "w", encoding="ascii", newline="\n") as out:
        for k in range(a.n):
            stage = ("dispatch", "attack", "target")[k % 3]
            base = saves[k % len(saves)]
            save = CA.mutate_attack(base, rng) if stage != "dispatch" else CC.mutate_colony(base, rng)
            g0 = E.Game.from_save(save)
            ais = [p for p in range(g0.num_players) if g0.players.u8(p, 0x28) != AF.HUMAN]
            if not ais:
                continue
            p = rng.choice(ais)
            env.tactical_off = rng.choice((0, 1))
            save = CC.aim_colony_ships(save, rng, p) if stage == "dispatch" else CA.gather_fleet(save, rng, p)
            case = env.case(save)
            f = case.f
            if stage == "dispatch":
                CC.post_mutate(env, f, p, rng)
            seed = rng.getrandbits(32)
            CC.setup(env, f, p, rng.randrange(5), seed, mem)
            if stage != "dispatch":
                CA.boost(env, f, p, rng)
            tac = env.o.r8(0x191CB4)
            if stage == "dispatch":
                def run(_t, f=f):
                    FC.colonisable_planets(f)
                    FC.drop_assigned_planets(f)
                    FC.colony_ships(f)
                write_case(out, stage, f, p, tac, seed, 0, 0, 0, None, run)
            elif stage == "attack":
                kind, x = rng.choice((1, 1, 2, 6)), rng.choice((0, 2))
                write_case(out, stage, f, p, tac, seed, kind, x, 0, None,
                           lambda _t, f=f, kind=kind, x=x: FA.attack_fleets(f, kind, x))
            else:
                stars = [s for s in range(f.g.num_stars) if f.fd.fleet(p, s) != -1]
                if not stars:
                    continue
                star, kind, x = rng.choice(stars), rng.choice((1, 1, 2, 6)), rng.choice((0, 2))
                tgt = struct.pack("<hhhHH", rng.randrange(f.g.num_players), rng.choice((-1, 0, 30, 200, 3000)),
                                  rng.choice((-1, -1, rng.randrange(360))), rng.randrange(0x10000), rng.randrange(0x10000))
                write_case(out, stage, f, p, tac, seed, kind, x, star, tgt,
                           lambda t, f=f, star=star, kind=kind, x=x: FA.attack_from(f, star, t, kind, x))
            written += 1
    print(f"{written} cases written to {a.out}; coverage colony {dict(sorted(FC.COVER.items()))}")
    print(f"coverage attack {dict(sorted(FA.COVER.items()))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
