# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Cases for the C++ parity test of the fleet planner's misc part (#192, tests/sim/ai_fleet_misc_test.cpp).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\ai_fleet_misc_cases.py OUT.bin SAVE.GAM ... [-n 8]

Per stage and case: the variation of `oracle/check_ai_fleet_misc.py` (the original's data pass run in the emulator,
the same random planner state), the state before the routine, the model's result after it (the model equals the
original there). The file holds game data (tables of the player's saves): keep it in local/tmp, never commit it.
Block format: 16-byte ASCII name (space padded), u32 length, the bytes; a case starts with the block "stage".
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleet_misc as FM  # noqa: E402
from oracle.check_ai_fleet_misc import FN, MODEL, DataPassFailed, make_env, mutate_misc, setup  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.fleet_harness import G_TACTICAL  # noqa: E402

GAME = ("colony", "planet", "star", "leader", "player", "event", "ship")
DATA = ("colony_info", "star_info", "info", "range", "range_ext", "strength", "strength_neb", "fleet", "ship_list",
        "turns", "stop_cache", "at_star", "star_threat")
AFTER_DATA = ("fleet", "star_threat", "stop_cache")
EFFECT = {"monster_message": 0, "war_declared": 1}


def block(out: bytearray, name: str, data: bytes) -> None:
    """Appends one named block (name, length, bytes) to the case file."""
    out += name.encode().ljust(16) + struct.pack("<I", len(data)) + bytes(data)


def tables(f) -> dict:
    """The raw tables of the game by name."""
    g = f.g
    return {"colony": g.colonies.data, "planet": g.planets.data, "star": g.stars.data, "leader": g.leaders.data,
            "player": g.players.data, "event": g.events.data, "ship": g.ships.data}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("-n", type=int, default=8)
    ap.add_argument("--seed", type=int, default=3)
    a = ap.parse_args(argv)
    saves = [p.read_bytes() for p in a.saves]
    msgs: list = []
    exe = default_exe()
    env, bufs = make_env(exe, saves, msgs)
    rng = random.Random(a.seed)
    out = bytearray()
    written = 0
    for stage in FN:
        k = 0
        while k < a.n:
            save = saves[k % len(saves)]
            try:
                case = env.case(mutate_misc(save, rng))
            except Exception:  # noqa: BLE001 - a variation that breaks the original's data pass: not a case
                env, bufs = make_env(exe, saves, msgs)
                continue
            setup(env, case, rng, stage, bufs)
            f = case.f
            g = f.g
            block(out, "stage", stage.encode())
            scal = (f.p, g.num_players, g.num_ships, g.num_colonies, g.num_stars, f.difficulty,
                    env.o.r8(G_TACTICAL), f.stardate, g.rng.state, f.fd.ship_list_count)
            block(out, "scalars", struct.pack("<10I", *[v & 0xFFFFFFFF for v in scal]))
            for name, data in tables(f).items():
                block(out, "t." + name, data)
            for name in DATA:
                block(out, "d." + name, f.fd[name])
            block(out, "marks", f.star_marks)
            block(out, "monsters", f.monster_at)
            block(out, "name", f.monster_name)
            try:
                MODEL[stage](f)
            except (ZeroDivisionError, IndexError, ValueError):
                out += b"skip".ljust(16) + struct.pack("<I", 0)
                k += 1
                continue
            block(out, "after", struct.pack("<2I", g.num_ships, g.rng.state))
            for name, data in tables(f).items():
                block(out, "a." + name, data)
            for name in AFTER_DATA:
                block(out, "b." + name, f.fd[name])
            block(out, "a.marks", f.star_marks)
            eff = [(EFFECT[e[0]], e[1], e[2]) for e in f.effects if e[0] in EFFECT]   # (kind, a, b)
            block(out, "effects", b"".join(struct.pack("<3i", *e) for e in eff))
            written += 1
            k += 1
    a.out.write_bytes(bytes(out))
    print(f"{written} cases, {len(out)} bytes")
    return 0


if __name__ == "__main__":
    sys.exit(main())
