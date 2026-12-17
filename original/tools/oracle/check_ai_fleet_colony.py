# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the fleet planner's colony ship part (#192): the original's routines against `ai_fleet_colony.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleet_colony.py SAVE.GAM ...
        [-n 200] [--seed 1] [--only list|dispatch] [--exe PATH] [--control]

One case = a random variation of a save (`fleet_harness.mutate_fleets` plus colony ships, queue heads, difficulty and
the empire), the original's whole AI data pass run for real, then on both sides with the planner's globals set:
- stage `list`: the colonisable list (0xD76B8), the library sort with the worth comparator (0xD7662) and the claimed
  planets (0xD7764); compared: the list, the colony table and every other game table;
- stage `dispatch`: the same list, then the colony ship dispatch 0xD896F; compared: every game table, the fleet index
  of the data pass, the list count and the generator state.
`--control` plants a model error (the check must then fail). Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleet_colony as FC  # noqa: E402
import ai_fleets as AF  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.fleet_harness import (G_COLONISABLE, G_COLONISABLE_N, G_DIFFICULTY, G_MARKS, G_MONSTERS, G_P,  # noqa: E402
                                  G_PREC, RNG_STATE, FleetEnv, mutate_fleets, put)

FN_LIST, FN_SORT, FN_WORTH_CMP, FN_DROP, FN_DISPATCH = 0xD76B8, 0x133EF4, 0xD7662, 0xD7764, 0xD896F
FN_MEMMOVE, FN_REFRESH = 0x1399FF, 0xA1C0D
STAGES = ("list", "dispatch")


def memmove(o, r) -> int:
    """Stand-in of the C library's memmove (its segment register use does not run in the emulator)."""
    o.write(r["eax"], o.read(r["edx"], r["ebx"]))
    return r["eax"]


def make_env(exe: str, saves: list) -> FleetEnv:
    env = FleetEnv(exe, saves)
    env.o.replace(FN_MEMMOVE, memmove)
    env.refreshes = []

    def refresh(o, r) -> None:          # the fleet list refresh of a colony ship order: a movement effect, recorded
        env.refreshes.append(1)
    env.o.replace(FN_REFRESH, refresh)
    return env


def mutate_colony(save: bytes, rng: random.Random) -> bytes:
    """`mutate_fleets` plus colony ships (kind 1) of every side, outpost queue heads, transit modes of colony ships."""
    b = bytearray(mutate_fleets(save, rng))
    g = E.Game.from_save(bytes(b))
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if b[so + 0x64] >= 3:
            continue
        if rng.random() < 0.25:
            b[so + 0x11] = 1
        if b[so + 0x11] == 1 and rng.random() < 0.3:
            b[so + 0x64] = rng.choice((0, 1, 2))
            mode = b[so + 0x64]
            if mode != 1:                   # in orbit or ordered away from a star: the ship is at a star
                s = rng.randrange(g.num_stars)
                put(b, so + 0x65, "h", s if mode == 0 else 1000 + rng.randrange(g.num_stars))
                put(b, so + 0x67, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0xF)[0])
                put(b, so + 0x69, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0x11)[0])
            else:
                put(b, so + 0x65, "h", 500 + rng.randrange(g.num_stars))
            b[so + 0x6D] = rng.choice((0, 1, 2, 3, 5, 9, 12))
    for c in range(g.num_colonies):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        if b[co] != 0xFF and rng.random() < 0.1:
            put(b, co + 0x115, "h", 0x0B)
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for off in (0x172, 0x1CB, 0x1C7):
            if rng.random() < 0.3:
                b[po + off] = rng.choice((0, 3))
        if rng.random() < 0.3:
            b[po + 0x28] = rng.choice((0, 1, 2, 3, 4, 5))
    return bytes(b)


def aim_colony_ships(save: bytes, rng: random.Random, p: int) -> bytes:
    """Colony ships of empire `p` on their way to stars with free planets (some with own warships flying with them),
    staging marks of the stars (+0x41, +0x2A)."""
    b = bytearray(save)
    g = E.Game.from_save(save)
    free = sorted({g.planets.u8(k, 2) for k in range(g.planets.count)
                   if g.planets.i16(k, 0) == -1 and g.planets.u8(k, 4) == 3 and g.planets.u8(k, 2) < g.num_stars})
    live = [i for i in range(g.num_ships) if b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x64] < 3]
    war = [i for i in live if b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x11] == 0 and b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x63] == p]
    for i in live:
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if b[so + 0x11] != 1 or rng.random() < 0.4:
            continue
        b[so + 0x63] = p
        r = rng.random()
        if free and r < 0.5:                # on its way to a free planet's star, maybe with warships
            dest = rng.choice(free)
            b[so + 0x64] = 1
            put(b, so + 0x65, "h", 500 + dest)
            b[so + 0x6D] = rng.choice((0, 1, 2, 3, 4, 6, 9, 11))
            for j in rng.sample(war, min(len(war), rng.choice((0, 1, 2, 4)))):
                jo = E.SHIP_OFF + j * E.SHIP_SIZE
                b[jo + 0x64] = 1
                b[jo + 0x65:jo + 0x6B] = b[so + 0x65:so + 0x6B]
                b[jo + 0x6D] = b[so + 0x6D]
        elif war and r < 0.8:               # in orbit where own warships are
            jo = E.SHIP_OFF + rng.choice(war) * E.SHIP_SIZE
            if b[jo + 0x64] == 0:
                b[so + 0x64] = 0
                b[so + 0x65:so + 0x6B] = b[jo + 0x65:jo + 0x6B]
    if rng.random() < 0.5:
        b[E.PLAYER_OFF + p * E.PLAYER_SIZE + 0x172] = 3
    for s in range(g.num_stars):
        to = E.STAR_OFF + s * E.STAR_SIZE
        if rng.random() < 0.3:
            b[to + 0x41] |= 1 << p
        if rng.random() < 0.2:
            b[to + 0x2A] ^= 1 << p
    return bytes(b)


def post_mutate(env: FleetEnv, f: "AF.Fleets", p: int, rng: random.Random) -> None:
    """Changes of data pass tables on both sides: extended / normal range bits, the star claim counter (+6 + 6 p) and
    the met-empires count (+0xC)."""
    o, fd = env.o, f.fd
    for name in ("range_ext", "range"):
        t = fd[name]
        for s in range(len(t)):
            if rng.random() < 0.15:
                t[s] ^= 1 << rng.randrange(f.g.num_players)
    for s in range(AF.STAR_SLOTS):
        if rng.random() < 0.25:
            fd["star_info"][s * 0x31 + 6 + p * 6] ^= 1
    g = f.g
    for c in range(g.num_colonies):             # outpost bases without a free planet of the list at their star
        if g.colonies.i8(c, 0) == p and g.colonies.u16(c, 0x115) == 0x0B and rng.random() < 0.5:
            fd["range_ext"][g.planets.u8(g.colonies.i16(c, 2), 2)] &= ~(1 << p) & 0xFF
    if rng.random() < 0.3:
        fd.w16("info", p * 0x3A + 0xC, rng.choice((0, -1, 1, 3)))
    for name, gaddr, _size in AF.DATA_TABLES:
        if name in ("range_ext", "range", "star_info", "info"):
            o.write(o.r32(gaddr), bytes(fd[name]))


def setup(env: FleetEnv, f: "AF.Fleets", p: int, difficulty: int, seed: int, mem: dict) -> None:
    """The planner's globals on both sides (empire, record, list, marks, monster marks, difficulty, generator)."""
    o = env.o
    o.w16(G_P, p)
    o.w32(G_PREC, env.st.addr("player", p))
    o.w32(G_COLONISABLE, mem["list"])
    o.w16(G_COLONISABLE_N, 0)
    o.write(mem["marks"], bytes(AF.STAR_SLOTS * 10))
    o.w32(G_MARKS, mem["marks"])
    f.p = p
    f.monster_at = bytearray(AF.STAR_SLOTS)
    for i in range(f.g.num_ships - 1, -1, -1):
        owner = f.ship_owner(i)
        if owner > 7 and f.ship_mode(i) == 0:
            f.monster_at[f.ship_loc(i)] = owner & 0xFF
    o.write(mem["monsters"], bytes(f.monster_at))
    o.w32(G_MONSTERS, mem["monsters"])
    o.w8(G_DIFFICULTY, difficulty)
    f.difficulty = difficulty
    o.w32(RNG_STATE, seed)
    f.g.rng.state = seed


def read_list(env: FleetEnv, mem: dict) -> list:
    o = env.o
    n = struct.unpack("<h", struct.pack("<H", o.r16(G_COLONISABLE_N)))[0]
    raw = o.read(mem["list"], 6 * max(n, 0))
    return [[struct.unpack_from("<h", raw, 6 * k)[0], struct.unpack_from("<I", raw, 6 * k + 2)[0]] for k in range(max(n, 0))]


def run_list(env: FleetEnv, f: "AF.Fleets", mem: dict) -> None:
    o = env.o
    o.call(FN_LIST, eax=mem["list"], edx=G_COLONISABLE_N)
    o.call(FN_SORT, eax=mem["list"], edx=o.r16(G_COLONISABLE_N), ebx=6, ecx=FN_WORTH_CMP)
    o.call(FN_DROP, eax=mem["list"], edx=G_COLONISABLE_N, max_insn=50_000_000)
    FC.colonisable_planets(f)
    FC.drop_assigned_planets(f)


def run(env: FleetEnv, saves: list, n: int, seed: int, only: str | None, control: bool) -> list[str]:
    rng = random.Random(seed)
    o = env.o
    mem = {"list": o.alloc(6 * 400), "marks": o.alloc(AF.STAR_SLOTS * 10), "monsters": o.alloc(AF.STAR_SLOTS)}
    errs: list[str] = []
    stats = {s: 0 for s in STAGES}
    for k in range(n):
        save = mutate_colony(saves[k % len(saves)], rng)
        g0 = E.Game.from_save(save)
        ais = [p for p in range(g0.num_players) if g0.players.u8(p, 0x28) != AF.HUMAN]
        if not ais:
            continue
        p = rng.choice(ais)
        case = env.case(aim_colony_ships(save, rng, p))
        f = case.f
        g = f.g
        stage = only or STAGES[k % len(STAGES)]
        post_mutate(env, f, p, rng)
        env.refreshes.clear()
        f.world.effects.clear()
        setup(env, f, p, rng.randrange(5), rng.getrandbits(32), mem)
        run_list(env, f, mem)
        e = []
        if stage == "dispatch":
            o.call(FN_DISPATCH, eax=mem["list"], edx=G_COLONISABLE_N, max_insn=400_000_000)
            FC.colony_ships(f)
        if control:
            if stage == "list" and f.colonisable:
                f.colonisable[-1][1] ^= 1
            else:
                g.ships.w8(0, 0x7F, g.ships.u8(0, 0x7F) ^ 1)
        got = read_list(env, mem)
        if stage == "list":
            if got != f.colonisable:
                e.append(f"list orig {got[-6:]} model {f.colonisable[-6:]} (n {len(got)}/{len(f.colonisable)})")
        elif len(got) != len(f.colonisable):
            e.append(f"list count orig {len(got)} model {len(f.colonisable)}")
        e += env.compare(case, data=("fleet",))
        n_eff = sum(1 for x in f.world.effects if x[0] == "ship_refresh")
        if len(env.refreshes) != n_eff:
            e.append(f"fleet list refreshes orig {len(env.refreshes)} model {n_eff}")
        stats[stage] += 1
        if e:
            errs.append(f"case {k} stage {stage} empire {p}: " + "; ".join(e[:4]))
    print("cases:", stats)
    return errs


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("saves", nargs="+")
    ap.add_argument("-n", type=int, default=50)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", choices=STAGES)
    ap.add_argument("--exe", default=None)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    saves = [Path(s).read_bytes() for s in a.saves]
    env = make_env(a.exe or default_exe(), saves)
    errs = run(env, saves, a.n, a.seed, a.only, a.control)
    print("coverage:", dict(sorted(FC.COVER.items())))
    for e in errs[:12]:
        print(e)
    print(f"{len(errs)} mismatching cases")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
