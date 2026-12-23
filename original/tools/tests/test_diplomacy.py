# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the diplomacy model (issue #90): hand-computed cases of the rules in docs/re/diplomacy.md.

The model is checked against the original's routines by original/tools/oracle/check_diplomacy.py (needs the owner's
installed game); these tests only restate the rules with small synthetic player tables.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diplomacy as D  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


def make(n=3, human=(0,), seed=1):
    """A small synthetic game."""
    t = bytearray(D.SLOTS * D.REC)
    d = D.Dip(t, n, Moo2Rng(seed))
    for p in range(n):
        d.set8(p, D.O_CTL, 0, 100 if p in human else 3)
        d.set8(p, D.O_PERS, 0, 3)
        for o in range(n):
            d.set8(p, D.O_CONTACT, o, 1)
            d.set8(p, D.O_PENDING, o, 0xFF)
    return d


def comps(d, a, b):
    """The relation fields of one player towards another."""
    return [d.i16(a, c, b) for c in D.O_REL]


class RelationEvent(unittest.TestCase):
    def test_positive_event_neutral_attitude(self):
        d = make()
        D.relation_event(d, 4, 0, 1, 0)           # AI 1 about human 0, attitude 0: divisor 1
        self.assertEqual(d.i8(1, D.O_ATT, 0), 4)
        self.assertEqual(d.i8(0, D.O_ATT, 1), 4)   # mirrored
        self.assertEqual(comps(d, 1, 0), [4, 4, 4, 4])
        self.assertEqual(d.i16(1, D.O_EV_AMT, 0), 4)

    def test_negative_event_is_doubled_when_liked_and_damped_when_disliked(self):
        d = make()
        d.set8(1, D.O_ATT, 0, 10)
        D.relation_event(d, -3, 0, 1, 0)
        self.assertEqual(d.i8(1, D.O_ATT, 0), 4)   # 10 - 6
        d = make()
        d.set8(1, D.O_ATT, 0, (-50) & 0xFF)
        D.relation_event(d, -6, 0, 1, 0)           # divisor |-50| / 25 + 1 = 3
        self.assertEqual(d.i8(1, D.O_ATT, 0), -52)

    def test_positive_event_is_doubled_when_disliked_but_never_above_ten(self):
        d = make()
        d.set8(1, D.O_ATT, 0, (-20) & 0xFF)
        D.relation_event(d, 20, 0, 1, 0)           # 40 would give +20: cut so that attitude + change <= 10
        self.assertEqual(d.i8(1, D.O_ATT, 0), 10)

    def test_no_effect_between_humans_unmet_or_at_total_war(self):
        d = make(human=(0, 1))
        D.relation_event(d, 5, 0, 1, 0)
        self.assertEqual(d.i8(1, D.O_ATT, 0), 0)
        d = make()
        d.set8(0, D.O_CONTACT, 1, 0)
        D.relation_event(d, 5, 0, 1, 0)
        self.assertEqual(d.i8(1, D.O_ATT, 0), 0)
        d = make()
        d.set8(0, D.O_TREATY, 1, 6)
        D.relation_event(d, 5, 0, 1, 0)
        self.assertEqual(d.i8(1, D.O_ATT, 0), 0)

    def test_attitude_cap_without_alliance(self):
        d = make()
        d.set8(1, D.O_ATT, 0, 60)
        D.relation_event(d, 30, 0, 1, 0)
        self.assertEqual(d.i8(1, D.O_ATT, 0), 65)
        d = make()
        d.set8(1, D.O_ATT, 0, 60)
        d.set8(1, D.O_TREATY, 0, 2)
        d.set8(0, D.O_TREATY, 1, 2)
        D.relation_event(d, 30, 0, 1, 0)
        self.assertGreater(d.i8(1, D.O_ATT, 0), 65)

    def test_message_record_for_human(self):
        d = make()
        D.relation_event(d, -10000, 0, 1, 7, 11, 12)
        self.assertEqual(d.i16(1, D.O_EV_AMT, 0), 10000)
        self.assertEqual((d.u8(1, D.O_EV_KIND, 0), d.i16(1, D.O_EV_X1, 0), d.i16(1, D.O_EV_X2, 0)), (7, 11, 12))
        self.assertEqual(d.i8(1, D.O_ATT, 0), 0)


class Treaties(unittest.TestCase):
    def test_refusal_penalty(self):
        d = make()
        D.refusal_penalty(d, 1, 0)
        self.assertEqual(comps(d, 1, 0), [-10] * 4)

    def test_declare_war_on_human(self):
        d = make()
        d.difficulty = 1
        D.declare_war(d, 0, 1)
        self.assertEqual((d.u8(0, D.O_TREATY, 1), d.u8(1, D.O_TREATY, 0)), (5, 5))
        self.assertEqual(comps(d, 0, 1), [-200, -200, -200, -130])
        self.assertEqual(d.i8(0, D.O_ATT_TARGET, 1), -10)
        self.assertTrue(-100 <= d.i8(0, D.O_ATT, 1) <= -76)     # -75 - rnd(25)
        self.assertEqual(d.u8(0, D.O_WARFLAG, 1), 1)
        d = make()
        d.difficulty = 3
        D.declare_war(d, 0, 1)
        self.assertEqual(d.u8(0, D.O_TREATY, 1), 6)              # hard levels: total war against a human

    def test_declare_war_between_ais_is_limited(self):
        d = make(human=())
        D.declare_war(d, 1, 2)
        self.assertEqual((d.u8(1, D.O_TREATY, 2), d.u8(2, D.O_TREATY, 1)), (4, 4))

    def test_pending_actions_clear_the_queue(self):
        d = make()
        d.set8(0, D.O_PENDING, 1, 0)
        D.pending_actions(d)
        self.assertEqual(d.u8(0, D.O_TREATY, 1), 5)
        self.assertEqual(d.u8(0, D.O_PENDING, 1), 0xFF)

    def test_peace_sets_bond_and_pulls_attitude_up(self):
        d = make()
        d.set8(0, D.O_ATT, 1, (-80) & 0xFF)
        D.make_peace(d, 0, 1)
        self.assertEqual((d.u8(0, D.O_TREATY, 1), d.i8(0, D.O_BOND, 1)), (3, 30))
        self.assertEqual(d.i8(0, D.O_ATT, 1), -30)
        self.assertEqual(d.i8(1, D.O_ATT, 0), -30)

    def test_breaking_an_alliance_resets_relations(self):
        d = make()
        d.set8(0, D.O_TREATY, 1, 2)
        d.set8(1, D.O_TREATY, 0, 2)
        D.break_treaty(d, 0, 1)
        self.assertEqual((d.u8(0, D.O_TREATY, 1), d.u8(1, D.O_TREATY, 0)), (0, 0))
        self.assertEqual(comps(d, 0, 1), [-200] * 4)
        self.assertEqual(d.u8(1, D.O_REFUSALS, 0), 1)


class Turn(unittest.TestCase):
    def test_turn_start_recovery_and_clamp(self):
        d = make()
        d.set16(1, D.O_REL[0], 0, -200)
        d.set16(1, D.O_REL[1], 0, -4)
        d.set16(1, D.O_REL[2], 0, 3)
        D.turn_start(d)
        self.assertEqual(comps(d, 1, 0), [-190, 0, 0, 0])

    def test_relax_adds_up_to_ten_per_turn(self):
        d = make()
        d.set16(1, D.O_REL[0], 0, -200)
        D.relax_relations(d)
        self.assertTrue(-198 <= d.i16(1, D.O_REL[0], 0) <= -190)

    def test_turn_begin_moves_events_and_ends_expired_peace(self):
        d = make()
        d.set16(1, D.O_EV_AMT, 0, -7)
        d.set8(1, D.O_TREATY, 0, 3)
        d.set8(0, D.O_TREATY, 1, 3)
        d.set8(0, D.O_BOND, 1, 1)
        D.turn_begin(d)
        self.assertEqual((d.i16(1, D.O_V737, 0), d.i16(1, D.O_EV_AMT, 0)), (-7, 0))
        self.assertEqual((d.u8(0, D.O_TREATY, 1), d.u8(1, D.O_TREATY, 0)), (0, 0))

    def test_drift_moves_attitude_by_at_most_one_towards_the_target(self):
        d = make(human=())
        d.set8(1, D.O_ATT_TARGET, 2, 50)
        before = d.i8(1, D.O_ATT, 2)
        D.attitude_drift(d)
        self.assertIn(d.i8(2, D.O_ATT, 1), (before, before + 1))   # the symmetric copy of the higher index wins

    def test_war_forces_attitude_to_minus_ninety(self):
        d = make(human=())
        d.set8(1, D.O_TREATY, 2, 4)
        d.set8(2, D.O_TREATY, 1, 4)
        D.attitude_drift(d)
        self.assertEqual(d.i8(1, D.O_ATT, 2), -90)


class Answers(unittest.TestCase):
    def test_score_classes_and_cost(self):
        d = make(human=(0,))
        d.set8(1, D.O_ATT, 0, 100)
        self.assertEqual(D.answer_class(d, 1, 0, 75, 0), 3)       # very friendly: accepts
        self.assertTrue(all(v < 0 for v in comps(d, 1, 0)))        # but every answer costs relation
        d = make(human=(0,))
        d.set8(1, D.O_ATT, 0, (-100) & 0xFF)
        self.assertEqual(D.answer_class(d, 1, 0, 75, 0), 0)       # hostile: flat refusal

    def test_can_change_treaty(self):
        d = make()
        self.assertEqual(D.can_change_treaty(d, 0, 1, 3), 0)       # peace only when at war
        d.set8(0, D.O_TREATY, 1, 5)
        self.assertEqual(D.can_change_treaty(d, 0, 1, 3), 1)
        self.assertEqual(D.can_change_treaty(d, 0, 1, 7), 0)       # no trade treaty while at war


if __name__ == "__main__":
    unittest.main()
