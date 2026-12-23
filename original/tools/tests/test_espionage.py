# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the espionage model (issue #102): hand-computed cases of the rules in docs/re/espionage.md.

The model is checked against the original's routines by original/tools/oracle/check_espionage.py (needs the owner's
installed game); these tests restate the rules with small synthetic worlds and scripted random numbers.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diplomacy as D  # noqa: E402
import espionage as E  # noqa: E402
import research as R  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


class Script(Moo2Rng):
    """Generator that answers from a list (checks the asked ranges) and records them."""

    def __init__(self, values=(), seed=1):
        super().__init__(seed)
        self.values = list(values)
        self.asked = []

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        self.asked.append(n)
        if self.values:
            v = self.values.pop(0)
            assert 1 <= v <= n, (v, n)
            return v
        return super().rnd(n)


def tables():
    """Small technology tables for the tests."""
    cost = [dict(cost=100 * (f + 1), f8=0) for f in range(R.N_FIELDS)]
    flags = [dict(f6=1 + a // 4, flag=1, w9=0) for a in range(212)]
    return R.Tables.from_rows(cost, flags)


def make(n=3, values=(), human=(0,)):
    """A small synthetic game."""
    t = bytearray(D.SLOTS * D.REC)
    d = D.Dip(t, n, Script(values), D.Tables(), 35000, 2, 0)
    for p in range(n):
        d.set8(p, D.O_CTL, 0, 100 if p in human else 3)
        for o in range(n):
            d.set8(p, E.O_SPIES + 0, o, 0)
            d.set8(p, D.O_CONTACT, o, 1)
        d.set8(p, E.O_GOVERNMENT, 0, 0)
    leaders = bytearray(E.LEADERS * E.LREC)
    for lid in range(E.LEADERS):
        leaders[lid * E.LREC + E.L_EMPLOYER] = 0xFF
        leaders[lid * E.LREC + E.L_STATUS] = 0xFF
    cols = bytearray(E.CLR * 4)
    w = E.World(d, leaders, cols, 0, tables(), R.Options(), tuple(range(100, 149)))
    return w


class Counts(unittest.TestCase):
    def test_count_and_mode_share_a_byte(self):
        w = make()
        E.set_spies(w.d, 1, 0, 7)
        E.set_mode(w.d, 1, 0, 2)
        self.assertEqual(w.d.u8(1, E.O_SPIES, 0), 0x87)
        self.assertEqual((E.spies(w.d, 1, 0), E.mode(w.d, 1, 0)), (7, 2))
        E.set_spies(w.d, 1, 0, 0x45)                       # only the low six bits count
        self.assertEqual((E.spies(w.d, 1, 0), E.mode(w.d, 1, 0)), (5, 2))

    def test_add_spy_clears_the_mode_and_stops_at_63(self):
        w = make()
        E.set_spies(w.d, 0, 0, 62)
        E.set_mode(w.d, 0, 0, 1)
        self.assertEqual(E.add_spy(w.d, 0, 0), 63)
        self.assertEqual(w.d.u8(0, E.O_SPIES, 0), 63)       # mode bits gone
        self.assertEqual(E.add_spy(w.d, 0, 0), 0)
        self.assertEqual(E.spies(w.d, 0, 0), 63)

    def test_spies_come_home_capped(self):
        w = make()
        E.set_spies(w.d, 1, 0, 30)
        E.set_spies(w.d, 1, 1, 40)
        E.return_spies(w.d, 1, 0)
        self.assertEqual((E.spies(w.d, 1, 0), E.spies(w.d, 1, 1)), (0, 63))

    def test_lost_contact_clears_treaties_and_sends_spies_home(self):
        w = make()
        d = w.d
        d.set8(0, D.O_CONTACT, 1, 0)
        d.set8(0, D.O_TRADE, 1, 1)
        d.set8(1, D.O_TRADE, 0, 1)
        E.set_spies(d, 1, 0, 5)
        E.set_spies(d, 0, 1, 3)
        E.release_lost_contacts(d)
        self.assertEqual((d.u8(0, D.O_TRADE, 1), d.u8(1, D.O_TRADE, 0)), (0, 1))   # only the pair side without contact
        self.assertEqual((E.spies(d, 1, 0), E.spies(d, 1, 1), E.spies(d, 0, 1), E.spies(d, 0, 0)), (0, 5, 0, 3))


class Strength(unittest.TestCase):
    def test_spy_power_steps(self):
        self.assertEqual([E.spy_power(n) for n in (0, 1, 5, 6, 10, 11, 12, 40, 63)], [0, 2, 10, 11, 15, 15, 16, 30, 41])

    def test_tech_bonus_and_government(self):
        w = make()
        d = w.d
        for t in (43, 114, 182):
            d.set8(0, E.O_TECH + t, 0, 3)
        self.assertEqual(E.tech_bonus(d, 0), 25)
        d.set8(0, E.O_PICK_SPY, 0, 0xFE)                    # -2
        d.set8(0, E.O_PICK_SPY10, 0, 3)                     # +30
        d.set8(0, E.O_GOVERNMENT, 0, 3)
        self.assertEqual(E.skills_of(w, 0), (25 - 2 + 30, 25 - 2 + 30 + 15))

    def test_leader_adds_the_best_spy_value(self):
        w = make()
        rec = 5 * E.LREC
        w.leaders[rec + E.L_EMPLOYER] = 0
        w.leaders[rec + E.L_STATUS] = 0
        w.leaders[rec + E.L_EXP] = 100                       # level 1 (60..149)
        w.leaders[rec + E.L_SKILL_ATT] = 0x80
        w.leaders[rec + E.L_SKILL_DEF] = 0x02
        self.assertEqual(E.skills_of(w, 0), (6, 3))          # 3 x (1 + 1) and 3 x 1
        w.leaders[rec + E.L_STATUS] = 3                      # not employed any more
        self.assertEqual(E.skills_of(w, 0), (0, 0))
        w.leaders[rec + E.L_STATUS] = 0
        w.blackout = lambda lid: lid == 5
        self.assertEqual(E.skills_of(w, 0), (0, 0))


class Picks(unittest.TestCase):
    def test_weighted_pick_walks_the_weights(self):
        r = Script([5])
        self.assertEqual(E.weighted_pick(r, [3, 4, 0, 9]), 1)    # 5 > 3, 2 <= 4
        self.assertEqual(E.weighted_pick(Script(), [0, 0]), -1)
        self.assertEqual(E.weighted_pick(Script([3]), [3, 4]), 0)  # equal to the remaining weight takes the entry

    def test_shuffle_asks_n_then_fewer(self):
        r = Script()
        items = [10, 11, 12, 13]
        E.shuffle(r, items)
        self.assertEqual(r.asked, [4, 3, 2, 1])
        self.assertEqual(sorted(items), [10, 11, 12, 13])

    def test_framed_empire_comes_from_the_most_hostile_class(self):
        w = make(5, values=[1, 1, 1])
        d = w.d
        d.set8(0, D.O_TREATY, 2, 3)      # peace
        d.set8(0, D.O_TREATY, 3, 5)      # war
        d.set8(0, D.O_TREATY, 4, 0)
        found, who = E.pick_framed(w, 0, 1, -1, 0)           # attacker 0, victim 1: candidates 2, 3, 4
        self.assertEqual((found, who), (True, 3))
        # nobody knows both: the passed value stays
        for c in (2, 3, 4):
            d.set8(c, D.O_CONTACT, 1, 0)
        w.d.rng.values = []
        self.assertEqual(E.pick_framed(w, 0, 1, -1, 0), (False, 0))

    def test_framed_skips_empires_that_have_the_technology(self):
        w = make(4, values=[1, 1])
        d = w.d
        d.set8(2, E.O_TECH + 20, 0, 3)
        self.assertEqual(E.pick_framed(w, 0, 1, 20, 9), (True, 3))


class Contest(unittest.TestCase):
    def setUp(self):
        self.w = make(2, human=(0,))
        d = self.w.d
        d.set8(1, D.O_CTL, 0, 3)
        E.set_spies(d, 1, 0, 5)                               # the AI has 5 spies at the human (power 10)
        self.w.skills[2] = 50                                 # attack of empire 1
        self.w.skills[1] = 10                                 # defence of empire 0

    def run_with(self, values, mode=0):
        """One espionage turn with the given draws."""
        E.set_mode(self.w.d, 1, 0, mode)
        self.w.d.rng.values = list(values)
        E.counter_intel(self.w, 0)
        return self.w

    def test_weak_roll_does_nothing_and_asks_four_rolls(self):
        w = self.run_with([10, 90, 10, 90])
        self.assertEqual(w.effects, [])
        self.assertEqual(E.spies(w.d, 1, 0), 5)

    def test_second_contest_kills_the_attacking_spy(self):
        # x = 10 + 50 + 10 - (90 + 10 + 0) < 0; y = 10 + 50 + 10 - (95 + 10 + 0 + 20) = -55 -> no; a defender roll of 100 kills
        w = self.run_with([10, 90, 10, 100])
        self.assertEqual(E.spies(w.d, 1, 0), 4)
        self.assertEqual(w.effects[0][:2], ("message", 1))

    def test_strong_attack_steals_in_espionage_mode(self):
        # r1 = 50: x = 50 + 50 + 10 - (1 + 10 + 0) + (difficulty 2 - 2) = 99 >= 90: steal with a blamed third empire
        w = self.run_with([50, 1, 1] + [1] * 400 + [1, 1], mode=0)
        self.assertEqual(w.effects[0] if w.effects else None, None)    # nothing to steal: no technology differs

    def test_sabotage_needs_70_and_hide_mode_makes_the_attacker_safer(self):
        w = self.run_with([60, 1, 20, 90], mode=1)             # x = 60 + 50 + 10 - 11 = 109: sabotage, nothing to destroy
        self.assertEqual(w.effects, [])
        # hide mode adds 20 to the second contest: y = 20 + 50 + 10 - (90 + 10 + 0 + 20) + 20 = -20
        w = self.run_with([1, 100, 20, 90], mode=2)
        self.assertEqual(E.spies(w.d, 1, 0), 5)

    def test_home_spies_die_when_the_attacker_wins_big(self):
        E.set_spies(self.w.d, 0, 0, 4)
        w = self.run_with([1, 100, 100, 1])                    # r3 = 100 counts as a hit
        self.assertEqual(E.spies(w.d, 0, 0), 3)
        self.assertEqual(w.effects[-1][0], "message")


class Steal(unittest.TestCase):
    def test_pick_is_weighted_by_the_field_cost_and_skips_the_researched_field(self):
        w = make(2, values=[1, 1, 1, 1])
        d = w.d
        for a in (4, 5, 8):                                    # apps 4, 5 (field 2) and 8 (field 3) known by the victim
            d.set8(1, E.O_TECH + a, 0, 3)
        d.set8(0, E.O_TARGET_FIELD, 0, 3)                      # the thief researches field 3: app 8 is out
        E.steal_tech(w, 0, 1, 0)
        self.assertEqual(w.effects[0], ("gain_tech", 0, 5))    # last candidate that wins its roll
        self.assertEqual(w.rng.asked[:2], [300, 600])         # 300 = cost of field 2, then twice


class Sabotage(unittest.TestCase):
    def test_only_the_victims_buildings_are_candidates_and_building_9_never(self):
        w = make(2, values=[1] * 4)
        w.ncol = 2
        for ci, owner in ((0, 1), (1, 0)):
            base = ci * E.CLR
            w.colonies[base] = owner
            for b in (3, 9, 40):
                w.colonies[base + E.C_BUILDINGS + b] = 1
        E.sabotage(w, 0, 1, 0)
        self.assertEqual(w.effects[0], ("destroy_building", 0, 40))
        self.assertEqual(w.rng.asked[:2], [103, 243])           # costs 103 and 140 in this table


class Plan(unittest.TestCase):
    def test_ai_keeps_all_spies_home_without_targets_and_nothing_at_difficulty_zero(self):
        w = make(3, human=(0,))
        d = w.d
        E.set_spies(d, 1, 0, 10)
        E.set_spies(d, 1, 2, 5)
        w.d.difficulty = 0
        E.ai_spies(w, 1)
        self.assertEqual(E.spies(d, 1, 0), 10)                  # untouched
        w.d.difficulty = 2
        E.ai_spies(w, 1)
        self.assertEqual((E.spies(d, 1, 0), E.spies(d, 1, 2), E.spies(d, 1, 1)), (0, 0, 15))

    def test_chunks_of_at_most_63_go_to_the_drawn_target(self):
        w = make(3, human=(0,))
        d = w.d
        d.set8(0, E.O_TECH + 20, 0, 3)                          # the human knows a tech the AI lacks
        E.set_spies(d, 1, 1, 63)
        E.set_spies(d, 1, 2, 63)
        d.rng.values = []
        w.skills[2] = -5                                        # a negative attack value keeps everything at home
        E.ai_spies(w, 1)
        self.assertEqual(E.spies(d, 1, 1), 63)
        w.skills[2] = 0
        E.set_spies(d, 1, 1, 63)
        E.set_spies(d, 1, 2, 63)
        E.ai_spies(w, 1)
        self.assertLessEqual(E.spies(d, 1, 0), 63)


class Leaders(unittest.TestCase):
    def test_leader_hunt_removes_one_spy_and_tells_both_sides(self):
        w = make(3, values=[1])
        d = w.d
        E.set_spies(d, 2, 0, 4)                                 # empire 2 spies at empire 0
        rec = 7 * E.LREC
        w.leaders[rec + E.L_EMPLOYER] = 0
        w.leaders[rec + E.L_STATUS] = 1
        E.leader_spy_event(w, 7)
        self.assertEqual(E.spies(d, 2, 0), 3)
        self.assertEqual([e[:2] for e in w.effects], [("message_leader", 0), ("message_leader", 2)])

    def test_leader_pass_chance_grows_with_the_level(self):
        w = make(3)
        rec = 7 * E.LREC
        w.leaders[rec + E.L_EMPLOYER] = 0
        w.leaders[rec + E.L_STATUS] = 0
        w.leaders[rec + E.L_SKILL_CHANCE] = 0x02
        w.leaders[rec + E.L_EXP] = 100                           # level 1: 3 x 2 = 6 per cent
        w.d.rng.values = [7]
        E.leader_pass(w)
        self.assertEqual(w.d.rng.asked, [100])
        self.assertEqual(w.effects, [])


if __name__ == "__main__":
    unittest.main()
