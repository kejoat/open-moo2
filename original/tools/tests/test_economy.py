# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of the economy model (synthetic saves only, no game data). The exact checks against the original are
oracle/check_economy.py (needs the installed game) and `economy.py SAVE...` on real saves."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import economy as E  # noqa: E402


def synthetic(pops, *, base_food=2, minerals=2, size=2, ptype=8, gov=3, queue=5, tax=0, buildings=(9,),
              kind=100, difficulty=0):
    """One empire with one colony (planet 0 at star 0) and the given pop_job words; the colony is the capital."""
    b = bytearray(E.SAVE_SIZE)
    struct.pack_into("<H", b, E.COUNT_COLONIES, 1)
    struct.pack_into("<H", b, E.COUNT_PLAYERS, 1)
    b[E.DIFFICULTY_OFF] = difficulty
    for c in range(1, E.COLONY_SLOTS):
        b[E.COLONY_OFF + c * E.COLONY_SIZE] = 0xFF
    co, pl, st, po = E.COLONY_OFF, E.PLANET_OFF, E.STAR_OFF, E.PLAYER_OFF
    b[co + 0x0A] = len(pops)
    for k, v in enumerate(pops):
        struct.pack_into("<I", b, co + 0x0C + 4 * k, v)
    struct.pack_into("<H", b, co + 0x115, queue)
    for bid in buildings:
        b[co + 0x136 + bid] = 1
    b[pl + 5], b[pl + 6], b[pl + 8], b[pl + 0x0A], b[pl + 0x0B] = size, 1, ptype, minerals, base_food
    for r in range(8):
        b[st + 0x42 + r] = 0xFF            # no colony leaders
    for lid in range(E.LEADER_SLOTS):
        b[E.LEADER_OFF + lid * E.LEADER_SIZE + 0x3A] = 0xFF
    b[po + E.P_KIND] = kind
    b[po + E.P_GOVERNMENT] = gov
    b[po + E.P_TAX_PERCENT] = tax
    struct.pack_into("<h", b, po + E.P_CAPITAL_PLANET, 0)
    return E.Game.from_save(bytes(b))


FARMER, WORKER, SCIENTIST = 0x0200, 0x0280, 0x0300    # pop_job words of race 0 (byte 1 bit 1 = working)


class Helpers(unittest.TestCase):
    def test_tdiv_truncates_toward_zero(self):
        self.assertEqual([E.tdiv(7, 2), E.tdiv(-7, 2), E.tdiv(7, -2), E.tdiv(-7, -2)], [3, -3, -3, 3])

    def test_isqrt(self):
        self.assertEqual([E.int_sqrt(x) for x in (0, 1, 3, 4, 65535, 65536, 10 ** 8)], [0, 1, 1, 2, 255, 256, 10000])
        self.assertEqual(E.int_sqrt(0xFFFFFFFF), 0xFFFF)

    def test_leader_level_steps(self):
        self.assertEqual([E.leader_level(e, False) for e in (0, 59, 60, 150, 300, 500, 1000)], [0, 0, 1, 2, 3, 4, 4])
        self.assertEqual(E.leader_level(1000, True), 5)

    def test_rejects_other_sizes(self):
        with self.assertRaises(ValueError):
            E.Game.from_save(b"\0" * 1000)


class ColonyStep(unittest.TestCase):
    def test_plain_colony(self):
        # 4 farmers x 2 food, 2 workers x 3 industry, 2 scientists x 3 research, 8 tax payers x 4 / 4 BC
        g = synthetic([FARMER] * 4 + [WORKER] * 2 + [SCIENTIST] * 2)
        E.colony_pass(g, 0)
        v = E.colony_values(g, 0)
        self.assertEqual((v["food"], v["industry"], v["research"], v["bc"]), (8, 6, 6, 8))
        self.assertEqual((v["food_upkeep"], v["pollution"], v["morale"]), (8, 0, 0))

    def test_trade_goods_and_tax(self):
        g = synthetic([WORKER] * 10, queue=0xFFFE, tax=20, minerals=0, size=4)
        E.colony_pass(g, 0)
        v = E.colony_values(g, 0)
        # 10 industry (no pollution at tolerance 10), 20 % tax = 2 BC taken from industry, 8 left: trade goods
        # (8 + 1) / 2 = 4, 10 pops pay (10 x 4 + 2) / 4 = 10
        self.assertEqual((v["tax_bc"], v["industry"], v["bc"]), (2, 8, 10 + 4 + 2))

    def test_pollution_above_tolerance(self):
        g = synthetic([WORKER] * 8, minerals=4, size=0)
        E.colony_pass(g, 0)
        v = E.colony_values(g, 0)
        # 8 workers x 8 = 64 industry, tolerance 2 (tiny): (64 - 2 + 1) / 2 = 31 lost
        self.assertEqual((v["pollution"], v["industry"]), (31, 33))

    def test_no_capital_morale(self):
        g = synthetic([FARMER] * 2, buildings=(), gov=0)
        E.colony_pass(g, 0)
        self.assertEqual(E.colony_values(g, 0)["morale"], -4 - 10)

    def test_ai_difficulty_bonus_per_pop(self):
        g = synthetic([WORKER] * 2, kind=0, difficulty=4)
        E.colony_pass(g, 0)
        # (2 x (60 + 40) + 10) / 20 = 10 from the workers, then (10 - 6 + 1) / 2 = 2 lost to pollution
        self.assertEqual(E.job_output(g, 0, E.JOB_INDUSTRY), 10)
        self.assertEqual(E.colony_values(g, 0)["industry"], 8)


class Growth(unittest.TestCase):
    def test_growth_and_starvation(self):
        g = synthetic([WORKER] * 4, ptype=8, size=2)      # max pop 12, no farmers: 4 pops unfed
        E.all_colony_calculations(g)
        # 8 half-food units short -> -25 x 8; growth int_sqrt((12 - 4) x 4 x 2000 / 12) = 73 at 100 %
        self.assertEqual(g.colonies.i16(0, 0xC8), -25 * 8 + 73)

    def test_housing_adds_growth(self):
        g = synthetic([WORKER] * 4, queue=0xFFFD)
        E.all_colony_calculations(g)
        # housing: + (9 industry - 0 upkeep) x 40 / 4 pops = +90 % -> 73 x 190 / 100 = 138
        self.assertEqual(g.colonies.i16(0, 0xC8), -25 * 8 + 138)

    def test_food_shipping_fills_deficit(self):
        g = synthetic([FARMER] * 2 + [WORKER] * 2)
        g.players.w16(0, 0x36, 10)                       # freighter capacity
        E.all_colony_calculations(g)
        self.assertEqual(g.players.i16(0, 0xB0), 0)       # 4 food produced, 4 eaten
        self.assertEqual(g.colonies.i16(0, 0xF3), 0)


class Officers(unittest.TestCase):
    def leader(self, g, lid=1, *, value=100, exp=0, skills=0, owner=0, state=0):
        """A test leader record."""
        ld = g.leaders
        ld.w8(lid, 0x3A, owner)
        ld.w8(lid, 0x39, state)
        ld.w16(lid, 0x32, value)
        ld.w16(lid, 0x24, exp)
        struct.pack_into("<I", ld.data, ld.off(lid, 0x26), skills)

    def test_upkeep_from_hire_value(self):
        g = synthetic([FARMER])
        self.leader(g, value=100, exp=0)              # 100 x (0 + 1) x 10 = 1000 -> (1000 + 99) / 100 = 10 BC
        self.assertEqual(E.officer_cost(g, 0, 1), 1000)
        self.assertEqual(E.officer_upkeep(g, 0, 1), 10)
        self.leader(g, value=100, exp=300)            # level 3: x 4
        self.assertEqual(E.officer_upkeep(g, 0, 1), 40)

    def test_upkeep_is_at_least_one_and_free_leader_costs_nothing(self):
        g = synthetic([FARMER])
        self.leader(g, value=0)
        self.assertEqual(E.officer_upkeep(g, 0, 1), 1)
        self.leader(g, E.LEADER_FREE, value=900)
        self.assertEqual(E.officer_upkeep(g, 0, E.LEADER_FREE), 0)

    def test_skills_and_famous_bonus(self):
        g = synthetic([FARMER])
        self.leader(g, 1, value=100, skills=E.SKILL_COST_DOUBLE)
        self.assertEqual((E.officer_cost(g, 0, 1), E.officer_upkeep(g, 0, 1)), (2000, 0))
        self.leader(g, 1, value=100)
        self.leader(g, 2, value=10, skills=E.SKILL_FAMOUS_A)    # level 0: bonus 60 for the whole empire
        self.assertEqual(E.famous_bonus(g, 0), 60)
        self.assertEqual(E.officer_cost(g, 0, 1), 1000 - 60)
        self.leader(g, 2, value=10, skills=E.SKILL_FAMOUS_A, state=2)   # not employed (state 2): no bonus
        self.assertEqual(E.famous_bonus(g, 0), 0)


class RngHelpers(unittest.TestCase):
    def test_shuffle_uses_one_draw_per_element(self):
        g = synthetic([FARMER])
        g.rng.state = 1234
        ref = E.Moo2Rng(1234)
        values = [10, 11, 12, 13]
        expect = list(values)
        for i in range(4):
            j = ref.rnd(4 - i) + i - 1
            expect[i], expect[j] = expect[j], expect[i]
        E.shuffle(g, values, 4)
        self.assertEqual(values, expect)
        self.assertEqual(g.rng.state, ref.state)

    def test_weighted_choice(self):
        g = synthetic([FARMER])
        self.assertEqual(E.weighted_choice(g, [0, 0, 0]), -1)
        self.assertEqual(g.rng.state, 0)                    # no draw without weight
        self.assertEqual(E.weighted_choice(g, [0, 5, 0]), 1)


class TurnApplication(unittest.TestCase):
    def test_accumulator_makes_a_new_pop_with_a_job(self):
        g = synthetic([FARMER] * 2 + [WORKER], ptype=8, size=2)
        E.all_colony_calculations(g)
        g.colonies.w16(0, 0xB4, 900)
        g.colonies.w16(0, 0xC8, 150)
        g.rng.state = 5
        E.apply_pop_growth(g, 0)
        self.assertEqual(g.colonies.u8(0, 0x0A), 4)
        self.assertEqual(g.colonies.i16(0, 0xB4), 50)       # 900 + 150 - 1000
        word = E.pop_word(g, 0, 3)
        self.assertEqual((word & 0xF, word & E.POP_WORKING != 0), (0, True))

    def test_no_room_caps_the_accumulator(self):
        g = synthetic([FARMER] * 12, ptype=8, size=2)       # max pop 12: full
        g.colonies.w16(0, 0xC8, 500)
        g.colonies.w16(0, 0xB4, 800)
        E.apply_pop_growth(g, 0)
        self.assertEqual((g.colonies.u8(0, 0x0A), g.colonies.i16(0, 0xB4)), (12, 999))

    def test_starvation_kills_a_non_farmer_first(self):
        g = synthetic([FARMER, WORKER, FARMER], ptype=8, size=2)
        g.colonies.w16(0, 0xC8, -1200)
        g.colonies.w16(0, 0xB4, 0)
        g.rng.state = 7
        E.apply_pop_growth(g, 0)
        # -1200: the worker dies (+1000), -200 is still below 0: a farmer dies too (+1000); the last pop is kept
        self.assertEqual(g.colonies.u8(0, 0x0A), 1)
        self.assertEqual(E.pop_word(g, 0, 0) & 0x180, 0)
        self.assertEqual(g.colonies.i16(0, 0xB4), 800)

    def test_assimilation_progress_and_integration(self):
        g = synthetic([FARMER, 0x0601], ptype=8, size=2)     # a flagged pop of race 1 (bit 10) and a farmer
        g.colonies.w8(0, E.O_ASSIMILATION, 3)
        g.colonies.w8(0, E.O_ASSIMILATION_PROGRESS, 230)
        g.players.w8(0, E.P_GOVERNMENT, 1)                   # rate 60
        E.apply_assimilation(g, 0)
        self.assertEqual(g.colonies.u8(0, E.O_ASSIMILATION_PROGRESS), (230 + 60) - 240)
        self.assertEqual(g.colonies.u8(0, E.O_ASSIMILATION), 4)
        self.assertEqual(E.pop_word(g, 0, 1) & E.POP_FLAGGED, 0)

    def test_ground_forces_train_every_fifth_turn(self):
        g = synthetic([FARMER] * 4, buildings=(9, 22))
        for _ in range(5):
            E.produce_ground_military(g, 0)
        self.assertEqual((g.colonies.i16(0, 0x130), g.colonies.u8(0, 0x135)), (1, 0))

    def test_ghost_colony_buildings_vanish_at_one_in_ten(self):
        g = synthetic([], buildings=(9, 22))
        g.rng.state = 99
        ref = E.Moo2Rng(99)
        E.ghost_colony(g, 0)
        draws = [ref.rnd(10) for _ in range(2)]
        self.assertEqual(sum(1 for e in g.effects if e[0] == "remove_building"), draws.count(1))
        self.assertEqual(g.rng.state, ref.state)

    def test_building_completion_takes_the_cost_and_adds_upkeep_to_the_treasury(self):
        g = synthetic([WORKER] * 6, queue=22, buildings=(9,))
        E.all_colony_calculations(g)
        g.colonies.w16(0, E.O_PROGRESS, 100)
        g.colonies.w16(0, E.O_QUEUE1, 0xFFFF)
        t0 = g.players.u32(0, E.P_TREASURY)
        E.apply_production(g, 0)
        self.assertEqual(g.colonies.u16(0, E.O_QUEUE0), 0xFFFF)
        self.assertEqual(g.colonies.u16(0, E.O_BUILT), 22)
        self.assertEqual(g.players.u32(0, E.P_TREASURY), t0 + E.BUILDING_UPKEEP[22])
        self.assertIn(("add_building", 0, 22), g.effects)
        self.assertEqual(g.colonies.i16(0, E.O_PROGRESS), 100 + g.colonies.i16(0, 0xE9) - g.colonies.u8(0, 0xF0) - 60)

    def test_progress_below_cost_is_stored(self):
        g = synthetic([WORKER] * 2, queue=3, buildings=(9,))      # cost 1000
        E.all_colony_calculations(g)
        E.apply_production(g, 0)
        self.assertEqual(g.colonies.u16(0, E.O_QUEUE0), 3)
        self.assertEqual(g.colonies.i16(0, E.O_PROGRESS), g.colonies.i16(0, 0xE9) - g.colonies.u8(0, 0xF0))

    def test_trade_goods_do_not_collect_progress(self):
        g = synthetic([WORKER] * 2, queue=0xFFFE)
        E.all_colony_calculations(g)
        E.apply_production(g, 0)
        self.assertEqual(g.colonies.i16(0, E.O_PROGRESS), 0)


if __name__ == "__main__":
    unittest.main()
