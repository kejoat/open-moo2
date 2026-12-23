# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/events_cases.inc: synthetic random-event cases for the C++ unit tests (issue #129).

    py -3 -I original/tools/events_unit_cases.py [--out tests/sim/events_cases.inc] [--random N]

Every case is a small invented world (event slots, players, colonies, planets, stars, ships, leaders; no game data), the
game options and a generator seed, plus operations, each with the result of the model (events.py, verified against the
original by the routine oracle) on a fresh copy of the world. The routines of other subsystems are replaced by fixed
functions of one case parameter (tech list, fleet, maximum population, damage answer) on both sides. The C++ test replays
every operation and must reproduce return value, generator state, all changed table bytes and the effect list exactly.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
import events as V  # noqa: E402
import world_cases as WC  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

OPS = ["event_luck_tick", "event_luck_roll", "player_has_bad_event", "slot9_running", "colony_event", "star_event",
       "clear_events_of_colony", "pick_colony", "pick_colony_habitable", "pick_colony_not_barren", "pick_colony_rich",
       "pick_colony_poor", "pick_contact", "pick_star_owned", "pick_ship", "pick_leader", "pick_star_colonized",
       "ships_in_orbit", "pirate_strength", "pick_victim", "trigger_chance", "domination_tally", "monster_event",
       "set_message_event", "reset_slots", "periodic_reset", "determine_event", "turn_effects", "damage_request"]
EFFECT = {n: i for i, n in enumerate(("tech_choices", "max_pop", "fleet_pick", "damage", "recalc", "gain_tech",
                                      "planet_changed", "relation", "leader_lost", "ship_lost", "research_complete",
                                      "spawn_monster", "colony_dies", "ship_lost_of"))}
# params: players, colonies, ships, stars, stardate, difficulty, opt_events, opt_invaders, mode, last_event, delay, hook
NCOL, NPLANET, NSTAR_SLOTS = 250, 360, 72


class FixedHooks(V.Hooks):
    """Fixed functions of one parameter; the C++ test has the same ones."""

    def __init__(self, hs):
        """Stand-ins for the hooks of the event model, derived from one seed."""
        self.hs = hs

    def tech_choices(self, p):
        return [(7 * p + 3 * self.hs + i * 11) % 200 + 1 for i in range((p + self.hs) % 3)]

    def fleet_pick(self, p):
        return ((p + self.hs) % 3, 10 + p, 20 + self.hs)

    def max_pop(self, c, p):
        return (c * 5 + self.hs) % 40

    def damage(self, req):
        resp = bytearray(0x49)
        resp[0x0C:0x0E] = ((sum(req) + self.hs) & 0xFFFF).to_bytes(2, "little")
        for i in range(0x31):
            resp[0x0E + i] = 1 if (i + req[1] + self.hs) % 3 == 0 else 0
        return bytes(resp)


def flat(e):
    """One effect as numbers."""
    out = [EFFECT[e[0]]]
    for x in e[1:]:
        if isinstance(x, (tuple, list)):
            if e[0] == "tech_choices":
                out.append(len(x))
            out.extend(x)
        elif isinstance(x, (bytes, bytearray)):
            out.extend(x)
        else:
            out.append(x)
    return out


class Model:
    """tables() = [events, players, colonies, planets, stars, ships, leaders]."""

    def __init__(self, params, seed, tables):
        """One event case: tables and settings."""
        n, nc, nsh, ns, stardate, diff, oe, oi, mode, last, delay, hs = params
        self.tabs = [bytearray(t) for t in tables]
        ev, pl, co, pn, st, sh, ld = self.tabs
        g = E.Game(E.Table(co, 0x169, NCOL), E.Table(pn, 0x11, NPLANET), E.Table(st, 0x71, NSTAR_SLOTS),
                   E.Table(ld, 0x3B, 67), E.Table(pl, 0xEA9, 8), E.Table(ev, 9, 36), E.Table(sh, 0x81, 500),
                   nc, n, nsh, diff)
        self.w = V.Ev(g=g, stardate=stardate, difficulty=diff, opt_events=oe, opt_invaders=oi, mode=mode,
                      last_event=last, delay=delay, num_stars=ns, rng=Moo2Rng(seed), hooks=FixedHooks(hs))

    def tables(self):
        return self.tabs

    def run(self, name, *a):
        """Runs one event operation on the model."""
        w = self.w
        res, lst = 0, []
        if name in ("determine_event", "turn_effects"):
            if a[0]:
                w.rng = Moo2Rng(a[0])
            getattr(V, name)(w)
        elif name == "set_message_event":
            V.set_message_event(w, a[0], a[1], a[3] if a[2] else None)
        elif name == "damage_request":
            lst = list(V.damage_request(w, ("impact", "accident", "quake")[a[0]], a[1]))
        elif name in ("event_luck_tick", "slot9_running", "domination_tally", "reset_slots", "periodic_reset",
                      "pick_star_colonized", "trigger_chance", "event_luck_roll"):
            r = getattr(V, name)(w)
            res = 0 if r is None else int(r)
        elif name == "pick_colony":
            res = V.pick_colony(w, a[0], bool(a[1]))
        else:
            r = getattr(V, name)(w, *a)
            res = 0 if r is None else int(r)
        return WC.Run(False, res, lst, w.rng.state, self.tabs, [flat(e) for e in w.effects])


def put(t, rec, size, off, v, n):
    """Writes a number of n bytes into a record."""
    b = rec * size + off
    t[b:b + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, "little")


def rand_world(rng, creation=True):
    """A random world for events."""
    n = rng.randint(2, 5)
    ns = rng.randint(3, 8)
    nplanets = 3 * ns
    nc = rng.randint(max(3, n), min(12, nplanets))
    nsh = rng.randint(0, 8)
    stardate = rng.choice([35051, 35100, 35200, 35310, rng.randrange(35100, 36500)]) if creation else rng.choice([35000, 35049, 35100, 35400])
    diff = rng.choice([0, 1, 2, 3, 4, 4]) if creation else rng.choice([0, 2, 4])
    ev, pl, co, pn, st, sh, ld = (bytearray(36 * 9), bytearray(8 * 0xEA9), bytearray(NCOL * 0x169),
                                  bytearray(NPLANET * 0x11), bytearray(NSTAR_SLOTS * 0x71), bytearray(500 * 0x81),
                                  bytearray(67 * 0x3B))
    for p in range(n):
        put(pl, p, 0xEA9, 0x24, rng.choice([0, 0, 0, 1]), 1)
        put(pl, p, 0xEA9, 0xA6, rng.choice([0, 5, 30, 100, 300, 600, 40000, rng.randrange(65536), rng.randrange(400)]), 2)
        put(pl, p, 0xEA9, 0x3C, rng.choice([0, 3, 20, 100, 700, rng.randrange(65536)]), 2)
        put(pl, p, 0xEA9, 0x36, rng.choice([0, 3, 4, 5, 9]), 2)
        put(pl, p, 0xEA9, 0x1EB, rng.choice([0, 5, 60, 2000, -10, rng.randrange(0, 10 ** 6)]), 4)
        put(pl, p, 0xEA9, 0x321, rng.randrange(0, 83), 1)
        put(pl, p, 0xEA9, 0x584, rng.randrange(256), 1)
        for k in range(8):
            put(pl, p, 0xEA9, 0x627 + k, rng.choice([0, 1, 2, 3, 4, 5]), 1)
        put(pl, p, 0xEA9, 0x8B6, rng.choice([0, 0, 1]), 1)
        put(pl, p, 0xEA9, 0x8B9, rng.choice([0, 0, 0, 0, 0, 1] if creation else [0, 1]), 1)
        put(pl, p, 0xEA9, 0xE73, rng.choice([0, 10, 100, 3000, rng.randrange(65536)]), 2)
        put(pl, p, 0xEA9, 0x32, rng.choice([0, 50, 100, 5000, 100000, -20, rng.randrange(0, 10 ** 7)]), 4)
    # stars with up to 3 planets, planets with colonies
    for s in range(ns):
        put(st, s, 0x71, 0x14, rng.choice([0xFF, rng.randrange(n), rng.randrange(n)]), 1)
        put(st, s, 0x71, 0x38, rng.choice([1 << rng.randrange(n), 1 << rng.randrange(n), rng.randrange(256), 0,
                                           (1 << rng.randrange(n)) | (1 << rng.randrange(n))]), 1)
        for k in range(5):
            idx = s * 3 + k if k < 3 and rng.random() < 0.9 else -1
            put(st, s, 0x71, 0x4A + 2 * k, idx, 2)
    for p in range(nplanets):
        put(pn, p, 0x11, 0, -1, 2)
        put(pn, p, 0x11, 2, p // 3, 1)
        put(pn, p, 0x11, 8, rng.randrange(10), 1)
        put(pn, p, 0x11, 0xA, rng.randrange(6), 1)
        put(pn, p, 0x11, 0xB, rng.randrange(0, 5), 1)
    free = list(range(nplanets))
    rng.shuffle(free)
    for c in range(nc):
        planet = free[c]
        put(co, c, 0x169, 0, c if c < n else rng.choice([rng.randrange(n), rng.randrange(n), 0xFF]), 1)
        put(co, c, 0x169, 2, planet, 2)
        put(pn, planet, 0x11, 0, c, 2)
        put(co, c, 0x169, 6, rng.choice([0, 0, 0, 1]) if c >= n else 0, 1)
        put(co, c, 0x169, 0xA, rng.choice([0, 1, 5, 20, rng.randrange(40)]), 1)
        put(co, c, 0x169, 0xEB, rng.choice([0, 3, 10, 40, 200, rng.randrange(0, 700)]), 2)
        for i in range(49):
            put(co, c, 0x169, 0x136 + i, rng.choice([0, 0, 1, 2]), 1)
        put(co, c, 0x169, 0x13F, rng.choice([0, 0, 1]), 1)
    for i in range(nsh):
        put(sh, i, 0x81, 0x63, rng.choice([rng.randrange(n), rng.randrange(n), 0xFF]), 1)
        put(sh, i, 0x81, 0x64, rng.choice([0, 0, 1, 2]), 1)
        put(sh, i, 0x81, 0x65, rng.choice([rng.randrange(ns), rng.randrange(ns), 0xFFFF]), 2)
        put(sh, i, 0x81, 0x10, rng.randrange(4), 1)
        put(sh, i, 0x81, 0x74, rng.choice([-1, -1, rng.randrange(67)]), 2)
    for i in range(67):
        put(ld, i, 0x3B, 0x3A, rng.choice([-1, rng.randrange(n), rng.randrange(n)]), 1)
        put(ld, i, 0x3B, 0x39, rng.choice([0xFF, 0, 1, 4, 0xFE]), 1)
    # event slots: mostly free; targets valid for their kind
    for k in range(36):
        state = rng.choice([0] * 12 + [3, 5]) if creation else rng.choice([1, 2, 2, 4, 6, 6, 5, 3, 0])
        put(ev, k, 9, 1, state, 1)
        put(ev, k, 9, 0, rng.randrange(n) if k in (0, 3, 4, 5, 6, 15, 18) else rng.choice([rng.randrange(n), 0xFF]), 1)
        put(ev, k, 9, 2, rng.choice([0, 1, 5, 6, 21, 22, 0xFF, 5, 6, 20, rng.randrange(256)]), 1)
        if k in (2, 16, 17, 7):
            tg = rng.randrange(nc)
        elif k in (1, 10, 11, 12):
            tg = rng.randrange(nplanets)
        elif k in (14, 24, 25, 19, 20, 21, 22, 23, 15):
            tg = rng.randrange(ns)
        elif k in (8, 27, 26):
            tg = rng.randrange(max(nsh, 1))
        elif k in (4, 5):
            tg = rng.randrange(n)
        elif k == 6:
            tg = rng.choice([100, 300, 500])
        else:
            tg = rng.choice([-1, rng.randrange(0, 200)])
        put(ev, k, 9, 3, tg, 2)
        put(ev, k, 9, 5, rng.choice([-1, 0, 1, 20, 100, 300, rng.randrange(-5, 400)]), 2)
        put(ev, k, 9, 7, rng.choice([-1, 0, 20, 100, 300, rng.randrange(-5, 400)]), 2)
    params = (n, nc, nsh, ns, stardate, diff, rng.choice([1, 1, 1, 1, 1, 0]), rng.choice([0, 1]), rng.choice([0, 0, 0, 0, 3]),
              stardate - rng.choice([200, 300, 450, 600, rng.randrange(100, 700)] if creation else [0, 50, 300]),
              rng.choice([5, 5, 9] if creation else [0, 3, 5]), rng.randrange(0, 7))
    return [ev, pl, co, pn, st, sh, ld], params


def pick_ops(rng, params, tables):
    """A random series of event operations."""
    n, nc, nsh, ns = params[0], params[1], params[2], params[3]
    ops = []

    def add(name, *args):
        ops.append((OPS.index(name), args))

    for name in ("event_luck_tick", "event_luck_roll", "slot9_running", "pick_star_colonized", "trigger_chance",
                 "domination_tally", "reset_slots", "periodic_reset", "pick_leader"):
        if name == "pick_leader":
            add(name, rng.randrange(n))
        else:
            add(name)
    for _ in range(3):
        add("player_has_bad_event", rng.randrange(n))
        add("colony_event", rng.randrange(nc))
        add("star_event", rng.randrange(ns))
        add("clear_events_of_colony", rng.randrange(nc))
        add("pick_colony", rng.randrange(n), rng.choice([0, 1]))
        for name in ("pick_colony_habitable", "pick_colony_not_barren", "pick_colony_rich", "pick_colony_poor",
                     "pick_contact", "pick_star_owned", "pick_ship"):
            add(name, rng.randrange(n))
        add("ships_in_orbit", rng.randrange(ns))
        add("pirate_strength", rng.randrange(ns))
        add("pick_victim", rng.choice([0, 1]))
        add("damage_request", rng.randrange(3), rng.randrange(nc))
    for _ in range(2):
        add("monster_event", rng.choice([9, 10, 11, 12, 13, 14, 15]), rng.choice([-1, rng.randrange(ns)]),
            rng.choice([-1, rng.randrange(n), 255]))
        k = rng.choice([29, 30, 31, 32, 33, 34, 35])
        add("set_message_event", k, rng.randrange(n), rng.choice([0, 1]), rng.randrange(-1, 5))
    for _ in range(30):
        add("determine_event", 0, 0, 0, rng.getrandbits(32) | 1)
    for _ in range(6):
        add("turn_effects", 0, 0, 0, rng.getrandbits(32) | 1)
    add("turn_effects", 0, 0, 0, 0)
    return ops


TARGET_KINDS = (14, 15, 16, 2, 24, 10, 0, 1, 11, 12, 17, 25)   # kinds the random seeds rarely make: search a seed that does


def seeds_for(params, seed, tables, rng):
    """For every target kind a determine_event seed that creates it in this world (when one is found), at most 150 tries."""
    found = []
    for kind in TARGET_KINDS:
        for _ in range(150):
            sd = rng.getrandbits(32) | 1
            m = Model(params, seed, tables)
            before = bytes(m.tabs[0][kind * 9:kind * 9 + 9])
            try:
                m.run("determine_event", sd)
            except (IndexError, ValueError, KeyError, TypeError, ZeroDivisionError):
                continue
            if bytes(m.tabs[0][kind * 9:kind * 9 + 9]) != before and m.tabs[0][kind * 9 + 1] in (1, 6):
                found.append(sd)
                break
    return found


def emit(count, path):
    """Writes the case file."""
    cases = []
    for idx in range(count):
        rng = random.Random(13900 + idx)
        tables, params = rand_world(rng, creation=idx % 3 != 2)
        seed = rng.getrandbits(32)
        ops = pick_ops(rng, params, tables)
        ops += [(OPS.index("determine_event"), (0, 0, 0, sd)) for sd in seeds_for(params, seed, tables, rng)]
        # determine_event / turn_effects carry their reseed in the fourth argument
        ops = [(c, a if OPS[c] not in ("determine_event", "turn_effects") else (a[3],)) for c, a in ops]
        done = WC.run_ops(lambda: Model(params, seed, tables), ops, OPS)
        # the C++ replay passes the reseed as op.d: re-pack the arguments (a, b, c, d)
        packed = []
        for code, args, before, run in done:
            if OPS[code] in ("determine_event", "turn_effects"):
                args = (0, 0, 0, args[0])
            packed.append((code, args, before, run))
        cases.append({"name": f"e{idx}", "params": list(params), "seed": seed, "tables": tables, "ops": packed})
    return WC.emit(path, "events_cases", "events_unit_cases.py", "original/tools/events.py", OPS, cases)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/events_cases.inc")
    ap.add_argument("--random", type=int, default=40, help="number of random worlds")
    a = ap.parse_args()
    n = emit(a.random, a.out)
    print(f"{a.random} worlds, {n} operations -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
