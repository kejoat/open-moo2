# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the leader model: original/tools/leaders.py against the original's routines (issue #112).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_leaders.py [--exe PATH] [-n 3000] [--seed 1]
                                                                                       [--only NAME[,NAME]] [--control]

Per case a random world is poked into the emulator (eight 0xEA9-byte player records, the 67 leader records, a ship table
and a star table, the empire count, the stardate and the generator), one routine runs, and the player, leader, ship and
star tables, the registers, the effect lists (colony recalculation and technology gain, recorded by stand-ins for the
callees; the tech availability test is a stand-in too) and the random state are compared with the model.
`--control` changes rule values of the model on purpose; the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import diplomacy as D  # noqa: E402
import leaders as L  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

PLAYERS_PTR, SHIPS_PTR, STARS_PTR, LEADERS_PTR = 0x18FF98, 0x18FF9C, 0x18B06C, 0x18B0DC
G_COUNT, G_NSTARS, G_STARDATE, RNG_STATE = 0x191998, 0x19199A, 0x18AFD8, 0x1B1E34
ADDR = dict(count0=0x9776C, count1=0x977AF, chance=0x9781D, cand=0x97C2D, pick=0x97B2D, make=0x97AD4, roll=0x97A66,
            xp=0x97C64, xp_pass=0x92FDA, release=0x933F2, timers=0x934CF, unassign=0x944A3, die=0x941C6,
            limbo=0x94376, commit=0x9718F, gift=0x99223, colony=0x98CEB, ship=0x98DAD, reset=0x979A0,
            level=0x94951, counted=0x9773F, cost=0x97A2D, famous=0x9488F, marooned=0x97F8D, newgame=0x98489)
CALLEES = dict(recalc_star=0xE2AB1, recalc_empire=0xE2D72, gate=0xE412B, gain=0xE4204)
SIZE = D.SLOTS * D.REC
NSHIPS, NSTARS = 12, 12


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


def gate(p: int, tech: int) -> bool:
    """Stand-in for the tech availability test (both sides): odd, non-zero technology ids pass."""
    return tech != 0 and tech & 1 == 1


def rand_table(rng: random.Random) -> bytearray:
    """Random tables of players, leaders, ships and stars."""
    t = bytearray(SIZE)
    for p in range(D.SLOTS):
        base = p * D.REC
        t[base + L.O_GOVERNMENT] = rng.randrange(9)
        t[base + L.O_PICK_BIG] = rng.choice([0, 0, 1])
        t[base + L.O_PICK_SMALL] = rng.choice([0, 0, 1])
        t[base + L.O_PICK_FAMOUS] = rng.choice([0, 1])
        t[base + L.O_PENDING_OFFER] = rng.choice([0xFF, rng.randrange(L.LEADERS), rng.randrange(L.LEADERS)])
        t[base + L.O_LAST_HIRE:base + L.O_LAST_HIRE + 2] = rng.choice(
            [0, 0, 35000, 35010, 35100, 34000, rng.randrange(0x10000)]).to_bytes(2, "little")
        t[base + L.O_HIRED_FLAG] = rng.choice([0, 1])
        t[base + D.O_RACE] = rng.randrange(14)
        t[base + L.O_CONTROL] = rng.choice([100, 100, 0, 1, 3, 5])
        t[base + L.O_NO_RESEARCH_FLAG] = rng.choice([0, 0, 1])
        t[base + L.O_TREASURY:base + L.O_TREASURY + 4] = (rng.choice([0, 100, 1000, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF, rng.randrange(1 << 32), rng.randrange(3000)])).to_bytes(4, "little")
    return t


def rand_leaders(rng: random.Random, n: int) -> bytearray:
    b = bytearray(L.LEADERS * L.LREC)
    for lid in range(L.LEADERS):
        r = lid * L.LREC
        for k in range(L.LREC):
            b[r + k] = rng.randrange(256)
        kind = rng.choice([0, 1])
        b[r + L.L_KIND] = kind if rng.random() < 0.97 else rng.randrange(256)
        b[r + L.L_EMPLOYER] = rng.choice([0xFF, 0xFF, 0xFF] + list(range(n)) * 2 + [rng.randrange(8)])
        b[r + L.L_STATUS] = rng.choice([0xFF, 0xFF, 0, 0, 1, 1, 2, 3, 4, 4, 5, 0xFE])
        e = rng.choice([0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000, 5000, 29999, 30000, 32767, 0x8000,
                        rng.randrange(0x10000)])
        b[r + L.L_EXP:r + L.L_EXP + 2] = e.to_bytes(2, "little")
        sk = rng.choice([0, 0x40, 0x80, 0xC0, 0x100, 0x200, rng.getrandbits(32)])
        b[r + L.L_SKILLS:r + L.L_SKILLS + 4] = sk.to_bytes(4, "little")
        sp = rng.choice([0, 0x10, 0x20, 0x30, rng.getrandbits(32)])
        b[r + L.L_SPECIAL:r + L.L_SPECIAL + 4] = sp.to_bytes(4, "little")
        b[r + L.L_TIMER] = rng.choice([0, 0, 1, 2, 5, 28, 29, 30, 0x7F, 0x80, 0xFF, rng.randrange(256)])
        asg = rng.choice([0xFFFF, 0xFFFF, rng.randrange(NSHIPS), rng.randrange(NSHIPS)])
        b[r + L.L_ASSIGNED:r + L.L_ASSIGNED + 2] = asg.to_bytes(2, "little")
        for k in range(3):
            b[r + L.L_GIFT + k] = rng.choice([0, 0, 1, 2, 3, 4, 5, rng.randrange(256)])
    return b


def rand_ships(rng: random.Random, n: int) -> bytearray:
    b = bytearray(NSHIPS * 0x81)
    for i in range(NSHIPS):
        r = i * 0x81
        b[r + 0x63] = rng.choice([rng.randrange(n), rng.randrange(n), rng.randrange(8)])
        v = rng.choice([0xFFFF, 0xFFFF, rng.randrange(L.LEADERS), rng.randrange(L.LEADERS)])
        b[r + 0x74:r + 0x76] = v.to_bytes(2, "little")
    return b


def rand_stars(rng: random.Random) -> bytearray:
    b = bytearray(NSTARS * 0x71)
    for i in range(NSTARS):
        r = i * 0x71
        b[r + 0x28] = rng.choice([0, 8, 11, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x5A, 0x4F, rng.randrange(0x50)])
        for e in range(8):
            b[r + 0x42 + e] = rng.choice([0xFF, 0xFF, rng.randrange(L.LEADERS), rng.randrange(256)])
    return b


def link(rng: random.Random, leaders: bytearray, ships: bytearray, stars: bytearray) -> None:
    """Make some leader / ship / star records point at each other, so the release and unassign paths run."""
    for lid in range(L.LEADERS):
        r = lid * L.LREC
        asg = int.from_bytes(leaders[r + L.L_ASSIGNED:r + L.L_ASSIGNED + 2], "little")
        emp = leaders[r + L.L_EMPLOYER]
        if asg >= NSHIPS or rng.random() < 0.4:
            continue
        if leaders[r + L.L_KIND] == 0:
            ships[asg * 0x81 + 0x74:asg * 0x81 + 0x76] = lid.to_bytes(2, "little")
            if emp < 8:
                ships[asg * 0x81 + 0x63] = emp
        elif leaders[r + L.L_KIND] == 1 and emp < 8:
            stars[asg * 0x71 + 0x42 + emp] = lid


class Check:
    """The emulator set up for the leader routines."""
    def __init__(self, exe: Path, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        self.control = control
        o = self.o
        self.player = o.alloc(SIZE)
        self.leaders = o.alloc(L.LEADERS * L.LREC)
        self.ships = o.alloc(NSHIPS * 0x81)
        self.stars = o.alloc(NSTARS * 0x71)
        o.w32(PLAYERS_PTR, self.player)
        o.w32(LEADERS_PTR, self.leaders)
        o.w32(SHIPS_PTR, self.ships)
        o.w32(STARS_PTR, self.stars)
        self.scratch = o.alloc(16)
        self.counts: dict = {}
        self.cover: dict = {}
        self.bad: list = []
        self.eff: list = []
        o.replace(CALLEES["recalc_star"], self._recalc_star)
        o.replace(CALLEES["recalc_empire"], self._recalc_empire)
        o.replace(CALLEES["gate"], self._gate)
        o.replace(CALLEES["gain"], self._gain)
        if control:
            L.LEVEL_START = (0, 60, 150, 300, 501, 1000)
            L.MAX_PER_KIND = 5
            L.OFFER_LIFETIME = 28
            L.MAX_TOTAL = 9
            L.LEADER_NEVER_OFFERED = (0x41,)
            L.GOV_GIFT_TECH = {0: 0x2B, 1: 0x5C, 2: 0x41, 3: 0x4D}
            L.FAMOUS_VALUE = {0x40: 600, 0x80: 899}

    # recorders ---------------------------------------------------------------------------------------------------
    def _recalc_star(self, o, regs):
        self.eff.append(("recalc_star", D.s16(regs["eax"]), D.s16(regs["edx"])))

    def _recalc_empire(self, o, regs):
        self.eff.append(("recalc_empire", D.s16(regs["eax"])))

    def _gate(self, o, regs):
        return 1 if gate((regs["eax"] - self.player) // D.REC, D.s16(regs["edx"])) else 0

    def _gain(self, o, regs):
        self.eff.append(("gain_tech", (regs["eax"] - self.player) // D.REC, D.s16(regs["edx"])))

    # model ---------------------------------------------------------------------------------------------------------
    def model(self, s: dict) -> L.World:
        d = D.Dip(bytearray(s["t"]), s["n"], Moo2Rng(s["state"]))
        w = L.World(d, bytearray(s["leaders"]), bytearray(s["ships"]), bytearray(s["stars"]), NSTARS, s["stardate"], gate)
        return w

    def poke(self, s: dict) -> None:
        """Writes a case into the emulator."""
        o = self.o
        o.write(self.player, bytes(s["t"]))
        o.write(self.leaders, bytes(s["leaders"]))
        o.write(self.ships, bytes(s["ships"]))
        o.write(self.stars, bytes(s["stars"]))
        o.w16(G_COUNT, s["n"])
        o.w16(G_NSTARS, NSTARS)
        o.w32(G_STARDATE, s["stardate"])
        o.w32(RNG_STATE, s["state"])
        self.eff = []

    def compare(self, name, case, w: L.World, regs=None, want=None) -> None:
        """Compares all tables, the generator and the effects after a routine."""
        o = self.o
        self.counts[name] = self.counts.get(name, 0) + 1
        for key, now, before in (("leaders changed", w.leaders, self._s["leaders"]), ("table changed", w.d.t, self._s["t"]),
                                 ("ships changed", w.ships, self._s["ships"]), ("stars changed", w.stars, self._s["stars"])):
            if bytes(now) != bytes(before):
                self.cover[f"{name}:{key}"] = self.cover.get(f"{name}:{key}", 0) + 1
        if regs is not None:
            self.cover[f"{name}:result nonzero"] = self.cover.get(f"{name}:result nonzero", 0) + (1 if regs else 0)
        for e in w.effects:
            self.cover[f"{name}:{e[0]}"] = self.cover.get(f"{name}:{e[0]}", 0) + 1
        got = {"t": o.read(self.player, SIZE), "l": o.read(self.leaders, L.LEADERS * L.LREC),
               "sh": o.read(self.ships, NSHIPS * 0x81), "st": o.read(self.stars, NSTARS * 0x71)}
        gs = o.r32(RNG_STATE)
        ok = (got["t"] == bytes(w.d.t) and got["l"] == bytes(w.leaders) and got["sh"] == bytes(w.ships)
              and got["st"] == bytes(w.stars) and gs == w.d.rng.state and self.eff == w.effects
              and (want is None or regs == want))
        if not ok:
            def first(a, b):
                return [(hex(i), a[i], b[i]) for i in range(len(a)) if a[i] != b[i]][:6]
            self.bad.append((name, case, "t" if got["t"] != bytes(w.d.t) else "", first(got["l"], w.leaders),
                             first(got["sh"], w.ships), first(got["st"], w.stars), hex(gs), hex(w.d.rng.state), regs, want,
                             None if self.eff == w.effects else (self.eff[:3], w.effects[:3])))

    # one case ------------------------------------------------------------------------------------------------------
    def run_case(self, rng: random.Random, only: set | None) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        s = dict(t=rand_table(rng), n=n, leaders=rand_leaders(rng, n), ships=rand_ships(rng, n), stars=rand_stars(rng),
                 state=rng.getrandbits(32),
                 stardate=rng.choice([35000, 35040, 35041, 35100, 35500, 36000, 40000, 39000, 34990]))

        link(rng, s["leaders"], s["ships"], s["stars"])
        self._s = s

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, *, retreg=False, mask=0xFFFFFFFF, case=None, signed16=False):
            if not want(name):
                return
            w = self.model(s)
            self.poke(s)
            try:
                r = fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            wreg = fn_model(w)
            if retreg:
                self.compare(name, case, w, r.eax & mask, (wreg or 0) & mask)
            else:
                self.compare(name, case, w)

        pl = rng.randrange(n)
        lid = rng.randrange(L.LEADERS)
        ld = lambda i: self.leaders + i * L.LREC  # noqa: E731
        go("count0", lambda: o.call(ADDR["count0"], eax=pl), lambda w: L.count_kind(w, pl, 0), retreg=True, mask=0xFFFF, case=pl)
        go("count1", lambda: o.call(ADDR["count1"], eax=pl), lambda w: L.count_kind(w, pl, 1), retreg=True, mask=0xFFFF, case=pl)
        go("counted", lambda: o.call(ADDR["counted"], eax=lid), lambda w: int(L.counts_towards_limit(w, lid)), retreg=True,
           mask=0xFF, case=lid)
        lv = rng.choice([x for x in range(L.LEADERS) if s["leaders"][x * L.LREC + L.L_EMPLOYER] != 0xFF] or [0])
        go("level", lambda: o.call(ADDR["level"], eax=lv), lambda w: L.officer_level(w, lv), retreg=True, mask=0xFFFF, case=lv)
        go("cand", lambda: o.call(ADDR["cand"], eax=lid), lambda w: int(L.offer_candidate(w, lid)), retreg=True, mask=0xFF,
           case=lid)
        go("chance", lambda: o.call(ADDR["chance"], eax=pl), lambda w: L.offer_chance(w, pl), retreg=True, mask=0xFFFF, case=pl)
        go("pick", lambda: o.call(ADDR["pick"], eax=pl), lambda w: L.offer_pick(w, pl), retreg=True, mask=0xFFFF, case=pl)
        go("make", lambda: o.call(ADDR["make"], eax=pl), lambda w: L.offer_make(w, pl), retreg=True, mask=0xFF, case=pl)
        go("roll", lambda: o.call(ADDR["roll"], eax=pl), lambda w: L.offer_roll(w, pl), case=pl)
        amt = rng.choice([1, 1, 2, 5, 60, 150, 300, 1000, 20000, 32767, -1, -5, 0x7FF0])
        emp = rng.randrange(n)
        go("xp", lambda: o.call(ADDR["xp"], eax=emp, edx=lid, ebx=amt & 0xFFFF), lambda w: L.add_experience(w, emp, lid, amt),
           case=(emp, lid, amt))
        go("xp_pass", lambda: o.call(ADDR["xp_pass"]), lambda w: L.experience_pass(w), case=n)
        go("reset", lambda: o.call(ADDR["reset"], eax=lid), lambda w: L.reset_experience(w, lid), case=lid)
        go("release", lambda: o.call(ADDR["release"], eax=lid), lambda w: L.release(w, lid), case=lid)
        go("timers", lambda: o.call(ADDR["timers"]), lambda w: L.timers(w), case=n)
        go("unassign", lambda: o.call(ADDR["unassign"], eax=lid), lambda w: L.unassign(w, lid), case=lid)
        go("die", lambda: o.call(ADDR["die"], eax=lid), lambda w: L.die(w, lid), case=lid)
        go("limbo", lambda: o.call(ADDR["limbo"]), lambda w: L.clear_limbo(w), case=n)
        hire = rng.randrange(2)
        go("commit", lambda: o.call(ADDR["commit"], eax=lid, edx=emp, ebx=hire), lambda w: L.commit(w, lid, emp, bool(hire)),
           case=(lid, emp, hire))
        go("gift", lambda: o.call(ADDR["gift"], eax=lid, edx=emp), lambda w: L.gift_techs(w, emp, lid), case=(lid, emp))
        pr_ = self.player
        go("cost", lambda: o.call(ADDR["cost"], eax=emp, edx=lid), lambda w: L.officer_cost(w, emp, lid), retreg=True, mask=0xFFFF,
           case=(emp, lid))
        go("famous", lambda: o.call(ADDR["famous"], eax=emp), lambda w: L.famous_bonus(w, emp), retreg=True, mask=0xFFFF, case=emp)
        mstar = rng.randrange(NSTARS)
        for k in range(L.LEADERS):                # make marooned leaders at that star likely
            if rng.random() < 0.08:
                r = k * L.LREC
                s["leaders"][r + L.L_STATUS] = 5
                s["leaders"][r + L.L_ASSIGNED:r + L.L_ASSIGNED + 2] = mstar.to_bytes(2, "little")
        go("marooned", lambda: o.call(ADDR["marooned"], eax=mstar, edx=self.scratch, ebx=emp),
           lambda w: L.rescue_marooned(w, mstar, emp), retreg=True, mask=0xFF, case=(mstar, emp))
        go("ai_offers", lambda: o.run(0xD7442, 0xD762E), lambda w: L.ai_offers(w), case=n)
        go("newgame", lambda: o.call(ADDR["newgame"]), lambda w: L.initial_offers(w), case=n)
        star = rng.randrange(NSTARS)
        travel = rng.choice([0, 1, 3, 5, 9, 200])
        go("colony", lambda: o.call(ADDR["colony"], eax=self.player + emp * D.REC, edx=ld(lid), ebx=self.stars + star * 0x71,
                                    ecx=travel), lambda w: L.assign_colony(w, emp, lid, star, travel), case=(emp, lid, star))
        ship = rng.randrange(NSHIPS)
        go("ship", lambda: o.call(ADDR["ship"], eax=0, edx=ld(lid), ebx=self.ships + ship * 0x81, ecx=travel),
           lambda w: L.assign_ship(w, lid, ship, travel), case=(lid, ship))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", "--count", type=int, default=1500)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change rule values in the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = Check(a.exe, a.control)
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case(rng, only)
    for name in sorted(c.counts):
        print(f"{name:14s} {c.counts[name]:6d} cases")
    for name in sorted(c.cover):
        print(f"  reached {name:34s} {c.cover[name]:6d}")
    print(f"mismatches: {len(c.bad)}")
    for e in c.bad[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if c.bad else "CONTROL DID NOT FAIL")
        return 0 if c.bad else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
