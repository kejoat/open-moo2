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


if __name__ == "__main__":
    unittest.main()
