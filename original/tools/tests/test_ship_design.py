# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the ship design model (issue #131): hand-computed cases of the rules in docs/re/ship-design.md.

The model is checked against the original's routines by original/tools/oracle/check_ship_design.py (needs the owner's
installed game); these tests restate the rules with small synthetic worlds from the rule file and need no game data.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ship_design as S  # noqa: E402

RULES = S.read_rules()


def world(known=(), govt=2, hull_tech=0, cur=0, flag=0, fields=()):
    """A small synthetic world."""
    t = bytearray(8 * S.PLAYER_REC)
    for p in range(8):
        t[p * S.PLAYER_REC + S.P_GOVERNMENT] = govt
        t[p * S.PLAYER_REC + S.P_HULL_SPACE_TECH] = hull_tech
    for tech in known:
        t[S.P_TECH_STATE + tech] = 3
    for f in fields:
        t[S.P_FIELD_STATE + f] = 3
    return S.World(RULES, t, cur, 8, flag)


def all_known():
    """A world where every technology is known."""
    return world(known=[k for k in range(1, 212) if k != 89])        # tech #89 would raise the hull space by a quarter


def put_design(w, hull, wid=3, count=1, arc=0x10, ammo=0, mods=0, specials=(), p=0, slot=0):
    """Writes a design into a player record."""
    d = bytearray(S.DESIGN_REC)
    d[S.D_HULL] = hull
    b = S.D_WEAPONS
    d[b:b + 2] = wid.to_bytes(2, "little")
    d[b + 2] = d[b + 3] = count
    d[b + 4] = arc
    d[b + 5:b + 7] = mods.to_bytes(2, "little")
    d[b + 7] = ammo
    for sid in specials:
        d[S.D_SPECIALS + (sid >> 3)] |= 1 << (sid & 7)
    w.p[S.slot_off(p, slot):S.slot_off(p, slot) + S.DESIGN_REC] = d
    return d


class ArithmeticTest(unittest.TestCase):
    def test_cost_and_space_percent_by_level(self):
        self.assertEqual([S.cost_given_m(100, k) for k in range(7)], [100, 75, 55, 40, 30, 25, 25])
        self.assertEqual(S.cost_given_m(1, 3), 1)                      # a positive cost never rounds to 0
        self.assertEqual([S.space_given_m(100, k, 0) for k in range(6)], [100, 80, 65, 50, 35, 25])
        self.assertEqual([S.space_given_m(100, k, 1) for k in range(6)], [100, 80, 70, 60, 50, 40])
        self.assertEqual([S.space_given_m(100, k, 2) for k in range(6)], [100] * 6)
        self.assertEqual(S.space_given_m(-12, 2, 0), -7)               # negative room (adds space) rounds toward zero

    def test_mod_bits(self):
        w = world()
        self.assertEqual(S.special_mods(w, 0), (100, 100))
        self.assertEqual(S.special_mods(w, 2), (200, 200))             # the heavy-mount bit doubles cost and space
        self.assertEqual(S.special_mods(w, 4), (50, 50))               # the point-defence bit halves them
        self.assertEqual(S.regular_mods(w, 0), (0, 0))
        self.assertEqual(S.regular_mods(w, 8), (50, 50))
        self.assertEqual(S.arc_bonus(0, 0x10), 50)
        self.assertEqual(S.arc_bonus(0, 2), 25)
        self.assertEqual(S.arc_bonus(1, 0x10), 0)                      # only beams pay for arcs

    def test_govt_discount_and_hull_space(self):
        w = world(govt=0)
        self.assertEqual(S.govt_discount(w, 0, 35), 24)
        self.assertEqual(S.govt_discount(world(govt=1), 0, 35), 12)
        self.assertEqual(S.govt_discount(world(govt=2), 0, 35), 35)
        self.assertEqual(S.hull_space(world(hull_tech=3), 0), 31)       # 25 x 125 percent
        self.assertEqual(S.hull_space(world(hull_tech=0), 0), 25)

    def test_ammo_adds_space_and_cost_for_missiles(self):
        self.assertEqual([S.ammo_add(a) for a in (0, 2, 5, 10, 15, 20, 3)], [0, 10, 20, 30, 35, 40, 0])


class DesignScreenTest(unittest.TestCase):
    """The values seen on the design screen of the running original (docs/re/rule-tables.md 2.1e): one 360 degree
    beam weapon (weapon id 3) on hull class 0 / 1 / 2 / 3 / 5 with everything known and no miniaturization."""

    def test_cost_and_free_space_of_five_hulls(self):
        w = all_known()
        for hull, cost, free in ((0, 35, 5), (1, 97, 35), (2, 317, 85), (3, 757, 185), (5, 4907, 985)):
            put_design(w, hull)
            t = S.initial_template(w, 0, 0)
            self.assertEqual(S.g32(t, S.T_COST), cost, hull)
            self.assertEqual(S.g32(t, S.T_HULL_SPACE) - S.g32(t, S.T_SPACE_USED), free, hull)

    def test_miniaturization_lowers_cost(self):
        base = all_known()
        put_design(base, 0)
        c0 = S.g32(S.initial_template(base, 0, 0), S.T_COST)
        fields = list(range(1, 75))                                       # every research field done
        w = world(known=range(1, 212), fields=fields)
        put_design(w, 0)
        self.assertLess(S.g32(S.initial_template(w, 0, 0), S.T_COST), c0)

    def test_cost_of_record_ignores_shield_and_template_matches_totals(self):
        w = all_known()
        d = put_design(w, 2)
        cost, t = S.cost_of_design(w, 0, d)
        self.assertEqual(cost, S.g32(t, S.T_COST))
        self.assertEqual(S.g16(t, S.T_SHIELD_COST), 0)


class StrategicTest(unittest.TestCase):
    NAMES = [b"h%d" % k for k in range(9)]

    def test_hull_counts_and_cost(self):
        w = all_known()
        S.update_strategic_designs(w, 0, self.NAMES)
        for slot in range(6):
            o = S.slot_off(0, slot)
            d = w.p[o:o + S.DESIGN_REC]
            self.assertEqual(d[S.D_HULL], slot)
            cost = int.from_bytes(d[S.D_COST:S.D_COST + 2], "little")
            self.assertEqual(cost, S.strategic_design_cost(w, 0, slot))
            self.assertEqual(cost, RULES["design.hull"][slot][0] * 3 // 2)   # government 2 pays full price
        # hull class 3: beams 4, missiles 2, special weapons 1, bombs 5 (one slot each, count in the first two bytes)
        d = w.p[S.slot_off(0, 3):S.slot_off(0, 3) + S.DESIGN_REC]
        counts = [d[S.D_WEAPONS + 8 * j + 2] for j in range(4)]
        self.assertEqual(counts, [4, 2, 1, 5])

    def test_better_beam_count_with_tech89(self):
        w = world(known=range(1, 212), hull_tech=3)
        S.update_strategic_designs(w, 0, self.NAMES)
        d = w.p[S.slot_off(0, 3):S.slot_off(0, 3) + S.DESIGN_REC]
        self.assertEqual(d[S.D_WEAPONS + 2], 6)                           # 4 x 3 / 2

    def test_picture_cycles_inside_the_hull_class(self):
        w = world()
        w.p[S.slot_off(0, 1) + S.D_PICTURE] = 8
        pics = []
        for _ in range(10):
            S.update_strategic_designs(w, 0, self.NAMES)
            pics.append(w.p[S.slot_off(0, 1) + S.D_PICTURE])
        self.assertEqual(pics[:3], [9, 10, 11])
        self.assertEqual(pics[6:8], [15, 8])                              # 8 pictures per class, then back
        self.assertEqual(w.p[S.slot_off(0, 5) + S.D_PICTURE], 0x2B)

    def test_no_technology_no_special_bits(self):
        w = world()
        self.assertEqual(S.best_special(w, 0, (1,)), 0)
        self.assertEqual(S.best_fuel(w, 0), 0)
        self.assertEqual(S.best_fuel(w, 9), 5)


class StructureTest(unittest.TestCase):
    def test_armour_percent_and_triple(self):
        w = all_known()
        d = bytearray(S.DESIGN_REC)
        d[S.D_HULL] = 0
        d[S.D_ARMOUR] = 6
        self.assertEqual(S.design_structure(w, d, 0), 40)                # hull points 4, armour +900 percent
        d[S.D_SPECIALS + 3] |= 8
        self.assertEqual(S.design_structure(w, d, 0), 120)
        self.assertEqual(S.design_structure(w, d, 1), RULES["design.hull"][0][8])


class Script:
    """Generator that answers from a list and records the asked ranges."""

    def __init__(self, values):
        self.values, self.asked = list(values), []

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        self.asked.append(n)
        v = self.values.pop(0)
        assert 1 <= v <= n
        return v


class AiTest(unittest.TestCase):
    def test_class_choice_theme_zero(self):
        w = world()
        for roll, want in ((1, 3), (16, 3), (17, 2), (18, 3), (19, 3), (20, 3)):
            r = Script([roll])
            self.assertEqual(S.ai_design_class(w, r, 0, 0), want, roll)
            self.assertEqual(r.asked, [20])
        w2 = world(known=[66])                                    # a fighter technology
        self.assertEqual(S.ai_design_class(w2, Script([16]), 0, 0), 1)
        self.assertEqual(S.ai_design_class(w2, Script([15]), 0, 0), 4)

    def test_theme_three_rolls_once_and_none_marker(self):
        w = world()
        w.p[S.P_THEME] = 3
        r = Script([7])
        self.assertEqual(S.ai_design_class(w, r, 0, 0), 2)
        self.assertEqual(r.asked, [20])
        self.assertEqual(S.ai_design_class(w, Script([]), 0, -1000), S.AI_CLASS_NONE)

    def test_special_legality(self):
        w = world()
        d = bytearray(S.DESIGN_REC)
        self.assertTrue(S.special_legal(w, d, 5))
        self.assertFalse(S.special_legal(w, d, 13))               # needs a shield
        d[0x12] = 1
        self.assertTrue(S.special_legal(w, d, 13))
        d[S.D_SPECIALS] |= 1 << 5
        row = RULES["design.special"][5][13:19]
        for other in row:
            if other not in (0, 5):
                self.assertFalse(S.special_legal(w, d, other))


if __name__ == "__main__":
    unittest.main()
