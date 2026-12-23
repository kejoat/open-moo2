# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/movement_cases.inc: synthetic fleet movement cases for the C++ unit tests (issue #139).

    py -3 -I original/tools/movement_unit_cases.py [--out tests/sim/movement_cases.inc] [--random N]

Every case is a small invented world (player, ship, star, leader, colony and planet records, up to four nebula pictures; no
game data), the counts and the two game switches, a generator seed, plus operations, each with the result of the model
(movement.py, verified against the original by the routine oracle) on a fresh copy of the world. The C++ test replays every
operation and must reproduce the return value, the list (values returned, then the empires' "moved" flags), the generator
state, every changed table byte and the effect list exactly. The numbers of the rule tables come from
data/rules/classic-1.31/movement.rules, the file the C++ port reads: the model's constants must equal them (checked).
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import movement as M  # noqa: E402
import world_cases as WC  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

RULES = Path(__file__).resolve().parents[2] / "data/rules/classic-1.31/movement.rules"
OPS = ["isqrt32", "parsecs_between", "step", "in_nebula", "in_zone", "arrive", "movement_pass", "ship_range",
       "near_supply", "star_supplied", "range_ok", "path_near_black_hole", "nearest_colony_star", "officer_level",
       "officer_bonus", "star_at", "best_drive", "update_range", "empire_speed", "update_empires", "plan_trip", "order",
       "recompute_etas", "remove_ship", "retreat_pass", "recall_pass"]
ENABLED = {"isqrt32", "parsecs_between", "step", "in_nebula", "in_zone", "arrive", "movement_pass", "ship_range",
           "near_supply", "star_supplied", "range_ok", "path_near_black_hole", "nearest_colony_star", "officer_level",
           "officer_bonus", "star_at", "best_drive", "update_range", "empire_speed", "update_empires", "plan_trip", "order",
           "recompute_etas", "remove_ship", "retreat_pass", "recall_pass"}   # operations the generator writes (the port grows step by step)
EFFECT = {"special_star": 0, "ship_refresh": 1, "leader_post_cleared": 2, "monster_left": 3, "owner_left": 4, "message": 5}
NSHIPS, NNEB, NEB_REC, NEB_MAX = 18, 4, 6 + 256, 16
NCOLONIES = 12
STAR_SLOTS = 73


class Strict(bytearray):
    """A table that refuses negative indexes and slices (the model would read the other end; the C++ table counts a fault)."""

    def __getitem__(self, k):
        if isinstance(k, slice):
            if (k.start or 0) < 0:
                raise IndexError(k)
        elif k < 0:
            raise IndexError(k)
        return super().__getitem__(k)

    def __setitem__(self, k, v):
        if isinstance(k, slice):
            if (k.start or 0) < 0:
                raise IndexError(k)
        elif k < 0:
            raise IndexError(k)
        super().__setitem__(k, v)


def check_rules() -> None:
    """The constants of the model equal the values of the rule file the port reads."""
    vals, tabs, name = {}, {}, None
    for line in RULES.read_text(encoding="utf-8").splitlines():
        line = line.split("#")[0].strip()
        if not line:
            continue
        p = line.split()
        if p[0] == "value":
            vals[p[1]] = int(p[2])
        elif p[0] == "table":
            name = p[1]
            tabs[name] = []
        elif name and p[0] not in ("openmoo2-rules", "ruleset"):
            tabs[name].append([int(x) for x in p])
    assert [r[0] for r in tabs["movement.drive"]] == list(M.DRIVE_TECH[1:])
    assert [r[1] for r in tabs["movement.drive"]] == list(M.DRIVE_PARSECS[1:])
    assert [r[0] for r in tabs["movement.fuel_cell"]] == list(M.FUEL_TECH[1:])
    assert [r[1] for r in tabs["movement.fuel_cell"]] == list(M.FUEL_RANGE[1:])
    assert vals["movement.fast_ships_bonus"] == M.FAST_SHIPS_BONUS
    assert vals["movement.zone_radius_sq"] == M.ZONE_RADIUS_SQ
    assert vals["movement.nebula_solid"] == M.NEBULA_SOLID
    assert vals["movement.black_hole_radius"] == M.BLACK_HOLE_RADIUS


def effect_row(e) -> list:
    """One effect as numbers."""
    k = EFFECT[e[0]]
    return [k] + [int(x) for x in e[1:]]


class Model:
    """The model world of one case; tables() = [players, ships, stars, leaders, colonies, planets, nebula pictures]."""

    def __init__(self, params, seed, tables):
        """One movement case: tables and settings."""
        n_ships, n_stars, n_players, n_colonies, game_mode, restrict = params
        self.tabs = [Strict(t) for t in tables]
        nebulae = []
        blob = self.tabs[6]
        for k in range(NNEB):
            r = k * NEB_REC
            w, h = blob[r + 4], blob[r + 5]
            if w and h:
                nebulae.append(M.Nebula(M.s16(blob[r] | blob[r + 1] << 8), M.s16(blob[r + 2] | blob[r + 3] << 8), w, h,
                                        bytes(blob[r + 6:r + 6 + w * h])))
        self.w = M.World(self.tabs[0], self.tabs[1], self.tabs[2], self.tabs[3], self.tabs[4], self.tabs[5], n_ships,
                         n_stars, n_players, n_colonies, nebulae, game_mode, restrict, Strict(8), [], Moo2Rng(seed))

    def tables(self):
        return self.tabs

    def run(self, name, *a):
        """Runs one movement operation on the model."""
        w, res, lst = self.w, 0, []
        try:
            if name == "isqrt32":
                res = M.isqrt32(a[0])
            elif name == "parsecs_between":
                res = M.parsecs_between(*a)
            elif name == "step":
                ship, dest, steps, check = a
                x, y, hit, zone = M.step_position(w, w.sb(ship, M.S_OWNER), w.l16(ship, M.S_X), w.l16(ship, M.S_Y), dest,
                                                  steps, bool(check))
                lst = [x, y, int(hit), int(zone)]
            elif name == "in_nebula":
                res = int(M.in_nebula(w, a[0], a[1]))
            elif name == "in_zone":
                res = int(M.in_zone(w, *a))
            elif name == "arrive":
                M.arrive(w, a[0], a[1])
            elif name == "movement_pass":
                M.movement_pass(w)
            elif name == "ship_range":
                res = M.ship_range(w, a[0])
            elif name == "near_supply":
                res = int(M.near_supply(w, *a))
            elif name == "star_supplied":
                res = int(M.star_supplied(w, *a))
            elif name == "range_ok":
                res = int(M.range_ok(w, *a))
            elif name == "path_near_black_hole":
                res = int(M.path_near_black_hole(w, *a))
            elif name == "nearest_colony_star":
                res = M.nearest_colony_star(w, *a)
            elif name == "officer_level":
                res = M.officer_level(w, a[0])
            elif name == "officer_bonus":
                res = M.officer_bonus(w, a[0])
            elif name == "star_at":
                res = M.star_at(w, *a)
            elif name == "best_drive":
                res = M.best_drive(w, a[0])
            elif name == "update_range":
                M.update_range(w, a[0])
            elif name == "empire_speed":
                res = M.empire_speed(w, a[0])
            elif name == "update_empires":
                M.update_empires(w)
            elif name in ("plan_trip", "order"):
                group = [s for s in a[:3] if s >= 0]
                tr = M.plan_trip(w, group, a[3])
                lst = list(tr)
                if name == "order":
                    M.set_destination(w, group, a[3], bytes(tr))
            elif name == "recompute_etas":
                M.recompute_etas(w, a[0])
            elif name == "remove_ship":
                M.remove_ship(w, a[0])
            elif name == "retreat_pass":
                M.retreat_pass(w, w.rng)
            elif name == "recall_pass":
                M.recall_pass(w)
        except RuntimeError:
            return WC.Run(True, 0, [], w.rng.state, self.tabs, [])
        return WC.Run(False, res, lst + list(w.moved), w.rng.state, self.tabs, [effect_row(e) for e in w.effects])


def rand_world(rng: random.Random):
    """A random world with fleets."""
    n = rng.randint(1, 5)
    ns = rng.randint(3, 9)
    nships = rng.randint(4, NSHIPS)
    ncol = rng.randint(0, NCOLONIES)
    players = Strict(8 * M.REC_PLAYER)
    ships = Strict(500 * M.REC_SHIP)
    stars = Strict(STAR_SLOTS * M.REC_STAR)
    leaders = Strict(67 * M.REC_LEADER)
    colonies = Strict(250 * M.REC_COLONY)
    planets = Strict(360 * M.REC_PLANET)
    blob = Strict(NNEB * NEB_REC)
    extra_ok = rng.random() < 0.3        # only some worlds leave a ship on the extra map point (the recall pass stops there)
    wide = rng.random() < 0.15           # a few worlds with large and wrapping coordinates

    def put(buf, off, v, n_bytes):
        buf[off:off + n_bytes] = (v & ((1 << (8 * n_bytes)) - 1)).to_bytes(n_bytes, "little")

    # players
    for p in range(8):
        b = p * M.REC_PLAYER
        players[b + M.P_CONTROL] = rng.choice([100, 0, 1, 2])
        put(players, b + M.P_RANGE, rng.choice([0, 4, 6, 9, 12, 255, rng.randrange(0, 20), 3, 1]), 2)
        players[b + M.P_BEST_DRIVE] = rng.randrange(7)
        players[b + M.P_SPEED] = rng.choice([0, 2, 3, 4, 5, 6, 7, 9, rng.randrange(256)])
        players[b + M.P_FAST_SHIPS] = rng.choice([0, 0, 1])
        players[b + M.P_FAMOUS] = rng.choice([0, 1])
        for j in range(8):
            players[b + M.P_TREATY + j] = rng.choice([0, 0, 1, 2, 2])
        for tech in list(M.DRIVE_TECH[1:]) + list(M.FUEL_TECH[1:]):
            players[b + M.P_TECH + tech] = rng.choice([0, 1, 2, 3, 3])
    # stars
    span = rng.choice([200, 400, 600, 600, 900])
    for s in range(ns + 1):
        b = s * M.REC_STAR
        x = rng.randrange(span) if not wide or rng.random() < 0.6 else rng.choice([0, 65535, 32767, 32768, 65000, 30000])
        y = rng.randrange(span) if not wide or rng.random() < 0.6 else rng.choice([0, 65535, 32767, 32768, 65000, 30000])
        put(stars, b + M.T_X, x, 2)
        put(stars, b + M.T_Y, y, 2)
        stars[b + M.T_COLOR] = rng.choice([0, 1, 2, 3, 4, 5, 6, 6])
        stars[b + M.T_SPECIAL] = rng.choice([0, 0, 0, 11, 3])
        stars[b + M.T_WORMHOLE] = rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(ns), rng.randrange(ns)])
        for k in range(9):
            if rng.random() < 0.15:
                stars[b + M.T_LANE + k] = rng.randrange(256) & rng.randrange(256) & rng.randrange(256)
        for off in (M.T_VISITED, M.T_ARRIVED, M.T_GUARD, M.T_COLONIZED, M.T_ZONE_MASK, M.T_GATE_A, M.T_GATE_B,
                    M.T_JUMP_MASK):
            stars[b + off] = rng.choice([0, 0, rng.randrange(256), rng.randrange(256)]) if off != M.T_VISITED \
                else rng.choice([0, 0, rng.randrange(256)])
        stars[b + M.T_HOLD] = rng.choice([0, 1])
        stars[b + M.T_FLAG66] = rng.choice([0, 1])
        for e in range(8):
            stars[b + M.S_LEADER_SLOT + e] = rng.choice([0xFF, 0xFF, rng.randrange(67)])
    # the lane bits of a blocked lane are mutual and a star has no lane to itself
    for s in range(ns):
        stars[s * M.REC_STAR + M.T_LANE + (s >> 3)] &= ~(1 << (s & 7)) & 0xFF
    # colonies and planets
    for c in range(ncol):
        b = c * M.REC_COLONY
        colonies[b] = rng.choice([rng.randrange(n), rng.randrange(8), 0xFF])
        planet = rng.randrange(0, 20)
        put(colonies, b + 2, planet, 2)
    for pl in range(20):
        planets[pl * M.REC_PLANET + 2] = rng.randrange(ns) if rng.random() < 0.95 else rng.randrange(80)
    # leaders
    for lid in range(67):
        b = lid * M.REC_LEADER
        leaders[b + M.LD_KIND] = rng.choice([0, 0, 1])
        put(leaders, b + M.LD_EXP, rng.choice([0, 59, 60, 150, 300, 500, 999, 1000, 30000, rng.randrange(1200)]), 2)
        put(leaders, b + M.LD_SPECIAL, rng.choice([0, 0x0100, 0x0200, 0x0300, rng.randrange(1 << 20)]), 4)
        leaders[b + M.LD_STATE] = rng.choice([0xFF, 0xFE, 0, 1, 2, 4, 5])
        leaders[b + M.LD_EMPLOYER] = rng.choice([rng.randrange(n), rng.randrange(8), 0xFF])
        leaders[b + M.LD_TIMER] = rng.choice([0, 0, 0, 1, 5, 0xFF, 0xFD])
        put(leaders, b + M.LD_LOC, rng.choice([0xFFFF, rng.randrange(nships), rng.randrange(nships)]), 2)
    # ships
    for i in range(nships):
        b = i * M.REC_SHIP
        owner = rng.choice([rng.randrange(n), rng.randrange(n), rng.randrange(n), rng.randrange(8), 8, 10, 11, 13, 14])
        ships[b + M.S_OWNER] = owner
        ships[b + M.S_KIND] = rng.choice([0, 1, 2, 3, 4, 5])
        put(ships, b + M.S_SPECIALS, rng.choice([0, 0, 1 << 11, rng.randrange(1 << 20)]), 4)
        ships[b + 0x10] = rng.randrange(256)
        ships[b + 0x14] = rng.choice([0, 1])
        mode = rng.choice([0, 0, 1, 1, 2, 2, 9, 9, 5, 6])
        ships[b + M.S_MODE] = mode
        star = rng.randrange(ns)
        dest = rng.randrange(ns)
        sx, sy = stars[star * M.REC_STAR + M.T_X] | stars[star * M.REC_STAR + M.T_X + 1] << 8, \
            stars[star * M.REC_STAR + M.T_Y] | stars[star * M.REC_STAR + M.T_Y + 1] << 8
        if mode in (0, 9, 5, 6):
            tripv = ns if extra_ok and rng.random() < 0.2 else star
            if tripv == ns:
                sx = stars[ns * M.REC_STAR + M.T_X] | stars[ns * M.REC_STAR + M.T_X + 1] << 8
                sy = stars[ns * M.REC_STAR + M.T_Y] | stars[ns * M.REC_STAR + M.T_Y + 1] << 8
            if mode == 5:
                tripv = 0xFFFF
        elif mode == 1:
            tripv = 500 + dest
            if rng.random() < 0.7:        # somewhere along the line to the star
                dx = stars[dest * M.REC_STAR + M.T_X] | stars[dest * M.REC_STAR + M.T_X + 1] << 8
                dy = stars[dest * M.REC_STAR + M.T_Y] | stars[dest * M.REC_STAR + M.T_Y + 1] << 8
                f = rng.random()
                sx, sy = int(sx + (dx - sx) * f) & 0xFFFF, int(sy + (dy - sy) * f) & 0xFFFF
            else:
                sx, sy = rng.randrange(span), rng.randrange(span)
        else:
            tripv = (1000 if rng.random() < 0.7 else 500) + dest
        put(ships, b + M.S_TRIP, tripv, 2)
        put(ships, b + M.S_X, sx, 2)
        put(ships, b + M.S_Y, sy, 2)
        ships[b + M.S_IGNORE_NEBULA] = rng.choice([0, 0, 0, 1])
        ships[b + M.S_SPEED] = rng.choice([1, 2, 3, 4, 5, 6, 7, 9, 10, 0xFF, 0, rng.randrange(256)])
        ships[b + M.S_LEFT] = rng.choice([0, 1, 2, 5, rng.randrange(256)])
        ships[b + M.S_AI_TASK] = rng.choice([0, 3, 7])
        put(ships, b + M.S_OFFICER, rng.choice([0xFFFF, 0xFFFF, rng.randrange(67)]), 2)
    # leaders on ships: the ship's pointer and the leader's location agree for some
    for i in range(nships):
        b = i * M.REC_SHIP
        lid = int.from_bytes(ships[b + M.S_OFFICER:b + M.S_OFFICER + 2], "little")
        if lid < 67 and rng.random() < 0.7:
            lb = lid * M.REC_LEADER
            leaders[lb + M.LD_KIND] = 0
            put(leaders, lb + M.LD_LOC, i, 2)
            if rng.random() < 0.8:
                leaders[lb + M.LD_TIMER] = 0
            leaders[lb + M.LD_SPECIAL + 1] = rng.choice([1, 2, 3, 0, 2])
            leaders[lb + M.LD_EMPLOYER] = rng.randrange(n)
    # nebula pictures
    for k in range(NNEB):
        if rng.random() < (0.7 if k == 0 else 0.4):
            w, h = rng.randint(2, NEB_MAX), rng.randint(2, NEB_MAX)
            r = k * NEB_REC
            a_, b_ = rng.randrange(ns), rng.randrange(ns)    # around the middle of the line between two stars
            ax, ay = int.from_bytes(stars[a_ * M.REC_STAR + M.T_X:a_ * M.REC_STAR + M.T_X + 2], "little"), \
                int.from_bytes(stars[a_ * M.REC_STAR + M.T_Y:a_ * M.REC_STAR + M.T_Y + 2], "little")
            bx, by = int.from_bytes(stars[b_ * M.REC_STAR + M.T_X:b_ * M.REC_STAR + M.T_X + 2], "little"), \
                int.from_bytes(stars[b_ * M.REC_STAR + M.T_Y:b_ * M.REC_STAR + M.T_Y + 2], "little")
            nx = (ax + bx) // 2 - w * 3 // 2 + rng.randrange(-20, 20)
            ny = (ay + by) // 2 - h * 3 // 2 + rng.randrange(-20, 20)
            put(blob, r, nx, 2)
            put(blob, r + 2, ny, 2)
            blob[r + 4], blob[r + 5] = w, h
            for c in range(w * h):
                blob[r + 6 + c] = rng.choice([0, 3, 5, 6, 9, 200, 9, 6])
    params = (nships, ns, n, ncol, rng.choice([0, 0, 1, 2, 3]), rng.choice([0, 0, 0, 2, 4, 6, 5]))
    return [players, ships, stars, leaders, colonies, planets, blob], params, rng


def inside_nebula(rng: random.Random, blob) -> tuple:
    """A point on or just around a nebula picture (any point when there is none)."""
    for k in rng.sample(range(NNEB), NNEB):
        r = k * NEB_REC
        w, h = blob[r + 4], blob[r + 5]
        if w and h:
            nx, ny = M.s16(blob[r] | blob[r + 1] << 8), M.s16(blob[r + 2] | blob[r + 3] << 8)
            return (nx + rng.randrange(-4, w * 3 + 4)) & 0xFFFF, (ny + rng.randrange(-4, h * 3 + 4)) & 0xFFFF
    return rng.randrange(700), rng.randrange(700)


def pick_ops(rng: random.Random, params, tables) -> list:
    """A random series of movement operations."""
    nships, ns, n, ncol, _gm, _rm = params
    ops = []
    ships = tables[1]

    def add(name, *args):
        if name in ENABLED:
            ops.append((OPS.index(name), args))

    def ship():
        return rng.randrange(nships)

    def star(extra=True):
        return rng.randrange(ns + (1 if extra else 0))

    def pl():
        return rng.randrange(n)

    def rangev():
        return rng.choice([0, 1, 3, 4, 6, 9, 12, 255, rng.randrange(40)])

    def coord():
        return rng.choice([rng.randrange(0, 700), rng.randrange(65536), rng.randrange(-100, 700)])

    for _ in range(3):
        add("isqrt32", rng.choice([0, 1, 3, 4, 899, 900, 0xFFFE0000, 0xFFFE0001, 0xFFFFFFFF, rng.getrandbits(32),
                                   rng.randrange(1_000_000)]))
        add("parsecs_between", coord(), coord(), coord(), coord())
        add("in_nebula", coord(), coord())
        add("in_nebula", *inside_nebula(rng, tables[6]))
        add("in_zone", pl(), coord(), coord(), star())
        st = star()
        sx = int.from_bytes(tables[2][st * M.REC_STAR + M.T_X:st * M.REC_STAR + M.T_X + 2], "little")
        sy = int.from_bytes(tables[2][st * M.REC_STAR + M.T_Y:st * M.REC_STAR + M.T_Y + 2], "little")
        add("in_zone", pl(), sx + rng.randrange(-100, 100), sy + rng.randrange(-100, 100), st)
    for _ in range(8):
        add("step", ship(), star(), rng.choice([0, 1, 2, 3, 5, 7, 9, 255, 300]), rng.choice([0, 1, 1]))
    for _ in range(3):
        add("arrive", ship(), star(False))
        add("ship_range", ship())
        add("near_supply", star(False), pl(), rangev())
        add("star_supplied", star(False), pl(), rangev())
        add("range_ok", star(False), pl(), rangev())
        add("path_near_black_hole", coord(), coord(), coord(), coord())
        add("nearest_colony_star", pl(), star(False))
        add("officer_level", rng.randrange(67))
        add("officer_bonus", ship())
        add("star_at", coord(), coord())
    holes = [k for k in range(ns) if tables[2][k * M.REC_STAR + M.T_COLOR] == M.BLACK_HOLE_CLASS]
    for _ in range(4):
        if holes:                     # a path across or near a black hole
            hx, hy = (int.from_bytes(tables[2][holes[0] * M.REC_STAR + o:holes[0] * M.REC_STAR + o + 2], "little")
                      for o in (M.T_X, M.T_Y))
            reach = rng.choice([30, 44, 46, 90, 200])
            ang = rng.randrange(-reach, reach + 1)
            add("path_near_black_hole", (hx - reach * 2) & 0xFFFF, (hy + ang) & 0xFFFF, (hx + reach * 2) & 0xFFFF,
                (hy - ang // 2) & 0xFFFF)
        add("path_near_black_hole", *[rng.randrange(0, 500) for _ in range(4)])
    for _ in range(2):
        add("best_drive", pl())
        add("update_range", pl())
        add("empire_speed", rng.randrange(0, 12))
    add("update_empires")
    for _ in range(8):
        first = ship()
        group = [first] + [s for s in (ship(), ship()) if rng.random() < 0.4]
        group += [-1] * (3 - len(group))
        dest = star()
        at = int.from_bytes(ships[first * M.REC_SHIP + M.S_TRIP:first * M.REC_SHIP + M.S_TRIP + 2], "little")
        if at < ns and rng.random() < 0.4 and tables[2][at * M.REC_STAR + M.T_WORMHOLE] != 0xFF:
            dest = tables[2][at * M.REC_STAR + M.T_WORMHOLE]       # through the wormhole of the star the group is at
        add("plan_trip", *group, dest)
        add("order", *group, dest)
    # ships standing at stars: group = the ships at the same star of the same owner
    for _ in range(4):
        add("order", ship(), -1, -1, star(False))
    add("recompute_etas", rng.choice([-1, pl(), 7]))
    add("movement_pass")
    for _ in range(2):
        add("remove_ship", ship())
    add("retreat_pass")
    add("recall_pass")
    rng.shuffle(ops)
    return ops


def emit(count: int, path: Path) -> int:
    """Writes the case file."""
    check_rules()
    cases = []
    for idx in range(count):
        rng = random.Random(13900 + idx)
        tables, params, rng = rand_world(rng)
        seed = rng.getrandbits(32)
        ops = pick_ops(rng, params, tables)
        done = WC.run_ops(lambda: Model(params, seed, tables), ops, OPS)
        cases.append({"name": f"m{idx}", "params": list(params), "seed": seed, "tables": tables, "ops": done})
    stat = {}
    for c in cases:
        for code, _args, before, run in c["ops"]:
            t, k = stat.setdefault(OPS[code], [0, 0])
            stat[OPS[code]][0] += 1
            lst = run.lst[2:4] if OPS[code] == "step" else (run.lst[:-8] if OPS[code] == "plan_trip" else [])
            stat[OPS[code]][1] += int(run.error or run.result != 0 or any(lst)
                                      or WC.diffs(before, run.tables) != [] or bool(run.effects))
    flags = {n: 0 for n in ("ok", "blocked", "no_drive", "out_of_range", "nav", "wormhole", "lane_b", "gate", "refused")}
    offs = {"ok": 5, "blocked": 0, "no_drive": 2, "out_of_range": 6, "nav": 7, "wormhole": 10, "lane_b": 11, "gate": 12,
            "refused": 13}
    for c in cases:
        for code, _a, _b, run in c["ops"]:
            if OPS[code] == "plan_trip" and not run.error:
                for n, o in offs.items():
                    flags[n] += int(run.lst[o] != 0)
    print("plan_trip flags:", flags)
    fx = {}
    for c in cases:
        for code, _a, _b, run in c["ops"]:
            if OPS[code] in ("retreat_pass", "recall_pass"):
                for e in run.effects:
                    fx[e[0]] = fx.get(e[0], 0) + 1
    print("retreat / recall effects by kind (0 special, 1 refresh, 2 post, 3 monster, 4 owner, 5 message):", fx)
    print("operations (informative results / all):", ", ".join(f"{n} {k}/{t}" for n, (t, k) in stat.items()))
    return WC.emit(path, "movement_cases", "movement_unit_cases.py", "original/tools/movement.py", OPS, cases)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/movement_cases.inc")
    ap.add_argument("--random", type=int, default=60, help="number of random worlds")
    a = ap.parse_args()
    n = emit(a.random, a.out)
    print(f"{a.random} worlds, {n} operations -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
