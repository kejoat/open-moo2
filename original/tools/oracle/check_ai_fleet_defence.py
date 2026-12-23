# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the fleet planner's defence moves (#192): the original's 0xD9F85 against `ai_fleet_defence.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_fleet_defence.py SAVE.GAM ...
        [-n 200] [--seed 1] [--exe PATH] [--only defence|ratios] [--control]

One case = a random variation of a save (`fleet_harness.mutate_fleets` plus threats: ships of other empires flying to
or parked at the empire's colonised stars, monsters in orbit of or flying to them, missions, the any-star drive bit,
the supply technologies), the original's whole AI data pass in the emulator, then the planner globals (empire, player
record, star marks, monster marks, the colonised-star count of the empire info) and 0xD9F85 on both sides. Compared:
every game table, the fleet index, the two travel caches, the star marks and the generator state. The bytes the
original reads from an unwritten stack slot (see the model's docstring) are captured at the entry of 0xD9A7E and given
to the model. Stage `ratios` runs 0xFEB70 alone on random fractions. `--control` plants a model error (the check must
then fail). Exit 0 only if every case matches.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

import unicorn

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_fleet_defence as FD  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.fleet_harness import G_MARKS, G_MONSTERS, G_P, G_PREC, FleetEnv, mutate_fleets, put  # noqa: E402

FN_DEFENCE, FN_ASSIGN, FN_RATIOS, FN_MEMMOVE = 0xD9F85, 0xD9A7E, 0xFEB70, 0x1399FF
G_INFO = 0x1A2204
# 0xD9A7E: entry ESP - 12 = EBP after ENTER, EBP - 0x82 - 0x92 = the "first covered turn" bytes per star
STALE_OFF = 12 + 0x82 + 0x92


def mutate_threats(save: bytes, rng: random.Random, p: int) -> bytes:
    """A save variation with more threats against the empire."""
    b = bytearray(mutate_fleets(save, rng))
    g = E.Game.from_save(bytes(b))
    if rng.random() < 0.4:                                  # more colonised stars of the empire
        for s in range(g.num_stars):
            if rng.random() < 0.3:
                b[E.STAR_OFF + s * E.STAR_SIZE + 0x38] |= 1 << p
        g = E.Game.from_save(bytes(b))
    own = [s for s in range(g.num_stars) if g.stars.u8(s, 0x38) >> p & 1]
    gift = rng.random() < 0.4                               # many defenders: other empires' ships change sides
    for q in range(g.num_players):
        po = E.PLAYER_OFF + q * E.PLAYER_SIZE
        for off in (0x172, 0x1C7, 0x1CB):
            if rng.random() < 0.2:
                b[po + off] = rng.choice((0, 3))
    for i in range(g.num_ships):
        so = E.SHIP_OFF + i * E.SHIP_SIZE
        owner = struct.unpack_from("<b", b, so + 0x63)[0]
        if b[so + 0x64] >= 3:
            continue
        if gift and owner < 8 and rng.random() < 0.4:
            b[so + 0x63] = owner = p
        if rng.random() < 0.15:
            b[so + 0x17 + 1] ^= 0x08                            # the any-star drive bit (bit 11)
        if owner == p:
            if rng.random() < 0.4:
                b[so + 0x7F] = rng.randrange(9)
            if rng.random() < 0.1:                          # a fresh order: still at a star
                b[so + 0x64] = 2
                put(b, so + 0x65, "h", 1000 + rng.randrange(g.num_stars))
                st = rng.randrange(g.num_stars)
                put(b, so + 0x67, "h", g.stars.i16(st, 0xF))
                put(b, so + 0x69, "h", g.stars.i16(st, 0x11))
            continue
        if not own:
            continue
        r = rng.random()
        if r < 0.04 and owner < 8:                          # becomes a monster
            b[so + 0x63] = rng.randrange(8, 15)
            owner = b[so + 0x63]
        if owner >= 8:
            b[so + 0x14] = rng.random() < 0.8
        r = rng.random()
        s = rng.choice(own)
        if r < 0.25:                                        # flying to an own star
            b[so + 0x64] = rng.choice((1, 1, 2)) if owner < 8 else rng.choice((1, 2))
            put(b, so + 0x65, "h", s + (500 if b[so + 0x64] == 1 else 1000))
            b[so + 0x6D] = rng.choice((1, 2, 3, 5, 8, 9, 10, 14))
            if b[so + 0x64] == 2:                           # a fresh order: still at its star
                st = rng.randrange(g.num_stars)
                put(b, so + 0x67, "h", g.stars.i16(st, 0xF))
                put(b, so + 0x69, "h", g.stars.i16(st, 0x11))
        elif r < 0.35:                                      # parked at an own star
            b[so + 0x64] = 0
            put(b, so + 0x65, "h", s)
            put(b, so + 0x67, "h", g.stars.i16(s, 0xF))
            put(b, so + 0x69, "h", g.stars.i16(s, 0x11))
    return bytes(b)


def mutate_tables(env: FleetEnv, f, rng: random.Random, p: int) -> None:
    """Random variation of the data pass tables the routine reads (en route, visible, threat and reach per turn, ship
    strengths), written identically to the emulator and the model."""
    import ai_fleets as AF
    fd, g = f.fd, f.g
    vals = (0, 1, 2, 5, 20, 100, 400, 1500, 30000, 70000)
    own = [s for s in range(g.num_stars) if g.stars.u8(s, 0x38) >> p & 1]
    changed = set()
    if rng.random() < 0.6:
        for s in own:
            for foe in range(g.num_players):
                if foe == p or rng.random() < 0.5:
                    continue
                first = rng.randrange(12)
                for t in range(10):
                    fd.w8("enroute", s * 0x50 + foe * 10 + t, rng.choice((1, 2)) if t >= first else 0)
                fd.w8("visible", s * 8 + foe, rng.random() < 0.3)
                for t in range(10):
                    fd.w32("at_star", s * 0xA00 + foe * 0x140 + p * 0x28 + t * 4, rng.choice(vals))
                    fd.w32("reach", s * 0xA00 + p * 0x140 + foe * 0x28 + t * 4,
                            rng.choice(vals + (0xFFFFFFFF,) * 3 + (90000,) * 3))
        changed |= {"enroute", "visible", "at_star", "reach"}
    if rng.random() < 0.5:
        for i in range(g.num_ships):
            if rng.random() < 0.5:
                for foe in range(8):
                    v = rng.choice((0, 1, 10, 50, 300, 2000, 30000, 40000))
                    fd.w16("strength", i * 16 + foe * 2, v)
                    fd.w16("strength_neb", i * 16 + foe * 2, v // 2)
        changed |= {"strength", "strength_neb"}
    if rng.random() < 0.5:                                  # travel caches: many equal turn counts
        for i in range(g.num_ships):
            if g.ships.i8(i, 0x63) != p:
                continue
            loc = g.ships.i16(i, 0x65)
            tset = rng.choice(((1, 2, 2, 3, 3, 4, 9, 12), (2, 2, 2, 3), (1,)))
            for s in own:
                t, hop = rng.choice(tset), rng.choice((s, s, s, rng.randrange(g.num_stars), 0x48))
                if 0 <= loc < 0x48 and rng.random() < 0.7:
                    c = loc * 0x900 + s * 0x20 + p * 4
                    fd["stop_cache"][c:c + 4] = bytes((t, hop, rng.choice((t, t, t - 1)), hop))
                elif loc >= 0x48 and rng.random() < 0.7:
                    fd["ship_turns2"][i * 0x90 + s * 2:i * 0x90 + s * 2 + 2] = bytes((t, hop))
        changed |= {"stop_cache", "ship_turns2"}
    o = env.o
    for name, gaddr, _size in AF.DATA_TABLES:
        if name in changed:
            o.write(o.r32(gaddr), bytes(fd.t[name]))


CASE_TABLES = ("turns", "stop_cache", "ship_turns", "ship_turns2", "reach", "at_star", "visible", "ship_list", "fleet",
               "strength", "strength_neb", "enroute", "range", "range_ext", "info")


def fnv64(b: bytes) -> int:
    h = 0xCBF29CE484222325
    for x in b:
        h = (h ^ x) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


def save_image(save: bytes, f) -> bytes:
    """The save with the model's game tables (the state after the data pass) patched in."""
    from oracle.fleet_harness import COUNT_OFF, FILE_OFF
    from oracle.save_state import TABLES
    g = f.g
    b = bytearray(save)
    mine = {"ship": g.ships, "player": g.players, "star": g.stars, "colony": g.colonies, "planet": g.planets,
            "leader": g.leaders}
    for name, off in FILE_OFF.items():
        n = TABLES[name][1] * TABLES[name][2]
        b[off:off + n] = bytes(mine[name].data[:n])
    put(b, COUNT_OFF["ship"], "H", g.num_ships)
    return bytes(b)


def write_case(out, name: str, p: int, tactical: int, f, stale: bytes, marks: bytes) -> None:
    """Inputs of one case for the C++ comparison (tests/sim/ai_fleet_defence_parity_test.cpp); the save image itself
    goes next to the case file (local only, never committed)."""
    out.write(f"case {name} {p} {tactical} {f.g.num_stars} {f.fd.ship_list_count}\n")
    out.write(f"stale {stale.hex()}\nmarks {marks.hex()}\n")
    for t in CASE_TABLES:
        out.write(f"t {t} {bytes(f.fd.t[t]).hex()}\n")


def write_want(out, f) -> None:
    """Writes the expected state for the C++ test."""
    g, fd = f.g, f.fd
    out.write(f"want ships {bytes(g.ships.data[:g.num_ships * 0x81]).hex()}\n")
    out.write(f"want fleet {bytes(fd.t['fleet']).hex()}\n")
    out.write(f"want marks {bytes(f.star_marks).hex()}\n")
    out.write(f"want hashes {fnv64(bytes(fd.t['ship_turns2']))} {fnv64(bytes(fd.t['stop_cache']))}\nend\n")


def check_ratios(env: FleetEnv, rng: random.Random, n: int, control: bool) -> int:
    """Compares the strength ratio routine on extreme numbers."""
    o, bad = env.o, 0
    pick = (0, 1, 2, 3, 5, 7, 10, 100, 1000, 65535, 70000, 0x7FFFFFFF, 0xFFFFFFFF)
    for _ in range(n):
        a, c = rng.choice(pick + (rng.getrandbits(32), rng.randrange(50))), rng.choice(pick + (rng.randrange(50),))
        bb, d = rng.choice(pick[1:] + (rng.randrange(1, 50),)), rng.choice(pick[1:] + (rng.getrandbits(32) | 1,))
        if rng.random() < 0.3:
            k = rng.randrange(1, 9)
            a, bb, c, d = a * k % 2**32, bb, c, d
        want = o.call(FN_RATIOS, eax=a, edx=bb, ebx=c, ecx=d).eax
        want = want - 2**32 if want & 0x80000000 else want
        got = FD.compare_ratios(a, bb, c, d)
        if control:
            got = -got
        if got != want:
            bad += 1
            if bad <= 5:
                print(f"ratios {a}/{bb} vs {c}/{d}: orig {want} model {got}")
    return bad


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("saves", nargs="+")
    ap.add_argument("-n", type=int, default=200)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--exe", default=None)
    ap.add_argument("--only", choices=("defence", "ratios"), default=None)
    ap.add_argument("--control", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--write-cases", metavar="DIR", help="also write the matching cases for the C++ comparison here "
                    "(cases.txt plus one save image per case; local only)")
    a = ap.parse_args()
    saves = [Path(s).read_bytes() for s in a.saves]
    env = FleetEnv(a.exe or default_exe(), saves)
    o = env.o
    # the library memmove switches segment registers, which the emulator cannot run: a byte copy stands in
    o.replace(FN_MEMMOVE, lambda oo, r: oo.write(r["eax"], oo.read(r["edx"], r["ebx"])))
    marks, monsters = o.alloc(720), o.alloc(72)
    o.w32(G_MARKS, marks)
    o.w32(G_MONSTERS, monsters)
    rng = random.Random(a.seed)
    bad = 0
    if a.only in (None, "ratios"):
        b = check_ratios(env, rng, a.n * 10, a.control)
        print(f"ratios: {a.n * 10} cases, {b} mismatches")
        bad += b
    if a.only == "ratios":
        return 1 if bad else 0
    stale: dict = {}

    def grab(uc, address, size, _):
        esp = uc.reg_read(unicorn.x86_const.UC_X86_REG_ESP)
        stale["b"] = bytes(uc.mem_read(esp - STALE_OFF, 72))
    o.uc.hook_add(unicorn.UC_HOOK_CODE, grab, None, FN_ASSIGN, FN_ASSIGN)
    if a.control:
        FD.MISSION_DEFEND = 4
    FD.COVER.clear()
    cases = 0
    out = None
    if a.write_cases:
        Path(a.write_cases).mkdir(parents=True, exist_ok=True)
        out = open(Path(a.write_cases) / "cases.txt", "w", encoding="ascii")
    for si, base in enumerate(saves):
        g0 = E.Game.from_save(base)
        owners = [q for q in range(g0.num_players) if any(g0.stars.u8(s, 0x38) >> q & 1 for s in range(g0.num_stars))]
        for k in range(a.n):
            p = rng.choice(owners)
            save = mutate_threats(base, rng, p)
            case = env.case(save)
            f = case.f
            # the planner's globals and a variation of the colonised-star count (weak flag below 4)
            o.w16(G_P, p)
            o.w32(G_PREC, env.st.addr("player", p))
            init = bytes(rng.random() < 0.05 for _ in range(720))
            o.write(marks, init)
            o.write(monsters, bytes(72))
            mutate_tables(env, f, rng, p)
            if rng.random() < 0.5:
                v = rng.choice((0, 1, 2, 3, 4, 5, 9))
                o.w16(o.r32(G_INFO) + p * 0x3A + 6, v)
                f.fd.w16("info", p * 0x3A + 6, v)
            fleet = o.r32(0x1A21C8)                         # empire 0 may write in front of the fleet index
            if fleet % 0x1000 == 0:
                try:
                    o.uc.mem_map(fleet - 0x1000, 0x1000)
                except Exception:  # noqa: BLE001 - already mapped
                    pass
            stale.clear()
            try:
                o.call(FN_DEFENCE, max_insn=2_000_000_000)
            except Exception as e:  # noqa: BLE001
                print(f"save {si} case {k} p {p}: original failed: {e}")
                bad += 1
                continue
            f.p = p
            f.star_marks = bytearray(init)
            pending = None
            if out is not None:
                import io
                pending = io.StringIO()
                name = f"case-{si}-{k}.GAM"
                (Path(a.write_cases) / name).write_bytes(save_image(save, f))
                write_case(pending, name, p, o.r8(0x191CB4), f, stale.get("b", b"\xff" * 72), init)
            try:
                FD.defence(f, stale.get("b"))
            except Exception as e:  # noqa: BLE001
                print(f"save {si} case {k} p {p}: model failed: {e!r}")
                bad += 1
                continue
            errs = env.compare(case, data=("fleet", "ship_turns2", "stop_cache"))
            got = o.read(marks, 720)
            if got != bytes(f.star_marks):
                i = next(j for j in range(720) if got[j] != f.star_marks[j])
                errs.append(f"star marks star {i // 10} turn {i % 10}: orig {got[i]} model {f.star_marks[i]}")
            cases += 1
            if pending is not None and not errs:
                write_want(pending, f)
                out.write(pending.getvalue())
            if errs:
                bad += 1
                if bad <= 10:
                    print(f"save {si} case {k} p {p}: " + "; ".join(errs[:4]))
    if out is not None:
        out.close()
    print(f"defence: {cases} cases, {bad} mismatching")
    print("coverage: " + ", ".join(f"{k} {v}" for k, v in sorted(FD.COVER.items())))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
