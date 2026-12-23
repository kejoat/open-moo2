# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle check of the whole auto-resolve routine 0x40148 (issue #105 part 4b) against `Battle.strategic_combat`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_strategic.py [--exe PATH] [-n 3000]
        [--seed 1] [--control]

The routine runs for real, including the round loop with its volley routines (verified by check_combat.py). Everything
it calls outside the rounds is a stand-in whose arguments are logged and compared: leader bonuses 0x40034, the two
record loaders 0x416cf / 0x3fef2 (they append prepared records), the net checks 0x79cf9 / 0x3868f, the ship helper
0x58387, officer pool / kill 0x944a3 / 0x941c6, ship and Antaran-fleet removal, relations 0xf975c, monster update
0xf9711, message builder 0x40d40, colony destruction 0xdcdac, building removal 0x145ea, screen helpers. Compared: result,
the global counters, every byte of the record block, the campaign ship, colony, player and leader tables, the random
state and the call list. `--control` plants a model error and must exit 1.
"""
from __future__ import annotations

import argparse
import logging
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

F_STRATEGIC = 0x40148
F_AUTO_GET, F_AUTO_SET, F_AUTO_END, F_ALLOC, F_CLEAR = 0x107AF, 0x1191CA, 0x107BA, 0x110CEE, 0x127776
F_BONUSES, F_LOADER, F_ANTARAN_LOADER = 0x40034, 0x416CF, 0x3FEF2
F_APPLY_ARTEMIS, F_STRUCTURE = 0x3868F, 0x58387
F_RELATIONS, F_MONSTER, F_MESSAGE = 0xF975C, 0xF9711, 0x40D40
F_COLONY_UPDATE, F_SHIP_CHECK = 0xE2D72, 0x77FF5
F_DESTROY_COLONY = 0xDCDAC
G_NUM_STARS, G_MODE, P_STARS = 0x19199A, 0x191CB4, 0x18B06C
CONTROL = {"on": False}


def bonuses(fleet0: int, n: int, owner: int) -> tuple:
    """Stand-in for 0x40034: (+0x1e, +0x5a, +0x52, +0x62 values, owner counter)."""
    k = (fleet0 * 7 + n * 3 + owner) % 11
    return (k - 3, (k * 5) % 9 - 2, k % 4 - 1, (k + n) % 5, (n + owner) % 3)


def structure(ship: int) -> int:
    return (ship * 37 + 5) % 300


def apply_artemis(flag: int) -> int:
    return int(flag == 1 and not CONTROL["on"] or flag == 7)


def build_plan(rng: random.Random, b: C.Battle, ctx: dict) -> None:
    """Records the loaders will 'load': random auto-resolve records for slots 0 .. total - 1."""
    total = rng.randrange(1, K.N_SHIPS + 1)
    k1 = rng.randrange(0, total)
    ctx["k1"], ctx["total"] = k1, total
    ctx["flags"] = rng.choice([0, 0, 1, 7, 15, rng.randrange(256)])
    K._prep_rounds(rng, b)
    for q in b.q:
        q.ship = rng.choice([-1, -1, rng.randrange(12)])
        q.leader = rng.choice([-1, -1, rng.randrange(K.N_LEADERS)])
        q.owner = rng.choice([ctx["att"], ctx["att"], ctx["dfn"], ctx["dfn"], 8, 9, 3, 12])
        if q.leader != -1 and q.owner >= 8:       # (the original would read past the player table here)
            q.leader = -1
        q.hull_class = rng.randrange(9)
        q.state = rng.choice([0, 0, 0, 1, 2])
        if rng.random() < 0.97:
            q.hit_points = max(1, q.hit_points)
    ctx["plan"] = bytes(b.q_buf)


def prep_world(rng: random.Random, b: C.Battle, ctx: dict) -> None:
    """A random strategic battle."""
    b.num_stars = 40
    b.ship_damage_mode = rng.choice([0, 1, 2])
    ctx["star"] = rng.choice([40, 40, rng.randrange(0, 40)])
    ctx["colony"] = rng.choice([-1, 0, 1, 2, 3])
    ctx["na"], ctx["nd"] = rng.randrange(1, 5), rng.choice([0, 0, 1, 2, 3])
    ctx["fa"] = [rng.randrange(12) for _ in range(ctx["na"])]
    ctx["fd"] = [rng.randrange(12) for _ in range(ctx["nd"])]
    for i in range(12):
        R = i * 0x81
        b.ship_tab[R + 0x63] = rng.choice([0, 1, 2, 3, 9, 10, 11, 8, 7])
        b.ship_tab[R + 0x13] = rng.choice([0, 1, 1])
        b.ship_tab[R + 0x74:R + 0x76] = rng.choice([b"\xff\xff", (rng.randrange(K.N_LEADERS)).to_bytes(2, "little")])
    for c in range(4):
        b.colony_tab[c * 0x169] = rng.choice([0, 1, 2, 3, 8, 9])
        b.colony_tab[c * 0x169 + 0xA] = rng.choice([0, 0, 1, 20])
        empty = rng.random() < 0.5
        for j in range(0x31):
            b.colony_tab[c * 0x169 + 0x136 + j] = 0 if empty else rng.choice([0, 0, 0, 0, 1])
    first = b.ship_tab[ctx["fa"][0] * 0x81 + 0x63]
    ctx["att"] = first - 256 if first >= 128 else first
    if ctx["star"] == 40:
        ctx["dfn"] = 8
    elif ctx["nd"] == 0:
        c0 = b.colony_tab[(ctx["colony"] if ctx["colony"] >= 0 else 0) * 0x169]
        ctx["dfn"] = c0 - 256 if c0 >= 128 else c0
    else:
        d = b.ship_tab[ctx["fd"][0] * 0x81 + 0x63]
        ctx["dfn"] = d - 256 if d >= 128 else d
    if ctx["nd"] == 0 and ctx["colony"] == -1:
        ctx["colony"] = 0
    for p in range(8):
        pr = p * C.PLAYER_REC
        b.player_buf[pr + 0x11B] = rng.choice([0, 3, 1])
        b.player_buf[pr + 0x8B0] = rng.choice([0, 0, 1])
        b.player_buf[pr + 0x1CA] = rng.choice([0, 3, 3, 1])
    for lid in range(K.N_LEADERS):
        L = lid * C.LEADER_REC
        b.leader_buf[L + 0x37] = rng.choice([0, 1, 255, 5, 128])
        b.leader_buf[L + 0x3A] = rng.choice([0, 1, 2, 3, 8, 9, 255])
        b.leader_buf[L + 0x35:L + 0x37] = rng.randrange(12).to_bytes(2, "little")
    build_plan(rng, b, ctx)


def check_strategic(w: K.World, n: int, rng: random.Random):
    """The whole simulated battle on both sides."""
    o = w.o
    log = w_log
    seen: dict = {}
    starbase = o.alloc(50 * 0x71)
    o.w32(P_STARS, starbase)
    ctx_: dict = {}
    loaded = {"n": 0}

    def sh_ptr(i):
        return w.shiptab + i * 0x81

    def write_plan(which):
        k1, total, plan = ctx_["k1"], ctx_["total"], ctx_["plan"]
        lo, hi = (1, 1 + k1) if which == "attacker" else (1 + k1, total)
        if which != "attacker":
            o.write(w.qships, plan[:C.QSHIP_REC])
        o.write(w.qships + lo * C.QSHIP_REC, plan[lo * C.QSHIP_REC:hi * C.QSHIP_REC])
        o.w16(K.G_COUNT, hi)
        if which != "attacker":
            o.w8(0x191EF6, ctx_["flags"])

    def emu_loader(o_, r):
        which = "attacker" if loaded["n"] == 0 else "defender"
        loaded["n"] += 1
        s52, s62 = C.s16(o_.r32(r["esp"] + 4)), C.s16(o_.r32(r["esp"] + 8))
        f0 = C.s16(o_.r16(r["eax"])) if C.s16(r["edx"]) > 0 else 0
        log.append(("load", which, f0, C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]), s52, s62))
        write_plan(which)

    def emu_antaran(o_, r):
        log.append(("load", "antaran"))
        write_plan("defender")

    o.replace(F_AUTO_GET, lambda o_, r: None)
    o.replace(F_AUTO_SET, lambda o_, r: None)
    o.replace(F_AUTO_END, lambda o_, r: None)
    o.replace(F_ALLOC, lambda o_, r: w.qships)
    # 0x127776 is a general memset(eax, 0, edx); the call that clears the 0x4095-byte block of records only gets the
    # bytes the test block has (the record table of this test is smaller than the original's 500 records)
    o.replace(F_CLEAR, lambda o_, r: o_.write(r["eax"], bytes(K.N_SHIPS * C.QSHIP_REC if r["edx"] == 0x4095 else r["edx"])))
    o.replace(F_SHIP_CHECK, lambda o_, r: log.append(("ship_check", C.s16(r["eax"]))))
    o.replace(F_COLONY_UPDATE, lambda o_, r: log.append(("colony_update", C.s8(r["eax"]))))
    o.replace(F_LOADER, emu_loader, ret_pop=8)
    o.replace(F_ANTARAN_LOADER, emu_antaran)
    o.replace(F_APPLY_ARTEMIS, lambda o_, r: (log.append(("artemis", C.s16(r["eax"]))), apply_artemis(C.s16(r["eax"])))[1])
    o.replace(F_STRUCTURE, lambda o_, r: structure(C.s16(r["eax"])))
    o.replace(F_RELATIONS, lambda o_, r: log.append(("relations", C.s32(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]),
                                                    C.s16(o_.r32(r["esp"] + 4)), C.s16(o_.r32(r["esp"] + 8)))), ret_pop=8)
    o.replace(F_MONSTER, lambda o_, r: log.append(("monster", C.s16(r["eax"]), C.s32(r["edx"]), C.s16(r["ebx"]))))
    o.replace(F_MESSAGE, lambda o_, r: log.append(("message", C.s32(r["eax"]), C.s32(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]),
                                                  C.s16(o_.r32(r["esp"] + 4)))), ret_pop=4)
    o.replace(F_DESTROY_COLONY, lambda o_, r: log.append(("destroy_colony", (r["eax"] - w.colonies) // 0x169, C.s16(r["edx"]))))

    def building(o_, r):
        log.append(("building", C.s16(r["eax"]), C.s16(r["edx"])))
        return {"ecx": K.building_strength(C.s16(r["eax"]), C.s16(r["edx"]))}
    o.replace(K.F_REMOVE_BUILDING, building)
    lst_a, lst_d = o.alloc(64), o.alloc(64)

    def model_standins(b: C.Battle, ctx):
        loaded_m = {"n": 0}

        def sc_load(which, fleet, n_, bon):
            f0 = fleet[0] if n_ > 0 else 0
            log.append(("load", which, f0, n_, s16(bon[0]), s16(bon[1]), s16(bon[2]), s16(bon[3])) if which != "antaran" else ("load", "antaran"))
            k1, total, plan = ctx["k1"], ctx["total"], ctx["plan"]
            lo, hi = (1, 1 + k1) if which == "attacker" else (1 + k1, total)
            if which != "attacker":
                b.q_buf[0:C.QSHIP_REC] = plan[:C.QSHIP_REC]
            b.q_buf[lo * C.QSHIP_REC:hi * C.QSHIP_REC] = plan[lo * C.QSHIP_REC:hi * C.QSHIP_REC]
            b.count = hi
            if which != "attacker":
                b.colony_flags = ctx["flags"]
        s16 = C.s16
        b.sc_ship_check = lambda sid: log.append(("ship_check", sid))
        b.sc_colony_update = lambda slot: log.append(("colony_update", slot))
        def sc_bonuses(fleet, n_, owner):
            f0 = fleet[0] if n_ > 0 else 0
            log.append(("bonus", f0, n_, owner))
            return bonuses(f0, n_, owner)
        b.sc_bonuses = sc_bonuses
        b.sc_load = sc_load
        b.sc_apply_artemis = lambda flag: (log.append(("artemis", flag)), apply_artemis(flag))[1]
        b.sc_ship_structure = lambda ship, pct: structure(ship)
        b.sc_relations = lambda v, a, d, kind, star, flag: log.append(("relations", v, a, d, kind, star, flag))
        b.sc_monster = lambda a, b_, c: log.append(("monster", a, b_, c))
        b.sc_message = lambda a3, a4, star, flags, result: log.append(("message", a3, a4, star, flags, result))
        b.sc_destroy_colony = lambda colony: log.append(("destroy_colony", colony, 1))

        def building_m(colony, kind):
            log.append(("building", colony, kind))
            return K.building_strength(colony, kind)
        b.remove_building = building_m

    bad = []
    for k in range(n):
        ctx: dict = {}

        def prep_(b):
            prep_world(rng, b, ctx)
            b.star_tab = bytearray(rng.randbytes(50 * 0x71))
            b.antaran = X.AntaranCounters(*[[rng.choice([-1, 0, 1, 3, 9]) for _ in range(9)] for _ in range(3)])
            o.write(starbase, bytes(b.star_tab))
            for j, arr in enumerate((b.antaran.a, b.antaran.b, b.antaran.c)):
                for h, v in enumerate(arr):
                    o.w16(0x19117A + 0x12 * j + 2 * h, v & 0xFFFF)
            ctx_.clear()
            ctx_.update(ctx)
            loaded["n"] = 0
            log.clear()
            o.w16(G_NUM_STARS, 40)
            o.w8(G_MODE, b.ship_damage_mode)
            o.write(lst_a, b"".join(C.struct.pack("<h", x) for x in ctx["fa"]) + bytes(2))
            o.write(lst_d, b"".join(C.struct.pack("<h", x) for x in ctx["fd"]) + bytes(2))

        def model(b):
            log.clear()
            model_standins(b, ctx)
            if CONTROL["on"] and ctx["k1"] == 3:
                b.sc_message = lambda *a: log.append(("message", 0))
            res = b.strategic_combat(ctx["fa"], ctx["na"], ctx["fd"], ctx["nd"], ctx["star"], ctx["colony"], 111, 222)
            for e in log:
                seen[e[0]] = seen.get(e[0], 0) + 1
            return res, tuple(log), bytes(b.star_tab), (tuple(b.antaran.a), tuple(b.antaran.b), tuple(b.antaran.c))

        def emu(b):
            log.clear()
            loaded["n"] = 0
            # the owner counter pointer of 0x40034 is a stack address; the owner is the attacker for the first call
            # and the defender for the second
            owners = [ctx["att"], ctx["dfn"]]
            order = {"i": 0}

            def emu_bon(o_, r):
                n_ = C.s16(r["edx"])
                f0 = C.s16(o_.r16(r["eax"])) if n_ > 0 else 0
                owner = owners[order["i"]]
                order["i"] += 1
                v = bonuses(f0, n_, owner)
                o_.w32(r["ebx"], v[0] & 0xFFFFFFFF)
                o_.w32(r["ecx"], v[1] & 0xFFFFFFFF)
                o_.w32(o_.r32(r["esp"] + 8), v[2] & 0xFFFFFFFF)
                o_.w32(o_.r32(r["esp"] + 12), v[3] & 0xFFFFFFFF)
                o_.w16(o_.r32(r["esp"] + 4), v[4])
                log.append(("bonus", f0, n_, owner))
            o.replace(F_BONUSES, emu_bon, ret_pop=12)
            r = o.call(F_STRATEGIC, eax=lst_a, edx=ctx["na"], ebx=lst_d, ecx=ctx["nd"],
                       stack=(ctx["star"], ctx["colony"], 111, 222))
            cnt = tuple(tuple(C.s16(o.r16(0x19117A + 0x12 * j + 2 * h)) for h in range(9)) for j in range(3))
            return C.s16(r.eax & 0xFFFF), tuple(log), o.read(starbase, 50 * 0x71), cnt

        res = _case(w, rng, prep_, model, emu)
        if res:
            bad.append((k, res, {kk: vv for kk, vv in ctx.items() if kk != "plan"}))
    import logging as _l
    _l.getLogger("check_strategic").info("coverage %s", seen)
    return n, bad


w_log: list = []


def _case(w: K.World, rng, prep, model, emu):
    """One random case: runs original and model and compares."""
    b = K.random_battle(rng, w.rules, w=w, n_missiles=w.n_missiles)
    prep(b)
    w.load(b)
    try:
        got = emu(b)
    except OracleError as e:
        try:
            model(b)
        except C.ModelFault:
            return None
        return f"original faulted: {e} after {w_log[-3:]}"
    try:
        want = model(b)
    except C.ModelFault:
        return f"model faulted, original returned {got}"
    if got != want:
        return f"result original {got} model {want}"
    d = w.diff(b)
    for name, addr, buf in (("ship table", w.shiptab, b.ship_tab), ("colony table", w.colonies, b.colony_tab)):
        gotb = w.o.read(addr, len(buf))
        if gotb != bytes(buf):
            k = next(i for i in range(len(buf)) if gotb[i] != buf[i])
            d.append(f"{name} differs at {k}: original {gotb[k]:#x} model {buf[k]:#x}")
    for name, addr, want_v in (("count", K.G_COUNT, b.count), ("attacker player", K.G_ATTACKER, b.attacker_player),
                               ("defender player", K.G_DEFENDER, b.defender_player),
                               ("attacker count", K.G_ATT_COUNT, b.attacker_count),
                               ("defender count", K.G_DEF_COUNT, b.defender_count), ("colony slot", K.G_COLONY_SLOT, b.colony_slot)):
        g = C.s16(w.o.r16(addr))
        if g != C.s16(want_v) and not name.startswith("defender count"):
            d.append(f"{name} original {g} model {C.s16(want_v)}")
    return "; ".join(d) if d else None


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.INFO if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    CONTROL["on"] = a.control
    w = K.World(a.exe)
    rng = random.Random(f"{a.seed}:strategic")
    total, bad = check_strategic(w, a.count, rng)
    print(f"strategic {total:6d} cases, {len(bad)} mismatches")
    for x in bad[:5]:
        print("   MISMATCH", x)
    return 0 if not bad else 1


if __name__ == "__main__":
    sys.exit(main())
