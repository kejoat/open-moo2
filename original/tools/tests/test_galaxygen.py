# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the galaxy generator model (synthetic player data only, no game files)."""
import random
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import galaxygen as G  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


def synthetic_data() -> G.PlayerData:
    """Made-up player data for the generator."""
    names = [f'S{k:03d}'.encode() + b'x' * (k % 7) for k in range(829)]
    widths = {f: ([0] * 32 + [4 + (c % 3) for c in range(32, 256)], 1) for f in range(6)}
    masks = []
    for k in range(12):
        w, h = 40 + k, 36 + k
        pic = bytearray(struct.pack('<HHHHBBBB', w, h, 0, 1, 0, 0, 0, 1)) + bytearray(8)
        pic += bytes(0x10 if (x + y) % 3 else 0 for y in range(h) for x in range(w))
        masks.append(bytes(pic))
    return G.PlayerData(names, widths, (185, 174), masks)


class Helpers(unittest.TestCase):
    def test_c_division(self):
        self.assertEqual(G.c_div(-7, 3), -2)
        self.assertEqual(G.c_div(7, -3), -2)
        self.assertEqual(G.c_mod(-7, 3), -1)
        self.assertEqual(G.c_div(-2, 3), 0)       # a point just left of a nebula maps to column 0

    def test_qsort_sorts_and_is_deterministic(self):
        rnd = random.Random(5)
        for n in (0, 1, 5, 15, 16, 29, 30, 42, 43, 72):
            for in_place in (False, True):
                items = [(rnd.randrange(6), k) for k in range(n)]
                a = list(items)
                G.watcom_qsort(a, lambda x, y: x[0] - y[0], in_place)
                self.assertEqual([x[0] for x in a], sorted(x[0] for x in items))
                b = list(items)
                G.watcom_qsort(b, lambda x, y: x[0] - y[0], in_place)
                self.assertEqual(a, b)

    def test_qsort_is_not_stable(self):
        # the first pass compares elements 3 apart, so equal keys can change their order
        a = [(1, 'a'), (0, 'b'), (1, 'c'), (0, 'd')]
        G.watcom_qsort(a, lambda x, y: x[0] - y[0], False)
        self.assertEqual(a, [(0, 'd'), (0, 'b'), (1, 'c'), (1, 'a')])

    def test_lane_near(self):
        self.assertTrue(G.lane_near(100, 100, 45, 0, 100, 300, 100))
        self.assertFalse(G.lane_near(100, 200, 45, 0, 100, 300, 100))
        self.assertFalse(G.lane_near(400, 100, 45, 0, 100, 300, 100))     # beyond the segment end
        self.assertTrue(G.lane_near(5000, 5000, 45, 0, 0, 10000, 10000))  # long lanes take the halving path

    def test_step_toward(self):
        self.assertEqual(G.step_toward(0, 0, 100, 50, 10), (10, 5))
        self.assertEqual(G.step_toward(0, 0, -20, 100, 10), (-2, 10))

    def test_parsecs_rounds_up(self):
        self.assertEqual(G.Generator.parsecs_xy(0, 0, 30, 0), 1)
        self.assertEqual(G.Generator.parsecs_xy(0, 0, 31, 0), 2)
        self.assertEqual(G.Generator.parsecs_xy(0, 0, 0, 0), 0)

    def test_weighted_choice(self):
        g = G.Generator(G.Settings(1), synthetic_data())
        g.rng = Moo2Rng(0)
        r = Moo2Rng(0).rnd(10)
        expect = 0 if r <= 3 else 1 if r <= 3 else 2
        self.assertEqual(g.weighted([3, 0, 7]), expect)
        self.assertEqual(g.weighted([0, 0]), -1)


class FullRun(unittest.TestCase):
    data = synthetic_data()

    def check_galaxy(self, size: int, players: int, seed: int) -> G.Generator:
        """Generates a galaxy and checks what must always hold."""
        g = G.Generator(G.Settings(seed, size=size, players=players), self.data, trace=True).run()
        n = G.GALAXY[size][0]
        self.assertEqual(g.star_total, n)
        self.assertEqual(g.rng.state, seed)                       # the original reseeds when it is done
        for s in range(n):
            self.assertTrue(0 <= g.x(s) < g.ext_x and 0 <= g.y(s) < g.ext_y, (s, g.x(s), g.y(s)))
            for o in range(5):
                p = g.orbit(s, o)
                if p >= 0:
                    self.assertEqual((g.pget(p, G.P_STAR), g.pget(p, G.P_ORBIT)), (s, o))
                    self.assertIn(g.pget(p, G.P_KIND), (1, 2, 3))
        used = [g.orbit(s, o) for s in range(n) for o in range(5) if g.orbit(s, o) >= 0]
        self.assertEqual(len(used), len(set(used)))
        self.assertTrue(all(p < g.bodies_used for p in used))     # bodies can be orphaned (see the near-planet step)
        self.assertEqual(g.sget(0, G.S_SPECIAL), G.SPECIAL_ORION)
        orion = [p for p in range(g.bodies_used) if g.pget(p, G.P_SPECIAL) == G.SPECIAL_ORION]
        self.assertEqual(len(orion), 1)
        self.assertEqual(g.pget(orion[0], G.P_STAR), 0)
        self.assertEqual(len(g.colonies), players)
        for owner, p in g.colonies:
            self.assertEqual((g.pget(p, G.P_KIND), g.pget(p, G.P_CLIMATE), g.pget(p, G.P_SIZE)), (3, 8, 2))
            self.assertEqual((g.pget(p, G.P_MINERALS), g.pget(p, G.P_GRAVITY)), (2, 1))
        return g

    def test_all_sizes(self):
        for size, players in ((0, 2), (1, 5), (2, 8)):
            with self.subTest(size=size):
                self.check_galaxy(size, players, 0x1234 + size)

    def test_same_seed_same_galaxy(self):
        a = G.Generator(G.Settings(0x11111111), self.data).run()
        b = G.Generator(G.Settings(0x11111111), self.data).run()
        self.assertEqual(a.stars, b.stars)
        self.assertEqual(a.planets, b.planets)

    def test_race_traits(self):
        races = [G.Race(water_dweller=True, large_home=True, minerals=1, artifacts=True, high_g=True), G.Race(), G.Race()]
        g = G.Generator(G.Settings(77, size=0, players=3, races=races), self.data).run()
        owner, p = next(c for c in g.colonies if c[0] == 0)
        self.assertEqual(g.pget(p, G.P_CLIMATE), G.CLIMATE_OCEAN)
        self.assertEqual(g.pget(p, G.P_SIZE), 3)
        self.assertEqual(g.pget(p, G.P_MINERALS), 3)
        self.assertEqual(g.pget(p, G.P_GRAVITY), 2)
        self.assertEqual(g.pget(p, G.P_SPECIAL), G.SPECIAL_ARTIFACTS)


if __name__ == '__main__':
    unittest.main()
