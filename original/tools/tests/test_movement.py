# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the fleet movement model (issue #132): hand-computed cases of the rules in docs/re/fleet-movement.md.

The model is checked against the original's routines by original/tools/oracle/check_movement.py (needs the owner's
installed game); these tests restate the rules with small synthetic worlds.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import movement as M  # noqa: E402


def world(stars, ships=()):
    """A small synthetic world."""
    st = bytearray((len(stars) + 1) * M.REC_STAR)
    for i, (x, y) in enumerate(stars):
        st[i * M.REC_STAR + M.T_X:i * M.REC_STAR + M.T_X + 2] = x.to_bytes(2, "little")
        st[i * M.REC_STAR + M.T_Y:i * M.REC_STAR + M.T_Y + 2] = y.to_bytes(2, "little")
        st[i * M.REC_STAR + M.T_WORMHOLE] = 0xFF
    sh = bytearray(max(1, len(ships)) * M.REC_SHIP)
    w = M.World(bytearray(8 * M.REC_PLAYER), sh, st, bytearray(67 * M.REC_LEADER), bytearray(8 * M.REC_COLONY),
                bytearray(8 * M.REC_PLANET), len(ships), len(stars), 2, 0)
    for i, (x, y, owner, mode, trip, speed, left) in enumerate(ships):
        w.set8(i, M.S_OWNER, owner)
        w.set8(i, M.S_MODE, mode)
        w.set16(i, M.S_TRIP, trip)
        w.set16(i, M.S_X, x)
        w.set16(i, M.S_Y, y)
        w.set8(i, M.S_SPEED, speed)
        w.set8(i, M.S_LEFT, left)
    return w


class StepTest(unittest.TestCase):
    def test_two_parsecs_along_an_axis(self):
        w = world([(0, 0), (100, 0)])
        self.assertEqual(M.step_position(w, 0, 0, 0, 1, 2, True)[:2], (60, 0))

    def test_arrival_inside_reach(self):
        w = world([(0, 0), (78, 0)])
        self.assertEqual(M.step_position(w, 0, 60, 0, 1, 2, True)[:2], (78, 0))

    def test_points_round_away_from_the_start(self):
        w = world([(0, 0), (40, 30)])           # length 50: one parsec = 24, 18
        self.assertEqual(M.step_position(w, 0, 0, 0, 1, 1, True)[:2], (24, 18))
        w = world([(0, 0), (10, 100)])
        x, y, _, _ = M.step_position(w, 0, 0, 0, 1, 1, True)
        self.assertEqual((x, y), (3, 30))       # 30 * 10 / 100 = 3 exactly; a remainder would round up

    def test_negative_direction(self):
        w = world([(100, 100), (0, 100)])
        self.assertEqual(M.step_position(w, 0, 100, 100, 1, 1, True)[:2], (70, 100))

    def test_zero_steps_count_as_one(self):
        w = world([(0, 0), (100, 0)])
        self.assertEqual(M.step_position(w, 0, 0, 0, 1, 0, True)[:2], (30, 0))

    def test_zone_of_a_rival_stops_the_trip(self):
        w = world([(0, 0), (200, 0)])
        w.stars[1 * M.REC_STAR + M.T_ZONE_MASK] = 0b10          # empire 1 has the flagged colony at star 1
        x, y, hit, zone = M.step_position(w, 0, 0, 0, 1, 9, True)
        self.assertTrue(zone)
        self.assertEqual((x, y), (120, 0))                      # first point within 90 units of the star: 110 .. 120
        # the owner itself is not slowed
        self.assertFalse(M.step_position(w, 1, 0, 0, 1, 9, True)[3])

    def test_nebula_stops_unless_ignored(self):
        w = world([(0, 0), (300, 0)])
        w.nebulae = [M.Nebula(55, 0, 10, 10, bytes([9]) * 100)]
        x, y, hit, zone = M.step_position(w, 0, 0, 0, 1, 5, True)
        self.assertTrue(hit)
        self.assertEqual((x, y), (60, 0))
        self.assertEqual(M.step_position(w, 0, 0, 0, 1, 5, False)[:2], (150, 0))


class PassTest(unittest.TestCase):
    def test_trip_then_arrival(self):
        w = world([(0, 0), (78, 0)], [(0, 0, 0, 2, 1000 + 500 + 1 - 500, 2, 2)])
        w.set16(0, M.S_TRIP, 1001)
        M.movement_pass(w)
        self.assertEqual((w.lb(0, M.S_MODE), w.l16(0, M.S_TRIP), w.l16(0, M.S_X), w.lb(0, M.S_LEFT)), (1, 501, 60, 1))
        M.movement_pass(w)
        self.assertEqual((w.lb(0, M.S_MODE), w.l16(0, M.S_TRIP), w.l16(0, M.S_X), w.lb(0, M.S_LEFT)), (0, 1, 78, 0))

    def test_speed_ff_arrives_at_once(self):
        w = world([(0, 0), (300, 0)], [(0, 0, 0, 1, 501, 0xFF, 1)])
        M.movement_pass(w)
        self.assertEqual((w.lb(0, M.S_MODE), w.l16(0, M.S_X)), (0, 300))

    def test_trip_turns_left_wraps_like_a_byte(self):
        w = world([(0, 0), (300, 0)], [(0, 0, 0, 1, 501, 2, 0)])
        M.movement_pass(w)
        self.assertEqual(w.lb(0, M.S_LEFT), 255)

    def test_idle_ship_loses_its_ai_task(self):
        w = world([(0, 0)], [(0, 0, 0, 0, 0, 2, 0)])
        w.set8(0, M.S_AI_TASK, 7)
        M.movement_pass(w)
        self.assertEqual(w.lb(0, M.S_AI_TASK), 0)


class BlackHolePathTest(unittest.TestCase):
    def setUp(self):
        # star 0 = black hole at (200, 100), star 1 = ordinary star, star 2 = destination
        self.w = world([(200, 100), (0, 0), (400, 100)])
        self.w.stars[M.T_COLOR] = 6
        self.w.n_stars = 3

    def test_path_through_the_hole_is_blocked(self):
        self.assertTrue(M.path_near_black_hole(self.w, 10, 100, 400, 100))

    def test_path_within_45_units_is_blocked(self):
        self.assertTrue(M.path_near_black_hole(self.w, 10, 140, 400, 140))

    def test_path_beyond_45_units_is_free(self):
        self.assertFalse(M.path_near_black_hole(self.w, 10, 150, 400, 150))

    def test_segment_ending_before_the_hole_is_free(self):
        self.assertFalse(M.path_near_black_hole(self.w, 10, 100, 100, 100))

    def test_no_move_is_never_blocked(self):
        self.assertFalse(M.path_near_black_hole(self.w, 200, 100, 200, 100))

    def test_plan_from_between_stars_sets_blocked(self):
        self.w.set16(0, M.S_X, 10)
        self.w.set16(0, M.S_Y, 100)
        self.w.players[M.P_SPEED] = 2
        self.w.players[M.P_RANGE:M.P_RANGE + 2] = (255).to_bytes(2, "little")
        tr = M.plan_trip(self.w, [0], 2)
        self.assertEqual(tr[M.TR_BLOCKED], 1)


class PlanTest(unittest.TestCase):
    def setUp(self):
        self.w = world([(0, 0), (100, 0), (400, 0)], [(0, 0, 0, 0, 0, 0, 0)])
        self.w.players[M.P_SPEED] = 2                          # empire 0: 2 parsecs a turn
        self.w.players[M.P_RANGE:M.P_RANGE + 2] = (255).to_bytes(2, "little")
        self.w.stars[M.T_COLONIZED] = 1                        # colony at star 0

    def test_eta_in_turns(self):
        tr = M.plan_trip(self.w, [0], 1)
        self.assertEqual((tr[M.TR_ETA], tr[M.TR_OK], tr[M.TR_SPEED]), (2, 1, 2))

    def test_no_drive(self):
        self.w.players[M.P_SPEED] = 0
        tr = M.plan_trip(self.w, [0], 1)
        self.assertEqual((tr[M.TR_NO_DRIVE], tr[M.TR_OK], tr[M.TR_ETA]), (1, 0, 0xFF))

    def test_out_of_supply_range(self):
        self.w.players[M.P_RANGE:M.P_RANGE + 2] = (3).to_bytes(2, "little")     # star 2 is 13.3 parsecs away
        self.w.n_colonies = 1                                  # colony 0: empire 0, planet 0 at star 0 (all zero bytes)
        tr = M.plan_trip(self.w, [0], 2)
        self.assertEqual((tr[M.TR_OUT_OF_RANGE], tr[M.TR_OK], tr[M.TR_RANGE_GAP]), (1, 0, 14))

    def test_wormhole_takes_one_turn(self):
        self.w.stars[M.T_WORMHOLE] = 2
        tr = M.plan_trip(self.w, [0], 2)
        self.assertEqual((tr[M.TR_ETA], tr[M.TR_SPEED], tr[M.TR_WORMHOLE]), (1, 0xFF, 1))

    def test_set_destination_marks_the_order(self):
        tr = M.plan_trip(self.w, [0], 1)
        M.set_destination(self.w, [0], 1, tr)
        self.assertEqual((self.w.lb(0, M.S_MODE), self.w.l16(0, M.S_TRIP), self.w.lb(0, M.S_LEFT)), (2, 1001, 2))

    def test_supply_range_values(self):
        w = world([(0, 0)])
        for tech, rng in ((167, 4), (51, 6), (98, 9), (194, 12), (184, 255)):
            w.players[M.P_TECH + tech] = 3
            M.update_range(w, 0)
            self.assertEqual(w.p16(0, M.P_RANGE), rng)

    def test_drive_speeds(self):
        w = world([(0, 0)])
        for k in range(1, 7):
            w.players[M.P_TECH + M.DRIVE_TECH[k]] = 3
            self.assertEqual(M.empire_speed(w, 0), k + 1)
        w.players[M.P_FAST_SHIPS] = 1
        self.assertEqual(M.empire_speed(w, 0), 9)


class RetreatTest(unittest.TestCase):
    def setUp(self):
        # stars 0 (0,0), 1 (60,0), 2 (600,0); one colony of empire 0 on star 0
        self.w = world([(0, 0), (60, 0), (600, 0)], [(60, 0, 0, M.MODE_RETREAT, 1, 0, 0)])
        self.w.n_colonies = 1
        self.w.stars[M.T_COLONIZED] = 1                               # supply: star 0 is a colony star of empire 0
        self.w.players[M.P_SPEED] = 3
        self.w.players[M.P_RANGE:M.P_RANGE + 2] = (4).to_bytes(2, "little")
        self.w.set16(0, M.S_OFFICER, 0xFFFF)
        self.rng = M.Moo2Rng(1)

    def test_retreating_ship_goes_to_nearest_colony_star(self):
        M.retreat_pass(self.w, self.rng)
        self.assertEqual((self.w.lb(0, M.S_MODE), self.w.l16(0, M.S_TRIP)), (1, 500))

    def test_no_colony_loses_the_ship_and_tells_the_owner(self):
        self.w.n_colonies = 0
        M.retreat_pass(self.w, self.rng)
        self.assertEqual((self.w.lb(0, M.S_MODE), self.w.l16(0, M.S_TRIP)), (M.MODE_FREE, 0xFFFF))
        self.assertEqual(self.w.effects, [("message", 0, 1, 2, 1, 0)])

    def test_ship_on_the_extra_point_goes_to_a_jump_star(self):
        w = world([(0, 0), (60, 0)], [(5, 5, 1, 0, 2, 0, 0)])
        w.stars[0 * M.REC_STAR + M.T_JUMP_MASK] = 0
        w.stars[1 * M.REC_STAR + M.T_JUMP_MASK] = 2                     # empire 1's bit
        M.retreat_pass(w, self.rng)
        self.assertEqual((w.l16(0, M.S_TRIP), w.l16(0, M.S_X), w.lb(0, M.S_MODE)), (1, 60, 0))
        self.assertNotEqual(self.rng.state, 1)                          # one candidate still draws once

    def test_recall_orders_ships_beyond_one_and_a_half_ranges_back(self):
        w = world([(0, 0), (600, 0)], [(600, 0, 0, 0, 1, 0, 0)])
        w.n_colonies = 1
        w.stars[M.T_COLONIZED] = 1
        w.players[M.P_SPEED] = 3
        w.players[M.P_RANGE:M.P_RANGE + 2] = (4).to_bytes(2, "little")  # star 1 is 20 parsecs from the colony
        M.recall_pass(w)
        self.assertEqual((w.lb(0, M.S_MODE), w.l16(0, M.S_TRIP)), (1, 500))


if __name__ == "__main__":
    unittest.main()
