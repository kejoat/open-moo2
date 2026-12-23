# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI data pass (#127): the original's whole data pass routine against `ai_data.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_data.py SAVE.GAM ...
        [-n 40] [--seed 1] [--exe PATH] [--control]

The data pass runs once per case on a random variation of a real save (ships en route, empires alive / human / in
contact / treaty classes, ship ranges, pop races, colonized and blockade masks, surrender marks). Callees that only feed
tables the model leaves out (ship strengths, travel turns, planet worths, stage weights, refit lists, the surrender
decision) are stand-ins. Compared: the 7-byte colony records, the star counters, the empire infos, the ships en route, the star
range masks and the star table (arrival masks and surrender marks). Exit 0 only if every case matches; `--control`
plants a model error.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_data as D  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_ai_colonies import mutate_ai, patch_segment_ops, prepare  # noqa: E402
from oracle.check_economy import diff_table  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

FN_DATA_PASS = 0xD3D34
G_COLONY_INFO, G_STAR_INFO, G_PLAYER_INFO = 0x1A21EC, 0x1A21F8, 0x1A2204
G_ENROUTE, G_ENROUTE_HUMAN, G_RANGE, G_RANGE_EXT = 0x1A21E4, 0x1A21D8, 0x1A2214, 0x1A2200
NOOP_ROUTINES = (0xFE8BD, 0xFE8BE, 0x1112EC, 0x5F379, 0xFF799, 0xD302E, 0xD3125, 0xDC47C, 0xDBE84, 0xE4AB3, 0x133EF4)
ZERO_ROUTINES = (0x5EF17, 0x5EF09, 0xFFBD6, 0xD3576, 0x1003F2, 0xFF6BE, 0xD33D1, 0xE4A09)


COVER: dict[str, int] = {k: 0 for k in ("colony priority", "colony r2/r4/r6", "star counters", "star arrival flag", "contacts")}


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


def mutate_data(save: bytes, rng: random.Random) -> bytes:
    """`mutate_ai` plus the inputs of the data pass."""
    b = bytearray(mutate_ai(save, rng))
    g = E.Game.from_save(bytes(b))
    n = g.num_players
    nstars = struct.unpack_from("<H", b, E.COUNT_STARS)[0]
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + 0x24] = rng.choice((0, 0, 0, 1))
        b[po + E.P_KIND] = rng.choice((100, 0, 1, 2, 3, 4, 5, 100))
        put(b, po + 0x324, "h", rng.choice((1, 2, 3, 4, 5, 6, 8, 12)))
        b[po + 0x8B1] = rng.random() < 0.4
        b[po + 0x8B6] = rng.random() < 0.4
        for r in range(n):
            b[po + 0x584 + r] = rng.random() < 0.5
            b[po + 0x627 + r] = rng.choice((0, 1, 2, 3, 4, 5, 6, 7))
    for c in E.live_colonies(g):
        co = E.COLONY_OFF + c * E.COLONY_SIZE
        for k in range(b[co + 0x0A]):
            v = struct.unpack_from("<I", b, co + 0x0C + 4 * k)[0]
            r = rng.choice((b[co], b[co], rng.randrange(n), rng.randrange(n), 9, 12))
            v = (v & ~0xF & ~0x400) | (r & 0xF) | (0x400 if rng.random() < 0.3 else 0)
            put(b, co + 0x0C + 4 * k, "I", v)
    for s in range(nstars):
        so = E.STAR_OFF + s * E.STAR_SIZE
        b[so + 0x38] = rng.choice((b[so + 0x38], rng.getrandbits(n) if n < 8 else rng.getrandbits(8)))
        b[so + 0x2A] = rng.choice((0, 0, rng.getrandbits(8)))
        b[so + 0x34] = rng.getrandbits(8)
        for p in range(n):
            b[so + 0x67 + p] = rng.choice((0xFF, 0xFF, 0xFF, 3, 8 + rng.randrange(n)))
        if rng.random() < 0.15:                                  # a wormhole partner
            b[so + 0x29] = rng.randrange(nstars)
        if rng.random() < 0.1:
            b[so + 0x1F + rng.randrange(9)] = rng.getrandbits(8)  # blocked lanes
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if rng.random() < 0.5:
            b[so + 0x64] = rng.choice((0, 0, 1, 1, 2, 3, 5, 6))
        if b[so + 0x64] == 1:
            put(b, so + 0x65, "h", 500 + rng.randrange(nstars))
            b[so + 0x6D] = rng.choice((0, 1, 3, 8, 9, 10, 14))
        elif b[so + 0x64] == 0:
            put(b, so + 0x65, "h", rng.randrange(nstars))
        elif b[so + 0x64] == 2:
            s = rng.randrange(nstars)
            put(b, so + 0x65, "h", 1000 + rng.randrange(nstars))
            put(b, so + 0x67, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0xF)[0])
            put(b, so + 0x69, "h", struct.unpack_from("<h", b, E.STAR_OFF + s * E.STAR_SIZE + 0x11)[0])
        b[so + 0x63] = rng.choice((b[so + 0x63], rng.randrange(n), 8))
    return bytes(b)


def setup_stubs(o: Oracle, allocs: list[int], pool: list[int]) -> None:
    """Stands in for the original's memory allocation with fixed buffers."""
    for a in pool:
        o.write(a, bytes(0x30000))

    def alloc(oo, r):
        allocs.append(pool[len(allocs)])
        return allocs[-1]
    o.replace(0x110D3C, alloc)
    for a in NOOP_ROUTINES:
        o.replace(a, lambda oo, r: None)
    for a in ZERO_ROUTINES:
        o.replace(a, lambda oo, r: 0)
    o.replace(0x5D3DB, lambda oo, r: 1)


def cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool,
          pool: list[int]) -> list[str]:
    """Compares the whole data pass on changed saves."""
    errs = []
    for k in range(n_cases + 1):
        save = base if k == 0 else mutate_data(base, rng)
        g = prepare(o, st, save, run_step=False)
        o.w32(0x18AFD8, struct.unpack_from("<I", save, 0x29)[0])
        nstars = struct.unpack_from("<H", save, E.COUNT_STARS)[0]
        allocs: list[int] = []
        setup_stubs(o, allocs, pool)
        o.call(FN_DATA_PASS, max_insn=900_000_000)
        want = D.compute(g, nstars)
        if control:
            want.colony_info[3] ^= 1
        COVER["colony priority"] += sum(want.colony_info[5::7])
        COVER["colony r2/r4/r6"] += sum(want.colony_info[2::7]) + sum(want.colony_info[4::7]) + sum(want.colony_info[6::7])
        COVER["star counters"] += sum(1 for i, v in enumerate(want.star_info) if v and i % 49 in (1, 2, 3, 4, 5, 6))
        COVER["star arrival flag"] += sum(1 for i, v in enumerate(want.star_info) if v and i % 49 in (6, 12, 18, 24, 30, 36, 42, 48))
        COVER["contacts"] += sum(want.player_info[p * 0x3A + 10] for p in range(8))
        e: list[str] = []
        for name, gaddr, mine, size in (("colony info", G_COLONY_INFO, want.colony_info, len(want.colony_info)),
                                        ("star info", G_STAR_INFO, want.star_info, len(want.star_info)),
                                        ("player info", G_PLAYER_INFO, want.player_info, 8 * D.INFO_STRIDE),
                                        ("en route", G_ENROUTE, want.enroute_ships, len(want.enroute_ships)),
                                        ("en route human", G_ENROUTE_HUMAN, want.enroute_human,
                                         len(want.enroute_human)),
                                        ("range", G_RANGE, want.star_range, 72),
                                        ("range extended", G_RANGE_EXT, want.star_range_ext, 72)):
            got = o.read(o.r32(gaddr), size)
            if name == "player info":                       # the strength sums at +0x1A.. come from stand-ins
                got = bytearray(got)
                for p in range(8):
                    got[p * D.INFO_STRIDE + 0x1A:p * D.INFO_STRIDE + 0x3A] = bytes(0x20)
            if got != bytes(mine):
                i = next(i for i in range(size) if got[i] != mine[i])
                e.append(f"{name} differs at {i}: orig {got[i]:#x} model {mine[i]:#x}")
        e += diff_table("star", E.STAR_SIZE, st.read_table("star"), bytes(g.stars.data))
        if e:
            errs.append(f"case {k}: " + "; ".join(e[:4]))
        for a in NOOP_ROUTINES + ZERO_ROUTINES + (0x110D3C, 0x5D3DB):
            o.unreplace(a)
    return errs


def run_checks(a) -> int:
    o = Oracle.from_exe(str(a.exe))
    patch_segment_ops(o)
    rng = random.Random(a.seed)
    saves = [p.read_bytes() for p in a.saves]
    st = SaveState(o, saves[0])
    o._heap = st.nebula + 0x10000
    pool = [o.alloc(0x30000) for _ in range(30)]          # the data pass takes 25 blocks, in a fixed order
    bad = 0
    errs: list[str] = []
    for sv in saves:
        errs += cases(o, st, sv, rng, a.n, a.control, pool)
    print(f"data pass: {(a.n + 1) * len(saves)} cases, {len(errs)} mismatching")
    print("  coverage (sums over all cases):", ", ".join(f"{k} {v}" for k, v in COVER.items()))
    for e in errs[:8]:
        print("   ", e[:400])
    return 1 if errs else bad


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=40)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
