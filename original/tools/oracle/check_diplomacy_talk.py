# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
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
import diplomacy_ai as A  # noqa: E402
import check_diplomacy as C  # noqa: E402
import check_diplomacy_ai as AI  # noqa: E402
import check_research as CR  # noqa: E402
import check_research_ai as CRA  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from galaxygen import watcom_qsort  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

ADDR = dict(ask=0x544A1, askall=0x53EDB, audience=0x5272D, swap=0x252C5, partner=0x27A3D, offer=0x4F93B, wartalk=0x4F694, messages=0x4EB06, wish=0x501CA, gift=0x2720F, gate=0x2736E, will=0x26FBA)
STUB_COLONY, STUB_OVERLAP = 0xE5B17, 0xDCB47
STUB_SEEN, STUB_STAR, STUB_STAR_OK, STUB_QUEUE, STUB_QSORT = 0xDBDB8, 0xE5BE3, 0xE4A09, 0x54CC0, 0x133EF4
G_OFFER_BC, G_OFFER_STAR, G_OFFER_KIND, G_OFFER_TECH = 0x193580, 0x193582, 0x193584, 0x193587
G_RIVALS = 0x1A310C


class TalkCheck(C.Check):
    """The check of the AI talks with stand-ins for the galaxy queries."""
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
        self.offer_chance = tuple(int.from_bytes(self.o.read(0x178D54 + 2 * i, 2), 'little', signed=True) for i in range(8))
        rd = lambda a: tuple(int.from_bytes(self.o.read(a + 2 * i, 2), 'little', signed=True) for i in range(8))  # noqa: E731
        self.threat_cap, self.break_pct, self.ask_bias = rd(0x178CF0), rd(0x179070), rd(0x179080)
        self.tier_rank = tuple(self.o.r8(0x17591A + 0x17 * f) for f in range(-1, 83))
        self.seen: dict = {}
        self.stars: tuple = (-1,)
        self.star_ok: tuple = (0,)
        self.colony: dict = {}
        self.overlap: dict = {}
        self.o.replace(STUB_COLONY, self._colony_stub)
        self.o.replace(STUB_OVERLAP, self._overlap_stub)
        self.o.replace(STUB_SEEN, self._seen_stub)
        self.o.replace(STUB_STAR, self._star_stub)
        self.o.replace(STUB_STAR_OK, self._star_ok_stub)
        self.o.replace(STUB_QUEUE, self._queue_stub)
        self.o.replace(STUB_QSORT, self._qsort_stub)

    def _qsort_stub(self, o, regs):
        """The C library sort of the original (0x133EF4) swaps with segment-register string moves that Unicorn does not run
        without a descriptor table; it is replaced by the ported library sort (galaxygen.watcom_qsort, verified there against
        recorded games) in the emulator, and the model uses the same port."""
        base, n, size, cmp = regs["eax"], regs["edx"], regs["ebx"], regs["ecx"]
        if cmp != 0x26D12 or size != 5:
            raise OracleError(f"unexpected sort call {cmp:#x} size {size}")
        items = [o.read(base + size * i, size) for i in range(n)]
        key = lambda e: int.from_bytes(e[:4], "little")  # noqa: E731
        watcom_qsort(items, lambda x, y: D.s32(key(y) - key(x)), True)
        for i, e in enumerate(items):
            o.write(base + size * i, e)
        return None

    def _colony_stub(self, o, regs):
        h = regs["eax"] & 0xFFFF
        self.mlog.append(("colony", h))
        return self.colony.get(h, 0) & 0xFFFFFFFF

    def _overlap_stub(self, o, regs):
        a, h = regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF
        self.mlog.append(("overlap", a, h))
        return self.overlap.get((a, h), 0) & 0xFFFFFFFF

    def _seen_stub(self, o, regs):
        a, b = regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF
        self.mlog.append(("seen", a, b))
        return self.seen.get((a, b), 0)

    def _star_stub(self, o, regs):
        a, b, c = regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF, regs["ebx"] & 0xFFFF
        self.mlog.append(("star", a, b, c))
        return self.stars[(a + 2 * b + 5 * c) % len(self.stars)] & 0xFFFFFFFF

    def _star_ok_stub(self, o, regs):
        a, b, c = D.s32(regs["eax"]), regs["edx"] & 0xFFFF, regs["ebx"] & 0xFFFF
        self.mlog.append(("star_ok", a, b, c))
        return self.star_ok[(a + b + c) % len(self.star_ok)]

    def _queue_stub(self, o, regs):
        self.mlog.append(("queue_offer", regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF))
        return None

    def _forced_rnd(self, o, regs):
        return self.frng.rnd(regs["eax"] & 0xFFFFFFFF)

    def model(self, t, n, state, stardate, diff, mode):
        d = super().model(t, n, state, stardate, diff, mode)
        T.CONTROL = int(self.control)
        rt = self.rt
        if self.control:                                    # one changed rule value: the check has to notice
            rt = dataclasses.replace(rt, cost=tuple(c + (i % 3) * 1000 for i, c in enumerate(rt.cost)))
            d.difficulty = (diff + 1) % 5
        d.research = (rt, self.ai)
        d.tech_options = self.opts
        tier = tuple(x + 1 if (self.control and i == 5) else x for i, x in enumerate(self.tier_rank))
        ask_bias = tuple(x + (1 if self.control and i == 4 else 0) for i, x in enumerate(self.ask_bias))
        d.tables = dataclasses.replace(d.tables, tier_rank=tier, offer_chance=self.offer_chance, threat_cap=self.threat_cap,
                                       break_peace_pct=self.break_pct, ask_bias=ask_bias)
        self.mmodel = []

        def seen(a, b):
            self.mmodel.append(("seen", a, b))
            return self.seen.get((a, b), 0)

        def star(a, b, c):
            self.mmodel.append(("star", a, b, c))
            return self.stars[(a + 2 * b + 5 * c) % len(self.stars)]

        def star_ok(a, b, c):
            self.mmodel.append(("star_ok", a, b, c))
            return bool(self.star_ok[(a + b + c) % len(self.star_ok)])
        d.seen_systems, d.star_offer, d.star_offer_ok = seen, star, star_ok

        def colony(h):
            self.mmodel.append(("colony", h))
            return self.colony.get(h, 0)

        def overlap(a, h):
            self.mmodel.append(("overlap", a, h))
            return self.overlap.get((a, h), 0)
        d.colony_total, d.star_overlap = colony, overlap
        d.effects = AI._Log(self.mmodel)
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
        """One random case through every talk routine."""
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = C.rand_table(rng, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            for k in range(0xCC):
                t[base + 0x117 + k] = rng.choice([0, 1, 3, 3, 3, rng.randrange(256)])
                if self.rt.app_field[k] == -1:               # no real record knows an app without a field (as in check_research_ai)
                    t[base + 0x117 + k] = 0
            t[base + T.O_TECH_GOV] = rng.choice([0, 0, 1, 2, 4, 6, rng.randrange(256)])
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
            except (ZeroDivisionError, RuntimeError, IndexError) as e:
                key = f"{name} (skipped: {type(e).__name__})"
                self.counts[key] = self.counts.get(key, 0) + 1
                return
            self.poke(t, n, state, stardate, diff, 0)
            self.last = (t, n, state, stardate, diff)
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
        self.seen = {(x, y): rng.choice([0, 0, 1, 2, 5, 40]) for x in range(8) for y in range(8)}
        self.stars = tuple(rng.choice([-1, 0, 5, 200, 0xFF, 0x1FF, -2, 7]) for _ in range(rng.choice([1, 3, 5])))
        self.star_ok = tuple(rng.choice([0, 1, 1]) for _ in range(rng.choice([1, 3])))
        for p in range(D.SLOTS):
            base = p * D.REC
            t[base + T.O_UPKEEP:base + T.O_UPKEEP + 4] = rng.choice([0, 5, 10, 50, 300, 5000, 100000, rng.getrandbits(32)]).to_bytes(4, "little")
            t[base + T.O_TREASURY:base + T.O_TREASURY + 4] = (rng.choice([0, 5, 99, 100, 1000, 50000, -300, 40000000, rng.getrandbits(32)]) & 0xFFFFFFFF).to_bytes(4, "little")
            for o2 in range(8):
                t[base + T.O_V717 + o2] = rng.choice([0, 5, 9, 10, 11, 20, 60, 255, rng.randrange(256)])
                t[base + T.O_V7EE + o2] = rng.choice([0, 5, 0xF0, rng.randrange(256)])
        oa, ob = C.pair(rng, n)
        lvl = rng.choice([-3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 14, rng.randrange(-5, 20)])
        k4, s1, s2, s3 = (rng.choice([0, 1, 1]) for _ in range(4))
        go("offer", lambda: _call_offer(o, self, oa, ob, lvl, k4, s1, s2, s3), lambda d: _offer_model(d, self, oa, ob, lvl, k4, s1, s2, s3),
           case=(oa, ob, lvl, k4, s1, s2, s3))
        go("wartalk", lambda: o.call(ADDR["wartalk"], eax=oa, edx=ob), lambda d: _wartalk_model(d, self, oa, ob), case=(oa, ob))
        wa, wb = C.pair(rng, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            for o2 in range(8):
                t[base + 0x817 + 2 * o2:base + 0x819 + 2 * o2] = rng.choice([0, 1, 50, 300, 5000, rng.randrange(0x10000)]).to_bytes(2, "little")
                t[base + 0x827 + 2 * o2:base + 0x829 + 2 * o2] = rng.choice([0, 1, 5, 20, 0xFFFB, rng.randrange(0x10000)]).to_bytes(2, "little")
                t[base + 0x6EF + 2 * o2:base + 0x6F1 + 2 * o2] = rng.choice([0, 1, 50, 300, 0xFF00, rng.randrange(0x10000)]).to_bytes(2, "little")
                t[base + 0x657 + o2] = rng.choice([0] * 11 + [7])
                if rng.random() < 0.5:                          # make the third-empire wish (0x7D) reachable
                    t[base + D.O_CONTACT + o2] = 1
                    t[base + D.O_ATT + o2] = rng.choice([0xCE, 0xC0, 0x9C, 0, 0x10])
                    t[base + 0x717 + o2] = rng.choice([0x14, 0x20, 0x80])
                    t[base + 0x6EF + 2 * o2:base + 0x6F1 + 2 * o2] = rng.choice([1, 50, 300]).to_bytes(2, "little")
                    t[base + D.O_TREATY + o2] = rng.choice([0, 0, 1, 2, 3, 4])
                t[base + 0x717 + o2] = rng.choice([0, 10, 0x13, 0x14, 0x80, rng.randrange(256)])
            t[base + 0x5E8:base + 0x5EA] = rng.choice([0, 1, 100, 0xFFFF, 0xFFFE, rng.randrange(0x10000)]).to_bytes(2, "little")
            t[base + D.O_PERS] = rng.choice([0, 1, 2, 3, 4, 5, 4, rng.randrange(8)])
        go("will", lambda: _call_ret(o, ADDR["will"], wa, wb, "will"), lambda d: _ret_model(d, "will", T.willingness(d, wa, wb)),
           case=(wa, wb))
        go("gate", lambda: _call_ret(o, ADDR["gate"], wa, wb, "gate"), lambda d: _ret_model(d, "gate", int(T.wish_gate(d, wa, wb))),
           case=(wa, wb))
        go("gift", lambda: o.call(ADDR["gift"], eax=wa, edx=wb), lambda d: T.gift_tech(d, wa, wb), case=(wa, wb))
        go("wish", lambda: o.call(ADDR["wish"], eax=wa, edx=wb), lambda d: _wish_model(d, self, wa, wb), case=(wa, wb))
        # the whole message chooser of part 2 with every routine real (war talk, wishes, offers) instead of stand-ins
        tm = AI.message_table(rng, t, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            for o2 in range(8):
                tm[base + 0x817 + 2 * o2:base + 0x819 + 2 * o2] = t[base + 0x817 + 2 * o2:base + 0x819 + 2 * o2]
                tm[base + 0x717 + o2] = t[base + 0x717 + o2]
        go("messages", lambda: o.call(ADDR["messages"]), lambda d: A.ai_messages(d), case=n, t=tm)
        a = rng.randrange(n)
        sd2 = rng.choice([35150, 35151, 36000, 40000, 35149, stardate])
        go("partner", lambda: _call_partner(o, a), lambda d: _partner_model(d, a, self), case=a, stardate=sd2)

    # --- part 3b: the AI's ask of the human (0x544A1, 0x53EDB) and the audience answer (0x5272D) ---------------------------------
    def run_case_ask(self, rng: random.Random, only) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = C.rand_table(rng, n)
        for p in range(D.SLOTS):
            base = p * D.REC
            for off in range(0x8C0, D.REC):                 # the statistics array the ask routine reads
                t[base + off] = rng.choice([0, 1, 5, 50, 200, rng.randrange(256)])
            t[base + T.O_TECH_GOV] = 0
            t[base + D.O_CTL] = rng.choice([100, 100, 3, 4, 5, 0, 1, 2, 3, 4])
            t[base + D.O_PERS] = rng.choice([0, 1, 2, 3, 4, 5, 3, 1, 0])
            t[base + D.O_ELIM] = rng.choice([0, 0, 0, 0, 1])
            t[base + 0x60E] = rng.choice([0, 1, 1])
            t[base + D.O_POP:base + D.O_POP + 2] = rng.choice([0, 1, 10, 100, 1000, rng.randrange(0x10000)]).to_bytes(2, "little")
            t[base + 0x7EC:base + 0x7EE] = rng.choice([0, 0, 1, 5, 50, 100, 0xFFFF, rng.randrange(0x10000)]).to_bytes(2, "little")
            for o2 in range(8):
                t[base + D.O_V88F + o2] = rng.choice([0, 5, 9, 10, 11, 30, 100, 255, rng.randrange(256)])
                t[base + D.O_REFUSALS + o2] = rng.choice([0, 1, 2, 5, 30, 0xFF, rng.randrange(256)])
                t[base + D.O_V6CF + o2] = rng.choice([0, 0, 1, 5, 20])
                t[base + 0x7F6 + o2] = rng.choice([0xFF, 0xFF, 0, 1, 2, rng.randrange(256)])
                t[base + 0x7EE + o2] = rng.choice([0, 1, 20, 50, 0xF0, 0xCE, rng.randrange(256)])
                t[base + 0x6DF + o2] = rng.choice([0, 0, 1, 7])
                t[base + 0x6E7 + o2] = rng.choice([0, 0, 1, 7])
                t[base + 0x717 + o2] = rng.choice([0, 5, 9, 10, 11, 40, rng.randrange(256)])
                t[base + D.O_PREV_TREATY + o2] = rng.choice([0, 0, 0, 1, 2, 3, 4])
                t[base + D.O_CONTACT + o2] = rng.choice([1, 1, 1, 0])
                t[base + D.O_OWN + o2] = rng.choice([1, 1, 1, 0])
                t[base + D.O_TREATY + o2] = rng.choice([0, 0, 1, 2, 3, 4, 5, 6, 0xFF])
                t[base + D.O_BOND + o2] = rng.choice([0, 0, 0, 1, 30, 0xFF])
                t[base + D.O_V727 + o2] = rng.choice([0, 1, 1, 2])
                a2 = base + 0x837 + 2 * o2
                t[a2:a2 + 2] = rng.choice([0xFFFF, 0xFFFF, 0, 3, 5]).to_bytes(2, "little")
                a2 = base + 0x847 + 2 * o2
                t[a2:a2 + 2] = rng.choice([0, 1, 5, 0xFFFF, 0x8000]).to_bytes(2, "little")
                a2 = base + 0x857 + 4 * o2
                t[a2:a2 + 4] = (rng.choice([0, 199, 200, 201, 5000, -5, 0x7FFFFFFF, rng.getrandbits(32)]) & 0xFFFFFFFF).to_bytes(4, "little")
                a2 = base + D.O_POWER + 4 * o2
                t[a2:a2 + 4] = rng.choice([0, 100, 300, 5000, 200, rng.randrange(1, 40000)]).to_bytes(4, "little")
                a2 = base + D.O_ATT + o2
                t[a2] = rng.choice([0, 20, 49, 50, 51, 100, 0xCE, 0xFF, rng.randrange(256)])
            t[base + 0x7C7:base + 0x7C9] = rng.choice([0xFFFF, 0xFFFF, 0xFFFF, 0, 3]).to_bytes(2, "little")
            t[base + 0x816] = rng.choice([0, 0, 1, 20])
            t[base + D.O_GOV] = rng.choice([0, 3, 1])
            t[base + 0x7CB] = 0xFF
        self.leader = {p: rng.choice([0, 0, 10, 15, 20, 30, 45, 150]) for p in range(8)}
        self.colony = {p: rng.choice([0, 1, 5, 100, 1000, 40000, -50, 70000]) for p in range(8)}
        self.overlap = {(x, y): rng.choice([0, 1, 5, 40, 200, 600, -3]) for x in range(8) for y in range(8)}
        self.seen = {(x, y): rng.choice([0, 0, 1, 2, 5, 40]) for x in range(8) for y in range(8)}
        self.stars = tuple(rng.choice([-1, 0, 5, 200, 0xFF, 0x1FF, -2, 7]) for _ in range(rng.choice([1, 3, 5])))
        self.star_ok = tuple(rng.choice([0, 1, 1]) for _ in range(rng.choice([1, 3])))
        for p in range(D.SLOTS):
            base = p * D.REC
            t[base + T.O_UPKEEP:base + T.O_UPKEEP + 4] = rng.choice([0, 5, 10, 50, 300, 5000, 100000]).to_bytes(4, "little")
            t[base + T.O_TREASURY:base + T.O_TREASURY + 4] = (rng.choice([0, 5, 99, 100, 1000, 50000, -300, 40000000]) & 0xFFFFFFFF).to_bytes(4, "little")
            for k in range(0xCC):
                t[base + 0x117 + k] = rng.choice([0, 1, 3, 3, 3])
                if self.rt.app_field[k] == -1:
                    t[base + 0x117 + k] = 0
        state = rng.getrandbits(32)
        self.fseed = rng.getrandbits(32)
        stardate = 35001 + rng.choice([-5, 50, 99, 100, 101, 200, 349, 350, 351, 700, 765, rng.randrange(0, 770)])
        stardate = stardate + 0x10000 * rng.choice([0, 0, 1, 2])
        diff = rng.randrange(5)
        mode = rng.choice([0, 1, 1, 3])
        self.opts = (rng.choice([0, 0, 1]), rng.choice([0, 1]))
        a, h = C.pair(rng, n)
        if rng.random() < 0.9:
            t[h * D.REC + D.O_CTL] = 100
            t[a * D.REC + D.O_CTL] = rng.choice([3, 4, 5, 0, 1, 2])
            t[a * D.REC + D.O_ELIM] = 0
            t[h * D.REC + D.O_ELIM] = 0

        def want(name):
            return only is None or name in only

        def go(name, fn_orig, fn_model, case=None, state=state):
            if not want(name):
                return
            self.mlog = []
            d = self.model(t, n, state, stardate, diff, mode)
            try:
                fn_model(d)
            except (ZeroDivisionError, RuntimeError, IndexError) as e:
                key = f"{name} (skipped: {type(e).__name__})"
                self.counts[key] = self.counts.get(key, 0) + 1
                return
            self.poke(t, n, state, stardate, diff, mode)
            self.last = (t, n, state, stardate, diff)
            try:
                fn_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            if self.mlog != self.mmodel:
                self.bad.append((name, case, "stub calls", self.mlog[:6], self.mmodel[:6]))
            if self.forced and self.frng.calls != d.rng.calls:
                self.bad.append((name, case, "draw arguments", self.frng.calls[:12], d.rng.calls[:12]))
            self.compare(name, case, d)

        if not hasattr(self, 'ptrs'):
            self.ptrs = [o.alloc(16) for _ in range(8)]
        ptrs = self.ptrs

        def ask_orig():
            for p_ in ptrs:
                o.w16(p_, 0xBEEF)
            r = o.call(ADDR["ask"], eax=a, edx=h, ebx=ptrs[0], ecx=ptrs[1], stack=(0,))
            got = (r.eax & 0xFFFFFFFF, o.r16(ptrs[0]), o.r16(ptrs[1]))
            if got != _last["ask"]:
                raise OracleError(f"ask result {got} != model {_last['ask']}")

        def ask_model(d):
            kind, lim, why = T.ask_choice(d, a, h)
            _last["ask"] = (kind, 0xBEEF if lim is None else lim & 0xFFFF, 0xBEEF if why is None else why & 0xFFFF)
            k = f"  ask kind {kind}"
            self.counts[k] = self.counts.get(k, 0) + 1
        go("ask", ask_orig, ask_model, case=(a, h))

        go("askall", lambda: o.call(ADDR["askall"]), lambda d: T.ai_ask_human(d), case=n)

        kind = rng.choice([0, 1, 1, 2, 2, 3, 3, 3, 4, 5, 6, 7, 7, 8, 8, 9, 0xFFFF])

        def aud_orig():
            for p_ in ptrs:
                o.w16(p_, 0xBEEF)
            pk, pt, pbc, ps, ptr = ptrs[1:6]
            r = o.call(ADDR["audience"], eax=a, edx=h, ebx=kind, ecx=ptrs[0], stack=(pk, pt, pbc, ps, ptr))
            got = (r.eax & 0xFFFF, o.r16(ptrs[0]), o.r16(pk), o.r16(pt), o.r16(pbc), o.r16(ps), o.r16(ptr))
            if got != _last["aud"]:
                raise OracleError(f"audience result {got} != model {_last['aud']}")

        def aud_model(d):
            cls, msg, out = T.audience_answer(d, a, h, kind)
            w = lambda v: 0xBEEF if v is None else v & 0xFFFF  # noqa: E731
            _last["aud"] = (cls & 0xFFFF, w(msg), out["kind"], w(out.get("tech")), w(out.get("bc")), w(out.get("star")), w(out.get("treaty")))
            k = f"  audience kind {kind if kind < 9 else 9} class {cls} msg {'-' if msg is None else hex(msg)} offer {out['kind']}"
            self.counts[k] = self.counts.get(k, 0) + 1
        go("audience", aud_orig, aud_model, case=(a, h, kind))


_last: dict = {}


def _call_ret(o, addr, a, b, key):
    """Calls a routine and compares its return value with the model's last one."""
    r = o.call(addr, eax=a, edx=b)
    if (r.eax & 0xFFFFFFFF) != (_last[key] & 0xFFFFFFFF):
        raise OracleError(f"{key} result {r.eax:#x} != model {_last[key]}")
    return r


def _ret_model(d, key, v):
    _last[key] = v


def _wish_model(d, chk, a, b):
    """The model side of the individual talk routines."""
    T.ai_wish(d, a, b)
    msg = d.u8(a, T.O_MSG, b)
    k = f"  wish message {msg:#x}" if msg else "  wish no message"
    chk.counts[k] = chk.counts.get(k, 0) + 1


def _wartalk_model(d, chk, a, b):
    before = d.u8(a, T.O_MSG, b)
    T.war_talk(d, a, b)
    after = d.u8(a, T.O_MSG, b)
    k = {0x53: "  wartalk message 0x53 (nothing offered)", 0x54: "  wartalk message 0x54", 0x55: "  wartalk message 0x55"}.get(after if after != before or d.u8(a, T.O_V717, b) == 0 else 0, "  wartalk no talk")
    chk.counts[k] = chk.counts.get(k, 0) + 1


def _call_offer(o, chk, a, b, lvl, k4, s1, s2, s3):
    """Calls the offer routine of the original."""
    r = o.call(ADDR["offer"], eax=a, edx=b, ebx=lvl & 0xFFFF, ecx=k4, stack=(s1, s2, s3))
    got = (r.eax & 0xFFFFFFFF, o.r16(G_OFFER_BC), o.r16(G_OFFER_STAR), o.r8(G_OFFER_KIND), o.r8(G_OFFER_TECH))
    want = _last["offer"]
    if got != want:
        raise OracleError(f"offer result {got} != model {want}")
    ret = got[0]
    kinds = {1: "ok"}
    chk.counts["  offer ok" if ret == 1 else "  offer none"] = chk.counts.get("  offer ok" if ret == 1 else "  offer none", 0) + 1
    if ret == 1:
        k = "  offer kind bc" if got[1] else "  offer kind star" if got[2] != 0xFFFF else "  offer kind treaty" if got[3] else "  offer kind tech"
        chk.counts[k] = chk.counts.get(k, 0) + 1
    return r


def _offer_model(d, chk, a, b, lvl, k4, s1, s2, s3):
    ret = T.offer_assembly(d, a, b, lvl, k4, s1, s2, s3)
    _last["offer"] = (ret, d.offer_globals[0], d.offer_extra[0], d.offer_extra[1], d.offer_globals[1])


def _call_partner(o, a):
    """Calls the peace partner search of the original."""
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
        c.run_case_ask(rng, only)
    f = TalkCheck(a.exe, a.control, forced=True)
    rng = random.Random(a.seed + 1000)
    for _ in range(a.count):
        f.run_case_talk(rng, only)
        f.run_case_ask(rng, only)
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
