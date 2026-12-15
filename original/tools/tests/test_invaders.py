# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests for invaders.py with synthetic inputs (no game files). Values marked 'live' were observed in the running 1.31
(2026-12-13, issue #48): average civilization, Tutor, turns poked to the check points."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import invaders as an  # noqa: E402


class InvaderTest(unittest.TestCase):
    def test_delay_by_civilization(self):
        self.assertEqual([an.delay(c) for c in (0, 1, 2)], [200, 100, 0])

    def test_income_schedule_live(self):
        # average civilization: first increment at turn 125 (live: both pools 1), next at 150 adds 2 to each
        self.assertIsNone(an.income(124, 1, 0))
        self.assertEqual(an.income(125, 1, 0), 1)
        self.assertEqual(an.income(150, 1, 0), 2)
        self.assertIsNone(an.income(100, 1, 0))
        self.assertEqual(an.income(25, 2, 0), 1)       # advanced: starts at once
        self.assertEqual(an.income(225, 0, 0), 1)      # pre-warp: delay 200

    def test_income_difficulty_bonus_rounds_up(self):
        self.assertEqual(an.income(25, 2, 3), 2)       # ceil(150 / 100)
        self.assertEqual(an.income(50, 2, 3), 3)       # ceil(300 / 100)
        self.assertEqual(an.income(25, 2, 4), 2)
        self.assertEqual(an.income(75, 2, 4), 6)

    def test_build_pass_live(self):
        # live: offensive pool 3 at turn 150 buys one small ship (cost 2), 1 left; defensive pool 3 buys nothing
        self.assertEqual(an.build(3, [0] * 9, an.MAX_OFFENSIVE, 50, 1, 0), (1, [1, 0, 0, 0, 0, 0, 0, 0, 0]))
        self.assertEqual(an.build(3, [0] * 9, an.MAX_DEFENSIVE, 50, 1, 0), (3, [0] * 9))

    def test_build_respects_maximum_and_size_order(self):
        pool, counts = an.build(100, [0] * 9, an.MAX_OFFENSIVE, 10, 1, 0)
        self.assertEqual(counts[:2], [4, 4])           # small and medium filled first
        self.assertEqual(sum(c * k for c, k in zip(counts, an.COST)) + pool, 100)

    def test_small_ships_stop_late(self):
        self.assertEqual(an.last_ship_turn(0, 2), 100)
        self.assertEqual(an.last_ship_turn(0, 3), 83)
        self.assertEqual(an.last_ship_turn(1, 4), 100)
        self.assertIsNone(an.last_ship_turn(2, 0))
        _, counts = an.build(10, [0] * 9, an.MAX_OFFENSIVE, 101, 1, 2)
        self.assertEqual(counts[0], 0)                 # past the small-ship limit the pool goes to a medium ship

    def test_first_titan_cuts_costs_on_hard(self):
        pool, counts = an.build(150, [4, 4, 3, 2, 0, 0, 0, 0, 0], an.MAX_OFFENSIVE, 10, 1, 3)
        self.assertEqual(counts[4], 2)
        self.assertEqual(pool, 150 - 75 - 67)          # 75, then 75 x 90 / 100 = 67

    def test_attack_trigger(self):
        self.assertEqual(an.attack_due(10, 41, True, 0, 1), (False, 0))   # 4 x 10 < 41
        self.assertEqual(an.attack_due(10, 40, False, 0, 1), (False, 0))  # nothing undeployed, counter 0
        self.assertEqual(an.attack_due(10, 40, True, 0, 2), (True, 1))    # live-like: counter 1, roll 2 <= 2
        self.assertEqual(an.attack_due(10, 40, True, 0, 3), (False, 1))
        self.assertEqual(an.attack_due(10, 40, False, 199, 200), (True, 199))  # live: counter 199 always attacks


if __name__ == "__main__":
    unittest.main()
