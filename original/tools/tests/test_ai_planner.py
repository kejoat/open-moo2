# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the AI empire building planner model on synthetic state (no game data); the original's routines are
compared by oracle/check_ai_planner.py and the live case turncmp/planner_live.py."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_needs as N  # noqa: E402
import ai_planner as P  # noqa: E402
import economy as E  # noqa: E402
import test_economy as T  # noqa: E402


def inputs(g, **kw):
    """Planner inputs for a synthetic game."""
    pi = P.PlannerInputs(ai=B.AiData(), info=N.AiInfo(bytes(8 * 0x3A)), nm=N.NeedsMem(), strengths=bytes(500 * 16),
                         enroute_human=bytes(72 * 10), planet_worth=bytes(8 * 0x2D0))
    for k, v in kw.items():
        setattr(pi, k, v)
    return pi


class Helpers(unittest.TestCase):
    def test_squish_closes_the_slot_and_drops_a_repeat_marker(self):
        g = T.synthetic([T.FARMER] * 2)
        for k, v in enumerate((1, 2, 0xFFF6, 4, 5, 6, 7)):
            g.colonies.w16(0, 0x115 + 2 * k, v)
        P.squish_slot(g, 0, 1)
        self.assertEqual([g.colonies.u16(0, 0x115 + 2 * k) for k in range(7)], [1, 4, 5, 6, 7, 0xFFFF, 0xFFFF])

    def test_deleting_a_queued_ship_frees_its_slot(self):
        g = T.synthetic([T.FARMER] * 2)
        g.colonies.w16(0, 0x115, -102 & 0xFFFF)                     # ship 2
        P.delete_from_queue(g, 0, 0)
        self.assertEqual((g.ships.u8(2, 0x64), g.ships.u16(2, 0x65)), (5, 0xFFFF))

    def test_industry_worth_is_industry_plus_pops_over_eight_minus_upkeep(self):
        g = T.synthetic([T.FARMER] * 2)
        g.colonies.w16(0, 0xE9, 30)
        g.colonies.w8(0, 0xF0, 7)
        g.colonies.w8(0, 0x0A, 17)
        self.assertEqual(P.industry_worth(g, 0), 30 + 2 - 7)


class Ships(unittest.TestCase):
    def test_ship_creation_reuses_only_a_dead_slot_of_the_owner(self):
        g = T.synthetic([T.FARMER] * 2)
        g.num_players = 2
        pi = inputs(g)
        self.assertEqual(P.create_ship(g, pi, 1, 5, 0), -1)          # no slot of empire 1 is free
        g.ships.w8(7, 0x63, 1)
        g.ships.w8(7, 0x64, 5)
        g.num_ships = 8
        self.assertEqual(P.create_ship(g, pi, 1, 5, 0), 7)
        self.assertEqual((g.ships.u8(7, 0x63), g.ships.u8(7, 0x64), g.ships.u16(7, 0x74)), (1, 0, 0xFFFF))

    def test_ship_gets_the_design_of_its_slot(self):
        g = T.synthetic([T.FARMER] * 2)
        pi = inputs(g)
        g.players.w8(0, P.P_DESIGN0 + 2 * 99 + 0x10, 3)
        s = P.create_ship(g, pi, 0, 2, 0)                            # empire 0 may use the slots beyond the count
        self.assertEqual((s, g.ships.u8(s, 0x10)), (0, 3))


class Cheat(unittest.TestCase):
    def test_no_cheat_early_in_the_game(self):
        g = T.synthetic([T.FARMER] * 2)
        refit = bytearray(P.REFIT_SIZE)
        struct.pack_into("<h", refit, 0, 1)
        before = g.rng.state
        P.upgrade_cheat(g, inputs(g), P.Hooks(), 0, refit, 0x88DB, 0)
        self.assertEqual((g.rng.state, bytes(refit)[:2]), (before, b"\x01\x00"))


class Planner(unittest.TestCase):
    def test_idle_colony_without_needs_is_left_to_the_building_choice(self):
        g = T.synthetic([T.FARMER] * 3, queue=0xFFFF, kind=2)
        g.colonies.w16(0, 0xE9, 40)
        P.plan_empire(g, inputs(g), P.Hooks(), 0)
        self.assertEqual(g.colonies.u16(0, 0x115), P.Q_NOTHING_YET)  # only the "do nothing" weight was above 0

    def test_a_colony_with_a_good_queue_is_not_touched(self):
        g = T.synthetic([T.FARMER] * 3, queue=5, kind=2)
        P.plan_empire(g, inputs(g), P.Hooks(), 0)
        self.assertEqual(g.colonies.u16(0, 0x115), 5)

    def test_freighter_need_makes_a_freighter_item(self):
        g = T.synthetic([T.FARMER] * 3, queue=0xFFFF, kind=2)
        g.colonies.w16(0, 0xE9, 40)
        g.players.w8(0, P.T_FREIGHT, 3)
        pi = inputs(g)
        pi.nm.m[N.A_WANTED_FREIGHT - N.BASE] = 4
        seen = set()
        for seed in range(1, 40):
            gg = T.synthetic([T.FARMER] * 3, queue=0xFFFF, kind=2)
            gg.colonies.w16(0, 0xE9, 40)
            gg.players.w8(0, P.T_FREIGHT, 3)
            gg.rng.state = seed
            pj = inputs(gg)
            pj.nm.m[N.A_WANTED_FREIGHT - N.BASE] = 4
            P.plan_empire(gg, pj, P.Hooks(), 0)
            seen.add(gg.colonies.u16(0, 0x115))
        self.assertEqual(seen, {P.Q_FREIGHTER, P.Q_NOTHING_YET})


class Surrender(unittest.TestCase):
    def test_hand_over_marks(self):
        import ai_data as D
        g = T.synthetic([T.FARMER] * 2)
        g.num_players = 3
        for e in range(3):
            g.stars.w8(0, D.S_MARK + e, 0xFF)
        g.stars.w8(0, D.S_MARK + 2, 1)                              # empire 2 already hands the star to empire 1
        D.surrender_star(g, 0, 1, 0)                                # empire 1 hands it to empire 0
        self.assertEqual([g.stars.i8(0, D.S_MARK + e) for e in range(3)], [-1, 0, 0])

    def test_capital_star_is_never_surrendered(self):
        import ai_data as D
        g = T.synthetic([T.FARMER] * 2)
        g.num_players = 2
        self.assertFalse(D.may_surrender_star(g, 0, 0, 1))          # the synthetic colony is the capital

    def test_neighbourhood_worth_of_a_lone_planet_is_its_base_worth(self):
        import ai_data as D
        g = T.synthetic([T.FARMER] * 2)
        base = bytearray(8 * 0x2D0)
        base[0:2] = (700).to_bytes(2, "little")
        out = D.neighbourhood_planet_worth(g, bytes(base), 1)
        self.assertEqual(int.from_bytes(out[0:2], "little"), 700)


if __name__ == "__main__":
    unittest.main()
