# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/leaders_cases.inc: synthetic leader cases for the C++ unit tests (issue #129).

    py -3 -I original/tools/leaders_unit_cases.py [--out tests/sim/leaders_cases.inc] [--random N]

Every case is a small invented world (player records, 67 leader records, a few ships and stars; no game data), the
empire count, the stardate, a tech-gate parameter and a generator seed, plus operations, each with the result of the model
(leaders.py, verified against the original by the routine oracle) on a fresh copy of the world. The C++ test replays every
operation and must reproduce return value, generator state, all changed table bytes and the effect list exactly.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import leaders as L  # noqa: E402
import world_cases as WC  # noqa: E402
from diplomacy import Dip, REC  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

OPS = ["level_of_exp", "officer_level", "level_for_roll", "count_kind", "offer_chance", "offer_candidate", "offer_pick",
       "offer_make", "offer_roll", "add_experience", "experience_pass", "reset_experience", "release", "timers",
       "unassign", "die", "clear_limbo", "gift_techs", "commit", "assign_colony", "assign_ship", "famous_bonus",
       "officer_cost", "ai_wants_leader", "rescue_marooned", "ai_offers", "initial_offers", "turn"]
NSHIPS, NSTARS_MAX = 10, 8
EFFECT = {"recalc_star": 0, "recalc_empire": 1, "gain_tech": 2}


class Model:
    """The model world of one case; tables() = [players, leaders, ships, stars]."""

    def __init__(self, params, seed, tables):
        """One leader case: tables and settings."""
        n, nstars, stardate, gate_mod = params
        self.tabs = [bytearray(t) for t in tables]
        d = Dip(t=self.tabs[0], n=n, rng=Moo2Rng(seed))
        gate = (lambda p, t: True) if gate_mod == 0 else (lambda p, t: (p + t) % gate_mod != 0)
        self.w = L.World(d=d, leaders=self.tabs[1], ships=self.tabs[2], stars=self.tabs[3], nstars=nstars,
                         stardate=stardate, tech_gate=gate)

    def tables(self):
        return self.tabs

    def run(self, name, *a):
        """Runs one leader operation on the model."""
        w, res, lst = self.w, 0, []
        if name == "level_of_exp":
            res = L.level_of_exp(a[0], bool(a[1]))
        elif name == "count_kind":
            res = L.count_kind(w, a[0], a[1])
        elif name == "commit":
            L.commit(w, a[0], a[1], bool(a[2]))
        elif name == "assign_ship":
            L.assign_ship(w, *a)
        elif name == "rescue_marooned":
            res = int(L.rescue_marooned(w, *a))
        elif name in ("experience_pass", "timers", "clear_limbo", "ai_offers", "initial_offers", "turn"):
            getattr(L, name)(w)
        else:
            r = getattr(L, name)(w, *a)
            res = 0 if r is None else int(r)
        fx = []
        for e in w.effects:
            fx.append([EFFECT[e[0]], e[1], e[2] if len(e) > 2 else 0])
        return WC.Run(False, res, lst, w.d.rng.state, self.tabs, fx)


def rand_world(rng: random.Random):
    """A random world with leaders."""
    n = rng.randint(1, 5)
    ns = rng.randint(2, NSTARS_MAX)
    stardate = rng.choice([35000, 35003, 35004, 35005, 35100, 35400, rng.randrange(35000, 36500)])
    players = bytearray(8 * REC)
    for p in range(n):
        b = p * REC
        players[b + 0x28] = rng.choice([100, 0, 1, 2])
        for off in (0x8B3, 0x8B2, 0x8BD, 0x59D, 0xE75):
            players[b + off] = rng.choice([0, 0, 1])
        players[b + 0x89F] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 255])
        players[b + 0x5A1] = rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(67)])
        last = rng.choice([0, 0, stardate - rng.randrange(0, 60), rng.randrange(65536)])
        players[b + 0xE6A:b + 0xE6C] = (last & 0xFFFF).to_bytes(2, "little")
        tr = rng.choice([0, 20, 5000, 100000, -50, rng.randrange(-1000, 10 ** 6), rng.randrange(0, 2500), rng.randrange(0, 2500)])
        players[b + 0x32:b + 0x36] = (tr & 0xFFFFFFFF).to_bytes(4, "little")
    leaders = bytearray(L.LEADERS * L.LREC)
    ships = bytearray(500 * 0x81)
    stars = bytearray(72 * 0x71)

    def word():
        """A random set of skills."""
        v = 0
        for bit in range(20):
            if rng.random() < 0.13:
                v |= 1 << bit
        return v

    for lid in range(L.LEADERS):
        b = lid * L.LREC
        kind = rng.choice([0, 1])
        leaders[b + 0x23] = kind
        exp = rng.choice([0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000, 29999, 30000, 32767, 65535, rng.randrange(1200)])
        leaders[b + 0x24:b + 0x26] = exp.to_bytes(2, "little")
        leaders[b + 0x26:b + 0x2A] = word().to_bytes(4, "little")
        leaders[b + 0x2A:b + 0x2E] = word().to_bytes(4, "little")
        for k in range(3):
            leaders[b + 0x2E + k] = rng.choice([0, 0, rng.randrange(1, 255)])
        leaders[b + 0x32:b + 0x34] = rng.choice([0, 10, 100, 300, rng.randrange(0, 3000), rng.randrange(0, 30), rng.randrange(0, 30)]).to_bytes(2, "little")
        st = rng.choice([0xFF, 0xFF, 0xFE, 0, 0, 1, 1, 2, 3, 4, 4, 5])
        leaders[b + 0x39] = st
        emp = -1 if st in (0xFF, 0xFE) and rng.random() < 0.8 else rng.randrange(n)
        leaders[b + 0x3A] = emp & 0xFF
        leaders[b + 0x37] = rng.choice([0, 1, 5, 28, 29, 30, 0xFF, 0xFD, rng.randrange(256)]) & 0xFF
        leaders[b + 0x38] = rng.choice([0, 1])
        limit = NSHIPS if kind == 0 else ns
        asg = rng.choice([-1, -1, rng.randrange(limit), rng.randrange(limit)])
        leaders[b + 0x35:b + 0x37] = (asg & 0xFFFF).to_bytes(2, "little")
    for i in range(NSHIPS):
        b = i * 0x81
        ships[b + 0x63] = rng.choice([0xFF, rng.randrange(n)])
        lead = rng.choice([-1, -1, rng.randrange(67)])
        ships[b + 0x74:b + 0x76] = (lead & 0xFFFF).to_bytes(2, "little")
    for s in range(ns):
        b = s * 0x71
        stars[b + 0x28] = rng.choice([0, 0, 0x50 + rng.randrange(n), 0x50 + rng.randrange(8), 0x5A, 3])
        for e in range(8):
            stars[b + 0x42 + e] = rng.choice([0xFF, 0xFF, rng.randrange(67)])
    # make some links consistent: the ship / star slot of an assigned leader names it
    for lid in range(L.LEADERS):
        b = lid * L.LREC
        asg = int.from_bytes(leaders[b + 0x35:b + 0x37], "little", signed=True)
        emp = leaders[b + 0x3A]
        if asg >= 0 and rng.random() < 0.7:
            if leaders[b + 0x23] == 0:
                ships[asg * 0x81 + 0x74:asg * 0x81 + 0x76] = lid.to_bytes(2, "little")
                ships[asg * 0x81 + 0x63] = emp
            elif emp < 8:
                stars[asg * 0x71 + 0x42 + emp] = lid
    return [players, leaders, ships, stars], (n, ns, stardate, rng.choice([0, 0, 2, 3, 5])), rng


def pick_ops(rng: random.Random, n: int, ns: int, leaders: bytearray) -> list:
    """A random series of leader operations."""
    ops = []
    employed = [lid for lid in range(67) if leaders[lid * 59 + 0x3A] != 0xFF and leaders[lid * 59 + 0x3A] < n]

    def lid():
        return rng.choice(employed) if employed and rng.random() < 0.6 else rng.randrange(67)

    def p():
        return rng.randrange(n)

    def add(name, *args):
        ops.append((OPS.index(name), args))

    for _ in range(3):
        add("level_of_exp", rng.choice([0, 59, 60, 150, 300, 500, 999, 1000, 30000, 65535, rng.randrange(65536)]),
            rng.choice([0, 1]))
    for _ in range(3):
        add("officer_level", lid())
        add("level_for_roll", lid())
        add("offer_candidate", lid())
        add("ai_wants_leader", p(), lid())
    for _ in range(3):
        add("count_kind", p(), rng.choice([0, 1]))
        add("offer_chance", p())
        add("famous_bonus", p())
        add("officer_cost", p(), lid())
    for _ in range(2):
        add("offer_pick", p())
        add("offer_make", p())
        add("offer_roll", p())
        add("add_experience", p(), lid(), rng.choice([1, 5, 100, 29999, 30000, -5, 32000, 40000]))
        add("reset_experience", lid())
        add("release", lid())
        add("unassign", lid())
        add("die", lid())
        add("gift_techs", p(), rng.choice([lid(), 47]))
        add("commit", lid(), p(), rng.choice([0, 1]))
        add("assign_colony", p(), lid(), rng.randrange(ns), rng.randrange(0, 13))
        add("assign_ship", lid(), rng.randrange(NSHIPS), rng.randrange(0, 13))
        add("rescue_marooned", rng.randrange(ns), p())
    for name in ("experience_pass", "timers", "clear_limbo", "ai_offers", "initial_offers", "turn"):
        add(name)
    return ops


def emit(count: int, path: Path) -> int:
    """Writes the case file."""
    cases = []
    for idx in range(count):
        rng = random.Random(12900 + idx)
        tables, params, rng = rand_world(rng)
        seed = rng.getrandbits(32)
        ops = pick_ops(rng, params[0], params[1], tables[1])
        done = WC.run_ops(lambda: Model(params, seed, tables), ops, OPS)
        cases.append({"name": f"l{idx}", "params": list(params), "seed": seed, "tables": tables, "ops": done})
    return WC.emit(path, "leaders_cases", "leaders_unit_cases.py", "original/tools/leaders.py", OPS, cases)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/leaders_cases.inc")
    ap.add_argument("--random", type=int, default=40, help="number of random worlds")
    a = ap.parse_args()
    n = emit(a.random, a.out)
    print(f"{a.random} worlds, {n} operations -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
