# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of turn_seq_mainstream.split: draws inside a seed save / restore bracket leave the main stream."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import turn_seq_mainstream as M  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


def draw(r: Moo2Rng, n: int, site: int) -> tuple[int, int, int]:
    """One recorded draw: limit, result and call site."""
    r.rnd(n)
    return n, site, r.state


class SplitTest(unittest.TestCase):
    def test_bracket_is_removed(self):
        r = Moo2Rng(0x1234)
        d = [draw(r, 100, 0x10)]
        saved = r.state
        d += [draw(r, 3, 0x20) for _ in range(5)]     # effect draws, then the state is restored
        r = Moo2Rng(saved)
        d += [draw(r, 7, 0x30), draw(r, 100, 0x10)]
        main, restores = M.split(0x1234, d)
        self.assertEqual([(i, site) for i, _n, site, _v in main], [(0, 0x10), (6, 0x30), (7, 0x10)])
        self.assertEqual(restores, 1)

    def test_plain_chain(self):
        r = Moo2Rng(7)
        d = [draw(r, n, 1) for n in (2, 3, 100, 1)]
        main, restores = M.split(7, d)
        self.assertEqual(len(main), 4)
        self.assertEqual(restores, 0)

    def test_reseeded_bracket_is_removed(self):
        r = Moo2Rng(0x1234)
        d = [draw(r, 100, 0x10)]
        saved = r.state
        t = Moo2Rng(0xCAFE)                           # the stack drawing routine seeds from the timer
        d += [draw(t, 3, 0x20), draw(t, 3, 0x21)]
        r = Moo2Rng(saved)
        d += [draw(r, 100, 0x10)]
        main, restores = M.split(0x1234, d)
        self.assertEqual([(i, site) for i, _n, site, _v in main], [(0, 0x10), (3, 0x10)])
        self.assertEqual(restores, 1)

    def test_unrelated_state_raises(self):
        r = Moo2Rng(7)
        d = [draw(r, 2, 1), (2, 1, 0xDEADBEEF)]
        with self.assertRaises(ValueError):
            M.split(7, d)


if __name__ == '__main__':
    unittest.main()
