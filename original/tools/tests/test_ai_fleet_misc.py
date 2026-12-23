# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of small helpers of the fleet planner's misc part (no game data); the routines are checked against the
original by oracle/check_ai_fleet_misc.py (needs the installed game)."""
import random
import sys
import unittest
from fractions import Fraction
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ai_fleet_misc as FM  # noqa: E402


def sign(x) -> int:
    """Sign of a number."""
    return (x > 0) - (x < 0)


class FractionCompare(unittest.TestCase):
    def test_equals_exact_comparison(self):
        rng = random.Random(5)
        for _ in range(3000):
            a, b, c, d = (rng.choice((0, 1, 2, 3, 7, rng.randrange(1, 1000), rng.randrange(1, 1 << 32)))
                          for _ in range(4))
            if b == 0 or d == 0:
                continue
            want = sign(Fraction(a, b) - Fraction(c, d))
            self.assertEqual(FM.frac_cmp(a, b, c, d), want, (a, b, c, d))

    def test_zero_numerators(self):
        self.assertEqual(FM.frac_cmp(0, 5, 0, 9), 0)
        self.assertEqual(FM.frac_cmp(0, 5, 3, 9), -1)
        self.assertEqual(FM.frac_cmp(3, 5, 0, 9), 1)

    def test_divide_by_zero_like_the_original(self):
        with self.assertRaises(ZeroDivisionError):
            FM.frac_cmp(4, 0, 4, 3)          # a >= b with b = 0: the original's divide fault


if __name__ == "__main__":
    unittest.main()
