# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the council model: original/tools/council.py against the original's routines (issue #115).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_council.py [--exe PATH] [-n 2000] [--seed 1]
                                                                                       [--only NAME[,NAME]] [--control]

Per case a random table of eight 0xEA9-byte player records plus random council globals are poked into the emulator, one
routine runs, and the whole table, the council globals, the registers, the recorded effects and the random generator
state are compared with the Python model. Screens, text, clips and the galaxy hand-over code are replaced by stand-ins
that record their arguments (the same effect list is compared with the model's). `--control` changes one rule value of the
model on purpose; the check must then fail. Exit code 0 = no mismatch.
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
import council as C  # noqa: E402
import diplomacy as D  # noqa: E402
import check_diplomacy as CD  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

RNG_FN = 0x1247A0
G = dict(d4=0x1920D4, d6=0x1920D6, d8=0x1920D8, d9=0x1920D9, da=0x1920DA, db=0x1920DB, dc=0x1920DC, dd=0x1920DD,
         de=0x1920DE, e0=0x1920E0, e2=0x1920E2, e4=0x1920E4, c8=0x1920C8, ca=0x1920CA, b4=0x1920B4, b6=0x1920B6,
         c4=0x1920C4)
VOTES, IDS = 0x192020, 0x192030
CUR, MODE, SUPP, STARCNT, STARS = 0x19199C, 0x191F3A, 0x1A4E74, 0x19199A, 0x18B06C
G_A08, G_A10, G_9E2 = 0x191A08, 0x191A10, 0x1919E2
NSTARS = 12
A = dict(weight=0x15B90, leaning=0x16021, cast=0x161E4, ai_votes=0x15EBC, human=0x1633C, count=0x15DF8, answer=0x1660B,
         trigger=0x168AF, end=0x13870, winner=0x139E8, humans=0xE505E, alive=0xE502A, may_surrender=0xE4CD2,
         surrender=0xE4D06, absorb=0xE4DC9, orion=0x78398, init=0x4D78E)
SETUP_FROM, SETUP_TO = 0x15764, 0x159BA
# UI callees replaced by "do nothing" (address, bytes of stack arguments the routine pops)
UI = {0x15BE9: 0, 0x153A0: 0, 0x1191CA: 0, 0x120DED: 0, 0x120BB5: 0, 0x120EB9: 0, 0x120E24: 0, 0x249F9: 0, 0x11C2F0: 0,
      0x119281: 0, 0x1265F2: 0, 0x24E08: 0, 0xFE8BE: 0, 0x13822: 0, 0x78E67: 0, 0x136B3: 0, 0xC5BB9: 0, 0x124D41: 0,
      0x128C32: 4, 0x1077D: 0, 0x124DEC: 0, 0x124C08: 0, 0x169C9: 0, 0x24DF0: 0, 0x24D4C: 0, 0x24D30: 0}


MUTATIONS = {"like": ("LIKE_PLUS", 25), "against": ("DISLIKE_MINUS", -13), "abstain": ("ABSTAIN_EVENT", -7),
             "roll": ("VOTE_ROLL", 201), "ally": ("ALLY_SCORE", 199), "war": ("WAR_SCORE", 0),
             "first_turn": ("FIRST_COUNCIL_TURN", 26), "empires": ("MIN_EMPIRES", 4)}


def seed_for(rng: random.Random, want: int) -> int:
    """A generator state whose first draw of 200 (the original's value, never the mutated one) is `want`."""
    while True:
        st = rng.getrandbits(32)
        if Moo2Rng(st).rnd(200) == want:
            return st


class Check(CD.Check):
    """The diplomacy check extended by the council's globals and stubs."""
    def __init__(self, exe: Path, control: bool) -> None:
        super().__init__(exe, False)
        self.cctl = control
        o = self.o
        self.stars = o.alloc(0x71 * NSTARS)
        o.w32(STARS, self.stars)
        self.textbuf = o.alloc(0x100)
        o.w32(G["c4"], self.textbuf)
        self.eff: list = []
        self.dialog = 0
        for addr, pop in UI.items():
            o.replace(addr, lambda oo, regs: 0, ret_pop=pop)
        o.replace(0x11C4C1, lambda oo, regs: self.dialog, ret_pop=0x28)
        o.replace(0xC66BD, lambda oo, regs: self.eff.append(("council_win_clips", s16(oo.r16(G["e0"])))) or 0)
        o.replace(0xC6762, lambda oo, regs: self.eff.append(("loser_clip",)) or 0)
        o.replace(0xC671B, lambda oo, regs: self.eff.append(("win_clip",)) or 0)
        o.replace(0xC673D, lambda oo, regs: self.eff.append(("antares_clips",)) or 0)
        o.replace(0x9F712, lambda oo, regs: self.eff.append(("score", s16(regs["eax"]))) or 0)
        o.replace(0x15239, lambda oo, regs: self.eff.append(("convene",)) or 0)
        o.replace(0xE4B5F, self._absorb_stub)
        o.replace(0xE493A, self._handover_stub)

    # stand-ins ----------------------------------------------------------------------------------------------------
    def _absorb_stub(self, o, regs):
        p, m = regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF
        self.eff.append(("absorb", p, D.s16(m)))
        o.w8(self.player + p * D.REC + C.O_MASTER, 0xFF)       # the original clears the byte inside the routine
        return 0

    def _handover_stub(self, o, regs):
        """Records a hand-over of votes."""
        k, p, v = regs["eax"] & 0xFFFF, regs["edx"] & 0xFFFF, regs["ebx"] & 0xFFFF
        self.eff.append(("star_handover", k, p, D.s16(v)))
        o.w8(self.stars + k * 0x71 + 0x67 + p, 0xFF)
        return 0

    # state -----------------------------------------------------------------------------------------------------------
    def poke_council(self, c: C.Council, d_n: int) -> None:
        o = self.o
        o.w16(G["e2"], c.session)
        o.w16(G["e0"], c.winner & 0xFFFF)
        o.w16(G["e4"], c.next_turn & 0xFFFF)
        o.w8(G["d8"], c.cand[0])
        o.w8(G["d9"], c.cand[1])
        o.w8(G["dd"], c.side)
        o.w8(G["de"], c.state)
        o.w8(G["dc"], c.chosen)
        o.w8(G["da"], c.voter)
        o.w16(G["d4"], c.weight & 0xFFFF)
        o.w16(G["d6"], c.total & 0xFFFF)
        o.w16(G["c8"], c.tally[0] & 0xFFFF)
        o.w16(G["ca"], c.tally[1] & 0xFFFF)
        o.w16(G["b4"], c.cand_votes[0] & 0xFFFF)
        o.w16(G["b6"], c.cand_votes[1] & 0xFFFF)
        o.w8(G["db"], len(c.voters))
        for i in range(8):
            o.w8(IDS + i, c.voters[i] if i < len(c.voters) else 0)
            o.w16(VOTES + 2 * i, (c.votes[i] if i < len(c.votes) else 0) & 0xFFFF)
        o.w16(CUR, c.current)
        o.w8(0x191CB0, c.difficulty)
        o.w8(MODE, c.mode)
        o.w8(SUPP, c.suppress_end)
        o.w16(STARCNT, c.star_count)
        o.w32(0x18AFD8, c.stardate & 0xFFFFFFFF)
        o.w16(0x191998, d_n)
        o.w16(G_A10, c.next_turn & 0xFFFF)
        for k in range(NSTARS):
            for p in range(8):
                v = c.star_marks[k][p] if k < len(c.star_marks) else 0xFF
                o.w8(self.stars + k * 0x71 + 0x67 + p, v)

    def snapshot(self) -> dict:
        """The council globals in the emulator."""
        o = self.o
        r = {k: o.r16(G[k]) for k in ("e2", "e0", "e4", "d4", "d6", "c8", "ca", "b4", "b6")}
        r.update({k: o.r8(G[k]) for k in ("d8", "d9", "da", "db", "dc", "dd", "de")})
        nv = min(o.r8(G["db"]), 8)         # entries beyond the count are stale in the original and not compared
        r["votes"] = tuple(o.r16(VOTES + 2 * i) for i in range(nv))
        r["ids"] = tuple(o.r8(IDS + i) for i in range(nv))
        r["a08"] = o.r16(G_A08)
        r["9e2"] = o.r16(G_9E2)
        r["marks"] = tuple(o.r8(self.stars + k * 0x71 + 0x67 + p) for k in range(NSTARS) for p in range(8))
        return r

    def model_snapshot(self, c: C.Council) -> dict:
        """The same values from the model."""
        r = dict(e2=c.session & 0xFFFF, e0=c.winner & 0xFFFF, e4=c.next_turn & 0xFFFF, d4=c.weight & 0xFFFF,
                 d6=c.total & 0xFFFF, c8=c.tally[0] & 0xFFFF, ca=c.tally[1] & 0xFFFF, b4=c.cand_votes[0] & 0xFFFF,
                 b6=c.cand_votes[1] & 0xFFFF, d8=c.cand[0], d9=c.cand[1], da=c.voter, db=len(c.voters), dc=c.chosen,
                 dd=c.side, de=c.state)
        nv = min(len(c.voters), 8)
        r["votes"] = tuple(c.votes[i] & 0xFFFF for i in range(nv))
        r["ids"] = tuple(c.voters[i] for i in range(nv))
        r["marks"] = tuple((c.star_marks[k][p] if k < len(c.star_marks) else 0xFF) for k in range(NSTARS) for p in range(8))
        return r

    # random inputs ---------------------------------------------------------------------------------------------------
    def rand_table(self, rng: random.Random, n: int) -> bytearray:
        t = CD.rand_table(rng, n)
        for p in range(D.SLOTS):
            b = p * D.REC
            pop = rng.choice([0, 1, 5, 10, 11, 55, 99, 100, 101, 357, 3000, 32767, 0xFFFF, 0x8000, rng.randrange(0x10000),
                              rng.randrange(1, 400)])
            t[b + C.O_POP:b + C.O_POP + 2] = pop.to_bytes(2, "little")
            t[b + C.O_VOTE] = rng.choice([0xFF, 0xFF] + list(range(8)))
            t[b + C.O_MASTER] = rng.choice([0xFF, 0xFF, 0xFF] + list(range(8)))
            for off in (C.O_ORION, C.O_ANTARES, C.O_COUNCIL_WINS, C.O_FLAG2D):
                t[b + off] = rng.choice([0, 0, 1, 2])
            for o_ in range(8):
                t[b + 0x827 + 2 * o_:b + 0x829 + 2 * o_] = rng.choice([0, 0, 1, 2, 5, 0xFFFF, rng.randrange(0x10000)]).to_bytes(2, "little")
                t[b + D.O_TREATY + o_] = rng.choice([0, 1, 2, 3, 4, 5, 6, 1, 2, 0x80, 0xFF])
        for p in range(D.SLOTS):
            t[p * D.REC + D.O_ELIM] = rng.choice([0, 0, 0, 1])
        return t

    def rand_council(self, rng: random.Random, n: int) -> C.Council:
        """A random council state."""
        c = C.Council()
        c.session = rng.choice([0, 1, 2, 3, 0, 5])
        c.winner = rng.choice([-1, -1, 0, 1, 2, 3, n - 1, 5])
        c.next_turn = rng.choice([25, 0, 30, -1, 100, rng.randrange(-100, 400)])
        a, b = rng.sample(range(n), 2)
        c.cand = [a, b]
        c.side = rng.randrange(2)
        c.state = rng.choice([0, 1, 2, 3, 4, 5, 6, 99])
        c.chosen = rng.randrange(8)
        c.voter = rng.choice([0xFF, 0, 3])
        c.weight = rng.choice([0, 1, 5, 20, 300, 3000, rng.randrange(-100, 400)])
        c.tally = [rng.choice([0, 3, 40, 200, 32000, rng.randrange(-100, 600)]) for _ in range(2)]
        c.total = rng.choice([0, 1, 10, 100, 300, 600, rng.randrange(-100, 1000)])
        c.cand_votes = [rng.choice([0, 1, 7, 60, 400]) for _ in range(2)]
        others = [p for p in range(n) if p not in c.cand]
        rng.shuffle(others)
        c.voters = others[:rng.randrange(0, len(others) + 1)] if others else []
        if rng.random() < 0.15 and c.voters:
            c.voters.append(rng.choice(c.cand))
        c.votes = [rng.choice([0, 1, 5, 30, 300, -4]) for _ in c.voters]
        c.current = rng.randrange(n)
        c.difficulty = rng.randrange(5)
        c.mode = rng.choice([0, 0, 0, 1, 2, 3])
        c.suppress_end = rng.choice([0, 0, 0, 1])
        c.star_count = rng.choice([NSTARS, NSTARS - 1, 7, 0, 1, 11])
        c.stardate = rng.choice([35000, 35024, 35025, 35026, 35100, 36000, rng.randrange(34990, 36000)])
        c.star_marks = [[rng.choice([0xFF, 0xFF, 0xFF, 0, 1, 2, 5, 0x80]) for _ in range(8)] for _ in range(NSTARS)]
        c.marked_stars = 0
        return c

    def rand_galaxy(self, rng: random.Random, c: C.Council, t: bytearray) -> None:
        """Star 0 orbits, planets, colonies for the Orion owner; owner marks of the stars for the trigger."""
        o = self.o
        orbits = []
        for k in range(5):
            if rng.random() < 0.3:
                orbits.append((-1, -1))
                o.w16(self.stars + 0x4A + 2 * k, 0xFFFF)
                continue
            kind = rng.choice([1, 2, 3, 3, 3])
            colony = rng.choice([-1, -1, 0, 1, 2])
            owner = rng.randrange(8) if colony != -1 else -1
            o.w16(self.stars + 0x4A + 2 * k, k)
            o.w8(self.planets + k * 0x11 + 4, kind)
            o.w16(self.planets + k * 0x11, colony & 0xFFFF)
            if colony != -1:
                o.w8(self.colonies + colony * 0x169, owner)
            orbits.append((kind, owner if colony != -1 else -1))
        # colonies are shared between planets: re-read owners so that the model sees what the emulator sees
        fixed = []
        for k, (kind, _own) in enumerate(orbits):
            if kind == -1:
                fixed.append((-1, -1))
                continue
            colony = struct.unpack("<h", o.read(self.planets + k * 0x11, 2))[0]
            fixed.append((kind, -1 if colony == -1 else o.r8(self.colonies + colony * 0x169)))
        c.orion_owner = C.orion_owner_of(fixed)
        c.marked_stars = 0
        for k in range(NSTARS):
            m = rng.choice([0xFF, 0xFF, 0, 1, 3])
            o.w8(self.stars + k * 0x71 + 0x14, m)
            if k < c.star_count and m != 0xFF:
                c.marked_stars += 1

    # compare -----------------------------------------------------------------------------------------------------
    def check(self, name: str, case, d: D.Dip, c: C.Council, eff_want: list | None = None, regs=None, want_regs=None,
              skip_keys: tuple = ()) -> None:
        self.counts[name] = self.counts.get(name, 0) + 1
        got = self.o.read(self.player, CD.SIZE)
        gs = self.o.r32(CD.RNG_STATE)
        snap = self.snapshot()
        want = self.model_snapshot(c)
        for k in skip_keys:
            snap.pop(k, None)
            want.pop(k, None)
        bad = [k for k, v in want.items() if k in snap and snap[k] != v]
        ok = got == bytes(d.t) and gs == d.rng.state and not bad and (want_regs is None or regs == want_regs)
        if eff_want is not None and self.eff != eff_want:
            ok = False
            bad.append("effects")
        if not ok:
            diff = [(hex(i), got[i], d.t[i]) for i in range(CD.SIZE) if got[i] != d.t[i]][:6]
            self.bad.append((name, case, diff, bad[:6], [(k, snap.get(k), want.get(k)) for k in bad[:3]], hex(gs),
                             hex(d.rng.state), regs, want_regs, self.eff[:4], (eff_want or [])[:4]))

    # one pass per random case ------------------------------------------------------------------------------------
    def run_case(self, rng: random.Random, only: set | None) -> None:
        o = self.o
        n = rng.choice([2, 3, 4, 5, 6, 7, 8])
        t = self.rand_table(rng, n)
        state = rng.getrandbits(32)
        c = self.rand_council(rng, n)
        diff = c.difficulty
        self.leader = {p: rng.choice([0, 0, 10, 15, 20, 30, 45, 150]) for p in range(8)}

        def want(name):
            return only is None or name in only

        def fresh():
            d = self.model(t, n, state, c.stardate, diff, c.session)
            d.rng = Moo2Rng(state)
            cc = C.Council(**{k: (list(v) if isinstance(v, list) else v) for k, v in c.__dict__.items()})
            cc.star_marks = [list(r) for r in c.star_marks]
            cc.tally = list(c.tally)
            cc.cand = list(c.cand)
            cc.cand_votes = list(c.cand_votes)
            if self.cctl:
                cc.difficulty = c.difficulty        # (control: see below)
            return d, cc

        def setup_state():
            self.poke(t, n, state, c.stardate, diff, c.session)
            self.rand_galaxy(rng, c, t)
            self.poke_council(c, n)
            self.eff = []

        def go(name, run_orig, run_model, *, case=None, skip=(), regs=False, eff=False, mask=0xFFFF):
            if not want(name):
                return
            d, cc = fresh()
            cc.orion_owner = c.orion_owner
            setup_state()
            cc.orion_owner = c.orion_owner
            cc.marked_stars = c.marked_stars
            try:
                r = run_orig()
            except OracleError as e:
                self.bad.append((name, case, "oracle error", str(e)))
                return
            w = run_model(d, cc)
            if eff:
                want_eff = [tuple(e) for e in d.effects]
                self.check(name, case, d, cc, want_eff, skip_keys=skip,
                           regs=(r.eax & mask) if regs else None, want_regs=(w & mask) if regs else None)
            else:
                self.check(name, case, d, cc, None, skip_keys=skip,
                           regs=(r.eax & mask) if regs else None, want_regs=(w & mask) if regs else None)

        a, b = c.cand
        v = rng.randrange(n)
        # value routines
        go("weight", lambda: o.call(A["weight"], eax=v), lambda d, cc: C.votes_of(d, v), regs=True, case=v,
           skip=("votes", "ids", "marks"))
        # the Orion owner and the leaning score at the edge of the draw
        # leaning: real generator
        if v not in (a, b):
            go("leaning", lambda: o.call(A["leaning"], eax=a, edx=v, ebx=b),
               lambda d, cc: int(C.leans(d, cc, a, v, b)), regs=True, case=(a, b, v))
            if want("leaning_edge"):
                # draws placed at the edge of the score: a state is searched whose first draw of 200 is the wanted value
                d0, cc0 = fresh()
                self.poke(t, n, state, c.stardate, diff, c.session)
                self.rand_galaxy(rng, c, t)
                cc0.orion_owner = c.orion_owner
                self.poke_council(c, n)
                score = C.leaning_score(d0, cc0, a, v, b)
                for r_ in sorted({min(max(x, 1), 200) for x in (score - 1, score, score + 1, 1, 200)}):
                    st = seed_for(rng, r_)
                    self.poke(t, n, st, c.stardate, diff, c.session)
                    self.poke_council(c, n)
                    dd_ = self.model(t, n, st, c.stardate, diff, c.session)
                    cc1 = fresh()[1]
                    cc1.orion_owner = c.orion_owner
                    try:
                        res = o.call(A["leaning"], eax=a, edx=v, ebx=b)
                    except OracleError as e:
                        self.bad.append(("leaning_edge", (a, b, v, r_), "oracle error", str(e)))
                        continue
                    exp = int(C.leans(dd_, cc1, a, v, b))
                    self.counts["leaning_edge"] = self.counts.get("leaning_edge", 0) + 1
                    if (res.eax & 0xFFFF) != exp or o.r32(CD.RNG_STATE) != dd_.rng.state:
                        self.bad.append(("leaning_edge", (a, b, v, r_, score), res.eax & 0xFFFF, exp))
        # orion owner (needs the galaxy poke of go): compare the byte
        if want("orion"):
            d, cc = fresh()
            self.poke(t, n, state, c.stardate, diff, c.session)
            self.rand_galaxy(rng, c, t)
            res = o.call(A["orion"])
            self.counts["orion"] = self.counts.get("orion", 0) + 1
            if (res.eax & 0xFF) != c.orion_owner:
                self.bad.append(("orion", None, res.eax & 0xFF, c.orion_owner))
        vote = rng.choice([0, 1, 2, 0, 1, 2, 3])
        voter = rng.randrange(n)
        go("cast", lambda: o.call(A["cast"], eax=vote, edx=voter),
           lambda d, cc: C.cast_vote(d, cc, vote, voter), case=(a, b, vote, voter),
           skip=("votes", "ids", "marks"))
        # candidate set-up (the logic part of the screen routine)

        def setup_orig():
            o.run(SETUP_FROM, SETUP_TO)
            return type("R", (), {"eax": 0})
        go("setup", setup_orig, lambda d, cc: C.setup(d, cc), case=n, skip=("marks", "dc", "dd", "de", "da", "d4", "c8", "ca", "e0", "e2", "e4"))
        go("ai_votes", lambda: (o.replace(A["human"], lambda oo, regs: 0), o.call(A["ai_votes"]))[1],
           lambda d, cc: C.ai_votes(d, cc), case=(a, b, tuple(c.voters)), skip=("marks",))
        o.unreplace(A["human"])
        for ch in (0, 1, 2, 7):
            if ch != 7 and rng.random() < 0.5:
                continue
            self.dialog = ch
            go("human", lambda: o.call(A["human"]), lambda d, cc: C.human_vote(d, cc, ch), case=(a, b, ch, c.current),
               skip=("marks", "votes", "ids"))
        go("count", lambda: o.call(A["count"]), lambda d, cc: C.count_votes(d, cc), case=(a, b, c.total, c.tally),
           skip=("marks", "votes", "ids"))
        # the human's answer to the result
        for ans in (0, 1, 2):
            if rng.random() < 0.6:
                continue
            self.dialog = ans

            def run_answer(ans=ans):
                return o.call(A["answer"])
            go("answer", run_answer, lambda d, cc, ans=ans: C.answer_result(d, cc, ans), case=(ans, a, b, c.session, c.current),
               skip=("votes", "ids"), eff=True)
        # surrender chain
        x, y = rng.randrange(n), rng.randrange(n)
        go("may_surrender", lambda: o.call(A["may_surrender"], eax=x, edx=y), lambda d, cc: int(C.may_surrender(d, x, y)), regs=True,
           case=(x, y), skip=("votes", "ids", "marks"), mask=0xFF)
        go("surrender", lambda: o.call(A["surrender"], eax=x, edx=y), lambda d, cc: C.surrender(d, x, y), case=(x, y),
           skip=("votes", "ids", "marks"))
        go("absorb", lambda: o.call(A["absorb"]), lambda d, cc: C.absorb_vassals(d, cc), case=n, skip=("votes", "ids"), eff=True)
        # counts and the winner
        go("humans", lambda: o.call(A["humans"]), lambda d, cc: C.humans_alive(d), regs=True, case=n, skip=("votes", "ids", "marks"))
        go("alive", lambda: o.call(A["alive"]), lambda d, cc: C.alive_count(d), regs=True, case=n, skip=("votes", "ids", "marks"))
        go("winner", lambda: o.call(A["winner"]), lambda d, cc: C.last_winner(d, cc), regs=True, case=(c.winner, n),
           skip=("votes", "ids", "marks"))
        # the end of the turn
        go("trigger", lambda: o.call(A["trigger"]),
           lambda d, cc: (self.eff_model_add(d, C.trigger(d, cc))), case=(c.stardate, c.next_turn, c.session, c.marked_stars),
           skip=("votes", "ids", "marks"), eff=True)
        o.w16(G_A10, rng.choice([0, 3, 7]))

        def run_end():
            return o.call(A["end"])

        def model_end(d, cc):
            over = C.end_check(d, cc)
            self.a08_want = 10 if over else o.r16(G_A10)
            return over
        if want("end"):
            d, cc = fresh()
            cc.orion_owner = c.orion_owner
            setup_state()
            a10 = o.r16(G_A10)
            o.w16(G_A08, 0x77)
            o.w16(G_9E2, 0)
            try:
                run_end()
            except OracleError as e:
                self.bad.append(("end", None, "oracle error", str(e)))
            else:
                over = C.end_check(d, cc)
                self.counts["end"] = self.counts.get("end", 0) + 1
                a08 = o.r16(G_A08)
                want08 = 10 if over else a10
                got = o.read(self.player, CD.SIZE)
                if got != bytes(d.t) or a08 != want08 or o.r16(G_9E2) != 0xFFFF or self.eff != [tuple(e) for e in d.effects]:
                    self.bad.append(("end", (c.mode, c.suppress_end, c.winner, c.current), self.eff[:4], d.effects[:4], a08, want08))
        # new-game values
        if want("init"):
            d, cc = fresh()
            self.poke(t, n, state, c.stardate, diff, c.session)
            self.poke_council(c, n)
            try:
                o.call(A["init"])
            except OracleError as e:
                self.bad.append(("init", n, "oracle error", str(e)))
            else:
                C.init_council(d, cc)
                self.counts["init"] = self.counts.get("init", 0) + 1
                got = o.read(self.player, CD.SIZE)
                votes_ok = all(got[p * D.REC + C.O_VOTE] == d.t[p * D.REC + C.O_VOTE] for p in range(n))
                if not votes_ok or o.r16(G["e2"]) != 0 or s16(o.r16(G["e0"])) != -1 or o.r16(G["e4"]) != 0x19:
                    self.bad.append(("init", n, o.r16(G["e2"]), o.r16(G["e0"]), o.r16(G["e4"])))

    def eff_model_add(self, d, convened: bool) -> int:
        if convened:
            d.effects.append(("convene",))
        return int(convened)


def s16(v: int) -> int:
    return D.s16(v)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--exe", type=Path, default=CD.default_exe())
    ap.add_argument("-n", "--count", type=int, default=2000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="")
    ap.add_argument("--control", nargs="?", const="like", choices=sorted(MUTATIONS),
                    help="change one rule value of the model (default: like): the check must fail")
    a = ap.parse_args()
    only = set(a.only.split(",")) if a.only else None
    if a.control:
        name, val = MUTATIONS[a.control]
        setattr(C, name, val)                 # one rule value of the model is wrong on purpose
    c = Check(a.exe, bool(a.control))
    rng = random.Random(a.seed)
    for _ in range(a.count):
        c.run_case(rng, only)
    for name in sorted(c.counts):
        print(f"{name:14s} {c.counts[name]:6d} cases")
    errs = c.bad
    print(f"mismatches: {len(errs)}")
    for e in errs[:15]:
        print("  ", e)
    if a.control:
        print("control run: failing is the expected result" if errs else "CONTROL DID NOT FAIL")
        return 0 if errs else 1
    return 1 if errs else 0


if __name__ == "__main__":
    sys.exit(main())
