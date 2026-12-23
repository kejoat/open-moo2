# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the diplomacy model: original/tools/diplomacy.py against the original's routines (issue #90).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_diplomacy.py [--exe PATH] [-n 2000] [--seed 1]
                                                                                         [--only NAME[,NAME]] [--control]

Per case a random table of eight 0xEA9-byte player records (random bytes, biased to the values the routines test) is
poked into the emulator, one routine runs, and the whole table, the registers and the random generator state are compared
with the Python model. Callees that reach into other subsystems (galaxy tables, officer table, change notices) are
replaced in the emulator only and by the same stand-in in the model. `--control` changes one rule value of the model on
purpose; the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import diplomacy as D  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

PLAYERS_PTR, RNG_STATE = 0x18FF98, 0x1B1E34
G_COUNT, G_STARDATE, G_DIFF, G_MODE = 0x191998, 0x18AFD8, 0x191CB0, 0x1920E2
G_PLANETS, G_COLONIES = 0x18B0D4, 0x18AB18
SIZE = D.SLOTS * D.REC
ADDR = dict(event=0x4E3B5, end_trade=0x519AC, end_research=0x5175B, end_tribute=0x51C02, break_treaty=0x5138E,
            declare_war=0x51078, make_peace=0x524FB, set_tribute=0x52049, set_treaty=0x5232E,
            penalty=0x524C3, clear_unmet=0x52602, clamp_rel=0x50AD1, pending=0x1FFED, answer=0x53146,
            turn_start=0x4DAB2, relax=0x50DAC, turn_begin=0x5090C, drift=0x4DD6B, init=0x4D78E, pressure=0x277CF,
            war_partners=0x50028, contacts=0x5008B, strength=0x500CF, score_ratio=0x50164, upkeep_ratio=0x5019E,
            power_trend=0x51DCE, pop_gap=0x51E98, trade_volume=0x51F0F, trade_gap=0x51FE5, worst=0x50FDF,
            temper=0x53E96, can_change=0x5265E)
STUB_NOTIFY, STUB_LEADER, STUB_NEAR = 0x1FEF5, 0xE5E09, 0xDBCC8


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


def rbyte(rng: random.Random) -> int:
    return rng.choice([0, 0, 1, 1, 2, 3, 4, 5, 6, 0xFF, rng.randrange(256)])


def rand_att(rng: random.Random) -> int:
    return (rng.randrange(-128, 128) if rng.random() < 0.15 else rng.randrange(-100, 101)) & 0xFF


def rand_table(rng: random.Random, n: int) -> bytearray:
    """A random player table."""
    t = bytearray(SIZE)
    for p in range(D.SLOTS):
        base = p * D.REC
        for off in range(0x24, 0x8C0):
            t[base + off] = rbyte(rng)
        t[base + D.O_ELIM] = rng.choice([0, 0, 0, 0, 1])
        t[base + D.O_RACE] = rng.randrange(14)
        t[base + D.O_PERS] = rng.choice([0, 1, 2, 3, 4, 4, 5, 5, 3])
        t[base + D.O_CTL] = rng.choice([100, 100, 3, 4, 5, 0, 1, 2])
        t[base + D.O_GOV] = rng.choice([0, 3, 1])
        for off in (D.O_PICK_CHARM, D.O_PICK_B2, D.O_PICK_B8):
            t[base + off] = rng.choice([0, 0, 1])
        pop = rng.choice([0, 1, 10, 100, 1000, rng.randrange(0x10000)])
        t[base + D.O_POP:base + D.O_POP + 2] = pop.to_bytes(2, "little")
        t[base + D.O_FOODNET:base + D.O_FOODNET + 2] = rng.randrange(-5, 5).to_bytes(2, "little", signed=True)
        for o in range(8):
            t[base + D.O_CONTACT + o] = rng.choice([0, 1, 1, 1])
            t[base + D.O_OWN + o] = rng.choice([0, 1, 1])
            t[base + D.O_TREATY + o] = rng.choice([0, 0, 1, 2, 3, 4, 5, 6][:6 if rng.random() < 0.8 else 8])
            t[base + D.O_TRADE + o] = rng.choice([0, 0, 1, 1, 2])
            t[base + D.O_RESEARCH + o] = rng.choice([0, 0, 1, 1, 2])
            t[base + D.O_ATT + o] = rand_att(rng)
            t[base + D.O_ATT_TARGET + o] = rand_att(rng)
            t[base + D.O_BOND + o] = rng.choice([0, 0, 1, 5, 30, 0xFF, 0x80, rng.randrange(256)])
            t[base + D.O_PENDING + o] = rng.choice([0xFF, 0xFF, 0, 1, 2, 3])
            t[base + D.O_V7E4 + o] = rng.choice([0xFF, 0, 1, 2, 3, 4, 5, 6, 7])
            t[base + D.O_V816] = rng.choice([0, 0, 1, 7])
            for comp in D.O_REL:
                v = rng.choice([0, -10, -200, 120, 130, -250, 5, rng.randrange(-300, 300), rng.randrange(-32768, 32768)])
                t[base + comp + 2 * o:base + comp + 2 * o + 2] = (v & 0xFFFF).to_bytes(2, "little")
            for off in (D.O_TRIBUTE, D.O_V737, D.O_V6EF, D.O_V6FF, D.O_EV_AMT, D.O_V817):
                v = rng.choice([0, 0, 1, 2, -1, 300, rng.randrange(-300, 300), 0xF9, 0xFA, 0xFB])
                t[base + off + 2 * o:base + off + 2 * o + 2] = (v & 0xFFFF).to_bytes(2, "little")
            pw = rng.choice([0, 1, 5, 100, 5000, rng.randrange(0, 100000)])
            t[base + D.O_POWER + 4 * o:base + D.O_POWER + 4 * o + 4] = pw.to_bytes(4, "little")
        t[base + D.O_SCORE:base + D.O_SCORE + 2] = rng.choice([0, 1, 50, 1000, rng.randrange(0, 30000)]).to_bytes(2, "little")
        t[base + D.O_UPKEEP:base + D.O_UPKEEP + 4] = rng.choice([0, 1, 50, 1000, rng.randrange(0, 100000)]).to_bytes(4, "little")
    return t


def pair(rng: random.Random, n: int) -> tuple:
    """Two different players."""
    a = rng.randrange(n)
    b = rng.choice([x for x in range(n) if x != a])
    return a, b


class Check:
    """The emulator set up for the diplomacy routines."""
    def __init__(self, exe: Path, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        self.control = control
        self.player = self.o.alloc(SIZE)
        self.o.w32(PLAYERS_PTR, self.player)
        self.planets = self.o.alloc(0x11 * 64)
        self.colonies = self.o.alloc(0x169 * 64)
        self.o.w32(G_PLANETS, self.planets)
        self.o.w32(G_COLONIES, self.colonies)
        self.tables = self._tables()
        self.counts: dict = {}
        self.bad: list = []
        self.leader: dict = {}
        self.near: dict = {}
        self.o.write(STUB_NOTIFY, b"\xC3")                     # change notices: screens and messages, not modelled
        self.o.replace(STUB_LEADER, self._leader_stub)
        self.o.replace(STUB_NEAR, self._near_stub, ret_pop=4)

    def _tables(self) -> D.Tables:
        """The rule tables read from the EXE."""
        o = self.o
        att = struct.unpack("<196h", o.read(0x178ED4, 196 * 2))
        rel = struct.unpack("<8h", o.read(0x178CCC, 16))
        bond = struct.unpack("<10h", o.read(0x17905C, 20))
        rew = struct.unpack("<10h", o.read(0x178DA4, 20))
        return D.Tables(att, rel, bond, rew)

    # stand-ins for callees ---------------------------------------------------------------------------------------
    def _leader_stub(self, o, regs):
        return self.leader.get(regs["eax"] & 0xFFFF, 0) & 0xFFFFFFFF

    def _near_stub(self, o, regs):
        """Stand-in for the nearest planet routine."""
        key = (regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF)
        planet, far, value, _pop = self.near.get(key, (-1, -1, 0, None))
        o.w32(o.r32(regs["esp"] + 4), planet)
        o.w32(regs["ebx"], far)
        o.w32(regs["ecx"], value)
        return None

    # model ---------------------------------------------------------------------------------------------------------
    def model(self, t: bytearray, n: int, state: int, stardate: int, diff: int, mode: int) -> D.Dip:
        tb = self.tables
        if self.control:
            tb = D.Tables(tb.race_attitude, tb.temper_relation, tuple(x + 1 for x in tb.bond_turns), tb.reward_pct)
        d = D.Dip(bytearray(t), n, Moo2Rng(state), tb, stardate, diff, mode)
        d.leader_bonus = lambda p: self.leader.get(p, 0)

        def near(a, b):
            planet, far, value, pop = self.near.get((a, b), (-1, -1, 0, None))
            return planet, far, value, pop
        d.near_colony = near
        return d

    def poke(self, t, n, state, stardate, diff, mode) -> None:
        """Writes table and globals into the emulator."""
        o = self.o
        o.write(self.player, bytes(t))
        o.w16(G_COUNT, n)
        o.w32(G_STARDATE, stardate)
        o.w8(G_DIFF, diff)
        o.w16(G_MODE, mode)
        o.w32(RNG_STATE, state)

    def compare(self, name, case, d: D.Dip, regs=None, want_regs=None) -> None:
        """Compares table, generator state and registers after a routine."""
        self.counts[name] = self.counts.get(name, 0) + 1
        got = self.o.read(self.player, SIZE)
        gs = self.o.r32(RNG_STATE)
        ok = got == bytes(d.t) and gs == d.rng.state and (want_regs is None or regs == want_regs)
        if not ok:
            diff = [(hex(i), got[i], d.t[i]) for i in range(SIZE) if got[i] != d.t[i]][:6]
            self.bad.append((name, case, diff, hex(gs), hex(d.rng.state), regs, want_regs))

    # one check per routine ------------------------------------------------------------------------------------
    def run_case(self, rng: random.Random, only: set | None) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = rand_table(rng, n)
        state = rng.getrandbits(32)
        stardate = rng.choice([35000, 35050, 35101, 35102, 36000, 40000, 34000, rng.randrange(30000, 60000)])
        diff = rng.randrange(5)
        mode = rng.choice([0, 0, 0, 3])
        self.leader = {p: rng.choice([0, 0, 10, 15, 20, 30, 45, 150]) for p in range(8)}

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, *, retreg=False, case=None):
            if not want(name):
                return
            d = self.model(t, n, state, stardate, diff, mode)
            self.poke(t, n, state, stardate, diff, mode)
            try:
                r = fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            wreg = fn_model(d)
            if retreg:
                self.compare(name, case, d, r.eax & 0xFFFF, wreg & 0xFFFF)
            else:
                self.compare(name, case, d)

        a, b = pair(rng, n)
        kind = rng.choice([0, 1, 2, 3, 4, 5, 10, 12, 13, 14, 15, 9, 8, 16, rng.randrange(-3, 40)])
        amount = rng.choice([1, -1, 2, 5, -5, 10, -10, 30, -30, 100, -100, 200, -10000, rng.randrange(-300, 300),
                             rng.randrange(-32768, 32768), 0])
        x1, x2 = rng.randrange(-300, 300), rng.randrange(-300, 300)
        go("event", lambda: o.call(ADDR["event"], eax=amount, edx=a, ebx=b, ecx=kind, stack=(x1 & 0xFFFF, x2 & 0xFFFF)),
           lambda d: D.relation_event(d, amount, a, b, kind, x1, x2), case=(a, b, amount, kind))
        for name, fn in (("end_trade", D.end_trade), ("end_research", D.end_research), ("end_tribute", D.end_tribute),
                         ("break_treaty", D.break_treaty), ("declare_war", D.declare_war), ("make_peace", D.make_peace)):
            go(name, lambda name=name: o.call(ADDR[name], eax=a, edx=b), lambda d, fn=fn: fn(d, a, b), case=(a, b))
        amt = rng.choice([0, 1, 2, 5, -1, 300])
        go("set_tribute", lambda: o.call(ADDR["set_tribute"], eax=a, edx=b, ebx=amt),
           lambda d: D.set_tribute(d, a, b, amt), case=(a, b, amt))
        k2 = rng.choice([1, 2, 3])
        go("set_treaty", lambda: o.call(ADDR["set_treaty"], eax=a, edx=b, ebx=k2), lambda d: D.set_treaty(d, a, b, k2),
           case=(a, b, k2))
        go("penalty", lambda: o.call(ADDR["penalty"], eax=a, edx=b), lambda d: D.refusal_penalty(d, a, b), case=(a, b))
        go("clear_unmet", lambda: o.call(ADDR["clear_unmet"]), lambda d: D.clear_unmet(d), case=n)
        go("clamp_rel", lambda: o.call(ADDR["clamp_rel"]), lambda d: D.clamp_rel_all(d), case=n)
        go("pending", lambda: o.call(ADDR["pending"]), lambda d: D.pending_actions(d), case=n)
        hard = rng.choice([0, 10, 30, 60, 100, -20, rng.randrange(-150, 250)])
        comp = rng.choice([0, 1, 2, 3, 0, 1, 2, 3])
        go("answer", lambda: o.call(ADDR["answer"], eax=a, edx=b, ebx=hard & 0xFFFF, ecx=comp),
           lambda d: D.answer_class(d, a, b, hard, comp), retreg=True, case=(a, b, hard, comp))
        go("relax", lambda: o.call(ADDR["relax"]), lambda d: D.relax_relations(d), case=n)
        go("turn_begin", lambda: o.call(ADDR["turn_begin"]), lambda d: D.turn_begin(d), case=n)
        go("pressure", lambda: o.call(ADDR["pressure"]), lambda d: D.pressure_on_humans(d), case=n)
        go("turn_start", lambda: o.call(ADDR["turn_start"]), lambda d: D.turn_start(d), case=n)
        if want("drift"):
            self.near = {}
            for i in range(n):
                for j in range(n):
                    planet = rng.choice([-1, 3, 5])
                    colony = rng.choice([-1, 2, 4])
                    far = rng.choice([-1, 7, 9])
                    value = rng.choice([0, 100, 101, 150, 400, 2000])
                    pop = rng.choice([0, 4, 5, 9, 40])
                    self.near[(i, j)] = (planet, far, value, None if colony == -1 else pop)
                    if planet != -1:
                        o.w16(self.planets + planet * 0x11, colony & 0xFFFF)
                        if colony != -1:
                            o.w8(self.colonies + colony * 0x169 + 0xA, pop)
            # the planet/colony tables hold one value per index, so the stand-in is made consistent with them
            for k, (planet, far, value, pop) in list(self.near.items()):
                if planet == -1:
                    continue
                colony = struct.unpack("<h", o.read(self.planets + planet * 0x11, 2))[0]
                cpop = None if colony == -1 else o.r8(self.colonies + colony * 0x169 + 0xA)
                self.near[k] = (planet, far, value, cpop)
            go("drift", lambda: o.call(ADDR["drift"]), lambda d: D.attitude_drift(d), case=n)
        if want("init"):
            def init_orig():
                return o.call(ADDR["init"])
            d = self.model(t, n, state, stardate, diff, mode)
            self.poke(t, n, state, stardate, diff, mode)
            try:
                init_orig()
                D.init_pair_state(d)
                self.compare("init", n, d)
                if o.r16(G_MODE) != d.mode:
                    self.bad.append(("init", n, "mode", o.r16(G_MODE), d.mode))
            except OracleError as e:
                self.bad.append(("init", n, "oracle error", str(e)))
        # value routines (return in AX) ---------------------------------------------------------------------------
        go("war_partners", lambda: o.call(ADDR["war_partners"], eax=a, edx=b), lambda d: D.war_partners(d, a, b), retreg=True,
           case=(a, b))
        go("contacts", lambda: o.call(ADDR["contacts"], eax=a, edx=b), lambda d: D.contacts_plus_one(d, a), retreg=True, case=a)
        for name, fn in (("strength", D.strength_ratio), ("score_ratio", D.score_ratio), ("upkeep_ratio", D.upkeep_ratio),
                         ("trade_volume", D.trade_volume_ratio), ("trade_gap", D.trade_gap), ("worst", D.worst_relation)):
            if True:
                go(name, lambda name=name: o.call(ADDR[name], eax=a, edx=b), lambda d, fn=fn: fn(d, a, b), retreg=True,
                   case=(a, b))
        go("temper", lambda: o.call(ADDR["temper"], eax=a, edx=b), lambda d: D.temper(d, a, b), retreg=True, case=(a, b))
        pk = rng.randrange(0, 10)
        go("can_change", lambda: o.call(ADDR["can_change"], eax=a, edx=b, ebx=pk), lambda d: D.can_change_treaty(d, a, b, pk),
           retreg=True, case=(a, b, pk))
        go("pop_gap", lambda: o.call(ADDR["pop_gap"], eax=a, edx=b), lambda d: D.pop_gap(d, a, b), retreg=True, case=(a, b))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", "--count", type=int, default=2000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change a rule value in the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = Check(a.exe, a.control)
    rng = random.Random(a.seed)
    for i in range(a.count):
        c.run_case(rng, only)
    for name in sorted(c.counts):
        print(f"{name:14s} {c.counts[name]:6d} cases")
    errs = [b for b in c.bad]
    print(f"mismatches: {len(errs)}")
    for e in errs[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if errs else "CONTROL DID NOT FAIL")
        return 0 if errs else 1
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
