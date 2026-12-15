r"""Routine check of the AI talk of the diplomacy model (issue #110): original/tools/diplomacy_talk.py against the original.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_diplomacy_talk.py [--exe PATH] [-n 2000]
                                                                                              [--seed 1] [--only NAME[,NAME]] [--control]

Same method as check_diplomacy_ai.py (random table of eight 0xEA9-byte records, one routine, whole table + random state
compared; a second pass replaces the random generator by a biased stand-in in emulator and model and compares the
argument of every draw too). Callees into other subsystems (systems seen by an empire, a system to offer, screens) are
replaced in the emulator and in the model by the same stand-in. `--control` changes one rule value of the model; the
check must then fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import dataclasses
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import diplomacy as D  # noqa: E402
import diplomacy_talk as T  # noqa: E402
import check_diplomacy as C  # noqa: E402
import check_diplomacy_ai as AI  # noqa: E402
import check_research as CR  # noqa: E402
import check_research_ai as CRA  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

ADDR = dict(swap=0x252C5, partner=0x27A3D)
G_RIVALS = 0x1A310C


class TalkCheck(C.Check):
    def __init__(self, exe, control, forced=False):
        super().__init__(exe, control)
        self.forced = forced
        self.frng = None
        self.fseed = 0
        if forced:
            self.o.replace(0x1247A0, self._forced_rnd)
        self.rt = CR.read_tables(self.o)
        self.ai = CRA.read_ai_tables(self.o)
        for a in CR.STUBS:                                  # colony / design recalculation: not part of the state
            self.o.write(a, b"\xC3")
        self.o.w32(0x19199A, 0)
        self.opts = (0, 0)
        self.galaxy = 0
        self.mlog: list = []
        self.mmodel: list = []

    def _forced_rnd(self, o, regs):
        return self.frng.rnd(regs["eax"] & 0xFFFFFFFF)

    def model(self, t, n, state, stardate, diff, mode):
        d = super().model(t, n, state, stardate, diff, mode)
        rt = self.rt
        if self.control:                                    # one changed rule value: the check has to notice
            rt = dataclasses.replace(rt, cost=tuple(c + (i % 3) * 1000 for i, c in enumerate(rt.cost)))
            d.difficulty = (diff + 1) % 5
        d.research = (rt, self.ai)
        d.tech_options = self.opts
        self.mmodel = []
        if self.forced:
            self.frng = AI.ForcedRng(self.fseed, state)
            d.rng = AI.ForcedRng(self.fseed, state)
        return d

    def poke(self, t, n, state, stardate, diff, mode) -> None:
        super().poke(t, n, state, stardate, diff, mode)
        o = self.o
        o.write(CR.G_RESTRICT, bytes([self.opts[0]]))
        o.write(CR.G_FLAG34, bytes([self.opts[1]]))
        o.write(G_RIVALS, bytes(24))

    def run_case_talk(self, rng: random.Random, only) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = C.rand_table(rng, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            for k in range(0xCC):
                t[base + 0x117 + k] = rng.choice([0, 1, 3, 3, 3, rng.randrange(256)])
            t[base + T.O_GOV] = rng.choice([0, 0, 1, 2, 4, 6, rng.randrange(256)])
            t[base + T.O_PICK_B2] = rng.choice([0, 0, 0, 1])
            t[base + D.O_CTL] = rng.choice([100, 3, 4, 5, 0, 1, 2, 3, 4])
            t[base + D.O_POP:base + D.O_POP + 2] = rng.choice([0, 1, 10, 100, 1000, rng.randrange(0x10000)]).to_bytes(2, "little")
            t[base + T.O_COUNCIL_VOTE] = rng.choice([0xFF, 0xFF, 0, 1, 2, 3, rng.randrange(256)])
            for o2 in range(8):
                t[base + D.O_ATT + o2] = rng.choice([0, 20, 40, 50, 60, 0xCE, 100, rng.randrange(256)])
        state = rng.getrandbits(32)
        self.fseed = rng.getrandbits(32)
        stardate = rng.choice([35000, 35001, 35002, 35150, 35151, 40000, 34999, rng.randrange(30000, 60000)])
        stardate = stardate - stardate % n + rng.randrange(n) if rng.random() < 0.8 else stardate
        diff = rng.randrange(5)
        self.opts = (rng.choice([0, 0, 1]), rng.choice([0, 1]))

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, case=None, state=state, t=t, stardate=stardate):
            if not want(name):
                return
            self.mlog = []
            d = self.model(t, n, state, stardate, diff, 0)
            try:                                            # run the model first: a case where the original hangs or divides by zero is skipped
                fn_model(d)
            except (ZeroDivisionError, RuntimeError) as e:
                key = f"{name} (skipped: {type(e).__name__})"
                self.counts[key] = self.counts.get(key, 0) + 1
                return
            self.poke(t, n, state, stardate, diff, 0)
            try:
                fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            if self.mlog != self.mmodel:
                self.bad.append((name, case, "stub calls", self.mlog[:6], self.mmodel[:6]))
            if self.forced and self.frng.calls != d.rng.calls:
                self.bad.append((name, case, "draw arguments", self.frng.calls[:12], d.rng.calls[:12]))
            if bytes(d.t) != bytes(t):
                self.counts[name + " (changed)"] = self.counts.get(name + " (changed)", 0) + 1
            self.compare(name, case, d)

        # the swap needs the 1-in-N style gates to pass: states whose first draws hit them are picked
        st2 = state
        if rng.random() < 0.85:
            for _ in range(200):
                st2 = rng.getrandbits(32)
                g = Moo2Rng(st2)
                if g.rnd(100) <= 40 and g.rnd(4) <= 3:
                    break
        go("swap", lambda: o.call(ADDR["swap"]), lambda d: T.tech_swap(d), case=n, state=st2)
        a = rng.randrange(n)
        sd2 = rng.choice([35150, 35151, 36000, 40000, 35149, stardate])
        go("partner", lambda: _call_partner(o, a), lambda d: _partner_model(d, a, self), case=a, stardate=sd2)


_last: dict = {}


def _call_partner(o, a):
    r = o.call(ADDR["partner"], eax=a)
    if (r.eax & 0xFFFFFFFF) != (_last["model"] & 0xFFFFFFFF):
        raise OracleError(f"partner result {r.eax:#x} != model {_last['model']}")
    return r


def _partner_model(d, a, chk):
    _last["model"] = T.peace_partner(d, a)
    k = "  partner found" if _last["model"] != -1 else "  partner -1"
    chk.counts[k] = chk.counts.get(k, 0) + 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=C.default_exe())
    ap.add_argument("-n", "--count", type=int, default=2000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", action="store_true", help="change a rule value in the model: the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    c = TalkCheck(a.exe, a.control)
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case_talk(rng, only)
    f = TalkCheck(a.exe, a.control, forced=True)
    rng = random.Random(a.seed + 1000)
    for _ in range(a.count):
        f.run_case_talk(rng, only)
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
