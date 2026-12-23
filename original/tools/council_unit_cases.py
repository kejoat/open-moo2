# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/council_cases.inc and tests/sim/endgame_cases.inc: synthetic council and end-of-game cases for the
C++ unit tests (issue #129).

    py -3 -I original/tools/council_unit_cases.py [--random N]

Every case is a small invented world (player records, council globals, star marks, ...; no game data) plus operations, each
with the result of the model (council.py, endgame.py, verified against the original by the routine oracle) on a fresh copy
of the world. The diplomacy routines the council calls (attitude event, ending agreements, war) are replaced by recorders
on both sides: the diplomacy port (#128) owns their bodies. The C++ test replays every operation and must reproduce return
value, council state, generator state, all changed table bytes and the effect list exactly.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import council as C  # noqa: E402
import diplomacy as D  # noqa: E402
import economy as E  # noqa: E402
import endgame as G  # noqa: E402
import world_cases as WC  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

REC = 0xEA9
COUNCIL_OPS = ["alive_count", "humans_alive", "votes_of", "ceil10", "trigger", "orion_owner_of", "leaning_score", "leans",
               "cast_vote", "setup", "ai_votes", "human_vote", "count_votes", "may_surrender", "surrender",
               "answer_result", "absorb_vassals", "init_council", "last_winner", "end_check", "hold_council"]
END_OPS = ["pick_states", "pick_flags", "race_modifier", "colony_population", "conquest_points", "tech_counts",
           "final_score", "star_colony_counts", "star_mark", "ship_icons_update", "marked_stars", "spy_count",
           "spy_set_count", "spy_return_home", "empire_eliminate", "absorb_empire", "star_handover"]
CEFFECT = {n: i for i, n in enumerate(("relation_event", "end_trade", "end_research", "end_tribute", "break_treaty",
                                       "declare_war", "council_win_clips", "star_handover", "absorb", "loser_clip",
                                       "win_clip", "antares_clips", "score"))}
EEFFECT = {n: i for i, n in enumerate(("fleet_update_a", "fleet_update_b", "colony_destroy", "ship_remove",
                                       "leader_release", "gain_tech", "colony_transfer", "star_refresh",
                                       "leader_to_pool"))}


def _record(name):
    """Stand-in for a diplomacy call that records its arguments."""
    def fn(d, *a):
        d.effects.append((name,) + tuple(a[:4] if name == "relation_event" else a))
    return fn


for _n in ("relation_event", "end_trade", "end_research", "end_tribute", "break_treaty", "declare_war"):
    setattr(D, _n, _record(_n))


def put(t, base, v, n):
    """Writes a number of n bytes into a table."""
    t[base:base + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, "little")


# --- council ---------------------------------------------------------------------------------------------------------
class CouncilModel:
    def __init__(self, params, seed, tables):
        """One council case: the tables and settings a C++ test rebuilds."""
        (n, session, winner, next_turn, c0, c1, side, state, chosen, voter, weight, total, t0, t1, cv0, cv1, dmode,
         current, difficulty, mode, suppress, star_count, marked, orion, stardate, nv, ns) = params
        self.tabs = [bytearray(t) for t in tables]
        aux = self.tabs[1]
        d = D.Dip(t=self.tabs[0], n=n, rng=Moo2Rng(seed))
        d.mode = dmode
        voters = list(aux[0:nv])
        votes = [int.from_bytes(aux[8 + 2 * i:10 + 2 * i], "little", signed=True) for i in range(nv)]
        marks = [list(aux[24 + 8 * k:32 + 8 * k]) for k in range(ns)]
        self.c = C.Council(session=session, winner=winner, next_turn=next_turn, cand=[c0, c1], side=side, state=state,
                           chosen=chosen, voter=voter, weight=weight, total=total, tally=[t0, t1],
                           cand_votes=[cv0, cv1], voters=voters, votes=votes, current=current, difficulty=difficulty,
                           mode=mode, suppress_end=suppress, star_count=star_count, marked_stars=marked,
                           orion_owner=orion, stardate=stardate, star_marks=marks)
        self.d = d

    def tables(self):
        return self.tabs

    def state(self):
        c = self.c
        out = [c.session, c.winner, c.next_turn, c.cand[0], c.cand[1], c.side, c.state, c.chosen, c.voter, c.weight,
               c.total, c.tally[0], c.tally[1], c.cand_votes[0], c.cand_votes[1], self.d.mode, len(c.voters)]
        out += list(c.voters) + list(c.votes)
        for row in c.star_marks:
            out += list(row)
        return out

    def run(self, name, *a):
        """Runs one council operation on the model."""
        d, c = self.d, self.c
        res = 0
        if name in ("alive_count", "humans_alive"):
            res = getattr(C, name)(d)
        elif name == "votes_of":
            res = C.votes_of(d, a[0])
        elif name == "ceil10":
            res = C.ceil10(a[0])
        elif name == "trigger":
            res = int(C.trigger(d, c))
        elif name == "orion_owner_of":
            kinds = [((a[0] >> (4 * i)) & 15) - 1 for i in range(5)]
            owners = [((a[1] >> (4 * i)) & 15) - 1 for i in range(5)]
            res = C.orion_owner_of(list(zip(kinds, owners)))
        elif name == "leaning_score":
            res = C.leaning_score(d, c, *a[:3])
        elif name == "leans":
            res = int(C.leans(d, c, *a[:3]))
        elif name == "cast_vote":
            C.cast_vote(d, c, a[0], a[1])
        elif name == "human_vote":
            C.human_vote(d, c, a[0])
        elif name == "may_surrender":
            res = int(C.may_surrender(d, a[0], a[1]))
        elif name == "surrender":
            C.surrender(d, a[0], a[1])
        elif name == "answer_result":
            C.answer_result(d, c, a[0])
        elif name == "last_winner":
            res = C.last_winner(d, c)
        elif name == "end_check":
            res = C.end_check(d, c)
        elif name == "hold_council":
            C.hold_council(d, c, a[0], a[1])
        else:
            getattr(C, name)(d, c)
        fx = []
        for e in d.effects:
            fx.append([CEFFECT[e[0]]] + [int(x) for x in e[1:]])
        return WC.Run(False, res, self.state(), d.rng.state, self.tabs[:1], fx)


def council_world(rng):
    """A random world for a council vote."""
    n = rng.randint(3, 6)
    ns = rng.randint(0, 10)
    pl = bytearray(8 * REC)
    for p in range(n):
        b = p * REC
        put(pl, b + 0x24, rng.choice([0, 0, 0, 1]), 1)
        put(pl, b + 0x28, rng.choice([100, 0, 1, 2, 3]), 1)
        put(pl, b + 0xA6, rng.choice([0, 5, 9, 10, 11, 25, 99, 100, 250, 3000, -7, rng.randrange(-32768, 32768),
                                      rng.randrange(0, 400)]), 2)
        for k in range(8):
            put(pl, b + 0x627 + k, rng.choice([0, 1, 2, 3, 4, 5, 6]), 1)
            put(pl, b + 0x62F + k, rng.choice([0, 0, 1]), 1)
            put(pl, b + 0x637 + k, rng.choice([0, 0, 1]), 1)
            put(pl, b + 0x617 + k, rng.randrange(-100, 100), 1)
            put(pl, b + 0x6D7 + k, rng.randrange(-60, 10), 1)
            put(pl, b + 0x7EE + k, rng.randrange(-30, 30), 1)
            put(pl, b + 0x827 + 2 * k, rng.choice([0, 0, 1, 2, 3, -1, rng.randrange(-300, 300)]), 2)
        put(pl, b + 0x8B3, rng.choice([0, 1]), 1)
        put(pl, b + 0x8B2, rng.choice([0, 1]), 1)
        put(pl, b + 0x1DF, rng.choice([0, 1, 2, 3, 4]), 1)
        put(pl, b + 0xE71, rng.choice([0xFF, rng.randrange(n)]), 1)
        put(pl, b + 0xE72, rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(n)]), 1)
        put(pl, b + 0x1EF, rng.choice([0, 0, 1]), 1)
        put(pl, b + 0x1F0, rng.choice([0, 0, 0, 1]), 1)
        put(pl, b + 0x2D, rng.choice([0, 1]), 1)
    nv = rng.randint(0, 6)
    aux = bytearray(24 + 8 * 10)
    for i in range(nv):
        aux[i] = rng.randrange(n)
        put(aux, 8 + 2 * i, rng.choice([0, 1, 2, 3, 5, 10, 40, rng.randrange(-5, 60)]), 2)
    for k in range(ns):
        for p in range(8):
            aux[24 + 8 * k + p] = rng.choice([0xFF, 0xFF, rng.randrange(n)])
    stardate = rng.choice([35000, 35024, 35025, 35030, 35100, 35500, rng.randrange(35000, 36500)])
    current = rng.randrange(n)
    pl[current * REC + 0x28] = 100
    params = (n, rng.choice([0, 1, 2, 3]), rng.choice([-1, -1, rng.randrange(n)]),
              rng.choice([0, 25, 30, 55, 80, rng.randrange(0, 200)]), rng.randrange(n), rng.randrange(n),
              rng.choice([0, 1]), rng.choice([0, 1, 2, 3, 4, 99]), rng.randrange(n), rng.choice([0xFF, rng.randrange(n)]),
              rng.choice([0, 3, 7, 12]), rng.choice([0, 10, 30, 100, -4]), rng.choice([0, 3, 10, 40]),
              rng.choice([0, 5, 20, 40]), rng.choice([0, 3, 10]), rng.choice([0, 3, 10]), rng.choice([0, 1, 2, 3]),
              current, rng.choice([0, 1, 2, 3, 4, 5]), rng.choice([0, 0, 0, 1, 2, 3]), rng.choice([0, 0, 0, 1]),
              ns, rng.randrange(0, 12), rng.choice([0xFF, 0xFF, rng.randrange(n), 0x80, 0xFE]), stardate, nv, ns)
    return [pl, aux], params


def council_ops(rng, params):
    """A random series of council operations."""
    n = params[0]
    ops = []

    def add(name, *args):
        ops.append((COUNCIL_OPS.index(name), args))

    def p():
        return rng.randrange(n)

    for name in ("alive_count", "humans_alive", "trigger", "setup", "ai_votes", "count_votes", "absorb_vassals",
                 "init_council", "last_winner", "end_check"):
        add(name)
    for _ in range(3):
        add("votes_of", p())
        add("ceil10", rng.choice([0, 1, 9, 10, 11, 19, 20, -1, -10, -11, 32767, -32768, rng.randrange(-300, 300)]))
        add("leaning_score", p(), p(), p())
        add("leans", p(), p(), p())
        add("cast_vote", rng.choice([0, 1, 2, 3]), p())
        add("human_vote", rng.choice([0, 1, 2, 5]))
        add("may_surrender", p(), p())
        add("surrender", p(), p())
        add("answer_result", rng.choice([0, 1, 2, 7]))
        add("hold_council", rng.choice([0, 1, 2]), rng.choice([0, 1, 2]))
        add("orion_owner_of", rng.randrange(1 << 20), rng.randrange(1 << 20))
    return ops


# --- end of the game ---------------------------------------------------------------------------------------------------
class EndModel:
    def __init__(self, params, seed, tables):
        """One end-of-game case: tables and settings."""
        n, nc, nsh, ns, current, size, stardate, gate_mod = params
        self.tabs = [bytearray(t) for t in tables]
        pl, co, pn, st, ld, sh, aux = self.tabs
        g = E.Game(E.Table(co, 0x169, 250), E.Table(pn, 0x11, 360), E.Table(st, 0x71, 72), E.Table(ld, 0x3B, 67),
                   E.Table(pl, REC, 8), E.Table(bytearray(36 * 9), 9, 36), E.Table(sh, 0x81, 500), nc, n, nsh, 0)
        gate = (lambda m, t: True) if gate_mod == 0 else (lambda m, t: (m + t) % gate_mod != 0)
        self.w = G.End(g=g, current=current, num_stars=ns, galaxy_size=size, stardate=stardate,
                       race_costs=bytes(aux), spy_hook_may_get=gate)

    def tables(self):
        return self.tabs[:6]

    def run(self, name, *a):
        """Runs one end-of-game operation on the model."""
        w = self.w
        pl = w.g.players
        res, lst = 0, []
        picks = bytes(pl.data[pl.off(a[0], 0x89F):pl.off(a[0], 0x89F) + 31]) if name in ("pick_states", "pick_flags") else b""
        if name == "pick_states":
            lst = G.pick_states(picks)
        elif name == "pick_flags":
            lst = G.pick_flags(picks)
        elif name == "tech_counts":
            lst = list(G.tech_counts(w, a[0]))
        elif name == "final_score":
            f = G.final_score(w, a[0])
            lst = [f[k] for k in ("conquest", "tech", "antares", "orion", "council", "captured", "people", "time",
                                  "total", "percent", "score")]
        elif name == "star_colony_counts":
            lst = G.star_colony_counts(w, a[0], bool(a[1]))
        elif name == "spy_set_count":
            G.spy_set_count(w, *a[:3])
        elif name == "spy_return_home":
            G.spy_return_home(w, *a[:2])
        elif name == "absorb_empire":
            G.absorb_empire(w, *a[:2])
        elif name == "star_handover":
            G.star_handover(w, *a[:3])
        elif name == "spy_count":
            res = G.spy_count(w, *a[:2])
        elif name in ("ship_icons_update",):
            G.ship_icons_update(w)
        else:
            r = getattr(G, name)(w, *a)
            res = 0 if r is None else int(r)
        fx = [[EEFFECT[e[0]]] + [int(x) for x in e[1:]] for e in w.effects]
        return WC.Run(False, res, lst, 0, self.tabs[:6], fx)


def end_world(rng):
    """A random world for absorption, hand-over and elimination."""
    n = rng.randint(2, 6)
    ns = rng.randint(2, 8)
    nplanets = 3 * ns
    nc = rng.randint(2, min(12, nplanets))
    nsh = rng.randint(0, 8)
    pl, co, pn, st, ld, sh = (bytearray(8 * REC), bytearray(250 * 0x169), bytearray(360 * 0x11), bytearray(72 * 0x71),
                              bytearray(67 * 0x3B), bytearray(500 * 0x81))
    for p in range(n):
        b = p * REC
        put(pl, b + 0x24, rng.choice([0, 0, 0, 1]), 1)
        put(pl, b + 0x32, rng.choice([0, 100, 5000, rng.randrange(0, 10 ** 8)]), 4)
        put(pl, b + 0x36, rng.randrange(0, 60000), 2)
        for k in range(8):
            put(pl, b + 0x584 + k, rng.choice([0, 1, 1]), 1)
            put(pl, b + 0x627 + k, rng.randrange(0, 7), 1)
            put(pl, b + 0x62F + k, rng.randrange(0, 3), 1)
            put(pl, b + 0x637 + k, rng.randrange(0, 3), 1)
            put(pl, b + 0x63F + 2 * k, rng.randrange(0, 50), 2)
            put(pl, b + 0xE57 + k, rng.choice([0, 1, 5, 20, 62, 63, 64 | 5, 128 | 63, rng.randrange(256)]), 1)
            put(pl, b + 0x1F2 + 2 * k, rng.choice([0, 0, rng.randrange(1, 65536)]), 2)
        put(pl, b + 0x40, rng.randrange(0, 60000), 2)
        put(pl, b + 0x204, rng.choice([0xFF, rng.randrange(n), rng.randrange(n), 9]), 1)
        put(pl, b + 0xE72, rng.choice([0xFF, rng.randrange(n)]), 1)
        put(pl, b + 0xE75, rng.choice([0, 0, 0, 1]), 1)
        put(pl, b + 0x8BA, rng.choice([0, 0, 0, 1]), 1)
        put(pl, b + 0x1EF, rng.choice([0, 1]), 1)
        put(pl, b + 0x1F0, rng.choice([0, 1]), 1)
        put(pl, b + 0x1F1, rng.choice([0, 1]), 1)
        put(pl, b + 0x202, rng.choice([0, 1, 5, 99, rng.randrange(65536)]), 2)
        put(pl, b + 0x155, rng.choice([0, 3, 3, 2]), 1)
        for i in range(0x53):
            put(pl, b + 0xC4 + i, rng.choice([0, 1, 3, 3]), 1)
            put(pl, b + 0x117 + i, rng.choice([0, 1, 3, 3]), 1)
        for i in range(8):
            put(pl, b + 0x21C + i, rng.choice([0, 0, 1, 7]), 1)
        picks = [rng.choice([0xCE, 0, 0x32, 0xFF, 0x64 & 0x3F, 0x80 + 0x20]) for _ in range(31)]
        picks[0] = rng.choice([0xCE, 0, 0x32, 0xFE, 4])        # -50 / 0 / 50: st[9] + 0x1B stays inside the record
        codes = ((-50, 50, 100), (-1, 2, 4), (-1, 1, 2), (-1, 1, 2), (-1, 1, 2), (-20, 25, 50), (-20, 20, 50),
                 (-10, 10, 20), (-10, 10, 20))
        for i in range(9):
            picks[i + 1] = rng.choice([codes[i][0], codes[i][1], codes[i][2], 0, 7]) & 0xFF
        for i in range(10, 31):
            picks[i] = rng.choice([0, 1, 0xFF])
        for i, v in enumerate(picks):
            pl[b + 0x89F + i] = v
    for s in range(ns):
        b = s * 0x71
        put(st, b + 0x14, rng.choice([0xFF, rng.randrange(n)]), 1)
        put(st, b + 0x38, rng.choice([1 << rng.randrange(n), rng.randrange(256)]), 1)
        put(st, b + 0x33, rng.randrange(256), 1)
        put(st, b + 0x37, rng.randrange(256), 1)
        for e in range(8):
            put(st, b + 0x42 + e, rng.choice([0xFF, 0xFF, rng.randrange(67)]), 1)
            put(st, b + 0x67 + e, rng.choice([0xFF, 0xFF, rng.randrange(n)]), 1)
        for k in range(5):
            put(st, b + 0x4A + 2 * k, s * 3 + k if k < 3 and rng.random() < 0.9 else -1, 2)
    for p in range(nplanets):
        put(pn, p * 0x11, -1, 2)
        put(pn, p * 0x11 + 2, p // 3, 1)
    free = list(range(nplanets))
    rng.shuffle(free)
    for c in range(nc):
        put(co, c * 0x169, rng.choice([rng.randrange(n), rng.randrange(n), 0xFF]), 1)
        put(co, c * 0x169 + 2, free[c], 2)
        put(pn, free[c] * 0x11, c, 2)
        put(co, c * 0x169 + 6, rng.choice([0, 1, 1]), 1)
        put(co, c * 0x169 + 0xA, rng.choice([0, 3, 40, 200, rng.randrange(256)]), 1)
    for i in range(nsh):
        put(sh, i * 0x81 + 0x63, rng.choice([rng.randrange(n), rng.randrange(n), 0xFF]), 1)
        put(sh, i * 0x81 + 0x74, rng.choice([-1, -1, rng.randrange(67)]), 2)
    for k in range(67):
        b = k * 0x3B
        kind = rng.choice([0, 1])
        put(ld, b + 0x23, kind, 1)
        put(ld, b + 0x39, rng.choice([0xFF, 0, 1, 4, 0xFE]), 1)
        put(ld, b + 0x3A, rng.choice([-1, rng.randrange(n), rng.randrange(n)]), 1)
        put(ld, b + 0x35, rng.choice([-1, rng.randrange(max(nsh, 1)) if kind == 0 else rng.randrange(ns)]), 2)
        put(ld, b + 0x37, rng.randrange(256), 1)
    aux = bytearray(64)
    for i in range(64):
        aux[i] = rng.choice([0, 1, 2, 3, 5, 0xFF, 0xFE, rng.randrange(256)])
    params = (n, nc, nsh, ns, rng.randrange(n), rng.randrange(5),
              rng.choice([35000, 35100, 35300, rng.randrange(35000, 36500)]), rng.choice([0, 0, 2, 3, 5]))
    return [pl, co, pn, st, ld, sh, aux], params


def end_ops(rng, params):
    """A random series of end-of-game operations."""
    n, nc, nsh, ns = params[:4]
    ops = []

    def add(name, *args):
        ops.append((END_OPS.index(name), args))

    for name in ("ship_icons_update", "marked_stars"):
        add(name)
    for _ in range(3):
        e = rng.randrange(n)
        for name in ("pick_states", "pick_flags", "race_modifier", "colony_population", "conquest_points",
                     "tech_counts", "final_score"):
            add(name, e)
        add("star_colony_counts", rng.randrange(ns), rng.choice([0, 1]))
        add("star_mark", rng.randrange(ns))
        add("spy_count", rng.randrange(n), rng.randrange(8))
        add("spy_set_count", rng.randrange(n), rng.randrange(8), rng.randrange(0, 80))
        add("spy_return_home", rng.randrange(n), rng.randrange(n))
        add("empire_eliminate", e)
        m = rng.randrange(n)
        add("absorb_empire", e, m)
        add("star_handover", rng.randrange(ns), rng.randrange(n), rng.randrange(n))
    return ops


def emit_all(count, out_dir):
    """Writes both case files."""
    cases = []
    for idx in range(count):
        rng = random.Random(14900 + idx)
        tables, params = council_world(rng)
        seed = rng.getrandbits(32)
        ops = council_ops(rng, params)
        done = WC.run_ops(lambda: CouncilModel(params, seed, tables), ops, COUNCIL_OPS)
        cases.append({"name": f"c{idx}", "params": list(params), "seed": seed, "tables": tables, "ops": done})
    n1 = WC.emit(out_dir / "council_cases.inc", "council_cases", "council_unit_cases.py", "original/tools/council.py",
                 COUNCIL_OPS, cases)
    cases = []
    for idx in range(count):
        rng = random.Random(15900 + idx)
        tables, params = end_world(rng)
        ops = end_ops(rng, params)
        done = WC.run_ops(lambda: EndModel(params, 0, tables), ops, END_OPS)
        cases.append({"name": f"g{idx}", "params": list(params), "seed": 0, "tables": tables, "ops": done})
    n2 = WC.emit(out_dir / "endgame_cases.inc", "endgame_cases", "council_unit_cases.py", "original/tools/endgame.py",
                 END_OPS, cases)
    return n1, n2


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out-dir", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim")
    ap.add_argument("--random", type=int, default=40, help="number of random worlds per area")
    a = ap.parse_args()
    n1, n2 = emit_all(a.random, a.out_dir)
    print(f"{a.random} worlds each: {n1} council operations, {n2} end-of-game operations -> {a.out_dir}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
