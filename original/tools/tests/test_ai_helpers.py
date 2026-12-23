# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the AI helper models of #147 (planet worths, rating table, travel turns, stage points, strength rating)
on synthetic state without game data; the original's routines are compared by oracle/check_ai_helpers.py."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_power as PW  # noqa: E402
import ai_stage as ST  # noqa: E402
import ai_tech as T  # noqa: E402
import ai_travel as V  # noqa: E402
import ai_worth as W  # noqa: E402
import combat_rules  # noqa: E402
import economy as E  # noqa: E402
import movement as M  # noqa: E402
import ship_design as S  # noqa: E402
import test_economy as TE  # noqa: E402


class Worth(unittest.TestCase):
    def test_only_a_free_planet_has_an_uncolonized_worth(self):
        g = TE.synthetic([TE.FARMER])
        g.planets.w8(0, 4, 1)
        self.assertEqual(W.uncolonized_worth(g, 0, 0), 0)
        g.planets.w8(0, 4, 3)
        g.planets.w16(0, 0, 0xFFFF)
        self.assertGreater(W.uncolonized_worth(g, 0, 0), 0)

    def test_special_planets_are_worth_more(self):
        g = TE.synthetic([TE.FARMER])
        g.planets.w8(0, 4, 3)
        g.planets.w16(0, 0, 0xFFFF)
        plain = W.uncolonized_worth(g, 0, 0)
        g.planets.w8(0, 0xF, 5)
        self.assertGreater(W.uncolonized_worth(g, 0, 0), plain)

    def test_the_worth_is_capped_at_16_bits(self):
        self.assertEqual(W._clamp(70000), 0xFFFF)
        self.assertEqual(W._clamp(-3), -3)

    def test_proximity_worth_is_zero_at_the_easiest_level(self):
        g = TE.synthetic([TE.FARMER])
        self.assertEqual(W.proximity_worth(g, B.AiData(), 0, 0, 0), 0)


class Rating(unittest.TestCase):
    def test_empty_table_and_dead_empire(self):
        rules, ground = S.read_rules(), combat_rules.read_rules()[1]
        g = TE.synthetic([TE.FARMER])
        g.players.w8(0, T.P_ALIVE, 1)
        out = T.compute_empire_ratings(rules, ground, bytes(g.players.data), 1, 2, g.rng, lambda p: -1)
        self.assertEqual(bytes(out), bytes(8 * T.REC))

    def test_refit_desirability_is_zero_for_another_owner_and_for_the_current_design(self):
        rules = S.read_rules()
        ratings = bytes([5] * (8 * T.REC))
        players = bytearray(8 * E.PLAYER_SIZE)
        ship = bytearray(0x81)
        ship[0x63], ship[0x5D] = 1, 2
        self.assertEqual(T.refit_desirability(rules, ratings, bytes(players), bytes(ship)), 0)
        ship[0x5D] = 1
        self.assertEqual(T.refit_desirability(rules, ratings, bytes(players), bytes(ship)), 5 * 10 + 5 * 7 + 5 * 5)
        ship[0x10] = 2
        design = 1 * E.PLAYER_SIZE + 0x326 + 2 * 99
        players[design:design + 99] = ship[:99]
        self.assertEqual(T.refit_desirability(rules, ratings, bytes(players), bytes(ship)), 0)


class Travel(unittest.TestCase):
    def world(self):
        """A small synthetic world."""
        stars = bytearray(M.REC_STAR * 72)
        for k, (x, y) in enumerate(((0, 0), (90, 0), (300, 0))):
            struct.pack_into("<hh", stars, k * M.REC_STAR + M.T_X, x, y)
            stars[k * M.REC_STAR + M.T_WORMHOLE] = 0xFF
        players = bytearray(8 * M.REC_PLAYER)
        players[M.P_SPEED] = 2
        return M.World(players, bytearray(500 * M.REC_SHIP), stars, bytearray(), bytearray(), bytearray(), 0, 3, 1, 0)

    def test_turns_follow_distance_and_speed(self):
        w = self.world()
        self.assertEqual(V.star_to_star_turns(w, 0, 1, 1), 0)
        self.assertEqual(V.star_to_star_turns(w, 0, 0, 1), 2)          # 3 parsecs at speed 2
        self.assertEqual(V.star_to_star_turns(w, 0, 0, 2), 5)          # 10 parsecs
        w.players[M.P_SPEED] = 0
        self.assertEqual(V.star_to_star_turns(w, 0, 0, 1), -1)

    def test_a_wormhole_takes_one_turn(self):
        w = self.world()
        w.stars[0 * M.REC_STAR + M.T_WORMHOLE] = 2
        self.assertEqual(V.star_to_star_turns(w, 0, 0, 2), 1)

    def test_stop_cache_remembers_the_answer(self):
        w = self.world()
        table = V.fill_turn_table(w, bytes([1] * 72), 3, 1)
        cache = bytearray([0xFF]) * V.CACHE_SIZE
        first = V.turns_with_stop(w, table, cache, bytes([1] * 72), bytes([1] * 72), 3, 0, 0, 2, True, False)
        self.assertEqual(first, V.turns_with_stop(w, table, cache, bytes([1] * 72), bytes([1] * 72), 3, 0, 0, 2, True, False))
        self.assertEqual(first[0], 5)


class Stage(unittest.TestCase):
    def test_highest_weight_first_and_neighbours_cleared(self):
        g = TE.synthetic([TE.FARMER])
        g.num_stars = 3
        weights = bytearray(72 * ST.STAGE_STRIDE)
        for s, w in ((0, 5), (1, 9), (2, 7)):
            struct.pack_into("<I", weights, s * ST.STAGE_STRIDE, w)
        turns = bytearray([0xFF]) * V.TABLE_SIZE
        turns[1 * 0x240 + 2 * 8] = 1                                   # star 2 is one turn from star 1
        ST.defensive_stage_points(g, 0, weights, bytes(72 * ST.STAGE_STRIDE), bytes(turns), bytes(72))
        self.assertEqual(g.players.u8(0, ST.P_MAIN_STAGE), 1)
        self.assertEqual([g.stars.u8(s, ST.S_STAGE_MARK) & 1 for s in range(3)], [1, 1, 0])
        self.assertEqual(struct.unpack_from("<I", weights, 2 * ST.STAGE_STRIDE)[0], 0)


class PowerRating(unittest.TestCase):
    def pw(self, **kw):
        """Strength rating of a synthetic empire."""
        g = TE.synthetic([TE.FARMER])
        crew = [list(r) for r in combat_rules.parse_tables()["combat.crew"]]
        return PW.PowerWorld(g, S.read_rules(), crew, **kw)

    def test_modifiers_scale_the_strength(self):
        pw = self.pw()
        self.assertEqual(PW.modified_weapon_strength(pw, 1000, 0), 1000)
        self.assertGreater(PW.modified_weapon_strength(pw, 1000, 2), 1000)
        self.assertEqual(PW.modified_weapon_strength(pw, 60000, 2), 64000)

    def test_hits_modifier_steps(self):
        self.assertEqual([PW.strength_hits_modifier(h) for h in (100, 50, 140)], [100, 55, 110])

    def test_planetary_shield_thresholds_are_applied_per_level(self):
        pw = self.pw(tactical_off=1)
        pw.g.ships.w8(0, 0x10, 3)
        pw.g.ships.w16(0, 0x7B, 0)
        pw.g.ships.w16(0, 0x7D, 0)
        pw.g.ships.w8(0, 0x63, 0)
        out = PW.strength_vs_planetary_shield(pw, 0)
        self.assertEqual(out[0], 90 * PW.current_hits(pw, 0) // PW.max_hits(pw, 0) & 0xFFFF)
        self.assertTrue(out[0] >= out[1] >= out[2] >= out[3])


if __name__ == "__main__":
    unittest.main()
