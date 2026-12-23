# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI empire needs (#127): the original's needs pass against `ai_needs.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_needs.py SAVE.GAM ...
        [-n 100] [--seed 1] [--exe PATH] [--control]

One case = a random variation of a save (ships and their kinds, modes, hulls; empire kinds, treasuries, income, techs,
treaties, spy counts) with random data pass tables and ship strengths (the strength routines are not ported: both sides
read the same random table). The whole needs pass runs (fleet sums, spy sums, the needs of every empire, last first);
compared: the 0x280-byte needs table and the generator state. Exit 0 only if every case matches; `--control` plants
a model error.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_needs as N  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_ai_colonies import mutate_ai, patch_segment_ops, prepare  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

FN_NEEDS, FRAME_UPDATE = 0xCFCB6, 0xFE8BE
G_INFO, G_STRENGTHS, RNG_STATE = 0x1A2204, 0x1A21DC, 0x1B1E34
COVER: dict[str, int] = {}


def put(b: bytearray, off: int, fmt: str, v: int) -> None:
    struct.pack_into("<" + fmt, b, off, v)


def mutate_needs(save: bytes, rng: random.Random) -> bytes:
    """A save variation that matters for the needs."""
    b = bytearray(mutate_ai(save, rng))
    g = E.Game.from_save(bytes(b))
    n = g.num_players
    for p in range(n):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + 0x24] = rng.choice((0, 0, 0, 1))
        b[po + E.P_KIND] = rng.choice((100, 0, 1, 2, 3, 4, 5, 100))
        put(b, po + 0x32, "i", rng.choice((-100, 0, 49, 50, 1000, 100000)))
        put(b, po + 0xB2, "h", rng.choice((-100, 0, 49, 50, 51, 200, 1023, 1024, 3000)))
        put(b, po + 0x3A, "h", rng.choice((0, 1, 3, 10, 40)))
        put(b, po + 0x3C, "h", rng.choice((0, 2, 10, 50)))
        put(b, po + 0x38, "h", rng.choice((-40, -7, -1, 0, 5)))
        b[po + 0x8A8] = rng.choice((0, 1, 40, 100, 0xFF, 0x80))
        b[po + 0x1D4] = rng.choice((3, 3, 0, 1))
        for r in range(n):
            b[po + 0x584 + r] = rng.random() < 0.6
            b[po + 0x627 + r] = rng.choice((0, 1, 3, 4, 5, 6, 7))
            b[po + 0xE57 + r] = rng.choice((0, 1, 2, 5, 0x3F, 0x40, 0xC3, rng.randrange(256)))
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        if rng.random() < 0.6:
            b[so + 0x64] = rng.choice((0, 0, 1, 2, 3, 4, 5, 6, 6))
        b[so + 0x63] = rng.choice((b[so + 0x63], rng.randrange(n), rng.randrange(n), 8))
        b[so + 0x10] = rng.choice((0, 1, 2, 3, 4, 5, 5, 6))
        b[so + 0x11] = rng.choice((0, 0, 0, 1, 2, 3, 4))
    if rng.random() < 0.25 and g.num_ships > 22:                 # exactly 19..21 transports of one empire
        owner, k = rng.randrange(n), rng.choice((19, 20, 21))
        for i in range(k):
            so = E.SHIP_OFF + i * E.SHIP_SIZE
            b[so + 0x63], b[so + 0x64], b[so + 0x11] = owner, 0, 2
    return bytes(b)


def random_info(rng: random.Random) -> bytes:
    """Random per-empire info records."""
    d = bytearray(8 * 0x3A)
    for p in range(8):
        for off in (0, 2, 4, 6, 8, 0xA, 0xC):
            put(d, p * 0x3A + off, "h", rng.choice((0, 0, 1, 2, 5, 9, 20)))
        for k in range(8):
            d[p * 0x3A + 0xE + k] = rng.random() < 0.5
    return bytes(d)


def cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool,
          info_addr: int, str_addr: int) -> list[str]:
    """Compares the needs pass on changed saves."""
    errs = []
    for k in range(n_cases + 1):
        save = base if k == 0 else mutate_needs(base, rng)
        g = prepare(o, st, save, run_step=False)
        info = random_info(rng)
        strengths = bytes(b for _ in range(500 * 8) for b in struct.pack("<H", rng.choice((0, 0, 1, 7, 40, 300, 2000, 30000))))
        o.write(info_addr, info)
        o.write(str_addr, strengths)
        seed = rng.getrandbits(32)
        o.w32(RNG_STATE, seed)
        g.rng.state = seed
        o.replace(FRAME_UPDATE, lambda oo, r: None)
        o.call(FN_NEEDS, max_insn=50_000_000)
        want = N.compute_empire_needs(g, N.AiInfo(info), strengths)
        if control:
            want.m[0x20] ^= 1
        got = o.read(N.BASE, N.END - N.BASE)
        e = []
        if got != bytes(want.m):
            i = next(i for i in range(len(got)) if got[i] != want.m[i])
            e.append(f"needs table differs at {N.BASE + i:#x}: orig {got[i]:#x} model {want.m[i]:#x}")
        if o.r32(RNG_STATE) != g.rng.state:
            e.append(f"rng orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
        for name, off in (("transport need", N.A_TRANSPORTS + 1), ("spy need", N.A_SPIES + 1), ("freight", N.A_WANTED_FREIGHT)):
            COVER[name] = COVER.get(name, 0) + sum(want.u8(off - 0 + 2 * p) != 0 for p in range(g.num_players)) \
                if name != "freight" else COVER.get(name, 0) + sum(want.u8(off + p) != 0 for p in range(g.num_players))
        COVER["strength need"] = COVER.get("strength need", 0) + sum(
            want.i32(N.A_STRENGTH + 12 * p + 8) != 0 for p in range(g.num_players))
        if e:
            errs.append(f"case {k}: " + "; ".join(e))
        o.unreplace(FRAME_UPDATE)
    return errs


def run_checks(a) -> int:
    o = Oracle.from_exe(str(a.exe))
    patch_segment_ops(o)
    o.replace(FRAME_UPDATE, lambda oo, r: None)             # hook before the first run
    o.unreplace(FRAME_UPDATE)
    rng = random.Random(a.seed)
    saves = [p.read_bytes() for p in a.saves]
    st = SaveState(o, saves[0])
    o._heap = st.nebula + 0x10000
    info_addr, str_addr = o.alloc(8 * 0x3A + 16), o.alloc(500 * 16 + 16)
    o.w32(G_INFO, info_addr)
    o.w32(G_STRENGTHS, str_addr)
    errs: list[str] = []
    for sv in saves:
        errs += cases(o, st, sv, rng, a.n, a.control, info_addr, str_addr)
    print(f"needs: {(a.n + 1) * len(saves)} cases, {len(errs)} mismatching")
    print("  coverage (non-zero needs summed over all cases):", ", ".join(f"{k} {v}" for k, v in COVER.items()))
    for e in errs[:8]:
        print("   ", e[:300])
    return 1 if errs else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=100)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
