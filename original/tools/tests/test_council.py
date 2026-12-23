# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the council model (issue #115): hand-computed cases of the rules in docs/re/council.md.

The model is checked against the original's routines by original/tools/oracle/check_council.py (needs the owner's
installed game); these tests only restate the rules with small synthetic player tables.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import council as C  # noqa: E402
import diplomacy as D  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


def make(n=5, human=0, pops=None, seed=1):
    """A small synthetic game."""
    t = bytearray(D.SLOTS * D.REC)
    d = D.Dip(t, n, Moo2Rng(seed))
    c = C.Council(current=human)
    for p in range(n):
        d.set8(p, D.O_CTL, 0, 100 if p == human else 3)
        d.set8(p, D.O_PERS, 0, 3)
        d.set16(p, C.O_POP, 0, (pops or [100, 90, 80, 70, 60, 50, 40, 30])[p])
        d.set8(p, C.O_VOTE, 0, 0xFF)
        d.set8(p, C.O_MASTER, 0, 0xFF)
        for o in range(n):
            d.set8(p, D.O_CONTACT, o, 1)
    c.star_count = 10
    c.marked_stars = 5
    c.stardate = 35000 + 25
    return d, c


class Votes(unittest.TestCase):
    def test_votes_round_up(self):
        self.assertEqual([C.ceil10(x) for x in (0, 1, 10, 11, 99, 100)], [0, 1, 1, 2, 10, 10])

    def test_candidates_and_voters(self):
        d, c = make(pops=[50, 100, 100, 70, 61])
        C.setup(d, c)
        self.assertEqual(c.cand, [1, 2])                 # a tie goes to the lower number
        self.assertEqual(c.voters, [3, 4, 0])            # sorted by votes (7, 7, 5), stable
        self.assertEqual(c.votes, [7, 7, 5])
        self.assertEqual(c.cand_votes, [10, 10])
        self.assertEqual(c.total, 39)

    def test_two_thirds_rule(self):
        d, c = make()
        c.cand = [1, 2]
        c.total, c.tally = 39, [26, 0]                   # need (2 * 39 + 2) / 3 = 26
        C.count_votes(d, c)
        self.assertEqual((c.session, c.side), (C.OTHER_ELECTED, 0))
        c.tally = [25, 25]
        c.session = C.IN_SESSION
        C.count_votes(d, c)
        self.assertEqual(c.session, C.IN_SESSION)         # nobody has two thirds

    def test_human_elected(self):
        d, c = make()
        c.cand, c.total, c.tally = [0, 1], 30, [0, 20]
        C.count_votes(d, c)
        self.assertEqual((c.session, c.side), (C.OTHER_ELECTED, 1))
        c.tally = [20, 0]
        C.count_votes(d, c)
        self.assertEqual(c.session, C.HUMAN_ELECTED)

    def test_war_never_votes_ally_always_votes(self):
        d, c = make()
        d.set8(2, D.O_TREATY, 3, 5)
        self.assertEqual(C.leaning_score(d, c, 3, 2, 1), -1)
        d.set8(2, D.O_TREATY, 3, 2)
        self.assertEqual(C.leaning_score(d, c, 3, 2, 1), 200)

    def test_score_parts(self):
        d, c = make()
        d.set8(2, D.O_ATT, 3, 10)
        d.set8(2, D.O_REP, 3, 5)
        d.set8(2, D.O_V7EE, 3, 3)
        d.set8(2, D.O_TRADE, 3, 1)
        d.set8(2, C.O_VOTE, 0, 3)                          # voted for the candidate last time
        self.assertEqual(C.leaning_score(d, c, 3, 2, 1), 10 + 5 + 6 + 25 + 50)

    def test_human_candidate_is_scaled_on_hard_levels(self):
        d, c = make()
        d.set8(2, D.O_ATT, 0, 60)
        c.difficulty = 2
        self.assertEqual(C.leaning_score(d, c, 0, 2, 1), 60)
        c.difficulty = 4
        self.assertEqual(C.leaning_score(d, c, 0, 2, 1), 60 * 6 // 10)

    def test_a_vote_changes_the_attitudes(self):
        d, c = make()
        c.cand = [1, 2]
        c.weight = 7
        C.cast_vote(d, c, 1, 3)
        self.assertEqual(c.tally, [7, 0])
        self.assertEqual(d.i8(3, C.O_VOTE), 1)
        self.assertEqual(d.i8(1, D.O_ATT, 3), 24)
        self.assertEqual(d.i8(2, D.O_ATT, 3), -12)


class Trigger(unittest.TestCase):
    def test_conditions(self):
        d, c = make()
        c.session = C.NO_COUNCIL
        self.assertTrue(C.trigger(d, c))
        self.assertEqual(c.next_turn, 50)
        d, c = make()
        c.stardate = 35000 + 24
        self.assertFalse(C.trigger(d, c))                   # too early
        d, c = make()
        c.marked_stars = 4
        self.assertFalse(C.trigger(d, c))                   # fewer than half of the stars taken
        d, c = make(n=2)
        self.assertFalse(C.trigger(d, c))                   # fewer than three empires
        d, c = make()
        c.session, c.next_turn = C.OTHER_ELECTED, 60
        self.assertFalse(C.trigger(d, c))                   # not yet the next meeting
        c.stardate = 35060
        self.assertTrue(C.trigger(d, c))


class Surrender(unittest.TestCase):
    def test_chain(self):
        d, c = make()
        d.set8(1, C.O_MASTER, 0, 2)
        C.surrender(d, 2, 3)                                 # 2 surrenders to 3: its vassal 1 follows
        self.assertEqual([d.i8(p, C.O_MASTER) for p in (1, 2)], [3, 3])
        self.assertFalse(C.may_surrender(d, 2, 3))
        self.assertTrue(C.may_surrender(d, 4, 3))

    def test_refusal_merges_everybody_but_the_human(self):
        d, c = make()
        c.cand, c.side, c.session, c.current = [1, 2], 0, C.OTHER_ELECTED, 0
        C.answer_result(d, c, 1)
        self.assertEqual(c.chosen, 1)
        self.assertEqual([e for e in d.effects if e[0] == "absorb"], [("absorb", 4, 1), ("absorb", 3, 1), ("absorb", 2, 1)])
        self.assertEqual(d.u8(1, D.O_TREATY, 0), 5)           # war between the chosen empire and the human


class Ending(unittest.TestCase):
    def test_orders(self):
        d, c = make()
        c.winner = 2
        self.assertEqual(C.end_check(d, c), 1)
        self.assertEqual(d.effects, [("loser_clip",), ("score", 0)])
        d, c = make()
        c.winner = 0
        C.end_check(d, c)
        self.assertEqual(d.effects, [("score", 0)])           # the winner's clips came with the vote
        d, c = make()
        d.set8(1, C.O_ANTARES, 0, 1)
        d.set8(3, C.O_ANTARES, 0, 1)
        C.end_check(d, c)
        self.assertEqual(d.effects, [("antares_clips",), ("score", 3), ("antares_clips",), ("score", 1)])
        d, c = make()
        c.mode = 2
        self.assertEqual(C.end_check(d, c), 0)

    def test_last_one_standing_and_no_human(self):
        d, c = make()
        for p in (1, 2, 3, 4):
            d.set8(p, D.O_ELIM, 0, 1)
        C.end_check(d, c)
        self.assertEqual(d.effects, [("win_clip",), ("score", 0)])
        d, c = make()
        d.set8(0, D.O_ELIM, 0, 1)
        C.end_check(d, c)
        self.assertEqual(d.effects, [("loser_clip",), ("score", 0)])


if __name__ == "__main__":
    unittest.main()
