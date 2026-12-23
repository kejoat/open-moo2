# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI empire building planner (#127): the original's routine 0xD10EE against `ai_planner.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_planner.py SAVE.GAM ...
        [-n 100] [--seed 1] [--exe PATH] [--control]

One case = a random variation of a save (empire kinds, treasuries, income, upkeep, technologies, treaties, design costs,
colony queues, buildings, industry, ships and their modes) plus random tables of the data and needs passes (colony
records, star counters, empire infos, needs table, ship strengths, ships en route, planet worths). The whole planner
of one empire runs in the emulator with real routines for everything it calls except: the screen update, the search
for the best colonisable planet, the hull class 5 design routine (the verified design routine of ship_design_ai.py) and
the two colony recalculations (their calls are recorded). The model gets the same answers. Compared: the colony,
ship, player and needs tables, the ship count, the recorded calls and the generator state. `--control` plants a model
error, the check must then fail. Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_buildings as B  # noqa: E402
import ai_data as D  # noqa: E402
import ai_needs as N  # noqa: E402
import ai_planner as P  # noqa: E402
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
from oracle.check_ai_buildings import mutate_can_build, random_ai_data, write_ai_data  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops, prepare  # noqa: E402
from oracle.check_economy import diff_table  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

FN_PLANNER, FRAME_UPDATE, FN_BEST_PLANET, FN_DOOM = 0xD10EE, 0xFE8BE, 0xD8C79, 0x56460
FN_COLONY_CALC, FN_PLAYER_CALCS, FN_MEMMOVE, FN_MEAN = 0xE2A70, 0xE2D72, 0x1399FF, 0xCFAE5
FN_CHOICE_U16, FN_CHOICE_I32 = 0xFE92D, 0xFE96F
FN_CHEAT, FN_REFRESH, FN_MAY_SURRENDER, FN_SURRENDER, FN_CONTEXT = 0xD5E19, 0xD5CEE, 0xE4A09, 0xE4AB3, 0xD3125
G_BASE_WORTH, G_PLANET_COUNT = 0x17B554, 0x1919A2
G_I_AI, G_P_AI, G_OUR, G_N_OUR, G_STARDATE, G_DIFFICULTY = 0x1A2234, 0x1A221C, 0x1A222C, 0x1A2238, 0x18AFD8, 0x191CB0
G_INFO, G_STRENGTHS, G_ENROUTE_H, G_WORTH = 0x1A2204, 0x1A21DC, 0x1A21D8, 0x17B558
G_COLONY_INFO, G_STAR_COUNTS, G_REFIT = 0x1A21EC, 0x1A21F8, 0x1A21C4
G_NUM_SHIPS, G_TACTICAL, G_LANG, G_ANOMALY_STATE, G_ANOMALY_STAR = 0x191994, 0x191CB4, 0x191CAE, 0x192C86, 0x192C88
NAME_COLONY, NAME_TRANSPORT = 0x174FEE, 0x17504E
RNG_STATE = 0x1B1E34
COVER: dict[str, int] = {}


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


def mutate_planner(save: bytes, rng: random.Random, target: int) -> bytes:
    """`mutate_can_build` plus what the planner reads: finances, gates, design costs, queues, ships."""
    b = bytearray(mutate_can_build(save, rng))
    g = E.Game.from_save(bytes(b))
    live = list(E.live_colonies(g))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + 0x28] = rng.choice((0, 1, 2, 2, 3, 4, 5, 6, 100))
        b[po + 0x816] = rng.random() < 0.25
        put(b, po + 0x32, "i", rng.choice((-500, 0, 40, 51, 1499, 1500, 3000, 90000, 5_000_000)))
        put(b, po + 0xB2, "h", rng.choice((-300, -5, -1, 0, 5, 6, 64, 700, 4000)))
        put(b, po + 0xB4, "i", rng.choice((-100, 0, 20, 500, 3000, 100000)))
        put(b, po + 0x3A, "h", rng.choice((-3, 0, 5, 10)))
        put(b, po + 0x3C, "h", rng.choice((-3, 0, 5, 10, 400)))
        for off in (P.T_OUTPOST, P.T_COLONY_SHIP, P.T_FREIGHT, P.T_TRANSPORT, P.T_GROUND_A, P.T_GROUND_B,
                    P.T_GROUND_C, P.T_BIG_A, P.T_BIG_B):
            b[po + off] = rng.choice((3, 3, 3, 0, 1))
        put(b, po + 0x324, "h", rng.choice((0, 3, 3, 5)))
        b[po + 0x5A0] = rng.choice((0, 1, 1, 1))
        for slot in range(6):
            put(b, po + P.P_DESIGN0 + 99 * slot + 0x5E, "h",
                rng.choice((0, 1, 20, 100, 400, 1500, 5000, 32767, -5)))
        for r in range(g.num_players):
            b[po + 0x584 + r] = rng.random() < 0.6
            b[po + 0x627 + r] = rng.choice((0, 1, 3, 4, 5, 6, 7))
    for c in live:
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        if rng.random() < 0.6:
            b[co] = target
        b[co + 6] = rng.choice((0, 0, 0, 0, 0, 0, 1))
        b[co + 0x141] = rng.choice((0, 1, 1))
        b[co + 0x14C] = rng.choice((0, 1))
        for k in range(7):
            q = rng.choice((0xFFFF, 0xFFFF, 0xFFFF, 0xFFFD, 0xFFFE, 0xFFF6, 5, 0x16, 0xFFDA, 0xFFF9, 0xFFFA, 0xFFFC,
                            0xFFF1, 0xFF9C - rng.randrange(40)) if k else
                           (0xFFFF, 0xFFFF, 0xFFFF, 0xFFFD, 0xFFFD, 0xFFFE, 0xFFFE, 5, 0xFFF9, 0xFFFC, 0xFF9C - rng.randrange(40)))
            put(b, co + 0x115 + 2 * k, "H", q)
            if k == 0 and 0xFF00 <= q < 0xFF9D:
                s = 0xFFFF - q - 99
                if 0 <= s < g.num_ships:
                    b[E.SHIP_OFF + s * E.SHIP_SIZE + 0x64] = rng.choice((0, 1, 4, 6))
                    b[E.SHIP_OFF + s * E.SHIP_SIZE + 0x11] = rng.choice((0, 0, 1, 2, 3))
    for i in range(g.num_ships + 4):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if i >= g.num_ships and rng.random() < 0.5:
            b[so + 0x63] = target
        if rng.random() < 0.15 and i < g.num_ships:
            b[so + 0x64] = 5
            b[so + 0x63] = target if rng.random() < 0.7 else rng.randrange(g.num_players)
        if i >= g.num_ships:
            continue
        if rng.random() < 0.2:
            b[so + 0x11] = rng.choice((0, 1, 2, 3))
    return bytes(b)


def random_needs(rng: random.Random) -> bytearray:
    """A random needs block."""
    m = bytearray(N.END - N.BASE)

    def w8(a, v):
        m[a - N.BASE] = v & 0xFF

    def w32(a, v):
        struct.pack_into("<I", m, a - N.BASE, v & 0xFFFFFFFF)

    for p in range(8):
        w8(N.A_COLONY_SHIPS + 3 * p, rng.choice((0, 0, 1, 2)))
        w8(N.A_WANTED_FREIGHT + p, rng.choice((0, 0, 1, 2, 5, 12, 255)))
        w8(N.A_TRANSPORTS + 2 * p, rng.choice((0, 1, 4)))
        w8(N.A_TRANSPORTS + 2 * p + 1, rng.choice((0, 0, 1, 3, 9)))
        w8(N.A_SPIES + 2 * p, rng.choice((0, 1, 4)))
        w8(N.A_SPIES + 2 * p + 1, rng.choice((0, 0, 1, 3, 9)))
        w32(N.A_SHIP + 0x38 * p + 0x24, rng.choice((0, 1, 2, 3, 4, 5, 5, 6, 9)))
        w32(N.A_STRENGTH + 12 * p, rng.choice((0, 0, 1, 100, 5000, 100000)))
        w32(N.A_STRENGTH + 12 * p + 8, rng.choice((-500, -1, 0, 1, 9, 10, 50, 300, 5000, 70000)))
    return m


def random_info(rng: random.Random) -> bytes:
    """Random per-empire info records."""
    d = bytearray(8 * 0x3A)
    for p in range(8):
        for off in (0, 2, 4, 6, 8, 0xA, 0xC):
            put(d, p * 0x3A + off, "h", rng.choice((0, 0, 1, 2, 5, 9, 20, -2, 60)))
        for k in range(8):
            d[p * 0x3A + 0xE + k] = rng.random() < 0.5
    return bytes(d)


def doom_record(seed: int, index: int) -> bytes:
    """A random ship design that stands in for the design AI."""
    r = random.Random(seed * 1000 + index)
    d = bytearray(r.getrandbits(8) for _ in range(99))
    struct.pack_into("<h", d, 0x5E, r.choice((0, 0, 3, 40, 300, 3000, 31000)))
    return bytes(d)


def cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool, mem: dict) -> list[str]:
    """Compares the planner for single colonies."""
    errs = []
    rules = S.read_rules()
    for k in range(n_cases + 1):
        g0 = E.Game.from_save(base)
        target = rng.randrange(g0.num_players)
        save = base if k == 0 else mutate_planner(base, rng, target)
        g = prepare(o, st, save, run_step=False)
        o.call(0xE2B31, max_insn=80_000_000)
        for name, t in (("colony", g.colonies), ("player", g.players), ("planet", g.planets), ("star", g.stars),
                        ("ship", g.ships)):
            t.data[:] = st.read_table(name)
        owners = sorted({g.colonies.i8(c, 0) for c in E.live_colonies(g) if 0 <= g.colonies.i8(c, 0) < 8})
        if not owners:
            continue
        p = target if target in owners and rng.random() < 0.85 else rng.choice(owners)
        for c in E.live_colonies(g):                       # industry values around the planner's thresholds
            if rng.random() < 0.6:
                g.colonies.w16(c, 0xE9, rng.choice((0, 5, 12, 13, 14, 15, 19, 20, 25, 60, 200)))
        st.write_table("colony", bytes(g.colonies.data))
        # random pass tables, identical on both sides
        ai = random_ai_data(g, rng)
        write_ai_data(o, mem["rec"], mem["counts"], g, ai)
        info = random_info(rng)
        strengths = b"".join(struct.pack("<H", rng.choice((0, 0, 1, 7, 40, 300, 2000, 30000))) for _ in range(500 * 8))
        enroute = bytes(int(rng.random() < 0.35) for _ in range(72 * 10))
        worth = b"".join(struct.pack("<H", rng.choice((0, 5, 100, 900, 4000, 30000, 65535, rng.randrange(65536))))
                         for _ in range(8 * 360))
        needs = random_needs(rng)
        o.write(mem["info"], info)
        o.write(mem["strengths"], strengths)
        o.write(mem["enroute"], enroute)
        o.write(mem["worth"], worth)
        o.write(N.BASE, bytes(needs))
        o.w8(G_TACTICAL, 0)
        anomaly = (rng.choice((0, 0, 2, 4, 6, 3)), rng.randrange(max(1, g.num_stars)))
        o.w8(G_ANOMALY_STATE, anomaly[0])
        o.w16(G_ANOMALY_STAR, anomaly[1])
        lang = o.r8(G_LANG)
        colony_name = o.read(NAME_COLONY + 16 * lang, 16)
        transport_name = o.read(NAME_TRANSPORT + 16 * lang, 16)
        # the best planet: often one at a star of the empire's colonies
        mine = [c for c in E.live_colonies(g) if g.colonies.i8(c, 0) == p]
        stars = {g.star_of(c) for c in mine}
        at_star = [pl for pl in range(g.planets.count) if g.planets.u8(pl, 2) in stars]
        best = rng.choice([-1, rng.randrange(360), rng.randrange(360)] + at_star * 3 if at_star else [-1, rng.randrange(360)])
        seed = rng.getrandbits(32)
        o.w32(RNG_STATE, seed)
        g.rng.state = seed
        mem["calls_o"].clear()
        mem["trace_o"].clear()
        calls_m: list = []
        mem["doom_n"] = 0
        mem["stats"] = {}
        mem["doom_seed"] = seed
        mem["best"] = best
        doom_n = [0]

        pi = P.PlannerInputs(ai=ai, info=N.AiInfo(info), nm=N.NeedsMem(), strengths=strengths, enroute_human=enroute,
                             planet_worth=worth, anomaly=anomaly, tactical_flag=0,
                             lookups=S.World(rules, g.players.data).lookups(), design_rules=rules,
                             colony_name=colony_name, transport_name=transport_name)
        pi.nm.m[:] = needs

        def doom_m(pp: int, buf: bytearray) -> None:
            buf[:] = doom_record(seed, doom_n[0])
            doom_n[0] += 1

        hooks = P.Hooks(best_planet=lambda pp: best, doom_design=doom_m,
                        colony_calc=lambda c: calls_m.append(("cc", c)),
                        player_calcs=lambda pp: calls_m.append(("pc", pp)), stats=mem["stats"])
        o.call(FN_PLANNER, eax=p, max_insn=400_000_000)
        P.plan_empire(g, pi, hooks, p)
        if control == "table":
            g.colonies.w16(0, 0x115, g.colonies.u16(0, 0x115) ^ 1)
        e = []
        for name, size, model_t in (("colony", E.COLONY_SIZE, g.colonies), ("ship", E.SHIP_SIZE, g.ships),
                                    ("player", E.PLAYER_SIZE, g.players)):
            e += diff_table(name, size, st.read_table(name), bytes(model_t.data))[:4]
        got_needs = o.read(N.BASE, N.END - N.BASE)
        if got_needs != bytes(pi.nm.m):
            i = next(i for i in range(len(got_needs)) if got_needs[i] != pi.nm.m[i])
            e.append(f"needs differ at {N.BASE + i:#x}: orig {got_needs[i]:#x} model {pi.nm.m[i]:#x}")
        if o.r16(G_NUM_SHIPS) != g.num_ships:
            e.append(f"ship count orig {o.r16(G_NUM_SHIPS)} model {g.num_ships}")
        if mem["trace_o"] != [(a, b) for a, b in hooks.trace]:
            e.append(f"draw weights orig {mem['trace_o']} model {hooks.trace}")
        if mem["calls_o"] != calls_m:
            e.append(f"calls orig {mem['calls_o']} model {calls_m}")
        if o.r32(RNG_STATE) != g.rng.state:
            e.append(f"rng orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
        if mem["doom_n"] != doom_n[0]:
            e.append(f"doom design calls orig {mem['doom_n']} model {doom_n[0]}")
        cover(mem, g, st, calls_m, pi)
        if e:
            e.sort(key=lambda x: x.startswith(("colony", "ship", "player")))
            errs.append(f"case {k} empire {p} model {mem['stats']}: " + "; ".join(e[:4]))
    return errs


def refit_cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool, mem: dict) -> list[str]:
    """The design refresh of queued warships (0xD5CEE) and the ship upgrade cheat (0xD5E19) with random refit lists."""
    errs = []
    for k in range(n_cases + 1):
        g0 = E.Game.from_save(base)
        target = rng.randrange(g0.num_players)
        save = base if k == 0 else mutate_planner(base, rng, target)
        g = prepare(o, st, save, run_step=False)
        o.call(0xE2B31, max_insn=80_000_000)
        for name, t in (("colony", g.colonies), ("player", g.players), ("planet", g.planets), ("star", g.stars),
                        ("ship", g.ships)):
            t.data[:] = st.read_table(name)
        mine = [c for c in E.live_colonies(g) if g.colonies.i8(c, 0) == target]
        if not mine:
            continue
        p = target
        for i in range(g.num_ships):                                  # hull classes and kinds of the queued ships
            g.ships.w8(i, 0x10, rng.choice((0, 1, 2, 3, 4, 5, 5)))
            g.ships.w8(i, 0x11, rng.choice((0, 0, 0, 1)))
            g.ships.w16(i, 0x65, rng.randrange(g.num_stars))
        st.write_table("ship", bytes(g.ships.data))
        for c in mine:                                                # some queue heads hold ships
            if g.num_ships and rng.random() < 0.5:
                g.colonies.w16(c, 0x115, -(rng.randrange(g.num_ships) + 100))
        st.write_table("colony", bytes(g.colonies.data))
        info = random_info(rng)
        enroute = bytes(int(rng.random() < 0.3) for _ in range(72 * 10))
        o.write(mem["info"], info)
        o.write(mem["enroute"], enroute)
        for sidx in range(g.num_stars):                               # star masks of empires with colonies there
            g.stars.w8(sidx, 0x38, rng.choice((0, 1 << p, 1 << p, rng.getrandbits(8))))
        st.write_table("star", bytes(g.stars.data))
        stardate = rng.choice((0x88DB, 0x88DC, 0x8000, 40000, 50000))
        difficulty = rng.randrange(5)
        o.w32(G_STARDATE, stardate)
        o.w8(G_DIFFICULTY, difficulty)
        n = rng.choice((0, 1, 2, 3, 5, 8, 12))
        refit = bytearray(P.REFIT_SIZE)
        struct.pack_into("<h", refit, 0, n)
        for i in range(n + 2):
            struct.pack_into("<hi", refit, 2 + 6 * i, rng.randrange(max(1, g.num_ships)) if g.num_ships else 0,
                             rng.choice((-3, 0, 1, 20, 300, 5000, 100000, rng.randrange(1, 900))))
        o.write(o.r32(G_REFIT) + p * P.REFIT_SIZE, bytes(refit))
        o.w16(G_I_AI, p)
        o.w32(G_P_AI, st.addr("player", p))
        our = [c for c in mine if rng.random() < 0.8]
        our_buf = b"".join(bytes([c]) + bytes(12) for c in our)
        o.write(mem["our"], our_buf)
        o.w32(G_OUR, mem["our"])
        o.w16(G_N_OUR, len(our))
        seed = rng.getrandbits(32)
        o.w32(RNG_STATE, seed)
        g.rng.state = seed
        mem["doom_n"] = 0
        mem["doom_seed"] = seed
        doom_n = [0]

        def doom_m(pp: int, buf: bytearray) -> None:
            buf[:] = doom_record(seed, doom_n[0])
            doom_n[0] += 1

        pi = P.PlannerInputs(ai=B.AiData(), info=N.AiInfo(info), nm=N.NeedsMem(), strengths=b"", enroute_human=enroute,
                             planet_worth=b"")
        hooks = P.Hooks(doom_design=doom_m)
        o.call(FN_REFRESH, max_insn=50_000_000)
        before = bytes(g.ships.data)
        P.refresh_queued_designs(g, hooks, p, our)
        COVER["refresh ships changed"] = COVER.get("refresh ships changed", 0) + sum(
            before[i * E.SHIP_SIZE:(i + 1) * E.SHIP_SIZE] != bytes(g.ships.data[i * E.SHIP_SIZE:(i + 1) * E.SHIP_SIZE])
            for i in range(g.num_ships))
        o.call(FN_CHEAT, max_insn=50_000_000)
        P.upgrade_cheat(g, pi, hooks, p, refit, stardate, difficulty)
        if control == "table":
            refit[3] ^= 1
        e = diff_table("ship", E.SHIP_SIZE, st.read_table("ship"), bytes(g.ships.data))[:4]
        got = o.read(o.r32(G_REFIT) + p * P.REFIT_SIZE, P.REFIT_SIZE)
        if got != bytes(refit):
            i = next(i for i in range(len(got)) if got[i] != refit[i])
            e.append(f"refit list differs at +{i:#x}: orig {got[i]:#x} model {refit[i]:#x}")
        if o.r32(RNG_STATE) != g.rng.state:
            e.append(f"rng orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
        if mem["doom_n"] != doom_n[0]:
            e.append(f"doom design calls orig {mem['doom_n']} model {doom_n[0]}")
        n_after = struct.unpack_from("<h", refit, 0)[0]
        COVER["refit entries used"] = COVER.get("refit entries used", 0) + (n - n_after if n_after < n else 0)
        COVER["refit cases with list"] = COVER.get("refit cases with list", 0) + int(n > 0 and stardate > 0x88DB)
        if e:
            e.sort(key=lambda x: x.startswith("ship"))
            errs.append(f"refit case {k} empire {p}: " + "; ".join(e[:4]))
    return errs


def mutate_surrender(save: bytes, rng: random.Random) -> bytes:
    """`mutate_planner` plus the star bytes and player bytes the surrender step reads."""
    b = bytearray(mutate_planner(save, rng, 0))
    g = E.Game.from_save(bytes(b))
    n = g.num_players
    for s in range(g.num_stars):
        so = E.STAR_OFF + s * E.STAR_SIZE
        b[so + 0x38] = rng.choice((0, 0, rng.getrandbits(8), rng.getrandbits(8), 0xFF))
        b[so + 0x33] = rng.getrandbits(8) if rng.random() < 0.5 else 0
        for k in range(9):
            b[so + 0x1F + k] = rng.choice((0, 0, 0, rng.getrandbits(8)))
        b[so + 0x29] = rng.choice((0xFF, 0xFF, rng.randrange(max(1, g.num_stars))))
        for e in range(n):
            b[so + 0x67 + e] = rng.choice((0xFF, 0xFF, 0xFF, rng.randrange(n), rng.randrange(n), 8 + rng.randrange(n)))
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        put(b, po + 0x324, "h", rng.choice((0, 1, 2, 3, 3, 5, 8)))
        put(b, po + 0x29, "h", rng.choice((-1, rng.randrange(g.planets.count))))
        for e in range(n):
            b[po + 0x627 + e] = rng.choice((0, 1, 2, 2, 3, 4, 6))
    return bytes(b)


def surrender_cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool,
                    mem: dict) -> list[str]:
    """The surrender test 0xE4A09 (with the range routines) and the hand-over 0xE4AB3 on random star tables."""
    errs = []
    for k in range(n_cases + 1):
        g = prepare(o, st, base if k == 0 else mutate_surrender(base, rng), run_step=False)
        for name, t in (("player", g.players), ("planet", g.planets), ("star", g.stars)):
            t.data[:] = st.read_table(name)
        star0 = bytes(g.stars.data)
        for _ in range(30):
            s, p, other = rng.randrange(g.num_stars), rng.randrange(g.num_players), rng.randrange(g.num_players)
            got = o.call(FN_MAY_SURRENDER, eax=s, edx=p, ebx=other, max_insn=5_000_000).eax & 0xFF
            want = int(D.may_surrender_star(g, s, p, other))
            if control == "table" and want:
                want = 0
            COVER[f"may surrender {want}"] = COVER.get(f"may surrender {want}", 0) + 1
            o.call(FN_SURRENDER, eax=s, edx=p, ebx=other, max_insn=5_000_000)
            D.surrender_star(g, s, p, other)
            e = []
            if got != want:
                e.append(f"may surrender star {s} p {p} other {other}: orig {got} model {want}")
            e += diff_table("star", E.STAR_SIZE, st.read_table("star"), bytes(g.stars.data))[:2]
            if e:
                errs.append(f"surrender case {k}: " + "; ".join(e))
            st.write_table("star", star0)
            g.stars.data[:] = star0
    return errs


def worth_cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool,
                mem: dict) -> list[str]:
    """The planet worth in its neighbourhood (0xD3125) from random base worths."""
    errs = []
    base_buf = o.alloc(8 * 0x2D0 + 16)
    o.w32(G_BASE_WORTH, base_buf)
    for k in range(n_cases + 1):
        g = prepare(o, st, base if k == 0 else mutate_planner(base, rng, rng.randrange(8)), run_step=False)
        for name, t in (("colony", g.colonies), ("planet", g.planets), ("star", g.stars)):
            t.data[:] = st.read_table(name)
        pc = o.r16(G_PLANET_COUNT)
        vals = (0, 0, 0, 1, 7, 50, 400, 3000, 65535)
        basev = b"".join(struct.pack("<H", rng.choice(vals) if rng.random() < 0.7 else rng.randrange(65536))
                         for _ in range(8 * 360))
        o.write(base_buf, basev)
        o.write(mem["worth"], bytes(8 * 0x2D0))
        o.call(FN_CONTEXT, max_insn=50_000_000)
        want = D.neighbourhood_planet_worth(g, basev, pc)
        if control == "table":
            want[0] ^= 1
        got = o.read(mem["worth"], 8 * 0x2D0)
        if got != bytes(want):
            i = next(i for i in range(len(got)) if got[i] != want[i])
            errs.append(f"worth case {k}: differs at player {i // 0x2D0} planet {(i % 0x2D0) // 2}: orig "
                        f"{struct.unpack_from('<H', got, i & ~1)[0]} model {struct.unpack_from('<H', bytes(want), i & ~1)[0]}")
        COVER["worth values > 0"] = COVER.get("worth values > 0", 0) + sum(1 for i in range(0, 8 * 0x2D0, 2) if got[i] | got[i + 1])
    return errs


def cover(mem: dict, g: "E.Game", st: SaveState, calls: list, pi) -> None:
    """Count what the cases reached (read from the model's final state)."""
    for c in range(g.num_colonies):
        q = g.colonies.i16(c, 0x115)
        if g.colonies.i8(c, 0) == -1:
            continue
        key = (f"queue {q & 0xFFFF:#x}" if q >= -99 and (q & 0xFFFF) in (0x28, 8, 0x29, 0x1A, 0x1B, 0x1C, 0x18, 0x17, 0xB, 0x16,
                                                                          0xFFF1, 0xFFF9, 0xFFDB, 0xFFDA) else
               "queued ship" if q < -99 else None)
        if key:
            COVER[key] = COVER.get(key, 0) + 1
    for c in calls:
        COVER[c[0]] = COVER.get(c[0], 0) + 1
    for k, v in mem["stats"].items():
        COVER[k] = COVER.get(k, 0) + v


def run_checks(a) -> int:
    o = Oracle.from_exe(str(a.exe))
    patch_segment_ops(o)
    mem: dict = {"calls_o": [], "trace_o": []}
    mem_state: dict = {}

    def best_planet(oo, r):
        return mem["best"] & 0xFFFFFFFF

    def doom(oo, r):
        oo.write(r["edx"], doom_record(mem["doom_seed"], mem["doom_n"]))
        mem["doom_n"] += 1

    # every hook is registered (and removed) before the first run: translated blocks ignore later hooks
    def choice(width: int, name: str):
        """The weighted choice routines, re-done in Python so the weight arrays can be compared (both are verified
        routines: sum, rnd(sum), first entry not below the rest)."""
        def fn(oo, r):
            n = r["edx"] & 0xFFFF
            w = list(struct.unpack_from("<" + ("H" if width == 2 else "I") * n, oo.read(r["eax"], width * n)))
            mem["trace_o"].append((name, w))
            total = sum(w) & 0xFFFFFFFF
            if total == 0:
                return 0xFFFFFFFF
            rg = Moo2Rng(oo.r32(RNG_STATE))
            x, i = rg.rnd(total), 0
            while w[i] < x:
                x -= w[i]
                i += 1
            oo.w32(RNG_STATE, rg.state)
            return i
        return fn

    hooks = ((FN_CHOICE_U16, choice(2, "nine")), (FN_CHOICE_I32, choice(4, "six")), (FRAME_UPDATE, lambda oo, r: None), (FN_BEST_PLANET, best_planet), (FN_DOOM, doom),
             (FN_COLONY_CALC, lambda oo, r: mem["calls_o"].append(("cc", r["eax"] & 0xFFFF)) or None),
             (FN_PLAYER_CALCS, lambda oo, r: mem["calls_o"].append(("pc", r["eax"] & 0xFFFF)) or None),
             (FN_MEMMOVE, lambda oo, r: oo.write(r["eax"], oo.read(r["edx"], r["ebx"]))))
    for addr, fn in hooks:
        o.replace(addr, fn)
    P.QUIRKS["cost_at_colony_zero"] = a.control != "cost"
    P.QUIRKS["record_by_position"] = a.control != "record"
    rng = random.Random(a.seed)
    saves = [p.read_bytes() for p in a.saves]
    st = SaveState(o, saves[0])
    o._heap = st.nebula + 0x10000
    mem["info"] = o.alloc(8 * 0x3A + 16)
    mem["strengths"] = o.alloc(500 * 16 + 16)
    mem["enroute"] = o.alloc(72 * 10 + 16)
    mem["worth"] = o.alloc(8 * 0x2D0 + 16)
    mem["rec"] = o.alloc(E.COLONY_SLOTS * 7 + 16)
    mem["counts"] = o.alloc(E.STAR_SLOTS * 0x31 + 16)
    for g_addr, key in ((G_INFO, "info"), (G_STRENGTHS, "strengths"), (G_ENROUTE_H, "enroute"), (G_WORTH, "worth"),
                        (G_COLONY_INFO, "rec"), (G_STAR_COUNTS, "counts")):
        o.w32(g_addr, mem[key])
    o.w32(G_REFIT, o.alloc(8 * 0xBBA + 16))
    mem["our"] = o.alloc(250 * 13 + 16)
    only = set(a.only.split(",")) if a.only else {"planner", "refit", "surrender", "worth"}
    errs: list[str] = []
    for name, fn in (("planner", cases), ("refit", refit_cases), ("surrender", surrender_cases), ("worth", worth_cases)):
        if name not in only:
            continue
        e = []
        for sv in saves:
            e += fn(o, st, sv, rng, a.n, a.control, mem)
        print(f"{name}: {(a.n + 1) * len(saves)} cases, {len(e)} mismatching")
        errs += e
    print("  coverage (colonies in the final state / calls):", ", ".join(f"{k} {v}" for k, v in sorted(COVER.items())))
    for e in errs[:8]:
        print("   ", e[:400])
    return 1 if errs else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=100)
    ap.add_argument("--only", default="", help="planner,refit,surrender,worth")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", choices=("table", "cost", "record"), nargs="?", const="table",
                    help="plant a model error: a changed table byte, the first-colony cost quirk off, the list-position record quirk off")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
