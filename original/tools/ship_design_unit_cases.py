# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/ship_design_cases.inc: synthetic ship design cases for the C++ unit tests (issue #148).

    py -3 -I original/tools/ship_design_unit_cases.py [--out tests/sim/ship_design_cases.inc] [--random N]

Every case is a small invented world (the player table of eight empires with technology and research states, design slots
and empire bytes; a few ship records; one 0x125-byte template and one 99-byte design record; no game data), five numbers
(the number of ships, the current player, the speed-bonus flag, the stardate, the "Tactical Combat off" switch), a
generator seed, plus operations, each with the result of the model (ship_design.py and ship_design_ai.py, verified against
the original by the routine oracle) on a fresh copy of the world. The C++ test replays every operation and must reproduce
the return value, the list, the generator state and every changed table byte exactly. The rule values come from
data/rules/classic-1.31/design.rules and research.rules, the files the C++ port reads: the model reads the same files.
Operations the model cannot run (a rule index outside its tables, a division by zero) are left out.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ship_design as S  # noqa: E402
import ship_design_ai as A  # noqa: E402
import world_cases as WC  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

OPS = ["mini_level", "tech_level", "mini_category", "cost_given_m", "space_given_m", "weapon_cost", "weapon_space",
       "best_fuel", "hull_space", "govt_discount", "template_costs", "template_space", "total_cost", "total_space_used",
       "base_speed", "update_calculated", "design_template", "cost_of_design", "ftl_speed", "design_speed",
       "initial_template", "update_player_design", "lookup", "best_special", "best_shield_special", "strat_count",
       "strategic_weapons", "strategic_design_cost", "auto_strategic_design", "update_strategic_designs",
       "update_strategic_ship", "design_structure", "hull_structure", "ship_armour_hits", "refresh_player_designs",
       "refresh_ships_in_production", "update_player_ship_designs", "refresh_ai_designs", "ai_design_class",
       "special_legal", "tier_known", "rival", "shield_space", "add_wishes", "add_theme_specials", "add_fighters",
       "bomb_choice", "add_bombs", "missile_choice", "add_missiles", "beam_favourite", "beam_choice", "add_beams",
       "ai_design_ship", "mod_bit_allowed", "refit_price", "fill_stack", "preview_arc_space", "preview_mod_space",
       "build_button_exists", "count_increment_fits", "ai_ship_upgrade_cheat"]
OP = {n: i for i, n in enumerate(OPS)}
LOOKUPS = ("missile", "beam", "bomb", "shield", "drive", "computer", "armour", "hull_special")
HULL_NAMES = [b"Qa0", b"Qb1", b"Qc2", b"Qd3", b"Qe4", b"Qf5"]     # invented stand-ins for the texts of the player's data
NSHIPS = 18
NSTARS = 6
QUEUE = 0xBBA
OPS_PER_CASE = 45
NP = 8                  # the number of empires of the game (the model's bound); the case tables hold the first NT
NT = 4
PREC = S.PLAYER_REC
SREC = S.SHIP_REC
RULES = S.read_rules()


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


class Model:
    """The model world of one case; tables() = [players, ships, template, design, refit queue, stars, humans en route]."""

    def __init__(self, params, seed, tables):
        """One design case: tables and settings."""
        n_ships, cur, speed_flag, stardate, tactical_off = params
        self.tabs = [Strict(t) for t in tables]
        self.n_ships = n_ships
        self.w = S.World(RULES, self.tabs[0], cur, NP, speed_flag, stardate)
        self.w.globals["tactical_off"] = tactical_off
        self.rng = Moo2Rng(seed)

    def tables(self):
        return self.tabs

    def set_tab(self, i: int, data) -> None:
        self.tabs[i][:] = bytes(data)

    def run(self, name, *a):
        """Runs one design operation on the model."""
        w, res, lst = self.w, 0, []
        players, ships, tmpl, design, queue, stars, enroute = self.tabs
        lk = w.lookups()
        try:
            if name == "mini_level":
                res = S.mini_level(w, a[0], a[1])
            elif name == "tech_level":
                res = S.tech_level(w, a[0], a[1])
            elif name == "mini_category":
                res = S.mini_category(w, a[0])
            elif name == "cost_given_m":
                res = S.cost_given_m(a[0], a[1])
            elif name == "space_given_m":
                res = S.space_given_m(a[0], a[1], a[2])
            elif name == "weapon_cost":
                res = S.weapon_cost(w, a[0], a[1], a[2] & 0xFF, a[2] >> 8, a[3])
            elif name == "weapon_space":
                res = S.weapon_space(w, a[0] & 0xFF, a[0] >> 8, a[1], a[2] & 0xFF, a[2] >> 8, a[3])
            elif name == "best_fuel":
                res = S.best_fuel(w, a[0])
            elif name == "hull_space":
                res = S.hull_space(w, a[0])
            elif name == "govt_discount":
                res = S.govt_discount(w, a[0], a[1])
            elif name == "template_costs":
                S.template_costs(w, a[0], tmpl)
            elif name == "template_space":
                S.template_space(w, a[0], tmpl)
            elif name == "total_cost":
                res = S.total_cost(w, tmpl)
            elif name == "total_space_used":
                res = S.total_space_used(tmpl)
            elif name == "base_speed":
                res = S.base_speed(w, tmpl)
            elif name == "update_calculated":
                S.update_calculated(w, a[0], tmpl)
                g = w.globals
                lst = [g["weapons_flag"], g["specials_flag"], S.s32(g["space_left"]), S.s32(g["cost_shown"])]
            elif name == "design_template":
                self.set_tab(2, S.design_template(w, a[0], bytes(design)))
            elif name == "cost_of_design":
                res, t = S.cost_of_design(w, a[0], bytes(design))
                self.set_tab(2, t)
            elif name == "ftl_speed":
                res = S.ftl_speed(w, a[0], a[1])
            elif name == "design_speed":
                res = S.design_speed(w, tmpl)
            elif name == "initial_template":
                self.set_tab(2, S.initial_template(w, a[0], a[1]))
            elif name == "update_player_design":
                S.update_player_design(w, a[0], a[1], tmpl)
            elif name == "lookup":
                res = (lk.missile, lk.beam, lk.bomb, lk.shield, lk.drive, lk.computer, lk.armour)[a[0]](a[1]) \
                    if a[0] < 7 else lk.hull_special(a[1], a[2])
            elif name == "best_special":
                kinds = ("hit", "damage", "beam_def", "missile_def", "missile_dmg")[a[1]]
                res = S.best_special(w, a[0], S.SPECIAL_BEST_KINDS[kinds], bool(a[2]))
            elif name == "best_shield_special":
                res = S.best_shield_special(w, a[0])
            elif name == "strat_count":
                res = S.strat_count(w, a[0], a[1], a[2])
            elif name == "strategic_weapons":
                S.strategic_weapons(w, design, a[0], a[1])
            elif name == "strategic_design_cost":
                res = S.strategic_design_cost(w, a[0], a[1])
            elif name == "auto_strategic_design":
                S.auto_strategic_design(w, a[0], a[1], HULL_NAMES)
            elif name == "update_strategic_designs":
                S.update_strategic_designs(w, a[0], HULL_NAMES)
            elif name == "update_strategic_ship":
                S.update_strategic_ship(w, ships, a[0])
            elif name == "design_structure":
                res = S.design_structure(w, bytes(design), a[0])
            elif name == "hull_structure":
                res = S.hull_structure(w, a[0], a[1], a[2])
            elif name == "ship_armour_hits":
                res = S.ship_armour_hits(w, bytes(ships), a[0])
            elif name == "refresh_player_designs":
                S.refresh_player_designs(w, a[0])
            elif name == "refresh_ships_in_production":
                S.refresh_ships_in_production(w, ships, self.n_ships, a[0])
            elif name == "update_player_ship_designs":
                S.update_player_ship_designs(w, a[0], ships, self.n_ships, HULL_NAMES)
            elif name == "refresh_ai_designs":
                A.refresh_ai_designs(w, self.rng, a[0], ships, self.n_ships, HULL_NAMES, a[1], a[2])
            elif name == "ai_design_class":
                res = S.ai_design_class(w, self.rng, a[0], a[1])
            elif name == "special_legal":
                res = int(S.special_legal(w, bytes(design), a[0]))
            elif name == "tier_known":
                res = A.tier_known(w, a[0], a[1])
            elif name == "rival":
                res = A.rival(w)
            elif name == "shield_space":
                res = A.shield_space(w, a[0], a[1], a[2])
            elif name in ("add_wishes", "add_theme_specials", "add_fighters", "add_bombs", "add_missiles", "add_beams"):
                ctr = [a[1]]
                p, budget = a[0], a[2]
                if name == "add_wishes":
                    entries = [tuple(r) for r in w.r["design.ai_devices"]] if a[3] == 12 else A.wish_list(w, a[3])
                    res = A.add_wishes(w, p, design, ctr, entries, budget)
                elif name == "add_theme_specials":
                    res = A.add_theme_specials(w, p, design, ctr, budget)
                elif name == "add_fighters":
                    res = A.add_fighters(w, p, design, ctr, budget)
                elif name == "add_bombs":
                    res = A.add_bombs(w, p, design, ctr, budget)
                elif name == "add_missiles":
                    res = A.add_missiles(w, p, design, ctr, budget, a[3] & 0xFF, a[3] >> 8)
                else:
                    res = A.add_beams(w, self.rng, p, design, ctr, budget, a[3] & 0xFF, a[3] >> 8)
                lst = [ctr[0]]
            elif name == "bomb_choice":
                res = A.bomb_choice(w, a[0])
            elif name == "missile_choice":
                ammo = [a[3] & 0xFF]
                wid, m = A.missile_choice(w, a[0], a[1], a[2], ammo, a[3] >> 8)
                lst = [wid, m, ammo[0]]
            elif name == "beam_favourite":
                res = A.beam_favourite(w, a[0])
            elif name == "beam_choice":
                ids, mods, arcs = A.beam_choice(w, self.rng, a[0], a[1], a[2])
                lst = list(ids) + list(mods) + list(arcs)
            elif name == "ai_design_ship":
                A.ai_design_ship(w, self.rng, a[0], design, a[1], a[2], a[3], HULL_NAMES)
            elif name == "mod_bit_allowed":
                res = int(A.mod_bit_allowed(w, None if a[0] < 0 else a[0], a[1]))
            elif name == "refit_price":
                res = A.refit_price(w, a[0], a[1], a[2])
            elif name == "preview_arc_space":
                res = A.preview_arc_space(w, None if a[0] < 0 else a[0], a[1], a[2], a[3])
            elif name == "preview_mod_space":
                flags = [(a[2] >> i) & 1 for i in range(15)]
                res = A.preview_mod_space(w, None if a[0] < 0 else a[0], a[1], flags, a[3] & 0xFF, a[3] >> 8)
            elif name == "build_button_exists":
                res = int(A.build_button_exists(tmpl))
            elif name == "count_increment_fits":
                res = int(A.count_increment_fits(w, tmpl, a[0]))
            elif name == "ai_ship_upgrade_cheat":
                res = A.ai_ship_upgrade_cheat(w, self.rng, a[0], queue, ships, stars, enroute, a[1], a[2], a[3], 0,
                                              HULL_NAMES)
            elif name == "fill_stack":
                ctr = [a[0]]
                res = A.fill_stack(design, ctr, a[1], a[2], lambda i: A.put_header(design, i, 0x21, 0x10, 5, 3))
                lst = [ctr[0]]
        except RuntimeError:
            return WC.Run(True, 0, [], self.rng.state, self.tabs, [])
        return WC.Run(False, int(res), lst, self.rng.state, self.tabs, [])


# --- random worlds ------------------------------------------------------------------------------------------------------
def put(buf, off, v, n):
    buf[off:off + n] = (v & ((1 << (8 * n)) - 1)).to_bytes(n, "little")


def rand_design(rng: random.Random, hull=None) -> bytearray:
    """A random ship design."""
    d = bytearray(S.DESIGN_REC)
    nm = bytes(rng.choice(b"ABCDEFGHJKLMNP") for _ in range(rng.randint(1, 6)))
    d[:len(nm) + 1] = nm + b"\0"
    d[S.D_HULL] = rng.randrange(6) if hull is None else hull
    d[0x11] = 0
    d[0x12] = rng.randrange(6)
    d[S.D_DRIVE] = rng.randrange(7)
    d[0x14] = rng.randrange(10)
    d[S.D_COMPUTER] = rng.randrange(6)
    d[S.D_ARMOUR] = rng.randrange(7)
    for _ in range(rng.choice([0, 1, 2, 3, 5])):
        sid = rng.randrange(1, 39)
        d[S.D_SPECIALS + (sid >> 3)] |= 1 << (sid & 7)
    for j in range(rng.randint(0, 5)):
        b = S.D_WEAPONS + 8 * j
        wid = rng.choice([rng.randrange(1, 46), rng.randrange(1, 14), rng.randrange(14, 28)])
        put(d, b, wid, 2)
        d[b + 2] = d[b + 3] = rng.choice([1, 1, 2, 3, 4, 10, rng.randrange(1, 40)])
        d[b + 4] = rng.choice([0x10, 1, 2, 4, 0x10, 8, 0])
        mods = 0
        for bit in rng.sample(range(0, 15), rng.choice([0, 0, 1, 2, 3])):
            mods |= 1 << bit
        put(d, b + 5, mods, 2)
        d[b + 7] = rng.choice([0, 2, 5, 10, 15, 20, 3])
    d[S.D_PICTURE] = rng.randrange(0x30)
    put(d, S.D_COST, rng.randrange(0, 4000), 2)
    d[S.D_SPEED] = rng.randrange(0, 30)
    put(d, S.D_STARDATE, rng.randrange(0, 60000), 2)
    return d


def rand_world(rng: random.Random):
    """A random world for the design rules."""
    players = Strict(NT * PREC)
    ships = Strict(NSHIPS * SREC)
    for p in range(NT):
        b = p * PREC
        frac = rng.choice([0.05, 0.3, 0.6, 0.85, 1.0])
        for tech in range(1, 212):
            players[b + S.P_TECH_STATE + tech] = 3 if rng.random() < frac else rng.choice([0, 0, 1, 2])
        for f in range(83):
            players[b + S.P_FIELD_STATE + f] = 3 if rng.random() < frac else rng.choice([0, 0, 1, 2])
        players[b + S.P_FIELD_STATE + 0x4A] = 0       # the unused field points to itself: never finished in a real game
        for k in range(8):
            players[b + S.P_REPEAT + k] = rng.choice([0, 0, 1, 2, 3, 5])
        players[b + S.P_GOVERNMENT] = rng.randrange(4)
        players[b + S.P_CONTROL] = 100 if p == 0 or rng.random() < 0.15 else rng.choice([0, 1, 2])
        players[b + S.P_EMPIRE_FLAG] = 0 if p == 0 else rng.choice([0, 1, 1, 1])
        players[b + S.P_OFFICER_FTL] = rng.choice([0, 0, 1])
        players[b + A.P_THEME2 - 1] = rng.choice([0, 1, 2, 3, 100, 0, 1, 2, 3, 5])        # theme byte 0x205
        players[b + A.P_THEME2] = rng.choice([0, 1, 2, 3, 4, 5, 6, 100, 7])
        players[b + A.P_ACC1] = rng.randrange(256) if rng.random() < 0.3 else rng.randrange(0, 20)
        players[b + A.P_ACC2] = rng.randrange(256) if rng.random() < 0.3 else rng.randrange(0, 20)
        players[b + A.P_SPECIAL_BLOCK] = rng.choice([0, 0, 1])
        put(players, b + 0xA6, rng.choice([5, 12, 80, 300, 300]), 2)
        for slot in range(6):
            o = b + S.P_DESIGNS + S.DESIGN_REC * slot
            players[o:o + S.DESIGN_REC] = rand_design(rng)
    n_ships = rng.randint(4, NSHIPS)
    for i in range(NSHIPS):
        o = i * SREC
        d = rand_design(rng)
        ships[o:o + S.DESIGN_REC] = d
        ships[o + S.S_OWNER] = rng.choice([rng.randrange(NT), rng.randrange(NT), rng.randrange(NT), rng.randrange(8, 15)])
        ships[o + 0x64] = rng.choice([0, 1, 4, 4, 6, 6, 9])
        put(ships, o + 0x65, rng.randrange(NSTARS), 2)
    return players, ships


def rand_extra(rng: random.Random, n_ships: int):
    """The refit queue of an empire, the star table (byte +0x38) and the human arrivals (10 bytes per star)."""
    queue = Strict(QUEUE)
    n = rng.choice([0, 1, 2, 3, 5])
    put(queue, 0, n, 2)
    for k in range(n):
        put(queue, 2 + 6 * k, rng.randrange(NSHIPS), 2)
        put(queue, 4 + 6 * k, rng.choice([0, 100, 450, 1000, 100000]), 4)
    stars = Strict(NSTARS * 0x71)
    for k in range(NSTARS):
        stars[k * 0x71 + 0x38] = rng.choice([0, 0, 1, 2, 3, 0xFF, 1 << rng.randrange(4)])
    enroute = Strict(NSTARS * 10)
    for k in range(NSTARS):
        enroute[k * 10 + 3] = rng.choice([0, 0, 0, 0, 1])
    return queue, stars, enroute


def pick_ops(rng: random.Random, players, ships, cur):
    """A random series of design operations."""
    ops = []

    def add(name, *a):
        ops.append((OP[name], tuple(a) + (0,) * (4 - len(a))))

    def pl():
        return rng.randrange(NT)

    def tech():
        return rng.choice([rng.randrange(0, 212), rng.randrange(0, 212), 0, 89, 100, 25, 63])

    def design_into_tab(p):
        return rand_design(rng)

    for _ in range(4):
        add("mini_level", pl(), tech())
        add("tech_level", rng.choice([pl(), pl(), -1, 8, 9]), tech())
        add("mini_category", tech())
    for _ in range(6):
        add("cost_given_m", rng.choice([0, 1, 5, 40, 100, 999, 40000, 70000, 65535]), rng.randrange(0, 8))
        add("space_given_m", rng.choice([0, 1, 5, 40, 100, 999, 40000, 70000, 65535]), rng.randrange(0, 8), rng.randrange(3))
    for _ in range(8):
        mods = 0
        for bit in rng.sample(range(0, 15), rng.choice([0, 0, 1, 2, 4])):
            mods |= 1 << bit
        arc, ammo = rng.choice([0x10, 1, 2, 4, 8, 0, 6]), rng.choice([0, 2, 5, 10, 15, 20, 3])
        add("weapon_cost", rng.randrange(0, 46), rng.choice([1, 2, 5, 40, 99, 255]), arc | ammo << 8, mods)
        add("weapon_space", pl() | rng.randrange(0, 46) << 8, rng.choice([1, 2, 5, 40, 99, 255]), arc | ammo << 8, mods)
    for _ in range(3):
        add("best_fuel", rng.choice([pl(), 8, 9]))
        add("hull_space", rng.randrange(0, 9))
        add("govt_discount", pl(), rng.choice([0, 1, 7, 100, 3333, 100000]))
        add("ftl_speed", rng.choice([pl(), pl(), 8, 12]), rng.randrange(0, 7))
        add("hull_structure", rng.randrange(0, 9), rng.choice([0, 1, 255]), pl())
        add("design_structure", rng.choice([0, 1]))
        add("ship_armour_hits", rng.randrange(NSHIPS))
        add("strat_count", pl(), rng.randrange(0, 9), rng.choice([4, 5, 6, 7]))
        add("strategic_design_cost", pl(), rng.randrange(0, 9))
        add("best_special", pl(), rng.randrange(5), rng.randrange(2))
        add("best_shield_special", rng.choice([pl(), 8]))
        add("special_legal", rng.randrange(0, 40))
        add("tier_known", pl(), rng.randrange(0, 42))
        add("shield_space", pl(), rng.randrange(0, 6), rng.randrange(0, 6))
        add("mod_bit_allowed", rng.choice([-1, rng.randrange(0, 46)]), rng.randrange(0, 15))
        add("refit_price", rng.randrange(0, 9), rng.choice([0, 100, 5000, 40000]), rng.choice([0, 100, 5000, 40000]))
    for k in range(8):
        add("lookup", k, rng.choice([pl(), pl(), 8, 9, 10, 11, 12, 13, 14, 15]), rng.randrange(0, 6))
    add("rival")
    add("bomb_choice", pl())
    add("beam_favourite", pl())
    for _ in range(3):
        add("ai_design_class", pl(), rng.choice([0, 0, -1000]))
    for _ in range(4):
        p = pl()
        add("update_strategic_ship", rng.randrange(NSHIPS))
        add("strategic_weapons", p, rng.randrange(0, 6))
        add("update_strategic_designs", p)
        add("auto_strategic_design", p, rng.randrange(0, 6))
        add("refresh_player_designs", p)
        add("refresh_ships_in_production", p)
        add("update_player_ship_designs", p)
        add("refresh_ai_designs", p, rng.choice([1, 2, 3]), rng.choice([0, 0, -1000]))
        add("design_template", p)
        add("cost_of_design", p)
        add("initial_template", p, rng.randrange(0, 6))
        add("update_player_design", p, rng.randrange(0, 6))
    # template operations (the template is a valid one of a random design of the player, then edited)
    for _ in range(14):
        p = pl()
        for name in ("template_costs", "template_space", "update_calculated"):
            add(name, p)
        add("total_cost")
        add("total_space_used")
        add("base_speed")
        add("design_speed")
    for _ in range(10):
        p = pl()
        add("add_wishes", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000, 5000]), rng.randrange(0, 13))
        add("add_theme_specials", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000]))
        add("add_fighters", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000]))
        add("add_bombs", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000]))
        add("missile_choice", p, rng.randrange(0, 6), rng.choice([5, 20, 60, 150, 400, 1000, 5000]),
            rng.choice([2, 5, 10, 15, 20]) | rng.choice([1, 2, 3]) << 8)
        add("add_missiles", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000]),
            rng.choice([2, 5, 10, 20]) | rng.choice([1, 2, 3]) << 8)
        add("beam_choice", p, rng.randrange(0, 6), rng.choice([1, 2, 3]))
        add("add_beams", p, rng.randrange(0, 9), rng.choice([5, 20, 60, 150, 400, 1000]),
            rng.randrange(3) | rng.choice([1, 2, 3]) << 8)
        add("fill_stack", rng.randrange(0, 10), rng.choice([0, 1, 20, 99, 100, 150, 500]), rng.choice([20, 99, 1]))
    for _ in range(14):
        add("ai_design_ship", pl(), rng.randrange(0, 6), rng.choice([0, 0, 0, -1000]), rng.choice([1, 2, 3]))
    for _ in range(8):
        wid = rng.choice([-1, rng.randrange(0, 46), rng.randrange(1, 14)])
        add("preview_arc_space", wid, rng.randrange(0, 20), rng.choice([0, 2, 5, 10, 20]), rng.randrange(0, 0x8000))
        add("preview_mod_space", wid, rng.randrange(0, 20), rng.randrange(0, 0x8000),
            rng.choice([0x10, 1, 2, 4, 0]) | rng.choice([0, 2, 5, 10]) << 8)
        add("build_button_exists")
        add("count_increment_fits", rng.randrange(0, 8))
        for _k in range(3):
            add("ai_ship_upgrade_cheat", pl(), rng.choice([1, 2, 5, 9]), rng.randrange(0, 5), rng.randrange(30000, 60000))
    rng.shuffle(ops)
    return ops


def edit_template(rng: random.Random, t: bytearray) -> None:
    """Valid edits of a template (every id inside its table)."""
    if rng.random() < 0.5:
        return
    S.p16(t, S.T_HULL, rng.randrange(0, 6))
    S.p16(t, S.T_SHIELD, rng.randrange(0, 6))
    S.p16(t, S.T_DRIVE, rng.randrange(0, 7))
    S.p16(t, S.T_COMPUTER, rng.randrange(0, 6))
    S.p16(t, S.T_ARMOUR, rng.randrange(0, 7))
    for j in range(8):
        if rng.random() < 0.5:
            S.p16(t, S.T_W_ID + 2 * j, rng.choice([0, 0, rng.randrange(1, 46)]))
            S.p16(t, S.T_W_COUNT + 2 * j, rng.randrange(0, 30))
            t[S.T_W_ARC + j] = rng.choice([0, 1, 2, 4, 8, 0x10])
            t[S.T_W_AMMO + j] = rng.choice([0, 2, 5, 10, 15, 20])
            S.p16(t, S.T_W_MODS + 2 * j, rng.randrange(0, 0x8000) if rng.random() < 0.5 else 0)
        if rng.random() < 0.4:
            S.p16(t, S.T_S_ID + 2 * j, rng.choice([0, rng.randrange(1, 40)]))
    S.p32(t, S.T_SPACE_USED, rng.randrange(0, 300))
    S.p32(t, S.T_HULL_SPACE, rng.randrange(1, 600))


def emit(count: int, path: Path) -> int:
    """Writes the case file."""
    cases = []
    for idx in range(count):
        rng = random.Random(14800 + idx)
        players, ships = rand_world(rng)
        n_ships = rng.randint(4, NSHIPS)
        cur = rng.randrange(NT)
        params = [n_ships, cur, rng.choice([0, 1]), rng.randrange(0, 60000), rng.choice([0, 1, 1])]
        seed = rng.getrandbits(32)
        ops = pick_ops(rng, players, ships, cur)
        rng.shuffle(ops)
        ops = ops[:OPS_PER_CASE]
        design = rand_design(rng)
        w0 = S.World(RULES, Strict(players), cur, NP, params[2], params[3])
        for _ in range(20):
            try:
                t = S.design_template(w0, rng.randrange(NT), bytes(rand_design(rng)))
                break
            except (IndexError, ValueError, ZeroDivisionError):
                t = bytearray(S.TEMPLATE)
        edit_template(rng, t)
        queue, stars, enroute = rand_extra(rng, n_ships)
        tables = [players, ships, t, design, queue, stars, enroute]
        done = WC.run_ops(lambda: Model(params, seed, tables), ops, OPS)
        cases.append({"name": f"d{idx}", "params": params, "seed": seed, "tables": tables, "ops": done})
    stat = {}
    for c in cases:
        for code, _a, bef, run in c["ops"]:
            t, k = stat.setdefault(OPS[code], [0, 0])
            stat[OPS[code]][0] += 1
            stat[OPS[code]][1] += int(run.result != 0 or any(run.lst) or WC.diffs(bef, run.tables) != [])
    print("operations (informative results / all):", ", ".join(f"{n} {k}/{t}" for n, (t, k) in stat.items()))
    return WC.emit(path, "ship_design_cases", "ship_design_unit_cases.py",
                   "original/tools/ship_design.py and ship_design_ai.py", OPS, cases)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/ship_design_cases.inc")
    ap.add_argument("--random", type=int, default=110, help="number of random worlds")
    a = ap.parse_args()
    n = emit(a.random, a.out)
    print(f"{a.random} worlds, {n} operations -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
