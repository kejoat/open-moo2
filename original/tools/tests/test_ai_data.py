# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the AI data pass, can-build test and needs models on synthetic state (no game data); the originals'
routines are compared by oracle/check_ai_data.py, check_ai_buildings.py (--only can) and check_ai_needs.py."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_data as D  # noqa: E402
import ai_needs as N  # noqa: E402
import economy as E  # noqa: E402
import test_economy as T  # noqa: E402


class DataPass(unittest.TestCase):
    def test_parsecs_round_up(self):
        self.assertEqual([D.parsecs_xy(0, 0, x, 0) for x in (0, 1, 30, 31, 60, 61)], [0, 1, 1, 2, 2, 3])

    def test_dominant_race_of_one_race_colony(self):
        g = T.synthetic([T.FARMER] * 4)
        self.assertEqual(D.dominant_race(g, 0), 0)

    def test_record_and_counters_of_a_lone_colony(self):
        g = T.synthetic([T.FARMER] * 3, kind=2)
        a = D.compute(g, 1)
        self.assertEqual(a.colony_info[0], 0)                      # dominant empire
        self.assertEqual(a.colony_info[1], E.colony_race_max_pop(g, 0, 0) & 0xFF)
        self.assertEqual(a.colony_info[5], 0)                      # no enemy ship on the way
        self.assertEqual(a.player_info[0], 1)                      # one colony


class CanBuild(unittest.TestCase):
    def test_special_queue_codes(self):
        g = T.synthetic([T.FARMER] * 3)
        got = {i: B.can_build(g, 0, i) for i in (0, -1, -2, -3, -7, -17, -37, -38, -39, 49)}
        self.assertEqual(got, {0: 0, -1: 1, -2: 1, -3: 1, -7: 1, -17: 0, -37: 1, -38: 1, -39: 0, 49: 0})

    def test_building_needs_its_tech(self):
        g = T.synthetic([T.FARMER] * 3)
        tech = B.BUILDING_TECH[4]
        self.assertEqual(B.can_build(g, 0, 4), 0)
        g.players.w8(0, E.P_TECH + tech, 3)
        self.assertEqual(B.can_build(g, 0, 4), 1)
        g.colonies.w8(0, 0x136 + 4, 1)                             # already built
        self.assertEqual(B.can_build(g, 0, 4), 0)


class Needs(unittest.TestCase):
    def test_war_level_is_the_worst_treaty(self):
        g = T.synthetic([T.FARMER] * 2)
        g.num_players = 3
        for k, t in ((1, 5), (2, 4)):
            g.players.w8(0, 0x584 + k, 1)
            g.players.w8(0, 0x627 + k, t)
        self.assertEqual(N.war_level(g, 0), 2)

    def test_empire_without_colony_ships_wants_one(self):
        g = T.synthetic([T.FARMER] * 2)
        nm = N.compute_empire_needs(g, N.AiInfo(bytes(8 * 0x3A)), bytes(500 * 16))
        self.assertEqual(nm.u8(N.A_COLONY_SHIPS + 1), 1)


if __name__ == "__main__":
    unittest.main()
