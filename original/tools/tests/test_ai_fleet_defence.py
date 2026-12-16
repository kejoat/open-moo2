# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the fleet planner's defence helpers (#192) without game data; the original's routines are compared
by oracle/check_ai_fleet_defence.py."""
import random
import sys
import unittest
from fractions import Fraction
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ai_fleet_defence as FD  # noqa: E402


class Ratios(unittest.TestCase):
    def test_sign_of_the_difference(self):
        rng = random.Random(5)

        def num():
            return rng.choice((0, rng.randrange(1, 60), rng.getrandbits(32)))

        def den():
            return rng.choice((rng.randrange(1, 60), rng.getrandbits(32) | 1))
        for _ in range(3000):
            a, b, c, d = num(), den(), num(), den()
            want = (Fraction(a, b) > Fraction(c, d)) - (Fraction(a, b) < Fraction(c, d))
            self.assertEqual(FD.compare_ratios(a, b, c, d), want, (a, b, c, d))

    def test_equal_fractions_and_zeros(self):
        self.assertEqual(FD.compare_ratios(2, 4, 3, 6), 0)
        self.assertEqual(FD.compare_ratios(0, 4, 0, 6), 0)
        self.assertEqual(FD.compare_ratios(0, 4, 1, 6), -1)
        self.assertEqual(FD.compare_ratios(1, 4, 0, 6), 1)


if __name__ == "__main__":
    unittest.main()
