r"""Routine check of the diplomacy AI initiative (issue #101): original/tools/diplomacy_ai.py against the original.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_diplomacy_ai.py [--exe PATH] [-n 2000]
                                                                                            [--seed 1] [--only NAME[,NAME]] [--control]

Same method as check_diplomacy.py (random table of eight 0xEA9-byte records, one routine, whole table + registers +
random state compared, callees into other subsystems replaced in emulator and model by the same stand-in).
`--control` changes one rule value of the model; the check must then fail. Exit code 0 = no mismatch.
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
import diplomacy_ai as A  # noqa: E402
import check_diplomacy as C  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

G_GALAXY = 0x191CB2
G_FLUX = 0x192BF6
STUB_TEMPER = 0x53E96
ADDR = dict(planner=0x25DF1, react=0x252D5, scare=0x25C7C, cascade=0x25AD2, conflict=0x25BC6, treaties=0x2552D, peace=0x2670A)
STUB_PEACE_PARTNER, STUB_TALK1, STUB_TALK2 = 0x27A3D, 0xE4D06, 0x233D2


def planner_table(rng: random.Random, t: bytearray, n: int):
    """A table in which the war planner's many conditions hold more often (contact, bond gone, strong, a turn that
    matches the empire index), so every branch is reached."""
    t = bytearray(t)
    for p in range(D.SLOTS):
        base = p * D.REC
        if rng.random() < 0.8:
            t[base + D.O_CTL] = rng.choice([3, 4, 5, 0, 1, 2])
        if rng.random() < 0.5:
            t[base + D.O_PERS] = 3
        if rng.random() < 0.9:
            t[base + D.O_ELIM] = 0
        for k in range(8):
            if rng.random() < 0.85:
                t[base + D.O_CONTACT + k] = 1
                t[base + D.O_OWN + k] = 1
                t[base + D.O_BOND + k] = rng.choice([0, 0, 0, 0xFF, 5])
            t[base + D.O_TREATY + k] = rng.choice([0, 0, 0, 0, 1, 2, 3, 4, 5])
            t[base + D.O_ATT + k] = rng.choice([0xCE, 0xE0, 0x9C, 5, 0xF0, 0xF8]) if rng.random() < 0.7 else t[base + D.O_ATT + k]
            if rng.random() < 0.3:
                a = base + D.O_V6FF + 2 * k
                t[a:a + 2] = rng.choice([1, 5, 0]).to_bytes(2, "little")
            pw = base + D.O_POWER + 4 * k
            t[pw:pw + 4] = rng.choice([1000, 5000, 200, 20000]).to_bytes(4, "little")
            if rng.random() < 0.25:
                t[base + D.O_TRADE + k] = 1
            if rng.random() < 0.2:
                t[base + D.O_RESEARCH + k] = 1
            if rng.random() < 0.25:
                a = base + D.O_TRIBUTE + 2 * k
                t[a:a + 2] = rng.choice([1, 2, 0xFFFF]).to_bytes(2, "little")
        a = base + D.O_V7EC
        t[a:a + 2] = rng.choice([0, 10, 60, 100, 1025]).to_bytes(2, "little")
    sd = 35000 + n * rng.randrange(0, 3000) + rng.randrange(n) + rng.choice([0, 0, 1])
    return t, sd


class ForcedRng:
    """Stand-in for the random generator: biased towards 1 and n so that rare gates and both sides of every threshold are
    reached. The emulator's generator routine is replaced by the same function (`forced` mode)."""

    def __init__(self, seed: int, state: int = 0):
        self.r = random.Random(seed)
        self.state = state
        self.calls: list = []

    def rnd(self, n: int) -> int:
        self.calls.append(n)
        x = self.r.random()
        if x < 0.25:
            return 1
        if x < 0.40:
            return n
        return self.r.randrange(1, n + 1)


class AiCheck(C.Check):
    def __init__(self, exe, control, forced=False):
        super().__init__(exe, control)
        self.forced = forced
        self.frng = None
        if forced:
            self.o.replace(0x1247A0, self._forced_rnd)
        self.partner: dict = {}
        self.galaxy = 0
        self.flux = 0
        self.tstub: dict = {}
        self.o.replace(STUB_TEMPER, self._temper_stub)
        self.talk: list = []
        self.o.replace(STUB_PEACE_PARTNER, self._partner_stub)
        self.o.replace(STUB_TALK1, self._talk_stub)
        self.o.write(STUB_TALK2, b"\xC3")

    def _forced_rnd(self, o, regs):
        return self.frng.rnd(regs["eax"] & 0xFFFFFFFF)

    def _partner_stub(self, o, regs):
        return self.partner.get(regs["eax"] & 0xFFFF, -1) & 0xFFFFFFFF

    def _temper_stub(self, o, regs):
        return self.tstub.get(regs["eax"] & 0xFFFF, 0)

    def _talk_stub(self, o, regs):
        self.talk.append((regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF))
        return None

    def model(self, t, n, state, stardate, diff, mode):
        d = super().model(t, n, state, stardate, diff, mode)
        if self.forced:
            self.frng = ForcedRng(self.fseed, state)
            self.calls_model = self.frng
            d.rng = ForcedRng(self.fseed, state)
        d.galaxy_size = self.galaxy
        d.flux_state = self.flux
        d.temper_call = lambda p: self.tstub.get(p, 0)
        if self.control:
            d.tables = D.Tables(d.tables.race_attitude, d.tables.temper_relation, d.tables.bond_turns, d.tables.reward_pct,
                                tuple(x + 1 for x in d.tables.threat_bias))
        d.peace_partner = lambda p: self.partner.get(p, -1)
        return d

    def run_case_ai(self, rng: random.Random, only) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = C.rand_table(rng, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            t[base + A.O_MIL:base + A.O_MIL + 2] = rng.choice([0, 1, 2, 5, 10, 16, 30, 100, 0xFFFB]).to_bytes(2, "little")
            t[base + A.O_FLUX_FLAG] = rng.choice([0, 1, 1])
            t[base + A.O_MOOD] = rng.choice([0, 1, 1])
            for b in range(8):
                if rng.random() < 0.5:
                    a = base + D.O_EV_AMT + 2 * b
                    t[a:a + 2] = (rng.choice([0, 1, -1, 5, -5, 20, -20, 60, -60, 10000, rng.randrange(-100, 100)]) & 0xFFFF
                                  ).to_bytes(2, "little")
                t[base + 0x7C7 + 0:base + 0x7C7 + 2] = rng.choice([0xFFFF, 0xFFFF, 3]).to_bytes(2, 'little')
                if rng.random() < 0.4:
                    t[base + D.O_EV_KIND + b] = rng.choice([0, 1, 5, 12])
        state = rng.getrandbits(32)
        self.fseed = rng.getrandbits(32)
        stardate = rng.choice([35000, 35001, 35002, 35150, 35151, 40000, 34999, rng.randrange(30000, 60000)])
        diff = rng.randrange(5)
        mode = 0
        self.galaxy = rng.randrange(5)
        self.flux = rng.choice([0, 0, 0, 2, 4, 6, 1, 3])
        self.tstub = {p: rng.randrange(7) for p in range(8)}
        self.partner = {p: rng.choice([-1, -1, 0, 1, 2]) for p in range(8)}
        self.leader = {p: 0 for p in range(8)}
        self.talk = []

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, case=None, state=state, t=t, stardate=stardate):
            if not want(name):
                return
            self.talk = []
            d = self.model(t, n, state, stardate, diff, mode)
            self.poke(t, n, state, stardate, diff, mode)
            o.w8(G_GALAXY, self.galaxy)
            o.w8(G_FLUX, self.flux)
            try:
                fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            log = fn_model(d) or []
            if self.forced and self.frng.calls != d.rng.calls:
                self.bad.append((name, case, "draw arguments", self.frng.calls[:12], d.rng.calls[:12]))
            if bytes(d.t) != bytes(t):
                self.counts[name + " (changed)"] = self.counts.get(name + " (changed)", 0) + 1
            self.compare(name, case, d)
            if self.talk != [(i, k) for (_, i, k) in [x for x in log if x[0] == "peace_talk"]] and name == "peace":
                self.bad.append((name, case, "talk list", self.talk, log))

        a, b = C.pair(rng, n)
        go("react", lambda: o.call(ADDR["react"]), lambda d: A.ai_react_events(d), case=n)
        go("scare", lambda: o.call(ADDR["scare"]), lambda d: A.scare_events(d), case=n)
        go("cascade", lambda: o.call(ADDR["cascade"], eax=a, edx=b), lambda d: A.ally_attacked(d, a, b), case=(a, b))
        go("conflict", lambda: o.call(ADDR["conflict"]), lambda d: A.ally_conflict(d), case=n)
        # the treaty step only looks at a pair after a 1-in-N draw: pick states whose first draws hit it often
        st2 = state
        if rng.random() < 0.85:
            while True:
                st2 = rng.getrandbits(32)
                g = Moo2Rng(st2)
                if g.rnd(250 - 40 * diff) == 1:
                    break
        go("treaties", lambda: o.call(ADDR["treaties"]), lambda d: A.ai_treaties(d), case=n, state=st2)
        tp, sdp = planner_table(rng, t, n)
        go("planner", lambda: o.call(ADDR["planner"]), lambda d: A.war_planner(d), case=n, t=tp, stardate=sdp)
        go("peace", lambda: o.call(ADDR["peace"]), lambda d: A.ai_peace(d), case=n)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=C.default_exe())
    ap.add_argument("-n", "--count", type=int, default=2000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change a rule value in the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = AiCheck(a.exe, a.control)
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case_ai(rng, only)
    # second pass: the generator replaced by a biased stand-in (rare gates and threshold edges), same comparison + draw arguments
    f = AiCheck(a.exe, a.control, forced=True)
    rng = random.Random(a.seed + 1000)
    for _ in range(a.count):
        f.run_case_ai(rng, only)
    for k, v in f.counts.items():
        c.counts["forced " + k] = v
    c.bad += f.bad
    for name in sorted(c.counts):
        print(f"{name:14s} {c.counts[name]:6d} cases")
    print(f"mismatches: {len(c.bad)}")
    for e in c.bad[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if c.bad else "CONTROL DID NOT FAIL")
        return 0 if c.bad else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
