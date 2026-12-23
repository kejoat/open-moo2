# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the new-game model: original/tools/newgame_sim.py against the original's routines (issue #145).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_newgame.py [--exe PATH] [-n 3000] [--seed 1]
                                                                                    [--only NAME[,NAME]] [--control]

Checks: `skills` (the leader skill roll, with and without the common-skill draw), `custom` (the race customisation of a
computer player on the hard levels, picks of both blocks and the random state), `ship` (a new ship's record, the ship
count and the returned slot; ship naming off, the names are checked on recorded new games). `--control` plants a model
error; the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import newgame_sim as N  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402

PLAYERS_PTR, SHIPS_PTR, COLONIES_PTR, PLANETS_PTR, STARS_PTR = 0x18FF98, 0x18FF9C, 0x18AB18, 0x18B0D4, 0x18B06C
G_NSHIPS, G_DIFF, G_NAMING, RNG_STATE = 0x191994, 0x191CB0, 0x191CB4, 0x1B1E34
FN_SKILLS, FN_CUSTOM, FN_SHIP = 0x93EB2, 0x150FB, 0xAF7B4
PLAYER_SIZE = 0xEA9
RULES = HERE.parents[2] / "data" / "rules" / "classic-1.31" / "newgame.rules"


def check_skills(o: Oracle, r: N.Rules, rng: random.Random, n: int, control: bool) -> tuple[int, list]:
    """The random skills of leaders."""
    out = o.alloc(16)
    bad = []
    for i in range(n):
        state = rng.getrandbits(32)
        kind, count, flag = rng.choice((0, 1, 2)), rng.choice((1, 2, 5, 5, 8)), rng.random() < 0.7
        o.w32(RNG_STATE, state)
        o.w32(out, 0xDEAD)
        o.w32(out + 4, 0xBEEF)
        o.call(FN_SKILLS, eax=out, edx=out + 4, ebx=kind, ecx=count, stack=(int(flag),))
        got = (o.r32(out), o.r32(out + 4), o.r32(RNG_STATE))
        m = Moo2Rng(state)
        spec, com = N.random_skills(m, r, kind + (1 if control and i % 7 == 0 else 0), count, flag)
        if got != (spec, com, m.state):
            bad.append((state, kind, count, flag, got, (spec, com, m.state)))
    return n, bad


def check_custom(o: Oracle, r: N.Rules, rng: random.Random, n: int, control: bool) -> tuple[int, list]:
    """The starting values of a custom race."""
    players = o.alloc(8 * PLAYER_SIZE)
    o.w32(PLAYERS_PTR, players)
    bad = []
    for i in range(n):
        state = rng.getrandbits(32)
        p, race, diff = rng.randrange(8), rng.randrange(13), rng.randrange(5)
        rec = players + p * PLAYER_SIZE
        a = bytes(rng.choice((0, 0, 1, 2, 3, 0xFF)) for _ in range(31))
        b = bytes(rng.choice((0, 0, 1, 2, 3, 0xFF)) for _ in range(31))
        o.write(rec + 0x89F, a)
        o.write(rec + 0x8BE, b)
        o.w8(rec + 0x25, race)
        o.w16(G_DIFF, diff)
        o.w32(RNG_STATE, state)
        o.call(FN_CUSTOM, eax=p)
        got = (o.read(rec + 0x89F, 31), o.read(rec + 0x8BE, 31), o.r32(RNG_STATE))
        m = Moo2Rng(state)
        ma, mb = bytearray(a), bytearray(b)
        N.customise(m, r, race, diff if not (control and i % 5 == 0) else diff - 1 if diff > 0 else 4, ma, mb)
        if got != (bytes(ma), bytes(mb), m.state):
            bad.append((state, p, race, diff))
    return n, bad


def check_ship(o: Oracle, r: N.Rules, rng: random.Random, n: int, control: bool) -> tuple[int, list]:
    """The starting ships."""
    players = o.alloc(8 * PLAYER_SIZE)
    ships = o.alloc(500 * N.SHIP_REC)
    colonies = o.alloc(250 * 0x169)
    planets = o.alloc(360 * 0x11)
    stars = o.alloc(72 * 0x71)
    for g, v in ((PLAYERS_PTR, players), (SHIPS_PTR, ships), (COLONIES_PTR, colonies), (PLANETS_PTR, planets),
                 (STARS_PTR, stars)):
        o.w32(g, v)
    o.w8(G_NAMING, 0)
    bad = []
    for i in range(n):
        owner, slot, colony = rng.randrange(8), rng.randrange(6), rng.randrange(40)
        planet, star = rng.randrange(300), rng.randrange(72)
        x, y = rng.randrange(1600), rng.randrange(1300)
        design = bytes(rng.getrandbits(8) for _ in range(99))
        o.write(players + owner * PLAYER_SIZE + 0x326 + slot * 99, design)
        o.w16(colonies + colony * 0x169 + 2, planet)
        o.w8(planets + planet * 0x11 + 2, star)
        o.w16(stars + star * 0x71 + 15, x)
        o.w16(stars + star * 0x71 + 17, y)
        used = rng.randrange(0, 200)
        # free slots after the used ones; the caller marks the next slot with the owner as the original's callers do
        o.write(ships, b"".join((b"\x00" * 0x64 + b"\x01" + b"\x00" * 0x1C) for _ in range(used)))
        for k in range(used, 500):
            o.write(ships + k * N.SHIP_REC + 0x63, bytes([rng.randrange(8)]))
            o.w8(ships + k * N.SHIP_REC + 0x64, 5)
        o.w8(ships + used * N.SHIP_REC + 0x63, owner)
        o.w16(G_NSHIPS, used)
        res = o.call(FN_SHIP, eax=owner, edx=slot, ebx=colony)
        got = o.read(ships + used * N.SHIP_REC, N.SHIP_REC)
        if control and i % 6 == 0:
            design = bytes([design[0] ^ 1]) + design[1:]
        exp = N.ship_record(r, design, owner, star, x, y)
        if got != exp or o.r16(G_NSHIPS) != used + 1 or (res.eax & 0xFFFF) != used:
            bad.append((owner, slot, used, [k for k in range(N.SHIP_REC) if got[k] != exp[k]][:6]))
    return n, bad


CHECKS = {"skills": check_skills, "custom": check_custom, "ship": check_ship}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    o = Oracle.from_exe(a.exe)
    r = N.read_rules(RULES)
    names = [s for s in a.only.split(",") if s] or list(CHECKS)
    rng = random.Random(a.seed)
    fail = 0
    for name in names:
        total, bad = CHECKS[name](o, r, rng, a.n, a.control)
        print(f"{name}: {total - len(bad)}/{total} equal" + (f", first mismatch {bad[0]}" if bad else ""))
        fail += bool(bad)
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main())
