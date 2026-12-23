# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the AI colony building choice model (synthetic state, no game data); the formulas are checked against the
original's routine by oracle/check_ai_buildings.py (needs the installed game)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import economy as E  # noqa: E402
import test_economy as T  # noqa: E402


def setup(kind=2, **kw):
    """A synthetic colony with its AI data."""
    g = T.synthetic([T.FARMER] * 6, kind=kind, **kw)
    return g, B.AiData()


class Scores(unittest.TestCase):
    def test_constants_and_default(self):
        g, ai = setup()
        self.assertEqual(B.building_score(g, ai, 0, 4), 5)
        self.assertEqual(B.building_score(g, ai, 0, 1), 0)           # no weight
        self.assertEqual(B.building_score(g, ai, 0, 48), 0)          # outside the 47 ids
        self.assertEqual(B.building_score(g, ai, 0, 9), 100)         # the capital planet

    def test_personality_bonus(self):
        g, ai = setup(kind=5)
        self.assertEqual(B.building_score(g, ai, 0, 15), 19)         # personality 5 adds 1 to 18
        g, ai = setup(kind=2)
        self.assertEqual(B.building_score(g, ai, 0, 15), 18)

    def test_population_terms(self):
        g, ai = setup(kind=4)
        self.assertEqual(B.building_score(g, ai, 0, 7), 6 + 13 + 2)  # pops + 13 + 2 for personality 4
        self.assertEqual(B.building_score(g, ai, 0, 36), 6 + 5 + 2)

    def test_clamp(self):
        g, ai = setup()
        ai.colony[0] = bytes([0, 255, 0, 0, 0, 255, 0])
        self.assertEqual(B.building_score(g, ai, 0, 8), 1000)


class Choice(unittest.TestCase):
    def test_draw_sets_queue_head(self):
        g, ai = setup()
        deleted = []
        g.rng.state = 12345
        B.choose_colony_building(g, ai, 0, lambda c, b: b in (4, 9), lambda c, b: deleted.append(b))
        self.assertIn(g.colonies.u16(0, 0x115), (4, 9, 0xFFFE))
        self.assertEqual(len(deleted) in (0, 1), True)


if __name__ == "__main__":
    unittest.main()
