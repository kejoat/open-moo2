# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the pure helpers of tactical_model.py with values worked out from the rules in docs/re/tactical-ai.md and
combat.md (the routine-by-routine comparison with the original is oracle/tactical_check.py, owner's PC only)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import tactical_model as TM  # noqa: E402

T = TM.Tactical


class GeometryTest(unittest.TestCase):
    def test_angle_axes_and_diagonal(self):
        self.assertEqual([T.angle(1, 0), T.angle(0, 1), T.angle(-1, 0), T.angle(0, -1)], [0, 90, 180, 270])
        self.assertEqual(T.angle(5, 5), 45)
        self.assertEqual(T.angle(0, 0), 0)

    def test_angle_uses_the_scaled_table(self):
        # atan(0.5) = 26.57 degrees; the original scales radians by 57: 26.43 -> 26
        self.assertEqual(TM.ATAN_DEG[64], 26)
        self.assertEqual(T.angle(128, 64), 26)
        self.assertEqual(T.angle(64, 128), 90 - 26)
        self.assertEqual(T.angle(-128, -64), 180 + 26)

    def test_grid_distance(self):
        self.assertEqual(T.grid_distance(0, 0, 4, 2), 5)
        self.assertEqual(T.grid_distance(3, 3, 3, 3), 0)
        self.assertEqual(T.grid_distance(10, 0, 0, 7), 13)

    def test_arcs_and_shield_facing(self):
        self.assertEqual(T.arc_of_bearing(0), 1 | 2)
        self.assertEqual(T.arc_of_bearing(90), 2 | 4)
        self.assertEqual(T.arc_of_bearing(180), 4 | 8)
        self.assertEqual([T.facing_shield(b) for b in (0, 90, 180, 270)], [0, 3, 2, 1])


class ExpectedDamageTest(unittest.TestCase):
    def test_fixed_damage_counts_every_hit(self):
        # threshold 40: rolls 40..95 hit with 1 damage, 96..100 count as 100 and do the maximum (1): 56 + 5
        self.assertEqual(T.actual_expected_damage(1, 1, 40, 0, 0), 61)

    def test_shield_at_or_above_maximum_stops_everything(self):
        self.assertEqual(T.actual_expected_damage(2, 5, 40, 0, 5), 0)

    def test_attack_bonus_shifts_the_rolls(self):
        self.assertGreater(T.actual_expected_damage(1, 10, 40, 30, 0), T.actual_expected_damage(1, 10, 40, 0, 0))


class RngTest(unittest.TestCase):
    def test_rnd_steps_the_state_in_memory(self):
        m = TM.Mem(bytearray(TM.G_RNG + TM.DATA_DELTA + 4))
        m.w32(TM.G_RNG + TM.DATA_DELTA, 1)
        t = T(m)
        v = t.rnd(100)
        self.assertTrue(1 <= v <= 100)
        self.assertEqual(m.g32(TM.G_RNG), (1 * 0x41C64E6D + 0x3039) & 0xFFFFFFFF)


class PlayHelpersTest(unittest.TestCase):
    """Pure helpers of tactical_play.MemBattle (flight line and turning direction)."""

    def setUp(self):
        import tactical_play as TP
        self.TP = TP

    def test_interpolate_moves_along_the_longer_axis(self):
        f = self.TP.MemBattle.interpolate
        self.assertEqual(f(0, 0, 0, 0, 100, 50, 2), (2, 1))
        self.assertEqual(f(0, 0, 0, 0, 30, 100, 12), (3, 12))
        self.assertEqual(f(99, 49, 0, 0, 100, 50, 2), (100, 50))      # never beyond the end
        self.assertEqual(f(0, 0, 0, 0, -40, 0, 6), (-6, 0))
        self.assertEqual(f(5, 5, 0, 0, 5, 5, 2), (5, 5))             # at the end: unchanged

    def test_turn_direction_takes_the_shorter_way(self):
        d = self.TP.MemBattle.turn_direction
        self.assertEqual(d(2, 0), -1)
        self.assertEqual(d(0, 2), 1)
        self.assertEqual(d(0, 8), 1)                                  # 8 apart: facing - target = -8
        self.assertEqual(d(8, 0), -1)
        self.assertEqual(d(15, 1), 1)
        self.assertEqual(d(1, 15), -1)


if __name__ == '__main__':
    unittest.main()
