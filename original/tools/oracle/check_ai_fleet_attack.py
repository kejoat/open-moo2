# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the fleet planner's attack part (#192): the original's routines against `ai_fleet_attack.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleet_attack.py SAVE.GAM ...
        [-n 200] [--seed 1] [--only defence|attack|target] [--exe PATH] [--control]

One case = a random variation of a save (`check_ai_fleet_colony.mutate_colony` plus treaties, ship queues of colonies,
treasuries, planetary buildings, Tactical Combat on or off), the original's whole AI data pass run for real, then on
both sides with the planner's globals set (empire, record, star marks, monster marks):
- stage `defence`: the planet defence strengths 0x5F747 and 0x5F804 of 20 random colonies against random foes
  (return values compared);
- stage `attack`: the attack missions 0xD97EE (kind 1, 2 or 6; bonus 0 or 2);
- stage `target`: 0xD94B3 with a target structure (the invasion plan's call) for a random fleet star.
Compared after `attack` / `target`: every game table, the fleet index, the star marks, the target structure and the
generator state. `--control` plants a model error (the check must then fail). Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleet_attack as FA  # noqa: E402
import ai_fleets as AF  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_ai_fleet_colony import make_env, mutate_colony, setup  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.fleet_harness import FleetEnv, put  # noqa: E402

FN_ATTACK, FN_ATTACK_FROM, FN_DEFENCE, FN_BASE = 0xD97EE, 0xD94B3, 0x5F747, 0x5F804
G_HULL_HITS = 0x178026            # hull record word +8 (stride 36): the base hit points of rules ai.base_hits
STAGES = ("defence", "attack", "target")


def mutate_attack(save: bytes, rng: random.Random) -> bytes:
    """`mutate_colony` plus hostile treaty states, ship items in the colony queues (with costs and progress),
    treasuries, planetary shields, defences and orbital bases."""
    b = bytearray(mutate_colony(save, rng))
    g = E.Game.from_save(bytes(b))
    war = [i for i in range(g.num_ships) if b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x64] < 3
           and b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x11] == 0]
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for r in range(g.num_players):
            if r != p and rng.random() < 0.5:
                b[po + 0x627 + r] = rng.choice((4, 5, 6))
                b[po + 0x80E + r] = b[po + 0x62F + r] = b[po + 0x637 + r] = 0
        put(b, po + 0x32, "i", rng.choice((-50, 0, 100, 800, 5000, 100000)))
        if rng.random() < 0.6:
            put(b, po + 0x324, "h", rng.choice((6, 12, 40)))
        for off in (0x8B8, 0x27, 0x16A, 0x136):
            if rng.random() < 0.3:
                b[po + off] = rng.choice((0, 1, 3, 4, 5))
    for c in range(g.num_colonies):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        if b[co] == 0xFF:
            continue
        for off in (0x14D, 0x14E, 0x152, 0x150, 0x151, 0x160, 0x165, 0x15E, 0x13E, 0x15F):
            if rng.random() < 0.15:
                b[co + off] = rng.choice((0, 1))
        if war and rng.random() < 0.4:
            for k in range(7):
                put(b, co + 0x115 + 2 * k, "h", rng.choice((-1, 3, -(rng.choice(war) + 100))))
            put(b, co + 0x125, "h", rng.choice((0, 10, 60, 300)))
    for i in war:
        if rng.random() < 0.3:
            put(b, E.SHIP_OFF + i * E.SHIP_SIZE + 0x5E, "h", rng.choice((5, 40, 150, 600)))
    return bytes(b)


def gather_fleet(save: bytes, rng: random.Random, p: int) -> bytes:
    """Most warships of `p` in orbit of one star (a big fleet), claim marks of the stars (+0x2A, +0x2B + empire)."""
    b = bytearray(save)
    g = E.Game.from_save(save)
    war = [i for i in range(g.num_ships) if b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x64] < 3
           and b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x11] == 0 and b[E.SHIP_OFF + i * E.SHIP_SIZE + 0x63] == p]
    if war and rng.random() < 0.6:
        s = rng.randrange(g.num_stars)
        sx, sy = (struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + o)[0] for o in (0xF, 0x11))
        for i in war:
            if rng.random() < 0.8:
                so = E.SHIP_OFF + i * E.SHIP_SIZE
                b[so + 0x64] = 0
                put(b, so + 0x65, "h", s)
                put(b, so + 0x67, "h", sx)
                put(b, so + 0x69, "h", sy)
                b[so + 0x7F] = rng.choice((0, 0, 5))
    for s in range(g.num_stars):
        to = E.STAR_OFF + s * E.STAR_SIZE
        if rng.random() < 0.2:
            b[to + 0x2A] = rng.getrandbits(8)
            for k in range(8):
                b[to + 0x2B + k] = rng.choice((0, 1 << p, rng.getrandbits(8)))
    return bytes(b)


def boost(env: FleetEnv, f: "AF.Fleets", p: int, rng: random.Random) -> None:
    """Changes of data pass tables on both sides that make targets likelier: the normal range, no rival reach, bomb
    strengths and strengths of the empire's ships."""
    o, g = env.o, f.g
    if rng.random() < 0.7:                  # targets inside the normal range (both sides)
        t = f.fd["range"]
        for s in range(len(t)):
            if rng.random() < 0.8:
                t[s] |= 1 << p
        o.write(o.r32(AF.DATA_TABLES[[x[0] for x in AF.DATA_TABLES].index("range")][1]), bytes(t))
    if rng.random() < 0.4:                  # no rival strength can reach any star (both sides)
        f.fd.t["reach"] = bytearray(len(f.fd["reach"]))
        o.write(o.r32(AF.DATA_TABLES[[x[0] for x in AF.DATA_TABLES].index("reach")][1]), bytes(f.fd["reach"]))
    if rng.random() < 0.5:                  # bomb strengths of the empire's ships (both sides)
        t = f.fd["bomb"]
        for i in range(g.num_ships):
            if g.ships.i8(i, 0x63) == p:
                for lv in range(4):
                    struct.pack_into("<H", t, i * 8 + lv * 2, rng.choice((0, 5, 40, 300)))
        o.write(o.r32(AF.DATA_TABLES[[x[0] for x in AF.DATA_TABLES].index("bomb")][1]), bytes(t))
    if rng.random() < 0.5:                  # strengths of the empire's ships (both sides)
        for name in ("strength", "strength_neb"):
            t = f.fd[name]
            for i in range(g.num_ships):
                if g.ships.i8(i, 0x63) == p:
                    for foe in range(8):
                        struct.pack_into("<H", t, i * 16 + foe * 2, rng.choice((0, 100, 2000, 30000)))
            o.write(o.r32(AF.DATA_TABLES[[x[0] for x in AF.DATA_TABLES].index(name)][1]), bytes(t))


def run(env: FleetEnv, saves: list, n: int, seed: int, only: str | None, control: bool) -> list[str]:
    rng = random.Random(seed)
    o = env.o
    mem = {"list": o.alloc(6 * 400), "marks": o.alloc(AF.STAR_SLOTS * 10), "monsters": o.alloc(AF.STAR_SLOTS),
           "tgt": o.alloc(16)}
    hits = tuple(o.r16(G_HULL_HITS + 36 * k) for k in range(5, 9))
    errs: list[str] = []
    if hits != FA.BASE_HITS:
        errs.append(f"base hit points of the EXE {hits} differ from the rules {FA.BASE_HITS}")
    stats = {s: 0 for s in STAGES}
    for k in range(n):
        stage = only or STAGES[k % len(STAGES)]
        save = mutate_attack(saves[k % len(saves)], rng)
        g0 = E.Game.from_save(save)
        ais = [p for p in range(g0.num_players) if g0.players.u8(p, 0x28) != AF.HUMAN]
        if not ais:
            continue
        p = rng.choice(ais)
        env.tactical_off = rng.choice((0, 1))
        case = env.case(gather_fleet(save, rng, p))
        f = case.f
        g = f.g
        env.refreshes.clear()
        f.world.effects.clear()
        setup(env, f, p, rng.randrange(5), rng.getrandbits(32), mem)
        boost(env, f, p, rng)
        e = []
        if stage == "defence":
            for _ in range(20):
                c = rng.randrange(g.num_colonies)
                if g.colonies.i8(c, 0) < 0:
                    continue
                foe = rng.randrange(g.num_players)
                for fn, model in ((FN_DEFENCE, FA.planet_defence), (FN_BASE, FA.orbital_base)):
                    got = o.call(fn, eax=c, edx=foe).eax & 0xFFFF
                    want = model(f, c, foe) & 0xFFFF
                    if got:
                        FA.cover(f"defence_{fn:x}_tactical_off{env.tactical_off}")
                    if control:
                        want ^= 1
                    if got != want:
                        e.append(f"{fn:#x} colony {c} foe {foe} tactical-off {env.tactical_off}: orig {got} model {want}")
        else:
            x = rng.choice((0, 2))
            tgt = None
            if stage == "attack":
                kind = rng.choice((1, 1, 2, 6))
                o.call(FN_ATTACK, eax=kind, edx=x, max_insn=1_500_000_000)
                FA.attack_fleets(f, kind, x)
            else:
                stars = [s for s in range(g.num_stars) if f.fd.fleet(p, s) != -1]
                if not stars:
                    continue
                star = rng.choice(stars)
                kind = rng.choice((1, 1, 1, 2, 6))
                tgt = bytearray(struct.pack("<hhhHH", rng.randrange(g.num_players), rng.choice((-1, 0, 30, 200, 3000)),
                                            rng.choice((-1, -1, rng.randrange(360))), rng.randrange(0x10000),
                                            rng.randrange(0x10000)))
                o.write(mem["tgt"], bytes(tgt))
                o.call(FN_ATTACK_FROM, eax=star, edx=mem["tgt"], ebx=kind, ecx=x, max_insn=500_000_000)
                FA.attack_from(f, star, tgt, kind, x)
            if control:
                g.ships.w8(0, 0x7F, g.ships.u8(0, 0x7F) ^ 1)
            e += env.compare(case, data=("fleet",))
            marks = o.read(mem["marks"], AF.STAR_SLOTS * 10)
            if marks != bytes(f.star_marks):
                i = next(i for i in range(len(marks)) if marks[i] != f.star_marks[i])
                e.append(f"star marks [{i // 10}][{i % 10}]: orig {marks[i]} model {f.star_marks[i]}")
            if tgt is not None and o.read(mem["tgt"], 10) != bytes(tgt):
                e.append(f"target orig {o.read(mem['tgt'], 10).hex()} model {bytes(tgt).hex()}")
            n_eff = sum(1 for x_ in f.world.effects if x_[0] == "ship_refresh")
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
    ap.add_argument("-n", type=int, default=60)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", choices=STAGES)
    ap.add_argument("--exe", default=None)
    ap.add_argument("--control", action="store_true")
    a = ap.parse_args()
    saves = [Path(s).read_bytes() for s in a.saves]
    env = make_env(a.exe or default_exe(), saves)
    errs = run(env, saves, a.n, a.seed, a.only, a.control)
    print("coverage:", dict(sorted(FA.COVER.items())))
    for e in errs[:12]:
        print(e)
    print(f"{len(errs)} mismatching cases")
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
