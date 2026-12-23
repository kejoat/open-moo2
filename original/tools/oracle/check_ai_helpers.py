# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI helper routines (#147): ship strength, planet worths, travel turns, stage weights, refit
desirability and the AI tech table against the original running in the emulator.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_helpers.py SAVE.GAM ...
        [--only uncolonized,colony,proximity,base,...] [-n 100] [--seed 1] [--exe PATH] [--control]

Each stage pokes a random variation of a real save into the emulator (and the model), runs the original routine and the
model on the same inputs and compares the answer and everything the routine writes (tables, generator state). Stage
names are listed in `STAGES`. `--control` plants a model error per stage; the check must then fail. Exit 0 only if every
case matches.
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
import ai_tech as T  # noqa: E402
import ai_power as PW  # noqa: E402
import ai_stage as ST  # noqa: E402
import ai_travel as V  # noqa: E402
import movement as M  # noqa: E402
import ai_worth as W  # noqa: E402
import combat_rules  # noqa: E402
import ship_design as S  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_ai_buildings import random_ai_data, write_ai_data  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops, prepare  # noqa: E402
from oracle.check_ai_planner import mutate_planner  # noqa: E402
from oracle.check_economy import diff_table  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

G_DIFFICULTY, G_COLONY_INFO, G_STAR_COUNTS = 0x191CB0, 0x1A21EC, 0x1A21F8
G_RANGE_EXT, G_RANGE, G_BASE_WORTH, G_PLANET_COUNT = 0x1A2200, 0x1A2214, 0x17B554, 0x1919A2
FRAME_UPDATE = 0xFE8BE
FN_TURNS, FN_STOP_TURNS, G_TURNS, G_STOP_CACHE, NEB_COUNT, GRID_TBL = 0xFFBD6, 0xD3576, 0x1A21E8, 0x1A21B8, 0x191F0D, 0x1882A4
FN_VS_SHIPS, FN_IN_NEBULA, FN_VS_PLANET, G_TACTICAL = 0x5EF17, 0x5EF09, 0x5F379, 0x191CB4
FN_STAGE, G_STAR_STAGE, G_BASE_STAGE = 0xDBE84, 0x1A21E0, 0x1A2210
FN_RATINGS, FN_REFIT, FN_BEST_PLANET, G_AITECH, RNG_STATE = 0xDC47C, 0xD33D1, 0xD8C79, 0x1A21D0, 0x1B1E34
FN_UNCOLONIZED, FN_COLONY_WORTH, FN_PROXIMITY, FN_BASE = 0xD27A7, 0xD2CAE, 0xD2AEA, 0xD302E
CACHE_KEYS = (0x17B568, 0x17B56D, 0x17B572)       # colony pointers of the three production caches (0 = invalid)
COVER: dict[str, int] = {}


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


def bump(key: str, n: int = 1) -> None:
    """Counts coverage."""
    COVER[key] = COVER.get(key, 0) + n


def mutate_worth(save: bytes, rng: random.Random) -> bytes:
    """`mutate_planner` plus the planet, colony and player bytes the worth routines read."""
    n_players = E.Game.from_save(save).num_players
    b = bytearray(mutate_planner(save, rng, rng.randrange(n_players)))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for off in (0x11A, 0x134, 0x19A, 0x16B, 0x11C, 0x8AB, 0x8AC, 0x8A9, 0x8AA, 0x8B0, 0x8B1):
            b[po + off] = rng.choice((0, 3, 3, 1)) if off < 0x200 else int(rng.random() < 0.4)
        b[po + 0x8A0] = rng.choice((0, 0x32, 100, 0xCE))
        for off in (0x8A1, 0x8A2, 0x8A3):
            b[po + off] = rng.choice((0, 1, 2, 0xFF, 0xFE, 3, 0x7F))
        b[po + E.P_GOVERNMENT] = rng.randrange(8)
        put(b, po + 0x324, "h", rng.choice((1, 2, 3, 4, 6, 9, 12)))
    for k in range(g.planets.count):
        po = E.PLANET_OFF + k * E.PLANET_SIZE
        b[po + 4] = rng.choice((3, 3, 3, 1, 0))
        b[po + 5] = rng.randrange(5)
        b[po + 6] = rng.randrange(4)
        b[po + 8] = rng.randrange(10)
        b[po + 0xA] = rng.randrange(5)
        b[po + 0xB] = rng.choice((0, 0, 1, 2, 3, 4, 5, 8))
        b[po + 0xF] = rng.choice((0, 0, 1, 4, 5, 10, 11, rng.randrange(14)))
    for c in E.live_colonies(g):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        b[co + 6] = rng.choice((0, 0, 0, 1))
        b[co + 0x14F] = rng.choice((0, 1))
        b[co + 0x13F] = rng.choice((0, 1))
        b[co + 0xDD] = rng.choice((0, 1, 2, 3, 9))
        b[co + 0xDE] = rng.choice((0, 1, 3, 8, 20))
        b[co + 0xDF] = rng.choice((0, 1, 3, 8, 20))
        b[co + 0xE2] = rng.randrange(10)
        b[co + 0x0A] = rng.choice((1, 2, 3, 5, 8, 12, 20))
    for s in range(g.num_stars):
        so = E.STAR_OFF + s * E.STAR_SIZE
        b[so + 0x16] = rng.choice((0, 1, 2, 3, 4, 5, 6))
        b[so + 0x38] = rng.choice((b[so + 0x38], rng.getrandbits(8), 0))
        b[so + 0x29] = rng.choice((0xFF, 0xFF, 0xFF, rng.randrange(g.num_stars)))
    return bytes(b)


def worth_ai_data(g: "E.Game", rng: random.Random) -> B.AiData:
    """Random data pass tables with the counter the proximity worth divides by never 0."""
    ai = random_ai_data(g, rng)
    for key, rec in list(ai.star_counts.items()):
        r = bytearray(rec)
        r[4] = rng.choice((1, 1, 2, 3, 5, 40))
        ai.star_counts[key] = bytes(r)
    for c, rec in list(ai.colony.items()):
        r = bytearray(rec)
        r[0] = rng.randrange(g.num_players)              # the dominant empire of a colony
        ai.colony[c] = bytes(r)
    return ai


class Env:
    """The emulator with the hooks every stage needs and the buffers shared by the stages."""

    def __init__(self, exe: Path, saves: list[Path]) -> None:
        self.o = Oracle.from_exe(str(exe))
        patch_segment_ops(self.o)
        self.o.replace(FRAME_UPDATE, lambda oo, r: None)
        self.saves = [p.read_bytes() for p in saves]
        self.st = SaveState(self.o, self.saves[0])
        self.o._heap = self.st.nebula + 0x10000
        self.rec = self.o.alloc(E.COLONY_SLOTS * 7 + 16)
        self.counts = self.o.alloc(E.STAR_SLOTS * 0x31 + 16)
        self.o.w32(G_COLONY_INFO, self.rec)
        self.o.w32(G_STAR_COUNTS, self.counts)
        self.base_buf = self.o.alloc(8 * 0x2D0 + 16)
        self.o.w32(G_BASE_WORTH, self.base_buf)
        self.ext = self.o.alloc(E.STAR_SLOTS + 16)
        self.o.w32(G_RANGE_EXT, self.ext)


def load_case(env: Env, save: bytes, rng: random.Random):
    """Loads a save with random AI data into the emulator and the model."""
    g = prepare(env.o, env.st, save, run_step=False)
    ai = worth_ai_data(g, rng)
    write_ai_data(env.o, env.rec, env.counts, g, ai)
    difficulty = rng.randrange(5)
    env.o.w8(G_DIFFICULTY, difficulty)
    for a in CACHE_KEYS:
        env.o.w32(a, 0)
    return g, ai, difficulty


def stage_uncolonized(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: worth of an uncolonised planet."""
    errs, o = [], env.o
    for k in range(n + 1):
        g, _, _ = load_case(env, env.saves[k % len(env.saves)] if k == 0 else mutate_worth(env.saves[k % len(env.saves)], rng), rng)
        for _ in range(40):
            planet, p = rng.randrange(g.planets.count), rng.randrange(g.num_players)
            got = o.call(FN_UNCOLONIZED, eax=env.st.addr("planet", planet), edx=env.st.addr("player", p), max_insn=2_000_000).eax
            want = W.uncolonized_worth(g, planet, p) & 0xFFFFFFFF
            if control == "table" and want:
                want ^= 1
            bump("uncolonized worth > 0", int(want > 0))
            bump("uncolonized free planets", int(g.planets.u8(planet, 4) == 3))
            if got != want:
                errs.append(f"uncolonized case {k} planet {planet} empire {p}: orig {got:#x} model {want:#x}")
    return errs


def stage_colony(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: worth of a colony."""
    errs, o = [], env.o
    for k in range(n + 1):
        g, ai, diff = load_case(env, env.saves[k % len(env.saves)] if k == 0 else mutate_worth(env.saves[k % len(env.saves)], rng), rng)
        live = list(E.live_colonies(g))
        for _ in range(40):
            if not live:
                break
            c, p = rng.choice(live), rng.randrange(g.num_players)
            for a in CACHE_KEYS:
                o.w32(a, 0)
            got = o.call(FN_COLONY_WORTH, eax=env.st.addr("colony", c), edx=env.st.addr("player", p), max_insn=5_000_000).eax
            want = W.colony_worth(g, ai, c, p, diff) & 0xFFFFFFFF
            if control == "table" and want:
                want ^= 1
            bump("colony worth > 0", int(want > 0))
            bump("colony worth of the owner", int(g.colonies.i8(c, 0) == p))
            if got != want:
                errs.append(f"colony case {k} colony {c} empire {p} difficulty {diff}: orig {got:#x} model {want:#x}")
    return errs


def stage_proximity(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: how close a planet is to an empire."""
    errs, o = [], env.o
    for k in range(n + 1):
        g, ai, diff = load_case(env, env.saves[k % len(env.saves)] if k == 0 else mutate_worth(env.saves[k % len(env.saves)], rng), rng)
        live = list(E.live_colonies(g))
        for _ in range(40):
            if not live:
                break
            c, p = rng.choice(live), rng.randrange(g.num_players)
            got = o.call(FN_PROXIMITY, eax=env.st.addr("colony", c), edx=env.st.addr("player", p), max_insn=5_000_000).eax
            want = W.proximity_worth(g, ai, c, p, diff) & 0xFFFFFFFF
            if control == "table" and want:
                want ^= 1
            bump("proximity worth > 0", int(want > 0))
            if got != want:
                errs.append(f"proximity case {k} colony {c} empire {p} difficulty {diff}: orig {got:#x} model {want:#x}")
    return errs


def stage_base(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: the base worth table."""
    errs, o = [], env.o
    for k in range(n + 1):
        g, ai, diff = load_case(env, env.saves[k % len(env.saves)] if k == 0 else mutate_worth(env.saves[k % len(env.saves)], rng), rng)
        ext = bytes(rng.choice((0, 0xFF, rng.getrandbits(8))) for _ in range(E.STAR_SLOTS))
        o.write(env.ext, ext)
        o.write(env.base_buf, bytes([0xAA]) * (8 * 0x2D0))
        pc = o.r16(G_PLANET_COUNT)
        o.call(FN_BASE, max_insn=200_000_000)
        want = W.base_planet_values(g, ai, ext, diff, pc)
        if control == "table":
            want[0] ^= 1
        got = o.read(env.base_buf, 8 * 0x2D0)
        bump("base table values > 0", sum(1 for i in range(0, len(got), 2) if got[i] | got[i + 1]))
        if got != bytes(want):
            i = next(i for i in range(len(got)) if got[i] != want[i])
            errs.append(f"base case {k}: empire {i // 0x2D0} planet {(i % 0x2D0) // 2}: orig {got[i & ~1]:#x}{got[i | 1]:02x} "
                        f"model {want[i & ~1]:#x}{want[i | 1]:02x}")
    return errs


FN_UNCOLONIZED = FN_UNCOLONIZED
def mutate_tech(save: bytes, rng: random.Random) -> bytes:
    """`mutate_worth` plus technology states, contacts, empire kinds and flags the rating table reads."""
    b = bytearray(mutate_worth(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for t in range(0x117, 0x117 + 212):
            b[po + t - 0] = rng.choice((0, 0, 3, 3, 3, 1, 2)) if rng.random() < 0.8 else b[po + t]
        b[po + 0x24] = rng.choice((0, 0, 0, 1))
        b[po + 0x27] = rng.choice((0, 1, 2, 2, 3, 4, 5))
        b[po + 0x28] = rng.choice((0, 1, 2, 3, 4, 100))
        for q in range(g.num_players):
            b[po + 0x584 + q] = int(rng.random() < 0.5)
        b[po + 0x8A7] = rng.choice((0, 1, 5, 0xFB))
        for off in (0x120, 0x12F, 0x1A7):
            b[po + off] = rng.choice((0, 3))
    return bytes(b)


def stage_techrec(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: the record of the AI's technology ratings."""
    errs, o = [], env.o
    rules = S.read_rules()
    ground = combat_rules.read_rules()[1]
    calls_o: list = []
    best_ret = [0]

    def hook(oo, r):
        calls_o.append(r["eax"] & 0xFFFF)
        return best_ret[0] & 0xFFFFFFFF
    o.replace(FN_BEST_PLANET, hook)
    buf = o.alloc(8 * T.REC + 16)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_tech(env.saves[k % len(env.saves)], rng)
        g, _, diff = load_case(env, save, rng)
        seed = rng.getrandbits(32)
        o.w32(RNG_STATE, seed)
        calls_o.clear()
        best_ret[0] = rng.choice((-1, 5))
        o.write(buf, bytes([0x55]) * (8 * T.REC))
        o.call(FN_RATINGS, eax=buf, max_insn=100_000_000)
        mrng = Moo2Rng(seed)
        calls_m: list = []

        def best(p, calls_m=calls_m):
            calls_m.append(p)
            return best_ret[0]
        want = T.compute_empire_ratings(rules, ground, bytes(g.players.data), g.num_players, diff, mrng, best)
        if control == "table":
            want[1] ^= 1
        got = o.read(buf, 8 * T.REC)
        bump("ratings records with values", sum(1 for p in range(8) if any(got[p * T.REC:(p + 1) * T.REC])))
        bump("ratings contact terms", sum(got[p * T.REC + 0xA] for p in range(8)))
        bump("ratings planet searches", len(calls_m))
        if got != bytes(want):
            i = next(i for i in range(len(got)) if got[i] != want[i])
            errs.append(f"techrec case {k}: empire {i // T.REC} byte +{i % T.REC:#x}: orig {got[i]:#x} model {want[i]:#x}")
        elif o.r32(RNG_STATE) != mrng.state:
            errs.append(f"techrec case {k}: rng orig {o.r32(RNG_STATE):#x} model {mrng.state:#x}")
        elif calls_o != calls_m:
            errs.append(f"techrec case {k}: planet search calls orig {calls_o} model {calls_m}")
    return errs


def stage_refit(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: how much a refit is wanted."""
    errs, o = [], env.o
    rules = S.read_rules()
    buf = o.alloc(8 * T.REC + 16)
    o.w32(G_AITECH, buf)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_tech(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        ratings = bytes(rng.choice((0, 1, 2, 3, 5, 6, 9, 30, 90)) for _ in range(8 * T.REC))
        o.write(buf, ratings)
        n_ships = g.ships.count if hasattr(g.ships, "count") else o.r16(0x191994)
        for _ in range(60):
            if o.r16(0x191994) == 0:
                break
            s = rng.randrange(o.r16(0x191994))
            sa = env.st.addr("ship", s)
            rec = bytearray(o.read(sa, E.SHIP_SIZE))
            owner = rng.randrange(g.num_players)
            rec[0x63] = owner
            rec[0x5D] = owner if rng.random() < 0.9 else rng.randrange(8)
            for off, hi in ((0x12, 6), (0x15, 6), (0x16, 8)):
                rec[off] = rng.randrange(hi)
            rec[0x10] = rng.randrange(6)
            for slot in range(8):
                struct.pack_into("<h", rec, 0x1C + 8 * slot, rng.choice((0, 0, rng.randrange(46))))
            if rng.random() < 0.3:                                  # the empire's current design of the hull class
                d0 = E.PLAYER_OFF  # noqa: F841
                design = bytes(g.players.data[owner * E.PLAYER_SIZE + 0x326 + 99 * min(rec[0x10], 4):][:99])
                rec[0:99] = design
                rec[0x63] = owner
                rec[0x5D] = owner
                rec[0x10] = min(rec[0x10], 4) if rng.random() < 0.8 else rec[0x10]
            o.write(sa, bytes(rec))
            got = o.call(FN_REFIT, eax=sa, max_insn=2_000_000).eax
            want = T.refit_desirability(rules, ratings, bytes(g.players.data), bytes(rec)) & 0xFFFFFFFF
            if control == "table" and want:
                want ^= 1
            bump("refit desirability > 0", int(want > 0))
            bump("refit design equal", int(want == 0 and rec[0x10] < 5 and bytes(rec[:99]) == bytes(
                g.players.data[owner * E.PLAYER_SIZE + 0x326 + 99 * rec[0x10]:][:99])))
            if got != want:
                errs.append(f"refit case {k} ship {s}: orig {got:#x} model {want:#x}")
    return errs


def mutate_travel(save: bytes, rng: random.Random) -> bytes:
    """`mutate_worth` plus the star and player bytes the travel routines read."""
    b = bytearray(mutate_worth(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + 0x5A0] = rng.choice((0, 1, 2, 3, 4, 6, 9))
        b[po + 0x17A] = rng.choice((0, 3, 0, 0))
        b[po + 0x1C1] = rng.choice((0, 3, 0, 0))
    for s in range(g.num_stars):
        so = E.STAR_OFF + s * E.STAR_SIZE
        b[so + 0x3D] = rng.choice((0, 0, 0xFF, rng.getrandbits(8)))
        b[so + 0x3E] = rng.choice((0, 0, 0xFF, rng.getrandbits(8)))
        b[so + 0x39] = rng.choice((0, 0, rng.getrandbits(8)))
        b[so + 0x28] = rng.choice((0, 0, 9, 3))
        if rng.random() < 0.15:
            b[so + 0x1F + rng.randrange(9)] = rng.getrandbits(8)
    return bytes(b)


def poke_nebulae(env: Env, rng: random.Random) -> list:
    """Random nebula pictures in the emulator (same layout as the movement check) and the model's list."""
    o = env.o
    if not hasattr(env, "grids"):
        env.grids = [o.alloc(0x10 + 24 * 24) for _ in range(4)]
        for k in range(4):
            o.w32(GRID_TBL + 16 * k, env.grids[k])
    nebs = []
    for _ in range(rng.choice((0, 1, 2, 3, 4))):
        w_, h_ = rng.randrange(3, 24), rng.randrange(3, 24)
        cells = bytes(rng.choice((0, 3, 6, 7, 9)) for _ in range(w_ * h_))
        nebs.append(M.Nebula(rng.randrange(0, 380), rng.randrange(0, 300), w_, h_, cells))
    o.w8(NEB_COUNT, len(nebs))
    for k, n in enumerate(nebs):
        o.write(env.st.nebula + 5 * k, n.x.to_bytes(2, "little") + n.y.to_bytes(2, "little") + b"\0")
        o.write(env.grids[k], n.w.to_bytes(2, "little") + n.h.to_bytes(2, "little") + bytes(12) + n.cells)
    return nebs


def movement_world(g: "E.Game", nebs: list) -> "M.World":
    """The movement model's world from the game object."""
    return M.World(bytearray(g.players.data), bytearray(g.ships.data), bytearray(g.stars.data), bytearray(0),
                   bytearray(g.colonies.data), bytearray(g.planets.data), g.num_ships, g.num_stars, g.num_players,
                   g.num_colonies, list(nebs))


def stage_turns(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: travel turns between stars."""
    errs, o = [], env.o
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_travel(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        nebs = poke_nebulae(env, rng)
        w = movement_world(g, nebs)
        for _ in range(30):
            p, a, b = rng.randrange(g.num_players), rng.randrange(g.num_stars), rng.randrange(g.num_stars)
            try:
                want = V.star_to_star_turns(w, p, a, b) & 0xFFFFFFFF
            except RuntimeError:
                continue
            got = o.call(FN_TURNS, eax=p, edx=a, ebx=b, max_insn=20_000_000).eax
            if control == "table" and want:
                want ^= 1
            bump("turns direct 1", int(want == 1))
            bump("turns -1", int(want == 0xFFFFFFFF))
            bump("turns > 1", int(1 < want < 0xFFFFFF))
            bump("turns with nebulae", int(want > 1 and bool(nebs)))
            if got != want:
                errs.append(f"turns case {k} empire {p} stars {a}->{b}: orig {got:#x} model {want:#x}")
    return errs


def stage_stopturns(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: travel turns with a stop, and their cache."""
    errs, o = [], env.o
    tbl = o.alloc(V.TABLE_SIZE + 16)
    cache = o.alloc(V.CACHE_SIZE + 16)
    ext, rngb = o.alloc(80), o.alloc(80)
    out = o.alloc(16)
    o.w32(G_TURNS, tbl)
    o.w32(G_STOP_CACHE, cache)
    o.w32(G_RANGE_EXT, ext)
    o.w32(G_RANGE, rngb)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_travel(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        w = movement_world(g, [])
        ns = g.num_stars
        table = bytearray([0xFF]) * V.TABLE_SIZE
        for a in range(ns):
            for b in range(ns):
                for p in range(8):
                    table[a * 0x240 + b * 8 + p] = rng.choice((0xFF, 0xFF, 0, 1, 2, 3, 4, 6, 9, 12, 40))
        extb = bytes(rng.choice((0xFF, 0xFF, rng.getrandbits(8))) for _ in range(72))
        rngv = bytes(rng.choice((0xFF, rng.getrandbits(8), rng.getrandbits(8) & extb[i])) for i in range(72))
        o.write(tbl, bytes(table))
        o.write(cache, b"\xff" * V.CACHE_SIZE)
        o.write(ext, extb)
        o.write(rngb, rngv)
        mcache = bytearray(b"\xff" * V.CACHE_SIZE)
        for _ in range(60):
            p, a, b = rng.randrange(g.num_players), rng.randrange(ns), rng.randrange(ns)
            want_stop, any_star = rng.random() < 0.7, rng.random() < 0.5
            o.w16(out, 0x1234)
            got = o.call(FN_STOP_TURNS, eax=p, edx=a, ebx=b, ecx=out if want_stop else 0, stack=(int(any_star),),
                         max_insn=5_000_000).eax & 0xFFFF
            turns, hop = V.turns_with_stop(w, bytes(table), mcache, extb, rngv, ns, p, a, b, want_stop, any_star)
            hop_o = o.r16(out) if want_stop else 0xFFFF
            if not want_stop:
                hop = 0xFFFF
            if control == "table" and turns:
                turns ^= 1
            bump("stop cached answers", int(mcache[a * 0x900 + b * 0x20 + p * 4 + 1] != 0xFF))
            bump("stop first hops", int(want_stop and hop < 0x48))
            bump("stop direct", int(mcache[a * 0x900 + b * 0x20 + p * 4 + 3] == b))
            if got != (turns & 0xFFFF) or hop_o != hop:
                errs.append(f"stopturns case {k} empire {p} {a}->{b} stop {want_stop} any {any_star}: orig {got} hop {hop_o:#x} model {turns} hop {hop:#x}")
        orig_cache = o.read(cache, V.CACHE_SIZE)
        if orig_cache != bytes(mcache):
            i = next(i for i in range(len(orig_cache)) if orig_cache[i] != mcache[i])
            errs.append(f"stopturns case {k}: cache byte {i:#x} orig {orig_cache[i]:#x} model {mcache[i]:#x}")
    return errs


def mutate_stage(save: bytes, rng: random.Random) -> bytes:
    """`mutate_travel` with at least one colonised star per living empire (the routine writes into the star table)."""
    b = bytearray(mutate_travel(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        b[E.PLAYER_OFF + p * E.PLAYER_SIZE + 0x24] = rng.choice((0, 0, 0, 1))
        for _ in range(rng.choice((1, 1, 2, 4))):
            b[E.STAR_OFF + rng.randrange(g.num_stars) * E.STAR_SIZE + 0x38] |= 1 << p
    for s in range(g.num_stars):
        b[E.STAR_OFF + s * E.STAR_SIZE + 0x41] = rng.choice((0, 0, rng.getrandbits(8)))
    return bytes(b)


def stage_stage(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: the choice of staging stars."""
    errs, o = [], env.o
    star_w, base_w, tbl, rngb = (o.alloc(72 * 0x20 + 16), o.alloc(72 * 0x20 + 16), o.alloc(V.TABLE_SIZE + 16), o.alloc(80))
    o.w32(G_STAR_STAGE, star_w)
    o.w32(G_BASE_STAGE, base_w)
    o.w32(G_TURNS, tbl)
    o.w32(G_RANGE, rngb)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_stage(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        table = bytes(rng.choice((0xFF, 0, 1, 1, 2, 3, 9)) for _ in range(V.TABLE_SIZE))
        rngv = bytes(rng.choice((0xFF, 0, rng.getrandbits(8))) for _ in range(72))

        def weights(zero_share: float) -> bytearray:
            return bytearray(b"".join(struct.pack("<I", 0 if rng.random() < zero_share else rng.choice(
                (1, 2, 7, 100, 5000, 400000, rng.getrandbits(32)))) for _ in range(72 * 8)))
        sw, bw = weights(rng.choice((0.3, 0.8, 1.0))), weights(rng.choice((0.2, 0.7)))
        for p in range(g.num_players):
            o.write(star_w, bytes(sw))
            o.write(base_w, bytes(bw))
            o.write(tbl, table)
            o.write(rngb, rngv)
            st0, pl0 = env.st.read_table("star"), env.st.read_table("player")
            model_sw = bytearray(sw)
            o.call(FN_STAGE, eax=p, max_insn=50_000_000)
            stats: dict = {}
            ST.defensive_stage_points(g, p, model_sw, bytes(bw), table, rngv, stats)
            for key, v in stats.items():
                bump("stage " + key, v)
            if control == "table":
                g.stars.w8(0, 0x41, g.stars.u8(0, 0x41) ^ 1)
            e = diff_table("star", E.STAR_SIZE, env.st.read_table("star")[:len(g.stars.data)], bytes(g.stars.data))[:2]
            e += diff_table("player", E.PLAYER_SIZE, env.st.read_table("player")[:len(g.players.data)], bytes(g.players.data))[:2]
            if o.read(star_w, 72 * 0x20) != bytes(model_sw):
                e.append("star stage weights differ")
            bump("stage picks", sum(1 for s in range(g.num_stars) if g.stars.u8(s, 0x41) >> p & 1))
            bump("stage main star set", int(g.players.u8(p, 0x59E) != 0xFF))
            if e:
                errs.append(f"stage case {k} empire {p}: " + "; ".join(e))
            env.st.write_table("star", st0)
            env.st.write_table("player", pl0)
            g.stars.data[:] = st0[:len(g.stars.data)]
            g.players.data[:] = pl0[:len(g.players.data)]
    return errs


def mutate_power(save: bytes, rng: random.Random) -> bytes:
    """`mutate_worth` plus ship records with weapons, leaders and the player bytes the strength routines read."""
    b = bytearray(mutate_worth(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for t in range(0x117, 0x117 + 212):
            if rng.random() < 0.7:
                b[po + t] = rng.choice((0, 0, 3, 3, 3, 1, 2))
        for off in (0x8A5, 0x8A6):
            b[po + off] = rng.choice((0, 5, 10, 0xF6, 0xFB, 20))
        b[po + 0x8BC] = rng.choice((0, 1))
        b[po + 0x8BD] = rng.choice((0, 1))
    for lid in range(E.LEADER_SLOTS):
        lo = E.LEADER_OFF + lid * E.LEADER_SIZE
        struct.pack_into("<H", b, lo + 0x24, rng.choice((0, 59, 60, 149, 300, 500, 1000, 5000)))
        b[lo + 0x2B] = rng.choice((0, 0x40, 0x80, 0xC0, 0x10))
        b[lo + 0x3A] = rng.randrange(g.num_players)
        b[lo + 0x37] = 0
    n_ships = g.num_ships
    for i in range(n_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        b[so + 0x63] = rng.choice([rng.randrange(g.num_players)] * 6 + [8, 9, 10, 11, 12, 13, 14])
        b[so + 0x5D] = b[so + 0x63]
        b[so + 0x10] = rng.randrange(6)
        b[so + 0x12] = rng.randrange(6)
        b[so + 0x13] = rng.randrange(7)
        b[so + 0x15] = rng.randrange(6)
        b[so + 0x16] = rng.randrange(7)
        b[so + 0x71] = rng.randrange(5)
        for k in range(5):
            b[so + 0x17 + k] = rng.choice((0, 0, rng.getrandbits(8)))
        for slot in range(8):
            wid = rng.choice((0, 0, rng.randrange(46), 0x1F, 0x1E, 0x1D, 0x1C, 0x22, 0x0D, 0x24, rng.randrange(46)))
            sb = so + 0x1C + 8 * slot
            struct.pack_into("<h", b, sb, wid)
            b[sb + 2] = rng.choice((0, 1, 2, 5, 20))
            b[sb + 3] = rng.choice((1, 1, 2, 3, 6, 12, 30))
            struct.pack_into("<H", b, sb + 5, rng.choice((0, 2, 4, 0x40, 0x42, rng.getrandbits(16) & 0x7FFF, 0x4000, 0x80)))
            b[sb + 7] = rng.choice((0, 1, 2, 3))
        struct.pack_into("<h", b, so + 0x74, rng.choice((-1, -1, rng.randrange(E.LEADER_SLOTS))))
        struct.pack_into("<H", b, so + 0x7B, rng.choice((0, 0, 5, 40, 300, 2000)))
        struct.pack_into("<H", b, so + 0x7D, rng.choice((0, 0, 5, 40, 300, 2000)))
        b[so + 0x13] = rng.choice((0, 1, 2))      # also the monsters' structure flag
    return bytes(b)


def power_world(env: Env, g: "E.Game", tactical_off: int, control: str | None = None) -> "PW.PowerWorld":
    """The strength model's world, optionally with a planted error."""
    crew = [list(r) for r in combat_rules.parse_tables()["combat.crew"]]
    drive = PW.DRIVE_DEFENCE if control != "quirk" else (0, 6, 8, 10, 12, 14, 17)      # a planted table error
    return PW.PowerWorld(g, S.read_rules(), crew, tactical_off, drive)


def stage_strength(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: space strength of a ship."""
    errs, o = [], env.o
    rules = S.read_rules()
    for tech, typ in enumerate(S.tech_types(rules)):
        o.w8(0x176085 + 13 * tech, typ)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_power(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        tactical_off = rng.choice((0, 0, 1))
        o.w8(G_TACTICAL, tactical_off)
        o.w8(0x191CB4, tactical_off)
        pw = power_world(env, g, tactical_off, control)
        ships0 = env.st.read_table("ship")
        for _ in range(30):
            if g.num_ships == 0:
                break
            i, foe = rng.randrange(g.num_ships), rng.choice(list(range(g.num_players)) * 3 + [8, 9, 10, 12, 14])
            fn, model = rng.choice(((FN_VS_SHIPS, PW.strength_vs_ships), (FN_IN_NEBULA, PW.strength_in_nebula)))
            try:
                got = o.call(fn, eax=i, edx=foe, max_insn=5_000_000).eax
            except Exception as e:                                      # noqa: BLE001
                errs.append(f"strength case {k} ship {i} foe {foe}: oracle error {e}")
                env.st.write_table("ship", ships0)
                g.ships.data[:] = ships0[:len(g.ships.data)]
                continue
            orig_ships = env.st.read_table("ship")
            try:
                want = model(pw, i, foe)
            except ZeroDivisionError:
                want = -1
            if control == "table" and want > 0:
                want ^= 1
            bump("strength > 0", int(want > 0))
            bump("strength capped", int(want == 64000))
            bump(f"strength tactical off {tactical_off}", 1)
            if got != want & 0xFFFFFFFF or orig_ships[:len(g.ships.data)] != bytes(g.ships.data):
                errs.append(f"strength case {k} ship {i} owner {g.ships.i8(i, 0x63)} foe {foe} off {tactical_off} fn {fn:#x}: orig {got} model {want}"
                            + (" (ship table differs)" if orig_ships[:len(g.ships.data)] != bytes(g.ships.data) else ""))
            env.st.write_table("ship", ships0)
            g.ships.data[:] = ships0[:len(g.ships.data)]
    return errs


def stage_bombstrength(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """Stage: bomb strength of a ship."""
    errs, o = [], env.o
    out = o.alloc(16)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_power(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        tactical_off = rng.choice((0, 0, 1))
        o.w8(G_TACTICAL, tactical_off)
        pw = power_world(env, g, tactical_off, control)
        for _ in range(30):
            if g.num_ships == 0:
                break
            i = rng.randrange(g.num_ships)
            try:
                want = tuple(PW.strength_vs_planetary_shield(pw, i))
            except ZeroDivisionError:                       # the original divides by zero here: no real ship has 0 hits
                bump("bomb strength skipped (0 hits)", 1)
                continue
            o.write(out, bytes(16))
            o.call(FN_VS_PLANET, eax=i, edx=out, max_insn=5_000_000)
            got = struct.unpack("<4H", o.read(out, 8))
            if control == "table":
                want = (want[0] ^ 1,) + want[1:]
            bump("bomb strength > 0", int(any(want)))
            if got != want:
                errs.append(f"bombstrength case {k} ship {i} off {tactical_off}: orig {got} model {want}")
    return errs


def stage_powerparts(env: Env, rng: random.Random, n: int, control: str | None) -> list[str]:
    """The small routines the strength rating is built from, one by one."""
    errs, o = [], env.o
    rules = S.read_rules()
    for tech, typ in enumerate(S.tech_types(rules)):
        o.w8(0x176085 + 13 * tech, typ)
    out3 = o.alloc(16)
    for k in range(n + 1):
        save = env.saves[k % len(env.saves)] if k == 0 else mutate_power(env.saves[k % len(env.saves)], rng)
        g, _, _ = load_case(env, save, rng)
        tactical_off = rng.choice((0, 0, 1))
        o.w8(G_TACTICAL, tactical_off)
        pw = power_world(env, g, tactical_off, control)
        ships0 = env.st.read_table("ship")
        for _ in range(25):
            if g.num_ships == 0:
                break
            i, foe = rng.randrange(g.num_ships), rng.choice(list(range(g.num_players)) * 2 + [8, 9, 10, 12, 14])
            owner = g.ships.i8(i, 0x63)
            checks = []
            checks.append(("max_hits", o.call(0x5F2F6, eax=i, max_insn=2_000_000).eax & 0xFFFF, PW.max_hits(pw, i) & 0xFFFF))
            checks.append(("current_hits", o.call(0x5F2C3, eax=i, max_insn=2_000_000).eax & 0xFFFF, PW.current_hits(pw, i) & 0xFFFF))
            st = rng.choice((0, 1, 100, 5000, 40000))
            mods = rng.getrandbits(16)
            checks.append(("modified", o.call(0x5EE27, eax=st, edx=mods).eax, PW.modified_weapon_strength(pw, st, mods)))
            h = rng.choice((-300, -5, 0, 1, 50, 99, 100, 101, 140, 400, 3000))
            checks.append(("hits_modifier", o.call(0x5EED4, eax=h & 0xFFFF).eax & 0xFFFFFFFF, PW.strength_hits_modifier(h) & 0xFFFFFFFF))
            checks.append(("base_defence", o.call(0x5EAE9, eax=foe).eax & 0xFFFF, PW.base_defence(pw, foe) & 0xFFFF))
            if owner < 8:
                checks.append(("point_defence", o.call(0x5699C, eax=owner).eax & 0xFFFF, PW.best_point_defence_weapon(pw, owner)))
            checks.append(("shield_value", o.call(0x5F871, eax=foe, edx=foe).eax & 0xFFFF, PW.shield_value_of(pw, foe) & 0xFFFF))
            if not tactical_off:
                o.write(out3, bytes(16))
                o.call(0x54E5B, eax=i, edx=out3, ebx=out3 + 4, ecx=out3 + 8, max_insn=2_000_000)
                checks.append(("attack_bonus", struct.unpack("<h", o.read(out3 + 8, 2))[0], PW.attack_bonus(pw, i)))
            for name, got, want in checks:
                if control == "table" and name == "modified":
                    want ^= 1
                bump("parts " + name, 1)
                if got != want:
                    errs.append(f"powerparts case {k} {name} ship {i} owner {owner} foe {foe} off {tactical_off}: orig {got} model {want}")
            env.st.write_table("ship", ships0)
    return errs


STAGES = {"uncolonized": stage_uncolonized, "colony": stage_colony, "proximity": stage_proximity, "base": stage_base,
          "techrec": stage_techrec, "refit": stage_refit, "turns": stage_turns, "stopturns": stage_stopturns, "stage": stage_stage, "strength": stage_strength, "powerparts": stage_powerparts, "bombstrength": stage_bombstrength}


def run_checks(a) -> int:
    env = Env(a.exe, a.saves)
    rng = random.Random(a.seed)
    W.QUIRKS["flags_of_dominant_race"] = a.control != "quirk"
    only = [s for s in a.only.split(",") if s] or list(STAGES)
    errs: list[str] = []
    for name in only:
        e = STAGES[name](env, rng, a.n, a.control)
        print(f"{name}: {(a.n + 1)} cases per save set, {len(e)} mismatching")
        errs += e
    print("  coverage:", ", ".join(f"{k} {v}" for k, v in sorted(COVER.items())))
    for e in errs[:10]:
        print("   ", e[:300])
    if a.control:
        print("control run: failing is the expected result" if errs else "CONTROL DID NOT FAIL")
        return 0 if errs else 1
    return 1 if errs else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=100)
    ap.add_argument("--only", default="", help=",".join(STAGES))
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", nargs="?", const="table", choices=("table", "quirk"),
                    help="plant a model error: a changed result, or the dominant-race flag quirk of the colony worth turned off")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
