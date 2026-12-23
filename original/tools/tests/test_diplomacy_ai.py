# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the AI initiative of the diplomacy model (issue #101): hand-computed cases of docs/re/diplomacy.md section 6.

The model is checked against the original's routines by original/tools/oracle/check_diplomacy_ai.py (needs the owner's
installed game); these tests only restate the rules with small synthetic player tables and a scripted generator.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diplomacy as D  # noqa: E402
import diplomacy_ai as A  # noqa: E402


class Script:
    """Generator stand-in: returns the queued values (then 1); records the argument of every draw."""

    def __init__(self, *values):
        self.values = list(values)
        self.calls = []
        self.state = 0

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        self.calls.append(n)
        return self.values.pop(0) if self.values else 1


def make(n=4, human=(0,), rng=None):
    """A small synthetic game."""
    t = bytearray(D.SLOTS * D.REC)
    d = D.Dip(t, n, rng or Script())
    for p in range(n):
        d.set8(p, D.O_CTL, 0, 100 if p in human else 3)
        d.set8(p, D.O_PERS, 0, 2)
        for o in range(n):
            d.set8(p, D.O_CONTACT, o, 1)
            d.set8(p, D.O_OWN, o, 1)
            d.set8(p, D.O_PENDING, o, 0xFF)
    return d


class EventReaction(unittest.TestCase):
    def test_bad_news_with_a_treaty_always_raises_the_counter(self):
        d = make()
        d.set8(1, D.O_TREATY, 2, 1)
        d.set8(1, 0x64F, 2, 5)
        d.set16(1, D.O_EV_AMT, 2, -10)
        A.ai_react_events(d)
        self.assertEqual((d.u8(1, D.O_REFUSALS, 2), d.u8(2, D.O_REFUSALS, 1)), (2, 2))

    def test_bad_news_without_a_treaty_is_a_chance_by_the_threat_value(self):
        d = make(rng=Script(60, 61))
        d.set8(1, D.O_PERS, 0, 1)                     # threat bias 30
        d.set8(2, D.O_PERS, 0, 1)
        d.set8(1, 0x64F, 2, 5)
        d.set16(1, D.O_EV_AMT, 2, -10)                # chance 30 + 20 = 50 percent
        A.ai_react_events(d)
        self.assertEqual(d.u8(1, D.O_REFUSALS, 2), 0)
        self.assertEqual(d.u8(1, 0x64F, 2), 0)         # forgotten

    def test_good_news_lowers_the_counter_by_chance_of_twice_the_amount(self):
        d = make(rng=Script(19))
        d.set8(1, D.O_REFUSALS, 2, 3)
        d.set8(1, 0x64F, 2, 5)
        d.set16(1, D.O_EV_AMT, 2, 10)
        A.ai_react_events(d)
        self.assertEqual((d.u8(1, D.O_REFUSALS, 2), d.u8(2, D.O_REFUSALS, 1)), (2, 2))

    def test_message_only_records_are_left_alone(self):
        d = make()
        d.set8(1, 0x64F, 2, 5)
        d.set16(1, D.O_EV_AMT, 2, 10000)
        A.ai_react_events(d)
        self.assertEqual(d.u8(1, 0x64F, 2), 5)


class AllianceRules(unittest.TestCase):
    def test_ally_conflict_cancels_both_alliances(self):
        d = make(n=4, human=())
        for a, b in ((1, 3), (1, 2)):
            d.set8(a, D.O_TREATY, b, 2)
            d.set8(b, D.O_TREATY, a, 2)
        d.set8(3, D.O_TREATY, 2, 4)
        d.set8(2, D.O_TREATY, 3, 4)
        A.ally_conflict(d)
        self.assertEqual([d.u8(1, D.O_TREATY, 2), d.u8(1, D.O_TREATY, 3), d.u8(2, D.O_TREATY, 1)], [0, 0, 0])

    def test_ally_attacked_joins_the_war_of_the_ally(self):
        d = make(n=4, human=())
        d.set8(1, D.O_TREATY, 2, 2)
        d.set8(2, D.O_TREATY, 1, 2)
        d.set8(2, D.O_TREATY, 3, 4)
        A.ally_attacked(d, 1, 2)
        self.assertEqual((d.u8(1, D.O_TREATY, 3), d.u8(3, D.O_TREATY, 1)), (4, 4))
        self.assertEqual(d.u8(1, A.O_WAR_CAUSE, 2), 3)


class WarPlanner(unittest.TestCase):
    def test_a_positive_taken_value_makes_a_certain_target(self):
        d = make(n=3, human=(), rng=Script(100))      # the food-deficit draw (0 deficit turns) fails
        d.stardate = 35001
        d.set16(1, D.O_V6FF, 2, 5)
        A.war_planner(d)
        self.assertEqual((d.u8(1, D.O_TREATY, 2), d.u8(2, D.O_TREATY, 1)), (4, 4))

    def test_a_bond_protects_the_target(self):
        d = make(n=3, human=(), rng=Script(100))
        d.stardate = 35001
        d.set16(1, D.O_V6FF, 2, 5)
        d.set8(1, D.O_BOND, 2, 3)
        A.war_planner(d)
        self.assertEqual(d.u8(1, D.O_TREATY, 2), 0)


class PeaceEnding(unittest.TestCase):
    def setUp(self):
        self.d = make(n=3, human=())
        for a, b in ((1, 2), (2, 1)):
            self.d.set8(a, D.O_TREATY, b, 4)
            self.d.set8(a, D.O_V717, b, 100)

    def test_long_war_ends_with_peace(self):
        A.ai_peace(self.d)                             # difficulty 0: 90 < 100
        self.assertEqual((self.d.u8(1, D.O_TREATY, 2), self.d.u8(2, D.O_TREATY, 1)), (3, 3))
        self.assertEqual(self.d.i8(1, D.O_BOND, 2), 30)

    def test_short_war_goes_on(self):
        self.d.set8(1, D.O_V717, 2, 50)
        self.d.set8(2, D.O_V717, 1, 50)
        A.ai_peace(self.d)
        self.assertEqual(self.d.u8(1, D.O_TREATY, 2), 4)

    def test_injected_partner_choice_opens_the_talk_instead(self):
        self.d.peace_partner = lambda p: 0
        log = A.ai_peace(self.d)
        self.assertEqual(self.d.u8(1, D.O_TREATY, 2), 4)
        self.assertIn(("peace_talk", 1, 0), log)


class AiTreaties(unittest.TestCase):
    def test_the_pass_costs_three_refusal_penalties_per_chosen_pair(self):
        d = make(n=2, human=())
        d.set8(0, D.O_TREATY, 1, 4)                   # at war: only the cascade and the penalties run
        A.ai_treaties(d)                              # the scripted generator answers 1: every pair is chosen
        self.assertEqual(d.i16(0, D.O_REL[0], 1), -30)
        self.assertEqual(d.i16(1, D.O_REL[0], 0), -30)


class Messages(unittest.TestCase):
    def setUp(self):
        self.d = make(n=3, human=(0,))
        self.d.war_talk = lambda a, b: None
        self.d.wishes = lambda a, b: None
        self.d.build_offer = lambda *args: 0

    def test_kind_17_message_follows_the_personality(self):
        self.d.set8(1, D.O_EV_KIND, 0, 17)
        A.ai_messages(self.d)
        self.assertEqual(self.d.u8(1, D.O_EV_POOL, 0), 3)       # personality 2 + 1

    def test_kind_18_message_depends_on_the_attitude(self):
        self.d.set8(1, D.O_EV_KIND, 0, 18)
        self.d.set8(1, D.O_ATT, 0, (-5) & 0xFF)
        A.ai_messages(self.d)
        self.assertEqual(self.d.u8(1, D.O_EV_POOL, 0), 9)       # 2 + 7
        d = make(n=3, human=(0,))
        d.war_talk = d.wishes = lambda a, b: None
        d.set8(1, D.O_EV_KIND, 0, 18)
        A.ai_messages(d)
        self.assertEqual(d.u8(1, D.O_EV_POOL, 0), 15)           # 2 + 13

    def test_war_kind_declares_war_on_the_human_and_names_the_message(self):
        self.d.set8(1, D.O_EV_KIND, 0, 10)
        A.ai_messages(self.d)
        self.assertEqual(self.d.u8(1, D.O_EV_POOL, 0), 0x50)
        self.assertEqual((self.d.u8(1, D.O_TREATY, 0), self.d.u8(0, D.O_TREATY, 1)), (5, 5))

    def test_numbers_are_dropped_when_a_race_pick_forbids_them(self):
        self.d.set8(1, D.O_EV_KIND, 0, 17)
        self.d.set8(1, 0x27, 0, 0x14)                            # personality byte 20: message 21, in the dropped range
        self.d.set8(1, D.O_PICK_B2, 0, 1)
        A.ai_messages(self.d)
        self.assertEqual(self.d.u8(1, D.O_EV_POOL, 0), 0)

    def test_bad_deed_first_refusal_gives_a_warning_number(self):
        d = make(n=3, human=(0,), rng=Script(1, 100, 100))      # first chance succeeds, the others fail
        d.war_talk = d.wishes = lambda a, b: None
        d.set8(1, D.O_EV_KIND, 0, 5)
        d.set16(1, D.O_EV_AMT, 0, -30)
        A.react_to_event(d, 1, 0)
        self.assertEqual(d.u8(1, D.O_REFUSALS, 0), 1)
        self.assertEqual(d.u8(1, D.O_EV_POOL, 0), 5 + 0x12)


if __name__ == "__main__":
    unittest.main()
