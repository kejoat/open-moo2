# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI colony building choice (#127): the original's routines against `ai_buildings.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_buildings.py SAVE.GAM ...
        [--only score,choose] [-n 100] [--seed 1] [--exe PATH] [--control]

Checks: `can` (the can-build test 0xE11BC for every queue item -130..60 of random colonies: result 0 / 1 / 2 must be
equal; the helper routines run in the emulator), `score` (the building weight routine 0xD0040 for every building id 0..49 of random colonies, with random player
flags, techs, tables of the AI data pass; the result must be equal) and `choose` (the weighted choice 0xD0B08 with
the can-build test and the queue deletion replaced by stand-ins on both sides: whole colony table, call list and
generator state must be equal). Exit 0 only if every case matches; `--control` plants a model error per check.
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
import economy as E  # noqa: E402
from oracle.check_economy import BASE_CACHES, diff_table  # noqa: E402
from oracle.check_ai_colonies import mutate_ai, prepare  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

FN_SCORE, FN_CHOOSE, FN_CAN_BUILD, FN_DELETE_PROD = 0xD0036, 0xD0B08, 0xE11BC, 0xB206F
G_COLONY_INFO, G_STAR_COUNTS, RNG_STATE = 0x1A21EC, 0x1A21F8, 0x1B1E34
STAR_COUNT_STRIDE = 0x31


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


def mutate_buildings(save: bytes, rng: random.Random) -> bytes:
    """`mutate_ai` plus the inputs the weight routine reads."""
    b = bytearray(mutate_ai(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + E.P_KIND] = rng.choice((0, 1, 2, 3, 3, 4, 4, 5, 100))
        put(b, po + 0x32, "i", rng.choice((-100, 0, 1000, 1499, 1500, 4000, 60000, 1_000_000)))
        put(b, po + 0xB2, "h", rng.choice((-3000, -64, -1, 0, 20, 64, 200, 4000, 30000)))
        put(b, po + 0xB0, "h", rng.choice((-20, -1, 0, 3, 30)))
        for o in (0x12D, 0x17E, 0x125):
            b[po + o] = rng.choice((0, 3, 3, 1))
        b[po + 0x59D] = rng.random() < 0.3
        b[po + E.P_GOVERNMENT] = rng.randrange(8)
        b[po + 0x8A0] = rng.choice((0, 1, 0x80, 0xFF, 5))
        for o in (0x8A9, 0x8AA, 0x8AB):
            b[po + o] = rng.random() < 0.4
        put(b, po + 0x3A, "h", rng.choice((-5, 0, 3, 10)))
        put(b, po + 0x3C, "h", rng.choice((-5, 0, 3, 10, 12)))
        live = [c for c in E.live_colonies(g)]
        if live and rng.random() < 0.6:
            put(b, po + 0x29, "h", g.planet_of(rng.choice(live)))
    for c in E.live_colonies(g):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        b[co + 0x0A] = rng.choice((1, 2, 3, 4, 5, 8, 12, 20))
        put(b, co + 8, "h", rng.choice((0, 3, 5, 6, 11, 40, 400)))
        put(b, co + 0xE9, "h", rng.choice((-3, 0, 8, 14, 16, 17, 30, 90)))
        b[co + 0xDD] = rng.choice((0, 1, 2, 3, 9))
        for o in (0x13D, 0x14C, 0x138):
            b[co + o] = rng.random() < 0.3
        po = E.PLANET_OFF + g.planet_of(c) * E.PLANET_SIZE
        b[po + 6] = rng.choice((0, 1, 2, 3))
        b[po + 8] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7, 8, 9))
        b[po + 10] = rng.choice((0, 1, 2, 3, 4))
    for s in range(E.STAR_SLOTS):
        b[E.STAR_OFF + s * E.STAR_SIZE + 0x39] = rng.getrandbits(8)
    return bytes(b)


SPECIAL_ITEMS = (1, 3, 9, 11, 0x19, 0x2E, 0x30, -4, -5, -6, -50, -51, -100, -101)
COVER: "collections.Counter" = __import__("collections").Counter()
TECH_OFFSETS = (0x11D, 0x11E, 0x11F, 0x140, 0x14E, 0x15C, 0x184, 0x1D1, 0x1D4)


def mutate_can_build(save: bytes, rng: random.Random) -> bytes:
    """`mutate_buildings` plus what the can-build test reads: tech states, building flags, queue slots, planet kinds,
    design slots, ships, pop races and marks."""
    b = bytearray(mutate_buildings(save, rng))
    g = E.Game.from_save(bytes(b))
    live = list(E.live_colonies(g))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        for t in B.BUILDING_TECH[1:]:
            b[po + E.P_TECH + t] = rng.choice((3, 3, 3, 0, 1))
        for o in TECH_OFFSETS:
            b[po + o] = rng.choice((3, 3, 0, 1))
        put(b, po + 0x324, "h", rng.choice((0, 3, 3, 5)))
        b[po + 0x5A0] = rng.choice((0, 1, 1))
        for o in (0x8A9, 0x8AA):
            b[po + o] = rng.random() < 0.5
        put(b, po + 0x29, "h", g.planet_of(rng.choice(live)))
        for k in range(8):
            do = po + 0x326 + k * 0x63
            b[do + 0x10] = rng.choice((0, 1, 2, 3, 4, 5, 6))
            b[do + 0x11] = rng.choice((0, 0, 1, 2, 3, 4, 5))
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        b[so + 0x10] = rng.choice((0, 1, 2, 3, 4, 5, 6))
        b[so + 0x11] = rng.choice((0, 0, 1, 2, 3, 4, 5))
    for c in live:
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        for o in (0x13E, 0x13F, 0x143, 0x14C, 0x14D, 0x14E, 0x15E, 0x15F) + tuple(0x136 + x for x in range(49)):
            b[co + o] = rng.random() < 0.15
        b[co + 0xE2] = rng.randrange(10)
        b[co + 0xDD] = rng.choice((0, 0, 1, 5))
        for k in range(7):
            put(b, co + 0x115 + 2 * k, "H", rng.choice((0xFFFF, 3, 3, 5, 0x19, 0xFFFD)))
        for k in range(b[co + 0x0A]):
            v = struct.unpack_from("<I", b, co + 0x0C + 4 * k)[0]
            v = (v & ~0x40F) | rng.choice((b[co], rng.randrange(10), 8, 3, 9)) | (0x400 if rng.random() < 0.15 else 0)
            put(b, co + 0x0C + 4 * k, "I", v)
    for s in range(E.STAR_SLOTS):
        so = E.STAR_OFF + s * E.STAR_SIZE
        for k in range(5):
            if rng.random() < 0.3:
                put(b, so + 0x4A + 2 * k, "h", rng.choice((-1, rng.randrange(g.planets.count))))
    for pl in range(g.planets.count):
        po = E.PLANET_OFF + pl * E.PLANET_SIZE
        b[po + 4] = rng.choice((0, 1, 2, 3, 3, 4))
        b[po + 0x10] = rng.getrandbits(8)
    return bytes(b)


def can_cases(o, st, base, rng, n_cases, control, info, counts) -> list[str]:
    """Compares "may this colony build it" on changed saves."""
    errs = []
    for k in range(n_cases + 1):
        save = mutate_can_build(base, rng)
        g = prepare(o, st, save, run_step=False)
        live = list(E.live_colonies(g))
        if not live:
            continue
        for c in rng.sample(live, min(len(live), 5)):
            for item in list(range(-130, -99)) + list(range(-56, 62)) + [0x7FFF]:
                got = o.call(FN_CAN_BUILD, eax=st.addr("colony", c), edx=item & 0xFFFF, max_insn=2_000_000).eax & 0xFF
                want = B.can_build(g, c, item)
                if control and item == 3:
                    want ^= 1
                COVER[(item if item in SPECIAL_ITEMS else 0, got)] += 1
                if got != want:
                    errs.append(f"can case {k} colony {c} item {item}: orig {got} model {want}")
    return errs


def random_ai_data(g: "E.Game", rng: random.Random) -> B.AiData:
    """Random AI data for every colony."""
    ai = B.AiData()
    for c in range(g.num_colonies):
        ai.colony[c] = bytes(rng.choice((0, 0, 1, 3, 7, 20, 100, 255)) for _ in range(7))
    for s in range(E.STAR_SLOTS):
        for p in range(g.num_players):
            ai.star_counts[(s, p)] = bytes(rng.choice((0, 0, 1, 2, 5, 40)) for _ in range(6))
    return ai


def write_ai_data(o: Oracle, info: int, counts: int, g: "E.Game", ai: B.AiData) -> None:
    """Writes the AI data tables into the emulator's memory."""
    o.write(info, bytes(E.COLONY_SLOTS * 7))
    o.write(counts, bytes(E.STAR_SLOTS * STAR_COUNT_STRIDE))
    for c, r in ai.colony.items():
        o.write(info + c * 7, r)
    for (s, p), r in ai.star_counts.items():
        o.write(counts + s * STAR_COUNT_STRIDE + 1 + p * 6, r)


def setup(o: Oracle, st: SaveState, save: bytes, rng: random.Random, info: int, counts: int):
    """Loads a changed save and lets the original build its AI data."""
    g = prepare(o, st, save, run_step=False)
    o.call(0xE2B31, max_insn=80_000_000)
    for name, t in (("colony", g.colonies), ("player", g.players), ("planet", g.planets), ("star", g.stars)):
        t.data[:] = st.read_table(name)          # the model starts from the emulator's state (inputs under test only)
    ai = random_ai_data(g, rng)
    write_ai_data(o, info, counts, g, ai)
    return g, ai


def score_cases(o, st, base, rng, n_cases, control, info, counts) -> list[str]:
    """Compares the weight of every building."""
    errs = []
    for k in range(n_cases + 1):
        g, ai = setup(o, st, mutate_can_build(base, rng), rng, info, counts)
        live = list(E.live_colonies(g))
        if not live:
            continue
        for c in rng.sample(live, min(len(live), 6)):
            for bid in range(0, 50):
                addr = st.addr("colony", c)
                got = o.call(FN_SCORE, eax=addr, edx=bid, ecx=addr, max_insn=200_000).eax & 0xFFFFFFFF
                if got & 0x80000000:
                    got -= 1 << 32
                want = B.building_score(g, ai, c, bid, lambda cc: B.colony_is_conquered(g, cc))
                if control and bid == 9:
                    want += 1
                if got != want:
                    errs.append(f"score case {k} colony {c} id {bid}: orig {got} model {want}")
    return errs


def choose_real_cases(o, st, base, rng, n_cases, control, info, counts) -> list[str]:
    return choose_cases(o, st, base, rng, n_cases, control, info, counts, real=True)


def choose_cases(o, st, base, rng, n_cases, control, info, counts, real=False) -> list[str]:
    """Compares the choice and the draws, with the original's or random weights."""
    errs = []
    for k in range(n_cases + 1):
        g, ai = setup(o, st, (mutate_can_build if real else mutate_buildings)(base, rng), rng, info, counts)
        live = list(E.live_colonies(g))
        if not live:
            continue
        tbl: dict[tuple[int, int], int] = {}
        deleted_o: list[tuple[int, int]] = []
        deleted_m: list[tuple[int, int]] = []

        def can_o(oo, r):
            c = (r["eax"] - st.addr("colony", 0)) // E.COLONY_SIZE
            return tbl.setdefault((c, r["edx"] & 0xFFFF), int(rng.random() < 0.4))

        def del_o(oo, r):
            deleted_o.append((r["eax"] & 0xFFFF, r["edx"] & 0xFFFF))

        if not real:
            o.replace(FN_CAN_BUILD, can_o)
            o.replace(FN_DELETE_PROD, del_o)
            o.replace(0xCFF02, lambda oo, r: 0)           # conquered test: not reached from the draw's own code
        for c in rng.sample(live, min(len(live), 4)):
            seed = rng.getrandbits(32)
            o.w32(RNG_STATE, seed)
            g.rng.state = seed
            deleted_o.clear()
            addr = st.addr("colony", c)
            o.call(FN_CHOOSE, eax=addr, max_insn=3_000_000)
            if real:
                B.choose_colony_building(g, ai, c, lambda cc, b: B.can_build(g, cc, b))
            else:
                B.choose_colony_building(g, ai, c, lambda cc, b: bool(tbl.get((cc, b), 0)),
                                         lambda cc, b: deleted_m.append((cc, b)), lambda cc: False)
            if control:
                g.colonies.w16(c, 0x115, g.colonies.u16(c, 0x115) ^ 1)
            e = diff_table("colony", E.COLONY_SIZE, st.read_table("colony"), bytes(g.colonies.data))
            if o.r32(RNG_STATE) != g.rng.state:
                e.append(f"rng orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
            if deleted_o != deleted_m:
                e.append(f"deleted orig {deleted_o} model {deleted_m}")
            deleted_m.clear()
            if e:
                errs.append(f"choose case {k} colony {c}: " + "; ".join(e[:3]))
        for addr in (FN_CAN_BUILD, FN_DELETE_PROD, 0xCFF02):
            o.unreplace(addr)
    return errs


def run_checks(a) -> int:
    o = Oracle.from_exe(str(a.exe))
    from oracle.check_ai_colonies import patch_segment_ops
    patch_segment_ops(o)
    for addr in (FN_CAN_BUILD, FN_DELETE_PROD, 0xCFF02):      # hook before the first run: translated blocks ignore later hooks
        o.replace(addr, lambda oo, r: None)
        o.unreplace(addr)
    rng = random.Random(a.seed)
    only = set(a.only.split(",")) if a.only else {"can", "score", "choose", "choose-real"}
    saves = [p.read_bytes() for p in a.saves]
    st = SaveState(o, saves[0])
    o._heap = st.nebula + 0x10000
    info = o.alloc(E.COLONY_SLOTS * 7 + 16)
    counts = o.alloc(E.STAR_SLOTS * STAR_COUNT_STRIDE + 16)
    o.w32(G_COLONY_INFO, info)
    o.w32(G_STAR_COUNTS, counts)
    bad = 0
    for name, fn in (("can", can_cases), ("score", score_cases), ("choose", choose_cases),
                     ("choose-real", choose_real_cases)):
        if name not in only:
            continue
        errs = []
        for sv in saves:
            errs += fn(o, st, sv, rng, a.n, a.control, info, counts)
        print(f"{name}: {(a.n + 1) * len(saves)} cases, {len(errs)} mismatching")
        if name == "can":
            print("  results 0/1/2 per special item:", {i: tuple(COVER[(i, r)] for r in (0, 1, 2)) for i in SPECIAL_ITEMS})
        for e in errs[:8]:
            print("   ", e[:300])
        bad += bool(errs)
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("--only", default="")
    ap.add_argument("-n", type=int, default=100)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
