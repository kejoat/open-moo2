# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the ground fight model (original/tools/ground.py and the boarding / raid methods of combat.py) with
made-up numbers (no game data). The byte-exact comparison with the original routines is
original/tools/oracle/check_ground.py; the last test runs a short version of it when the oracle venv (Unicorn) and
the owner's 1.31 EXE are present.
Run: py -3 -I -m unittest discover original/tools/tests
"""
import random
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import combat as C  # noqa: E402
import ground as G  # noqa: E402


def rules():
    """Small rule tables for the tests."""
    r = G.GroundRules()
    r.armour_a[0], r.armour_b[0] = 4, 1
    r.rifle_a[0], r.rifle_b[0] = 3, 2
    r.shield_a[0], r.shield_b[0] = 1, 0
    r.other_armour_a = r.other_rifle_a = r.other_shield_a = 5
    return r


class Setup(unittest.TestCase):
    def test_other_side_block(self):
        b = G.troop_block(rules(), bytes(8 * 0xEA9), 9, 0)
        self.assertEqual(list(b[:5]), [10, 10, 1, 10, 1])
        self.assertEqual(b[5], 5)
        self.assertEqual(b[0xF], (0 * 2 - 4) & 0xFF)       # level 0: 2 x level - 4

    def test_player_block_defaults(self):
        r = rules()
        r.level = 7
        b = G.troop_block(r, bytes(8 * 0xEA9), 2, 0)       # no technology known: item 0 of each table
        self.assertEqual((b[5], b[6], b[9], b[0xA], b[7], b[8]), (4, 1, 3, 2, 1, 0))
        self.assertEqual(b[0xF], 5)                        # level - 2 for a player not marked 0x64

    def test_board_setup_layout(self):
        a, b = G.board_setup(rules(), bytes(8 * 0xEA9), 0, 5, 7, 1, 3, 2)
        self.assertEqual(G._w(a, 0), 0)
        self.assertEqual(G._w(a, 0xC), 5)
        self.assertEqual(G._w(b, 0xC), 3)
        self.assertEqual(G._w(a, 0x22), 1)
        self.assertEqual(G._w(a, 0x34), 7)
        self.assertEqual(a[0x16], 1)                       # class 0 is empty: the pointer moves to class 1
        self.assertEqual(a[0x18:0x1A], b"\xff\xff")


class Round(unittest.TestCase):
    def fixed(self, *values):
        """A generator that returns the given values."""
        vals = list(values)
        return lambda n: vals.pop(0)

    def test_lower_total_takes_the_hit_tie_hits_both(self):
        a, b = G.board_setup(rules(), bytes(8 * 0xEA9), 0, 4, 0, 1, 4, 0)
        a[0x13] = b[0x13] = 9                              # a unit survives many hits: only the counters move
        G._set_w(a, 4, 10)
        G._set_w(b, 4, 50)
        G.round_(self.fixed(1, 1), a, b)                   # A's total is lower: only A takes the hit
        self.assertEqual((a[0x17], b[0x17]), (1, 0))
        a, b = G.board_setup(rules(), bytes(8 * 0xEA9), 0, 4, 0, 1, 4, 0)
        a[0x13] = b[0x13] = 9
        G._set_w(a, 4, 100)
        G._set_w(b, 4, 100)
        G.round_(self.fixed(30, 30), a, b)
        self.assertEqual((a[0x17], b[0x17]), (1, 1))
        self.assertEqual((a[0x19], b[0x19]), (0xFF, 0xFF))

    def test_unit_dies_after_its_hit_points(self):
        a, b = G.board_setup(rules(), bytes(8 * 0xEA9), 0, 2, 0, 1, 2, 0)
        a[0x13] = 1                                        # one hit point per unit
        G._set_w(a, 4, 0)
        G._set_w(b, 4, 500)
        G.round_(self.fixed(1, 1), a, b)
        self.assertEqual(a[0x19], 1)                       # class 1 lost a unit
        self.assertEqual(G._w(a, 0xC), 1)


class Boarding(unittest.TestCase):
    def ships(self):
        """A battle with two sides of ships."""
        b = C.Battle(3, rng=None)
        b.ground_rules = rules()
        b.ships[1].owner, b.ships[2].owner = 0, 1
        b.ships[1].leader = b.ships[2].leader = -1
        return b

    def test_same_owner_does_nothing(self):
        b = self.ships()
        b.ships[2].owner = 0
        b.ships[2].marines = 5
        b.resolve_capture(1, 2, 3, 0, 0)
        self.assertEqual(b.ships[2].marines, 5)

    def test_no_boarders_keep_the_marines(self):
        b = self.ships()
        b.ships[2].marines = 5
        b.resolve_capture(1, 2, 0, 0, 0)
        self.assertEqual(b.ships[2].marines, 5)

    def test_won_boarding_hands_the_ship_over(self):
        b = self.ships()
        b.ships[2].marines = 0
        took = []
        b.take_ship = lambda t, x, y, flag: took.append((t, x, y))
        b.resolve_capture(1, 2, 4, 7, 9)
        self.assertEqual(took, [(2, 7, 9)])
        self.assertEqual(b.ships[2].marines, 4)

    def test_raid_same_owner(self):
        b = self.ships()
        b.ships[2].owner = 0
        self.assertEqual(b.resolve_raid(1, 2, 6), 6)


class OracleCheck(unittest.TestCase):
    def test_against_original(self):
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest("Unicorn not installed (oracle venv)")
        from oracle import check_combat, check_ground
        exe = check_combat.default_exe()
        if not exe.is_file():
            self.skipTest("1.31 EXE not installed")
        for name, (kind, fn) in check_ground.CHECKS.items():
            env = check_ground.Ground(str(exe)) if kind == "g" else check_combat.World(str(exe))
            total, bad = fn(env, 30, random.Random(name), False)
            self.assertEqual(bad, [], name)


if __name__ == "__main__":
    unittest.main()
