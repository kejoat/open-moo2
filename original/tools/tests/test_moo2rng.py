# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the MOO2 RNG reimplementation (algorithm only, no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from moo2rng import MASK, MULT, INC, Moo2Rng  # noqa: E402


class Moo2RngTest(unittest.TestCase):
    def test_step_from_zero(self):
        r = Moo2Rng(0)
        self.assertEqual(r.step(), 0x3039)
        self.assertEqual(r.step(), (0x3039 * MULT + INC) & MASK)

    def test_seed_masks_to_32_bit(self):
        r = Moo2Rng()
        r.seed(0x1_0000_0005)
        self.assertEqual(r.state, 5)

    def test_n_zero_returns_one_without_step(self):
        r = Moo2Rng(1234)
        self.assertEqual(r.rnd(0), 1)
        self.assertEqual(r.state, 1234)

    def test_n_one_always_one_and_steps(self):
        r = Moo2Rng(99)
        self.assertEqual(r.rnd(1), 1)
        self.assertEqual(r.state, (99 * MULT + INC) & MASK)

    def test_range(self):
        r = Moo2Rng(7)
        for n in (2, 3, 6, 10, 100, 1000, 65535, 0x7FFFFFFF):
            for _ in range(200):
                v = r.rnd(n)
                self.assertTrue(1 <= v <= n, (n, v))

    def test_rnd_matches_formula(self):
        r = Moo2Rng(42)
        s = (42 * MULT + INC) & MASK
        self.assertEqual(r.rnd(100), s // (MASK // 100) + 1)

    def test_rejection_loop(self):
        # state whose successor is 0xFFFFFFFF: rejected for n = 3 (limit 0xFFFFFFFF), so two steps are consumed
        inv = pow(MULT, -1, 1 << 32)
        s = ((MASK - INC) * inv) & MASK
        r = Moo2Rng(s)
        self.assertEqual(r.step(), MASK)
        r = Moo2Rng(s)
        v = r.rnd(3)
        s2 = (MASK * MULT + INC) & MASK
        self.assertEqual(r.state, s2)
        self.assertEqual(v, s2 // (MASK // 3) + 1)

    def test_large_n_rejects_often(self):
        # n = 0xC0000000: q = 1, limit = 0xC0000000, every state >= limit is rejected
        r = Moo2Rng(0)
        for _ in range(100):
            v = r.rnd(0xC0000000)
            self.assertLess(r.state, 0xC0000000)
            self.assertEqual(v, r.state + 1)

    def test_n_above_half_range(self):
        r = Moo2Rng(5)
        v = r.rnd(0xFFFFFFFF)
        self.assertEqual(v, r.state + 1)


if __name__ == "__main__":
    unittest.main()
