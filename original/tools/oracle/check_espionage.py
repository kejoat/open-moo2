# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the espionage model: original/tools/espionage.py against the original's routines (issue #102).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_espionage.py [--exe PATH] [-n 1500] [--seed 1]
                                                                                           [--only NAME[,NAME]] [--control]

Per case a random world is poked into the emulator (eight 0xEA9-byte player records, the 67 leader records, a colony table,
the attack / defence value globals, the star statistic table, difficulty, stardate and the research options), one routine
runs, and the player table, leader table, colony table, the value globals, the registers, the effect lists (tech gain,
building destruction, messages, news records: the callees are replaced by recorders) and the random state are compared with
the model. The relation event (diplomacy.py, verified on its own) and the tech availability test (research.py) run for
real. `--control` changes rule values of the model on purpose; the check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import diplomacy as D  # noqa: E402
import espionage as E  # noqa: E402
import research as R  # noqa: E402
import check_research as CR  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

PLAYERS_PTR, RNG_STATE = 0x18FF98, 0x1B1E34
G_COUNT, G_STARDATE, G_DIFF, G_MODE = 0x191998, 0x18AFD8, 0x191CB0, 0x1920E2
G_LEADERS, G_COLONIES, G_NCOL, G_STAR = 0x18B0DC, 0x18AB18, 0x191996, 0x1A2204
G_SKILLS = 0x1A4E78
G_RESTRICT, G_FLAG34 = 0x191CB4, 0x191CAF
SIZE = D.SLOTS * D.REC
NCOL_MAX = 12
ADDR = dict(power=0x101483, count=0x1026CF, mode=0x1026F1, setcount=0x10278D, setmode=0x1027B5, add=0x10294B,
            back=0x1019F0, techbonus=0x100A3E, skills=0x100A83, framed=0x100BC5, steal=0x10119C, sabotage=0x10130A,
            counter=0x1014A4, lev_event=0x101768, lev_pass=0x1018A3, ai=0x100D19, turn=0x10192B)
STUB_NOTIFY, STUB_LEADER = 0x1FEF5, 0xE5E09
CALLEES = dict(message=0xEF629, news=0xFD846, gain=0xE4204, destroy=0x145EA, blackout=0xE1F9E)


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


def rbyte(rng: random.Random) -> int:
    return rng.choice([0, 0, 1, 1, 2, 3, 4, 5, 6, 0xFF, rng.randrange(256)])


def spy_byte(rng: random.Random) -> int:
    """A spy count with its mode bits, often none or few."""
    cnt = rng.choice([0, 0, 0, 1, 1, 2, 3, 4, 5, 6, 9, 10, 11, 12, 20, 33, 62, 63, rng.randrange(64)])
    return cnt | rng.choice([0, 0, 0x40, 0x40, 0x80, 0xC0]) if rng.random() < 0.9 else rng.randrange(256)


def rand_table(rng: random.Random, n: int) -> bytearray:
    """Random tables of the players, leaders and colonies."""
    t = bytearray(SIZE)
    for p in range(D.SLOTS):
        base = p * D.REC
        for off in range(0x24, 0x8C0):
            t[base + off] = rbyte(rng)
        t[base + D.O_ELIM] = rng.choice([0, 0, 0, 0, 1])
        t[base + D.O_PERS] = rng.choice([0, 1, 2, 3, 3, 4, 5])
        t[base + D.O_CTL] = rng.choice([100, 100, 0, 1, 2, 3, 4, 5])
        t[base + E.O_GOVERNMENT] = rng.randrange(8)
        t[base + E.O_PICK_SPY] = rng.choice([0, 0, 1, 0xFF, 5, 0xFB, rng.randrange(256)]) & 0xFF
        t[base + E.O_PICK_SPY10] = rng.choice([0, 0, 1, 0xFF, 2, rng.randrange(256)]) & 0xFF
        t[base + E.O_PICK_FAMOUS] = rng.choice([0, 1])
        t[base + E.O_TARGET_FIELD] = rng.choice([0, rng.randrange(1, 0x53), rng.randrange(1, 0x53)])
        for a in range(212):
            t[base + E.O_TECH + a] = rng.choice([0, 0, 1, 3, 3, 3, 2])
        for o in range(8):
            t[base + E.O_SPIES + o] = spy_byte(rng)
            t[base + D.O_CONTACT + o] = rng.choice([0, 1, 1, 1])
            t[base + D.O_TREATY + o] = rng.choice([0, 0, 1, 2, 3, 4, 5, 6])
            t[base + E.O_NOCONTACT_CD + o] = rng.choice([0, 0, 0, 0, 1, 7])
            t[base + D.O_ATT + o] = (rng.randrange(-100, 101)) & 0xFF
            t[base + D.O_BOND + o] = rng.choice([0, 0, 5])
            t[base + D.O_PENDING + o] = 0xFF
            t[base + D.O_V7E4 + o] = 0xFF
            for comp in D.O_REL:
                v = rng.choice([0, -10, 120, 5, rng.randrange(-300, 300)])
                t[base + comp + 2 * o:base + comp + 2 * o + 2] = (v & 0xFFFF).to_bytes(2, "little")
        t[base + D.O_RACE] = rng.randrange(14)
    return t


def rand_leaders(rng: random.Random) -> bytearray:
    b = bytearray(E.LEADERS * E.LREC)
    for lid in range(E.LEADERS):
        r = lid * E.LREC
        for k in range(E.LREC):
            b[r + k] = rng.randrange(256)
        b[r + E.L_EMPLOYER] = rng.choice([0xFF, 0xFF, 0, 1, 2, 3, 4, 5, 6, 7, 0, 1, 2])
        b[r + E.L_STATUS] = rng.choice([0, 0, 1, 1, 2, 3, 4, 5, 0xFE, 0xFF])
        e = rng.choice([0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000, 5000, 30000, rng.randrange(0x10000)])
        b[r + E.L_EXP:r + E.L_EXP + 2] = e.to_bytes(2, "little")
        b[r + E.L_SKILL_CHANCE] = rng.choice([0, 2, 2, 3, 1, rng.randrange(256)])
        b[r + E.L_SKILL_ATT] = rng.choice([0, 0x40, 0x80, 0xC0, 0x3F, rng.randrange(256)])
        b[r + E.L_SKILL_DEF] = rng.choice([0, 1, 2, 3, 0xFC, rng.randrange(256)])
    return b


def rand_colonies(rng: random.Random, n: int, ncol: int) -> bytearray:
    b = bytearray(E.CLR * NCOL_MAX)
    for ci in range(NCOL_MAX):
        r = ci * E.CLR
        for k in range(E.CLR):
            b[r + k] = rng.choice([0, 0, 0, rng.randrange(256)])
        b[r + E.C_OWNER] = rng.choice([rng.randrange(n), rng.randrange(n), rng.randrange(8), 0xFF])
        for bid in range(E.BUILDINGS):
            b[r + E.C_BUILDINGS + bid] = rng.choice([0, 0, 1, 1, 1, rng.randrange(256)])
        b[r + E.C_BUILDINGS] = 0          # building 0 has cost 0: rnd(0) would fault the original (id 0 is never built)
    return b


class Check:
    """The emulator set up for the espionage routines."""
    def __init__(self, exe: Path, control: bool) -> None:
        self.o = Oracle.from_exe(exe)
        self.control = control
        o = self.o
        self.player = o.alloc(SIZE)
        self.leaders = o.alloc(E.LEADERS * E.LREC)
        self.colonies = o.alloc(E.CLR * NCOL_MAX)
        self.star = o.alloc(0x3A * 8)
        o.w32(PLAYERS_PTR, self.player)
        o.w32(G_LEADERS, self.leaders)
        o.w32(G_COLONIES, self.colonies)
        o.w32(G_STAR, self.star)
        o.w32(G_MODE, 0)
        self.rt = CR.read_tables(o)
        self.dt = self._dip_tables()
        self.bcost = tuple(o.r32(0x176B45 + 0x13 * b) for b in range(E.BUILDINGS))
        self.counts: dict = {}
        self.cover: dict = {}
        self.bad: list = []
        self.eff: list = []
        self.blk: set = set()
        o.write(STUB_NOTIFY, b"\xC3")
        o.replace(STUB_LEADER, lambda o_, r: 0)
        o.replace(CALLEES["message"], self._message, ret_pop=0x18)
        o.replace(CALLEES["news"], self._news)
        o.replace(CALLEES["gain"], self._gain)
        o.replace(CALLEES["destroy"], self._destroy)
        o.replace(CALLEES["blackout"], self._blackout)
        if control:
            orig_power = E.spy_power
            E.spy_power = lambda n: orig_power(n) + (1 if n == 12 else 0)
            E.TECH_BONUS = ((43, 10), (114, 10), (147, 10), (173, 10), (182, 6))

    def _dip_tables(self) -> D.Tables:
        """The diplomacy rule tables read from the EXE."""
        o = self.o
        att = struct.unpack("<196h", o.read(0x178ED4, 196 * 2))
        rel = struct.unpack("<8h", o.read(0x178CCC, 16))
        bond = struct.unpack("<10h", o.read(0x17905C, 20))
        rew = struct.unpack("<10h", o.read(0x178DA4, 20))
        return D.Tables(att, rel, bond, rew)

    # recorders for callees that leave the routine under test -------------------------------------------------------
    def _message(self, o, regs):
        sp = regs["esp"]
        rec = o.read(sp + 4, 18)
        who = o.r32(sp + 4 + 0x14)
        if rec[0] == 0x0F:
            self.eff.append(("message_leader", who, (rec[0], rec[2], rec[3], rec[4], rec[5])))
        else:
            self.eff.append(("message", who, rec))

    def _news(self, o, regs):
        self.eff.append(("news", o.read(regs["eax"], 8)))

    def _gain(self, o, regs):
        self.eff.append(("gain_tech", (regs["eax"] - self.player) // D.REC, regs["edx"] & 0xFFFF))

    def _destroy(self, o, regs):
        self.eff.append(("destroy_building", regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF))

    def _blackout(self, o, regs):
        return 1 if (regs["eax"] - self.leaders) // E.LREC in self.blk else 0

    # model ---------------------------------------------------------------------------------------------------------
    def model(self, s: dict) -> E.World:
        d = D.Dip(bytearray(s["t"]), s["n"], Moo2Rng(s["state"]), self.dt, s["stardate"], s["diff"], 0)
        d.leader_bonus = lambda p: 0
        ro = R.Options(tactical_combat_off=s["restrict"], invader_attacks=s["flag34"], difficulty=s["diff"],
                       stardate_x10=s["stardate"])
        w = E.World(d, bytearray(s["leaders"]), bytearray(s["colonies"]), s["ncol"], self.rt, ro, self.bcost,
                    list(s["skills"]), list(s["star"]), lambda lid: lid in self.blk)
        if self.control:
            w.rule_tweak = 1
        return w

    def poke(self, s: dict) -> None:
        """Writes a case into the emulator."""
        o = self.o
        o.write(self.player, bytes(s["t"]))
        o.write(self.leaders, bytes(s["leaders"]))
        o.write(self.colonies, bytes(s["colonies"]))
        o.w16(G_COUNT, s["n"])
        o.w16(G_NCOL, s["ncol"])
        o.w32(G_STARDATE, s["stardate"])
        o.w8(G_DIFF, s["diff"])
        o.w8(G_RESTRICT, s["restrict"])
        o.w8(G_FLAG34, s["flag34"])
        o.write(G_SKILLS, struct.pack("<16h", *s["skills"]))
        for p in range(8):
            o.write(self.star + 0x3A * p + 10, struct.pack("<h", s["star"][p]))
        o.w32(RNG_STATE, s["state"])
        self.eff = []

    def compare(self, name, case, s, w: E.World, regs=None, want=None) -> None:
        """Compares tables, generator, effects and registers after a routine."""
        o = self.o
        self.counts[name] = self.counts.get(name, 0) + 1
        for e in w.effects:        # coverage: how often each kind of effect was reached per routine
            kind = e[0] + (f"{e[2][0]:x}" if e[0] == "message" else "")
            self.cover[f"{name}:{kind}"] = self.cover.get(f"{name}:{kind}", 0) + 1
        if bytes(w.d.t) != bytes(s["t"]):
            self.cover[f"{name}:table changed"] = self.cover.get(f"{name}:table changed", 0) + 1
        got = o.read(self.player, SIZE)
        gs = o.r32(RNG_STATE)
        gl = o.read(self.leaders, E.LEADERS * E.LREC)
        gc = o.read(self.colonies, E.CLR * NCOL_MAX)
        gk = struct.unpack("<16h", o.read(G_SKILLS, 32))
        ok = (got == bytes(w.d.t) and gs == w.d.rng.state and gl == bytes(w.leaders) and gc == bytes(w.colonies)
              and list(gk) == w.skills and self.eff == w.effects and (want is None or regs == want))
        if not ok:
            diff = [(hex(i), got[i], w.d.t[i]) for i in range(SIZE) if got[i] != w.d.t[i]][:6]
            self.bad.append((name, case, diff, hex(gs), hex(w.d.rng.state), regs, want,
                             None if self.eff == w.effects else (self.eff[:3], w.effects[:3]),
                             None if list(gk) == w.skills else (gk, w.skills)))

    # one case ------------------------------------------------------------------------------------------------------
    def run_case(self, rng: random.Random, only: set | None) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        ncol = rng.randrange(0, NCOL_MAX + 1)
        s = dict(t=rand_table(rng, n), n=n, ncol=ncol, leaders=rand_leaders(rng), colonies=rand_colonies(rng, n, ncol),
                 state=rng.getrandbits(32), diff=rng.randrange(5),
                 stardate=rng.choice([35000, 35030, 35031, 36000, 40000, 30000]),
                 restrict=rng.choice([0, 0, 1]), flag34=rng.choice([0, 1]),
                 skills=[rng.choice([0, 0, 5, 10, 25, 30, -5, -30, 80, 100, rng.randrange(-60, 120), rng.randrange(-32768, 32768)])
                         if rng.random() < 0.9 else rng.randrange(-100, 100) for _ in range(16)],
                 star=[rng.choice([-1, 0, 1, 7]) for _ in range(8)])
        self.blk = {lid for lid in range(E.LEADERS) if rng.random() < 0.1}
        t = s["t"]

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, *, retreg=False, mask=0xFFFFFFFF, case=None):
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
                self.compare(name, case, s, w, r.eax & mask, (wreg or 0) & mask)
            else:
                self.compare(name, case, s, w)

        pr = lambda p: self.player + p * D.REC          # noqa: E731
        a = rng.randrange(n)
        v = rng.choice([x for x in range(n) if x != a])
        # small routines ------------------------------------------------------------------------------------------
        k = rng.choice([-3, -1, 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 12, 13, 20, 30, 63, 64, 100, rng.randrange(-100, 200)])
        go("power", lambda: o.call(ADDR["power"], eax=k & 0xFFFFFFFF), lambda w: E.spy_power(k), retreg=True, case=k)
        go("count", lambda: o.call(ADDR["count"], eax=a, edx=v), lambda w: E.spies(w.d, a, v), retreg=True, mask=0xFFFF, case=(a, v))
        go("mode", lambda: o.call(ADDR["mode"], eax=a, edx=v), lambda w: E.mode(w.d, a, v), retreg=True, case=(a, v))
        val = rng.randrange(0, 256)
        go("setcount", lambda: o.call(ADDR["setcount"], eax=a, edx=v, ebx=val), lambda w: E.set_spies(w.d, a, v, val), case=(a, v, val))
        m = rng.randrange(4)
        go("setmode", lambda: o.call(ADDR["setmode"], eax=a, edx=v, ebx=m), lambda w: E.set_mode(w.d, a, v, m), case=(a, v, m))
        sl = rng.choice([v, a])
        go("add", lambda: o.call(ADDR["add"], eax=a, edx=sl), lambda w: E.add_spy(w.d, a, sl), retreg=True, mask=0xFF, case=(a, sl))
        go("back", lambda: o.call(ADDR["back"], eax=a, edx=v), lambda w: E.return_spies(w.d, a, v), case=(a, v))
        go("techbonus", lambda: o.call(ADDR["techbonus"], eax=pr(a)), lambda w: E.tech_bonus(w.d, a), retreg=True, mask=0xFFFF,
           case=a)

        def skills_run():
            return o.call(ADDR["skills"], eax=pr(a), edx=G_SKILLS + 4 * a, ebx=G_SKILLS + 4 * a + 2)

        def skills_model(w):
            w.skills[2 * a], w.skills[2 * a + 1] = E.skills_of(w, a)
        go("skills", skills_run, skills_model, case=a)
        # pick_framed ---------------------------------------------------------------------------------------------
        tech = rng.choice([-1, -1, rng.randrange(212)])
        slot = G_SKILLS + 64                        # scratch word after the value table (inside the data object)
        init = rng.choice([a, 0, 5])
        if want("framed"):
            res = {}

            def framed_run():
                o.w16(slot, init)
                r = o.call(ADDR["framed"], eax=a, edx=v, ecx=tech & 0xFFFFFFFF, ebx=slot)
                res["w"] = struct.unpack("<h", o.read(slot, 2))[0]
                return r
            w = self.model(s)
            self.poke(s)
            try:
                r = framed_run()
                found, fr = E.pick_framed(w, a, v, tech, init)
                self.counts["framed"] = self.counts.get("framed", 0) + 1
                if (r.eax & 0xFF) != int(found) or res["w"] != D.s16(fr) or o.r32(RNG_STATE) != w.d.rng.state:
                    self.bad.append(("framed", (a, v, tech, init), r.eax & 0xFF, found, res["w"], fr))
            except OracleError as e:
                self.bad.append(("framed", (a, v, tech), "oracle error", str(e)))
        flag = rng.randrange(2)
        go("steal", lambda: o.call(ADDR["steal"], eax=pr(a), edx=pr(v), ebx=flag), lambda w: E.steal_tech(w, a, v, flag),
           case=(a, v, flag))
        fr = rng.choice([a, a, rng.randrange(n)])
        go("sabotage", lambda: o.call(ADDR["sabotage"], eax=a, edx=v, ebx=fr), lambda w: E.sabotage(w, a, v, fr), case=(a, v, fr))
        go("counter", lambda: o.call(ADDR["counter"], eax=pr(a)), lambda w: E.counter_intel(w, a), case=a)
        lid = rng.choice([x for x in range(E.LEADERS) if s["leaders"][x * E.LREC + E.L_EMPLOYER] != 0xFF])   # the pass skips -1
        go("lev_event", lambda: o.call(ADDR["lev_event"], eax=self.leaders + lid * E.LREC), lambda w: E.leader_spy_event(w, lid),
           case=lid)
        go("lev_pass", lambda: o.call(ADDR["lev_pass"]), lambda w: E.leader_pass(w), case=n)
        go("ai", lambda: o.call(ADDR["ai"], eax=pr(a)), lambda w: E.ai_spies(w, a), case=a)
        go("lost_contacts", lambda: o.run(0xEB3FB, 0xEB4BA), lambda w: E.release_lost_contacts(w.d), case=n)
        go("turn", lambda: o.call(ADDR["turn"]), lambda w: E.turn(w), case=n)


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
    for i in range(a.count):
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
