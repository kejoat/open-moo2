# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the end-of-game part 2 model (issue #123): hand-computed cases of the rules in docs/re/council.md section 8.

The model is checked against the original's routines by original/tools/oracle/check_endgame.py (needs the owner's installed
game); these tests restate the rules with small synthetic tables (no game data).
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import endgame as E  # noqa: E402
import economy as X  # noqa: E402
from economy import Table  # noqa: E402


def make(n=3, colonies=4, ships=3, stars=3, size=1):
    """A small synthetic game."""
    def tab(sz, cnt):
        return Table(bytearray(sz * cnt), sz, cnt)

    g = X.Game(tab(X.COLONY_SIZE, X.COLONY_SLOTS), tab(X.PLANET_SIZE, X.PLANET_SLOTS), tab(X.STAR_SIZE, X.STAR_SLOTS),
               tab(X.LEADER_SIZE, X.LEADER_SLOTS), tab(X.PLAYER_SIZE, X.PLAYER_SLOTS), tab(X.EVENT_SIZE, X.EVENT_SLOTS),
               tab(X.SHIP_SIZE, X.SHIP_SLOTS), colonies, n, ships, 2)
    for k in range(X.LEADER_SLOTS):
        g.leaders.w8(k, E.LD_OWNER, 0xFF)
    for s in range(X.STAR_SLOTS):
        for e in range(8):
            g.stars.w8(s, E.STAR_HAND + e, 0xFF)
            g.stars.w8(s, E.STAR_LEADER + e, 0xFF)
    for s in range(X.SHIP_SLOTS):
        g.ships.w16(s, E.SH_LEADER, 0xFFFF)
    w = E.End(g, current=0, num_stars=stars, galaxy_size=size, stardate=35000 + 100, race_costs=bytes(64),
              spy_hook_may_get=lambda m, t: True)
    return w


def colony(w, c, planet, owner, pop):
    """Sets owner and population of a colony."""
    w.g.colonies.w8(c, E.COL_OWNER, owner)
    w.g.colonies.w16(c, E.COL_PLANET, planet)
    w.g.colonies.w8(c, E.COL_POP, pop)
    w.g.planets.w16(planet, E.PL_COLONY, c)
    w.g.planets.w8(planet, E.PL_STAR, 0)


class Score(unittest.TestCase):
    def test_parts_and_total(self):
        w = make()
        pl = w.g.players
        for i in range(10):
            pl.w8(0, E.P_AREAS + i, 3)        # ten finished areas -> 30
        pl.w8(0, E.P_FLAGS_8, 1)
        pl.w8(0, E.P_FLAGS_8 + 3, 2)          # two flag bytes -> 10
        pl.w8(0, E.P_ANTARES, 1)
        pl.w8(0, E.P_COUNCIL, 1)
        pl.w16(0, E.P_CAPTURED, 9)            # 9 x 2 / (size + 1 = 2) = 9
        pl.w16(0, E.P_CONQUERED + 2, 35050)   # one empire eliminated -> 50
        colony(w, 0, 0, 0, 12)
        colony(w, 1, 1, 0, 8)
        colony(w, 2, 2, 1, 99)
        for i in range(2):
            w.g.planets.w16(i, E.PL_COLONY, i)
        p = E.final_score(w, 0)
        self.assertEqual((p["tech"], p["antares"], p["council"], p["captured"], p["conquest"], p["people"]),
                         (40, 250, 100, 9, 50, 20))
        # time part: ((1 + 1) x 20 + 80) x 3 empires - 100 turns = 260
        self.assertEqual(p["time"], 260)
        self.assertEqual(p["total"], 40 + 250 + 100 + 9 + 50 + 20 + 260)
        self.assertEqual(p["percent"], 100 + 10 * 10)          # no picks: the whole budget is left
        self.assertEqual(p["score"], (p["total"] * 200 + 0x32) // 100)

    def test_no_people_no_time_part(self):
        w = make()
        p = E.final_score(w, 1)
        self.assertEqual((p["people"], p["time"]), (0, 0))

    def test_race_modifier_costs(self):
        w = make()
        rec = bytearray(64)
        rec[3 * 0 + 1] = 4                    # first pick code, second column costs 4
        rec[E.COST_TOTAL_AT + 0] = 1          # entry 9 (first byte halved) = 0 costs 1
        w.race_costs = bytes(rec)
        pl = w.g.players
        picks = bytearray(31)
        picks[1] = E.PICK_CODES[0][1] & 0xFF
        pl.data[pl.off(0, E.P_PICKS):pl.off(0, E.P_PICKS) + 31] = picks
        self.assertEqual(E.race_modifier(w, 0), 100 + 10 * (10 - 4 - 1))
        pl.w8(0, E.P_TECH_FLAG, 3)
        self.assertEqual(E.race_modifier(w, 0), 100 + 10 * (10 - 4 - 1 + 4))
        rec[1] = 120                          # overspent: no bonus, the floor is 100
        w.race_costs = bytes(rec)
        pl.w8(0, E.P_TECH_FLAG, 0)
        self.assertEqual(E.race_modifier(w, 0), 100)

    def test_flag_pick_split(self):
        picks = bytearray(31)
        picks[15] = 0xFF
        a = E.pick_flags(bytes(picks))
        self.assertEqual((a[15], a[16]), (0, 1))
        picks[15] = 1
        a = E.pick_flags(bytes(picks))
        self.assertEqual((a[15], a[16]), (1, 0))
        picks[16] = 1                          # byte 16 lands in word 17
        self.assertEqual(E.pick_flags(bytes(picks))[17], 1)


class Marks(unittest.TestCase):
    def setUp(self):
        self.w = make(n=3, stars=2)
        g = self.w.g
        g.stars.w16(0, E.STAR_ORBIT, 0)
        g.stars.w16(0, E.STAR_ORBIT + 2, 1)
        for j in range(2, 5):
            g.stars.w16(0, E.STAR_ORBIT + 2 * j, 0xFFFF)
        for j in range(5):
            g.stars.w16(1, E.STAR_ORBIT + 2 * j, 0xFFFF)
        for p in range(X.PLANET_SLOTS):
            g.planets.w16(p, E.PL_COLONY, 0xFFFF)
        colony(self.w, 0, 0, 2, 5)
        colony(self.w, 1, 1, 2, 5)

    def test_foreign_colonies_need_contact(self):
        w = self.w
        self.assertEqual(E.star_mark(w, 0), -1)               # no contact with empire 2
        w.g.players.w8(0, E.P_CONTACT + 2, 1)
        self.assertEqual(E.star_mark(w, 0), 2)
        w.g.players.w8(0, E.P_CONTACT + 2, 0)
        w.g.players.w8(0, E.P_SEE_ALL, 1)                     # the see-all flag shows everybody
        self.assertEqual(E.star_mark(w, 0), 2)
        self.assertEqual(E.star_mark(w, 1), -1)

    def test_current_empire_wins_and_ties_go_low(self):
        w = self.w
        w.g.players.w8(0, E.P_SEE_ALL, 1)
        colony(w, 2, 2, 1, 1)
        w.g.stars.w16(0, E.STAR_ORBIT + 4, 2)
        self.assertEqual(E.star_mark(w, 0), 2)                # two colonies beat one
        colony(w, 3, 3, 0, 1)
        w.g.stars.w16(0, E.STAR_ORBIT + 6, 3)
        self.assertEqual(E.star_mark(w, 0), 0)                # the current empire, whatever the counts
        E.ship_icons_update(w)
        self.assertEqual((w.g.stars.u8(0, E.STAR_MARK), w.g.stars.u8(1, E.STAR_MARK)), (0, 0xFF))
        self.assertEqual(E.marked_stars(w), 1)


class Bodies(unittest.TestCase):
    def test_eliminate(self):
        w = make(n=3, colonies=2, ships=2)
        g = w.g
        colony(w, 0, 0, 1, 5)
        g.colonies.w8(0, E.COL_FLAG6, 1)
        colony(w, 1, 1, 1, 5)
        g.ships.w8(1, E.SH_OWNER, 1)
        g.ships.w8(0, E.SH_OWNER, 2)
        g.leaders.w8(4, E.LD_OWNER, 1)
        g.leaders.w8(4, E.LD_KIND, 0)
        g.leaders.w16(4, E.LD_REF, 1)
        g.leaders.w8(4, E.LD_STATE, 1)
        g.ships.w16(1, E.SH_LEADER, 4)
        g.players.w8(1, E.P_KILLER, 0)
        g.players.w8(0, E.P_SPIES + 1, 5)
        g.players.w8(1, E.P_TREATY + 0, 3)
        E.empire_eliminate(w, 1)
        self.assertEqual(g.players.u8(1, E.P_ELIM), 1)
        self.assertEqual(w.effects[0], ("colony_destroy", 0, -1))
        self.assertIn(("ship_remove", 1), w.effects)
        self.assertEqual((g.leaders.u8(4, E.LD_STATE), g.leaders.u8(4, E.LD_OWNER), g.ships.u16(1, E.SH_LEADER)), (0xFE, 0xFF, 0xFFFF))
        self.assertEqual(g.players.u8(0, E.P_SPIES + 1), 0)
        self.assertEqual(g.players.u8(0, E.P_SPIES + 0), 5)   # the spies came home
        self.assertEqual(g.players.u8(1, E.P_TREATY + 0), 0)
        self.assertEqual(g.players.u16(0, E.P_CONQUERED + 2), 35100)   # empire 0 killed it

    def test_absorb_adds_treasury_and_clears_master(self):
        w = make(n=3, colonies=1, ships=1)
        g = w.g
        g.players.w8(1, E.P_MASTER, 0)
        g.players.w16(1, E.P_TOTAL_A, 7)
        g.players.w16(0, E.P_TOTAL_A, 5)
        g.players.data[g.players.off(1, E.P_TREASURY):g.players.off(1, E.P_TREASURY) + 4] = (1000).to_bytes(4, "little")
        g.players.data[g.players.off(0, E.P_TREASURY):g.players.off(0, E.P_TREASURY) + 4] = (50).to_bytes(4, "little")
        g.players.w8(1, E.P_SPIES + 2, 40)
        g.players.w8(0, E.P_SPIES, 40)
        g.ships.w8(0, E.SH_OWNER, 1)
        g.players.w8(1, E.P_TECH_STATE + 5, 3)
        E.absorb_empire(w, 1, 0)
        self.assertEqual(g.ships.u8(0, E.SH_OWNER), 0)
        self.assertEqual(g.players.u16(0, E.P_TOTAL_A), 12)
        self.assertEqual(g.players.u32(0, E.P_TREASURY), 1050)
        self.assertEqual(g.players.u8(0, E.P_SPIES) & 0x3F, 63)          # 40 + 40 capped
        self.assertEqual(g.players.u8(1, E.P_MASTER), 0xFF)
        self.assertEqual(g.players.u8(1, E.P_ELIM), 1)
        self.assertIn(("gain_tech", 0, 5), w.effects)

    def test_handover(self):
        w = make(n=3, stars=1)
        g = w.g
        for j in range(5):
            g.stars.w16(0, E.STAR_ORBIT + 2 * j, 0xFFFF)
        g.stars.w16(0, E.STAR_ORBIT, 0)
        colony(w, 0, 0, 1, 3)
        g.stars.w8(0, E.STAR_MASK, 0b010)
        g.stars.w8(0, E.STAR_HAND + 1, 2)
        g.stars.w8(0, E.STAR_LEADER + 1, 9)
        E.star_handover(w, 0, 1, 2)
        self.assertEqual(g.stars.u8(0, E.STAR_MASK), 0b100)
        self.assertEqual(g.stars.u8(0, E.STAR_PRESENT) & 4, 4)
        self.assertEqual(g.stars.u8(0, E.STAR_HAND + 1), 0xFF)
        self.assertEqual(g.stars.u8(0, E.STAR_LEADER + 1), 0xFF)
        self.assertEqual(w.effects, [("colony_transfer", 0, 2), ("star_refresh", 0), ("leader_to_pool", 9)])


if __name__ == "__main__":
    unittest.main()
