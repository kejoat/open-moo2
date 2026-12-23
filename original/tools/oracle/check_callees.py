# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle checks of the small routines the auto-resolve combat calls outside its rounds (issue #119), against
`original/tools/combat_callees.py`:

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_callees.py [--exe PATH] [-n 3000]
        [--seed 1] [--only NAME[,NAME...]] [--control]

Checks: `tech` (nine "best known component" lookups 0x56b26 0x568eb 0x56ca2 0x5679e 0x56726 0x5680d 0x5685f 0x5eb39
0x56d3a for sides 0..15 with random tech tables, the real code and the real EXE tables), `structure` (monster branch
of 0x58387), `antaran` (0x646f9, 0x6474b on the three counter arrays), `net` (0x79cf9), `officers` (0x944a3, 0x941c6)
and `shipkill` (0xa163a with the pool routine for real). The colony recalculation (0xe2d72) and the ship validity
check (0x77ff5) are stand-ins whose calls are compared. `--control` plants a model error per check and must exit 1.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import combat as C  # noqa: E402
import combat_callees as X  # noqa: E402
from oracle import check_combat as K  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

CONTROL = {"on": False}
P_STARS = 0x18B06C
A_ANT = 0x19117A                     # three arrays of nine 16-bit counters, 0x12 bytes apart
F_BEST = {"missile": 0x56B26, "beam": 0x568EB, "bomb": 0x56CA2, "shield": 0x5679E, "drive": 0x56726,
          "computer": 0x5680D, "armour": 0x5685F}
F_ATTACK, F_HULL_SPECIAL, F_STRUCTURE, F_NET = 0x5EB39, 0x56D3A, 0x58387, 0x79CF9
F_POOL, F_KILL_OFFICER, F_KILL_SHIP, F_COLONY_UPDATE, F_SHIP_CHECK = 0x944A3, 0x941C6, 0xA163A, 0xE2D72, 0x77FF5
N_STARS = 14


def check_tech(w: K.World, n: int, rng: random.Random):
    """The best known equipment."""
    o = w.o
    for f in F_BEST.values():
        o.unreplace(f)
    tables = X.TechTables.read(o.r16, o.r8)
    bad = []
    for k in range(n):
        buf = bytearray(rng.randbytes(8 * C.PLAYER_REC))
        for p in range(8):                       # techs: mostly 0..3 with many known ones
            b = p * C.PLAYER_REC + X.TECH_KNOWN
            for t in range(250):
                buf[b + t] = rng.choice([0, 1, 3, 3, 3, 2])
        o.write(w.players, bytes(buf))
        look = X.TechLookups(tables, buf)
        for p in range(16):
            hull = rng.randrange(9)
            got = {name: C.s16(o.call(f, eax=p).eax & 0xFFFF) for name, f in F_BEST.items()}
            got["attack"] = C.s16(o.call(F_ATTACK, eax=p).eax & 0xFFFF)
            got["special"] = C.s16(o.call(F_HULL_SPECIAL, eax=p, edx=hull).eax & 0xFFFF)
            want = {name: getattr(look, name)(p) for name in F_BEST}
            want["attack"] = look.attack(p)
            want["special"] = look.hull_special(p, hull)
            if CONTROL["on"] and p == 3 and k % 7 == 0:
                want["bomb"] += 1
            if got != want:
                bad.append((k, p, hull, {a: (got[a], want[a]) for a in got if got[a] != want[a]}))
                break
    return n, bad


def check_structure(w: K.World, n: int, rng: random.Random):
    """Structure points of a hull."""
    o = w.o
    bad = []
    for k in range(n):
        b = bytearray(rng.randbytes(12 * 0x81))
        owner, flag = rng.choice([10, 11, 12, 13, 14, 15, 20]), rng.choice([0, 1, 2, 0x80])
        i = rng.randrange(12)
        b[i * 0x81 + 0x63], b[i * 0x81 + 0x13] = owner, flag
        o.write(w.shiptab, bytes(b))
        ecx = rng.randrange(1, 9999)
        got = C.s16(o.call(F_STRUCTURE, eax=i, ecx=ecx).eax & 0xFFFF)
        want = X.monster_structure(owner, flag)
        if want is None:
            want = ecx
        if CONTROL["on"] and owner == 13 and flag:
            want += 1
        if got != want:
            bad.append((k, owner, flag, got, want))
    return n, bad


def check_antaran(w: K.World, n: int, rng: random.Random):
    """Equipment of the monsters."""
    o = w.o
    bad = []
    for k in range(n):
        arrs = [[rng.choice([-2, -1, 0, 1, 2, 5, rng.randrange(-5, 40)]) for _ in range(9)] for _ in range(3)]
        for j, a in enumerate(arrs):
            for h, v in enumerate(a):
                o.w16(A_ANT + 0x12 * j + 2 * h, v & 0xFFFF)
        h = rng.randrange(9)
        which = rng.choice(["defence", "offence"])
        m = X.AntaranCounters(*[list(a) for a in arrs])
        if which == "defence":
            o.call(0x646F9, eax=h)
            m.defence_lost(h)
        else:
            o.call(0x6474B, eax=h)
            m.offence_lost(h)
            if CONTROL["on"] and h == 3:
                m.c[h] += 1
        got = [[C.s16(o.r16(A_ANT + 0x12 * j + 2 * q)) for q in range(9)] for j in range(3)]
        if got != [m.a, m.b, m.c]:
            bad.append((k, which, h, got, [m.a, m.b, m.c]))
    return n, bad


def check_net(w: K.World, n: int, rng: random.Random):
    """The warp net of a star."""
    o = w.o
    star = o.alloc(X.STAR_REC)
    bad = []
    for k in range(n):
        rec = bytearray(rng.randbytes(X.STAR_REC))
        o.write(star, bytes(rec))
        p = rng.randrange(8)
        got = o.call(F_NET, eax=w.players + p * C.PLAYER_REC, edx=star).eax & 0xFFFFFFFF
        want = X.net_present(rec, p)
        if CONTROL["on"] and p == 5:
            want ^= 1
        if got != want:
            bad.append((k, p, got, want))
    return n, bad


def _officer_world(w: K.World, rng: random.Random):
    """Random leaders, ships and stars for the officer routines."""
    leaders = bytearray(rng.randbytes(K.N_LEADERS * C.LEADER_REC))
    ships = bytearray(rng.randbytes(12 * 0x81))
    stars = bytearray(rng.randbytes(N_STARS * X.STAR_REC))
    for i in range(K.N_LEADERS):
        L = i * C.LEADER_REC
        leaders[L + 0x23] = rng.choice([0, 0, 1, 1, 2])
        leaders[L + 0x35:L + 0x37] = rng.choice([-1, rng.randrange(12), rng.randrange(12), rng.randrange(12)]).to_bytes(2, "little", signed=True)
        leaders[L + 0x37] = rng.choice([0, 1, 5, 200, 255])
        leaders[L + 0x39] = rng.choice([0, 1, 5, 5, 0xFE, 2])
        leaders[L + 0x3A] = rng.choice([0, 3, 7, 8, 255, 9])
    for s in range(12):
        ships[s * 0x81 + 0x74:s * 0x81 + 0x76] = rng.choice([-1, rng.randrange(K.N_LEADERS), rng.randrange(K.N_LEADERS)]).to_bytes(2, "little", signed=True)
    return leaders, ships, stars


def _officer_case(w: K.World, rng: random.Random, f_orig: int, model_fn, extra=None):
    """One officer routine on both sides."""
    o = w.o
    o.w32(P_STARS, w.stars)
    log: list = []
    o.replace(F_COLONY_UPDATE, lambda o_, r: log.append(("colony", C.s8(r["eax"]))))
    o.replace(F_SHIP_CHECK, lambda o_, r: log.append(("check", C.s16(r["eax"]))))
    leaders, ships, stars = _officer_world(w, rng)
    o.write(w.leaders, bytes(leaders))
    o.write(w.shiptab, bytes(ships))
    o.write(w.stars, bytes(stars))
    i = rng.randrange(K.N_LEADERS) if extra is None else rng.randrange(12)
    o.call(f_orig, eax=i)
    mlog: list = []
    model_fn(leaders, ships, stars, i, lambda s: mlog.append(("colony", s)))
    if extra is not None:
        mlog.insert(0, ("check", i))
    d = []
    for name, addr, buf in (("leaders", w.leaders, leaders), ("ships", w.shiptab, ships), ("stars", w.stars, stars)):
        got = o.read(addr, len(buf))
        if got != bytes(buf):
            q = next(j for j in range(len(buf)) if got[j] != buf[j])
            d.append(f"{name} differ at {q}: original {got[q]:#x} model {buf[q]:#x}")
    if log != mlog:
        d.append(f"calls original {log} model {mlog}")
    return i, d


def check_officers(w: K.World, n: int, rng: random.Random):
    """The officer routines."""
    bad = []
    for k in range(n):
        pool = k % 2 == 0
        fn = X.officer_return_to_pool if pool else X.officer_remove
        if CONTROL["on"] and not pool and k % 9 == 1:
            def fn(l, s, st, i, cb, _f=X.officer_remove):
                _f(l, s, st, i, cb)
                l[i * C.LEADER_REC + 0x37] = 1
        i, d = _officer_case(w, rng, F_POOL if pool else F_KILL_OFFICER, fn)
        if d:
            bad.append((k, "pool" if pool else "remove", i, d))
    return n, bad


def check_shipkill(w: K.World, n: int, rng: random.Random):
    """Removal of a destroyed ship from the campaign."""
    bad = []
    for k in range(n):
        def model(l, s, st, i, cb):
            X.remove_campaign_ship(l, s, st, i, cb)
            if CONTROL["on"] and k % 11 == 0:
                s[i * 0x81 + 0x64] = 6
        i, d = _officer_case(w, rng, F_KILL_SHIP, model, extra=True)
        if d:
            bad.append((k, i, d))
    return n, bad


CHECKS = {"tech": check_tech, "structure": check_structure, "antaran": check_antaran, "net": check_net,
          "officers": check_officers, "shipkill": check_shipkill}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="plant a model error per check; must exit 1")
    a = ap.parse_args(argv)
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    CONTROL["on"] = a.control
    failed = 0
    for name in [x for x in a.only.split(",") if x] or list(CHECKS):
        w = K.World(a.exe)
        w.stars = w.o.alloc(N_STARS * X.STAR_REC)
        total, bad = CHECKS[name](w, a.count, random.Random(f"{a.seed}:{name}"))
        failed += len(bad)
        print(f"{name:10s} {total:6d} cases, {len(bad)} mismatches")
        for x in bad[:5]:
            print("   MISMATCH", x)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    try:
        sys.exit(main())
    except OracleError as e:
        print("oracle error:", e, file=sys.stderr)
        sys.exit(2)
