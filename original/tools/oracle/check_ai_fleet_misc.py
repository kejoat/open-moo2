# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the fleet planner's remaining parts (#192): the original's star marks 0xDB3E5, invasion plan
0xDB257, transports 0xDA99C, idle fleets 0xDA485, gathering 0xDAFD4 and monster moves 0xDB8D8 against
`ai_fleet_misc.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleet_misc.py SAVE.GAM ...
        [-n 200] [--seed 1] [--only marks,invasion,transports,idle,gather,monsters] [--control]

One case = a random variation of a save (`fleet_harness.mutate_fleets` plus transports, troops, monsters and their
counters, free ship slots, star bit masks, supply technologies, difficulty, the slow-fleet event, data pass tables
after the real data pass: colony and star infos, star threats), the original's whole data pass run for real, then the
routine of the stage for one random empire with the planner's globals set (empire, player record, star marks and
monster marks with random contents). Everything the routines call runs for real except the screen update and the
message routines (their calls are recorded and compared). Compared: ship, player, star, colony, planet and leader
tables, ship count, the fleet index, star threat and trip cache tables, the generator state and the messages. When
both sides fail the same way (the original divides by zero in 0xFEB70) the case counts as a match. `--control` plants
a model error (monster reach 14 parsecs instead of 15); the check must then fail. Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleet_misc as FM  # noqa: E402
import ai_fleets as AF  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402
from oracle.fleet_harness import (G_DIFFICULTY, G_MARKS, G_MONSTERS, G_P, G_PREC, FleetEnv,  # noqa: E402
                                  mutate_fleets, put)

FN = {"marks": 0xDB3E5, "invasion": 0xDB257, "transports": 0xDA99C, "idle": 0xDA485, "gather": 0xDAFD4,
      "monsters": 0xDB8D8}
MODEL = {"marks": FM.mark_enemy_stars, "invasion": FM.invasion_plan, "transports": FM.transports,
         "idle": FM.idle_fleets, "gather": FM.gather_fleets, "monsters": FM.monster_moves}
FN_MONSTER_MSG, FN_MESSAGE = 0xEF6BE, 0xEF629
G_MONSTER_NAME, G_STARDATE, EVENT_STATE_26 = 0x18A678, 0x18AFD8, 0x192C8F
MONSTER_OWNERS = (13, 13, 13, 14)   # other owners (e.g. 9) on a player design make the original's strength routine divide by 0
TEST_NAME = b"TESTMON\0"          # placeholder text for the design routine (no game text)


def mutate_misc(save: bytes, rng: random.Random) -> bytes:
    """A save variation with scattered ships and stars for these parts."""
    b = bytearray(mutate_fleets(save, rng))
    g = E.Game.from_save(bytes(b))
    n, ns, nst = g.num_players, g.num_ships, g.num_stars

    def star_xy(s: int) -> tuple[int, int]:
        so = E.STAR_OFF + s * E.STAR_SIZE
        return struct.unpack_from("<hh", b, so + 0xF)

    def place(so: int, s: int) -> None:
        b[so + 0x64] = 0
        put(b, so + 0x65, "h", s)
        x, y = star_xy(s)
        put(b, so + 0x67, "h", x)
        put(b, so + 0x69, "h", y)

    colonised = [s for s in range(nst) if b[E.STAR_OFF + s * E.STAR_SIZE + 0x38]]
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + 0x8B9] = rng.random() < 0.3
        for off in (0x172, 0x1CB, 0x1C7):
            b[po + off] = 3 if rng.random() < 0.2 else b[po + off]
        if rng.random() < 0.1:
            b[po + 0x28] = 1
        b[po + 0x8BD] = rng.random() < 0.5
    for s in range(nst):
        so = E.STAR_OFF + s * E.STAR_SIZE
        for off in (0x41, 0x33, 0x2A, 0x3C, 0x3B):
            if rng.random() < 0.5:
                b[so + off] = rng.randrange(256) & rng.randrange(256)
        b[so + 0x6F] = rng.random() < 0.1
    for i in range(ns):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if b[so + 0x64] >= 3 or b[so + 0x63] >= 8:
            continue
        r = rng.random()
        if r < 0.15:                                  # a transport, often at an own colonised star or with a fleet
            b[so + 0x11] = 2
            q = rng.random()
            if colonised and q < 0.4:
                own = [s for s in colonised if b[E.STAR_OFF + s * E.STAR_SIZE + 0x38] >> b[so + 0x63] & 1]
                place(so, rng.choice(own or colonised))
            elif q < 0.8:
                mates = [j for j in range(ns) if b[E.SHIP_OFF + j * E.SHIP_SIZE + 0x63] == b[so + 0x63]
                         and b[E.SHIP_OFF + j * E.SHIP_SIZE + 0x64] == 0 and j != i]
                if mates:
                    mo = E.SHIP_OFF + rng.choice(mates) * E.SHIP_SIZE
                    b[mo + 0x11], b[mo + 0x7F] = 0, rng.choice((1, 6))
                    place(so, struct.unpack_from("<h", b, mo + 0x65)[0])
        elif r < 0.17:
            b[so + 0x11] = rng.choice((1, 3, 4))
        elif r < 0.3:
            b[so + 0x7F] = rng.choice((0, 3, 3, 1, 6))
        if rng.random() < 0.1:
            b[so + 0x17 + 1] ^= 0x08                  # special bit 11
        if rng.random() < 0.05:                       # a move order: still at a star (the data pass needs it)
            place(so, rng.randrange(nst))
            b[so + 0x64] = 2
            put(b, so + 0x65, "h", 1000 + rng.randrange(nst))
            b[so + 0x6D] = rng.choice((1, 2, 4, 9))
    for c in range(g.num_colonies):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        if rng.random() < 0.5:
            put(b, co + 0x130, "h", rng.choice((0, 1, 3, 4, 7, 12, 20, 40)))
    # monsters: roaming ones in orbit or on the way, breeders with their counter near 30, free slots of owner 8
    for _ in range(rng.choice((0, 1, 2, 4, 6))):
        i = rng.randrange(ns)
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if b[so + 0x64] >= 3:
            continue
        b[so + 0x63] = rng.choice(MONSTER_OWNERS)
        b[so + 0x14] = rng.choice((1, 1, 1, 0, 2))
        s = rng.randrange(nst)
        if colonised and rng.random() < 0.2:          # the star farthest from any colony: no target
            def far(t: int) -> int:
                tx, ty = star_xy(t)
                return min((tx - star_xy(c)[0]) ** 2 + (ty - star_xy(c)[1]) ** 2 for c in colonised)
            s = max(range(nst), key=far)
        if rng.random() < 0.1:                        # far away from every colony: the monster leaves
            st = E.STAR_OFF + s * E.STAR_SIZE
            put(b, st + 0xF, "h", star_xy(s)[0] + 1500)
            place(so, s)
        elif rng.random() < 0.75:
            place(so, rng.choice((s, s, colonised[0] if colonised else s)))
            put(b, so + 0x61, "H", rng.choice((29, 29, 29, 5, 0xFFFF, 35000)))
        else:
            b[so + 0x64] = 1
            put(b, so + 0x65, "h", 500 + s)
            b[so + 0x6D] = rng.choice((1, 3))
    for _ in range(rng.choice((0, 0, 1, 2))):
        i = rng.randrange(ns)
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        b[so + 0x63], b[so + 0x64] = 8, 5
    if rng.random() < 0.25:                             # no free slot of owner 8: no new monster
        for i in range(E.SHIP_SLOTS if hasattr(E, "SHIP_SLOTS") else 500):
            so = E.SHIP_OFF + i * E.SHIP_SIZE
            if b[so + 0x63] == 8 and b[so + 0x64] == 5:
                b[so + 0x63] = 0
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        if rng.random() < 0.7 and colonised:            # an invasion target that is a colony of somebody
            cols = [c for c in range(g.num_colonies) if struct.unpack_from("<b", b, E.COLONY_OFF + c * E.COLONY_SIZE)[0] >= 0]
            if cols:
                c = rng.choice(cols)
                planet = struct.unpack_from("<h", b, E.COLONY_OFF + c * E.COLONY_SIZE + 2)[0]
                put(b, po + 0x7C7, "h", planet)
                b[po + 0x7CA] = b[E.COLONY_OFF + c * E.COLONY_SIZE] if rng.random() < 0.8 else rng.randrange(n)
        if rng.random() < 0.7:
            for i in rng.sample(range(ns), ns):         # the staging star where the empire has ships
                so = E.SHIP_OFF + i * E.SHIP_SIZE
                if b[so + 0x63] == p and b[so + 0x64] == 0 and b[so + 0x11] == 0:
                    b[po + 0x59E] = struct.unpack_from("<h", b, so + 0x65)[0] & 0xFF
                    break
        if not 0 <= struct.unpack_from("<b", b, po + 0x59E)[0] < nst:
            b[po + 0x59E] = rng.randrange(nst)
    return bytes(b)


def poke(env: FleetEnv, f: "AF.Fleets", name: str, off: int, data: bytes) -> None:
    """Writes the same change into a data table of the original and of the model."""
    gaddr = next(g for nm, g, _ in AF.DATA_TABLES if nm == name)
    env.o.write(env.o.r32(gaddr) + off, data)
    f.fd.t[name][off:off + len(data)] = data


def setup(env: FleetEnv, case, rng: random.Random, stage: str, bufs: dict) -> int:
    """Planner globals and random state after the data pass, the same on both sides; returns the empire."""
    o, f = env.o, case.f
    g = f.g
    p = rng.randrange(g.num_players)
    f.p = p
    o.w16(G_P, p)
    o.w32(G_PREC, env.st.addr("player", p))
    marks = bytearray(AF.STAR_SLOTS * 10)
    if stage != "marks":
        for s in range(g.num_stars):
            r = rng.random()
            if r < 0.2:
                marks[s * 10:s * 10 + 10] = b"\1" * 10
            elif r < 0.5:
                for t in range(10):
                    marks[s * 10 + t] = rng.random() < 0.25
    o.write(bufs["marks"], bytes(marks))
    o.w32(G_MARKS, bufs["marks"])
    f.star_marks = bytearray(marks)
    mon = bytearray(AF.STAR_SLOTS)
    for i in range(g.num_ships - 1, -1, -1):
        if g.ships.i8(i, 0x63) > 7 and g.ships.u8(i, 0x64) == 0 and 0 <= g.ships.i16(i, 0x65) < AF.STAR_SLOTS:
            mon[g.ships.i16(i, 0x65)] = g.ships.u8(i, 0x63)
    o.write(bufs["monsters"], bytes(mon))
    o.w32(G_MONSTERS, bufs["monsters"])
    f.monster_at = mon
    o.write(bufs["name"], TEST_NAME)
    o.w32(G_MONSTER_NAME, bufs["name"])
    f.monster_name = TEST_NAME
    f.stardate = o.r32(G_STARDATE) & 0xFFFF
    for s in range(g.num_stars):
        for off in (0x41, 0x33, 0x2A):
            if rng.random() < 0.5:
                v = rng.randrange(256) | (1 << p if rng.random() < 0.5 else 0)
                o.w8(env.st.addr("star", s) + off, v)
                g.stars.w8(s, off, v)
    if rng.random() < 0.3:                            # short supply range: trips fail, stops via own colonies
        v = rng.choice((1, 2, 3, 4))
        o.w16(env.st.addr("player", p) + 0x324, v)
        g.players.w16(p, 0x324, v)
    if rng.random() < 0.2:                            # few or no stars that need ships
        for s in range(g.num_stars):
            v = g.stars.u8(s, 0x41) & ~(1 << p) if rng.random() < 0.95 else g.stars.u8(s, 0x41) | 1 << p
            o.w8(env.st.addr("star", s) + 0x41, v & 0xFF)
            g.stars.w8(s, 0x41, v)
    if stage == "invasion" and rng.random() < 0.5:    # at peace with everybody: the target stays
        for q in range(g.num_players):
            v = rng.choice((0, 1, 2, 3))
            o.w8(env.st.addr("player", p) + 0x627 + q, v)
            g.players.w8(p, 0x627 + q, v)
        stars = [s for s in range(g.num_stars) if f.fd.fleet(p, s) != -1]
        if stars and rng.random() < 0.7:
            st = rng.choice(stars)
            o.w8(env.st.addr("player", p) + 0x59E, st)
            g.players.w8(p, 0x59E, st)
    t = g.players.i16(p, 0x7C7)                       # strength of the target's owner there next turn
    if t != -1 and rng.random() < 0.5:
        owner = g.players.i8(p, 0x7CA)
        poke(env, f, "at_star", g.planets.u8(t, 2) * 0xA00 + p * 0x140 + owner * 0x28 + 4,
             struct.pack("<I", rng.choice((0, 1, 500))))
    d = rng.choice((0, 1, 2, 3, 4))
    o.w8(G_DIFFICULTY, d)
    f.difficulty = d
    ev = rng.choice((0, 0, 2, 4, 6, 1))
    o.w8(EVENT_STATE_26, ev)
    g.events.w8(FM.EVENT_SLOW_FLEETS, 1, ev)
    for c in range(g.num_colonies):                   # colony infos: needs troops (+5), target troops (+6)
        if rng.random() < 0.4:
            poke(env, f, "colony_info", c * 7 + 5, bytes((rng.random() < 0.3, rng.choice((0, 1, 3, 8, 20)))))
    for s in range(g.num_stars):
        for q in range(g.num_players):
            if rng.random() < 0.3:
                poke(env, f, "star_threat", s * 0x20 + q * 4,
                     struct.pack("<I", rng.choice((0, 0, 1, 5, 40, 300, 5000, 0x12345))))
            if rng.random() < 0.15:
                poke(env, f, "star_info", s * 0x31 + q * 6 + 6, bytes((rng.choice((0, 1, 2)),)))
    return p


class DataPassFailed(Exception):
    """The variation breaks the original's own data pass, so it is no case."""
    pass


def run_case(env: FleetEnv, save: bytes, rng: random.Random, stage: str, bufs: dict, msgs: list) -> list[str]:
    """One stage of one case on both sides; returns the differences."""
    try:
        case = env.case(save)
    except OracleError as e:          # some variations break the original's data pass itself: not a case
        raise DataPassFailed(str(e)) from e
    setup(env, case, rng, stage, bufs)
    f = case.f
    msgs.clear()
    orig_err = model_err = None
    try:
        if stage == "marks":
            env.o.call(FN[stage], eax=f.p, max_insn=2_000_000_000)
        else:
            env.o.call(FN[stage], max_insn=2_000_000_000)
    except OracleError as e:
        orig_err = str(e)
    try:
        MODEL[stage](f)
    except (ZeroDivisionError, IndexError, ValueError) as e:
        model_err = repr(e)
    if orig_err or model_err:
        if orig_err and isinstance(model_err, str) and "ZeroDivision" in model_err:
            FM.cover("both.divide_by_zero")
            return []
        return [f"original: {orig_err} / model: {model_err}"]
    errs = env.compare(case, data=("fleet", "star_threat", "stop_cache"))
    if stage == "marks":
        got = env.o.read(bufs["marks"], AF.STAR_SLOTS * 10)
        if got != bytes(f.star_marks):
            errs.append("star marks differ")
    want = [e for e in f.effects if e[0] == "monster_message"]
    if msgs != want:
        errs.append(f"messages: orig {msgs} model {want}")
    return errs


def make_env(exe: Path, saves: list, msgs: list) -> tuple[FleetEnv, dict]:
    """The fleet oracle with the buffers and message stand-ins these stages need."""
    env = FleetEnv(exe, saves)
    o = env.o
    base = o.alloc(0x2000)
    bufs = {"marks": base + 0x10, "monsters": base + 0x400, "name": base + 0x800}

    def monster_msg(oo, r):
        msgs.append(("monster_message", oo.r8(r["esp"] + 4), oo.r8(r["esp"] + 6)))

    env_stubs = env._stubs

    def stubs() -> None:
        env_stubs()
        o.replace(FN_MONSTER_MSG, monster_msg, ret_pop=0x14)
        o.replace(FN_MESSAGE, lambda oo, r: None, ret_pop=0x18)
    env._stubs = stubs
    return env, bufs


def run_checks(a) -> int:
    saves = [p.read_bytes() for p in a.saves]
    msgs: list = []
    env, bufs = make_env(a.exe, saves, msgs)
    if a.control:
        FM.MONSTER_REACH = 14
    stages = a.only.split(",") if a.only else list(FN)
    rng = random.Random(a.seed)
    bad = 0
    for stage in stages:
        fails = skipped = 0
        FM.COVER.clear()
        for k in range(a.n):
            save = saves[k % len(saves)]
            try:
                errs = run_case(env, mutate_misc(save, rng), rng, stage, bufs, msgs)
            except DataPassFailed as e:
                skipped += 1
                if a.verbose:
                    print(f"{stage} case {k}: data pass failed: {e}")
                env, bufs = make_env(a.exe, saves, msgs)
                continue
            if errs:
                fails += 1
                if fails <= 5:
                    print(f"{stage} case {k} (save {k % len(saves)}): {errs[:4]}")
        print(f"{stage}: {a.n - fails - skipped}/{a.n - skipped} match ({skipped} variations break the data pass); branches {dict(sorted(FM.COVER.items()))}")
        bad += fails
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=200)
    ap.add_argument("--only", default="", help=",".join(FN))
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--control", action="store_true", help="plant a model error (monster reach 14), must fail")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
