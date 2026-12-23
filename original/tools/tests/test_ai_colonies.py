# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the AI colony planner model (synthetic saves only, no game data). Expected values were produced by
the original's routines in the routine oracle (oracle/check_ai_colonies.py needs the installed game)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_colonies as A  # noqa: E402
import economy as E  # noqa: E402
import test_economy as T  # noqa: E402

FARMER, WORKER, SCIENTIST = 0x0200, 0x0280, 0x0300


def order(keys, size, aligned):
    """The order the original's quicksort leaves."""
    items = [(k, i) for i, k in enumerate(keys)]
    A.wc_qsort(items, lambda a, b: (a[0] & 7) - (b[0] & 7), size, aligned)
    return [i for _, i in items]


class Qsort(unittest.TestCase):
    def test_sorts(self):
        import random
        rng = random.Random(3)
        for n in (0, 1, 2, 9, 16, 31, 44, 120):
            keys = [rng.randrange(5) for _ in range(n)]
            got = [keys[i] for i in order(keys, 4, True)]
            self.assertEqual(got, sorted(keys))

    def test_tie_order_matches_the_original(self):
        # vectors taken from the original's routine (record size, aligned array)
        k1 = [1, 0, 1, 2, 0, 0, 2, 0, 1, 2, 0, 2, 0, 0, 0, 1, 1, 0, 0, 0]
        self.assertEqual(order(k1, 4, True), [5, 7, 10, 12, 13, 14, 17, 18, 19, 1, 4, 0, 2, 15, 16, 8, 9, 3, 11, 6])
        k2 = [1, 2, 1, 0, 0, 1, 1, 2, 2, 0, 0, 2, 2, 1, 2, 2, 2, 1]
        self.assertEqual(order(k2, 4, True), [3, 4, 9, 10, 17, 5, 6, 13, 2, 0, 8, 16, 11, 12, 15, 1, 7, 14])


def planned(pops, **kw):
    """A synthetic game after the job planner."""
    g = T.synthetic(pops, kind=2, tax=10, **kw)
    E.all_colony_calculations(g)
    ai = A.Ai(g, 0)
    ai.collect()
    ai.jobs()
    return g.pops(0)


class Jobs(unittest.TestCase):
    # expected pop words from the original's job assignment of one colony (oracle)
    def test_all_farmers_become_workers_at_the_end(self):
        self.assertEqual(planned([FARMER] * 6), [0x200] * 4 + [0x280] * 2)

    def test_scientist_appears_when_workers_exist(self):
        self.assertEqual(planned([WORKER] * 3 + [FARMER] * 4), [0x200] * 4 + [0x300, 0x280, 0x280])

    def test_no_food_world(self):
        self.assertEqual(planned([FARMER] * 12, base_food=0), [0x300] * 3 + [0x280] * 9)


if __name__ == "__main__":
    unittest.main()
