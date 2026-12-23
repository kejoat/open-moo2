# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the ported combat helper routines (original/tools/combat_callees.py) with made-up table numbers (no game
data). The byte-exact comparison with the original code is original/tools/oracle/check_callees.py; the last test runs a
short version of it when the oracle venv (Unicorn) and the owner's 1.31 EXE are present.
Run: py -3 -I -m unittest discover original/tools/tests
"""
import random
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(TOOLS.parent))
import combat_callees as X  # noqa: E402


def tables():
    """Small technology tables for the tests."""
    t = X.TechTables()
    t.weapon_tech = list(range(100, 140))
    t.weapon_kind = [0] * 10 + [1] * 10 + [3] * 10 + [4] * 10
    t.weapon_max = list(range(1, 41))
    t.weapon_rank = list(range(1, 41))
    t.shield_tech = [0, 10, 11, 12, 13, 14]
    t.drive_tech = [0, 20, 21, 22, 23, 24, 25]
    t.computer_tech = [0, 30, 31, 32, 33, 34]
    t.computer_attack = [0, 10, 20, 30, 40, 50]
    t.armour_tech = [0, 0, 40, 41, 42, 43, 44]
    return t


def players(known):
    """Player records with the given known technologies."""
    buf = bytearray(8 * X.PLAYER_REC)
    for p, techs in known.items():
        for t in techs:
            buf[p * X.PLAYER_REC + X.TECH_KNOWN + t] = 3
    return buf


class Tech(unittest.TestCase):
    def test_best_beam_is_the_strongest_known(self):
        look = X.TechLookups(tables(), players({0: [100, 105, 103]}))
        self.assertEqual(look.beam(0), 5)
        self.assertEqual(look.beam(1), 3)             # nothing known: the default weapon

    def test_monsters_have_fixed_answers(self):
        look = X.TechLookups(tables(), players({}))
        self.assertEqual((look.beam(8), look.missile(9), look.bomb(8), look.shield(8), look.drive(9)), (0xB, 0x14, 0x18, 7, 4))

    def test_computer_attack_adds_the_race_bonus(self):
        buf = players({2: [31, 32]})
        buf[2 * X.PLAYER_REC + X.COMPUTER_BONUS] = 0xFB      # -5
        self.assertEqual(X.TechLookups(tables(), buf).attack(2), 30 - 5)

    def test_hull_special_skips_the_big_weapons_on_small_hulls(self):
        look = X.TechLookups(tables(), players({0: [130, 135, 137]}))
        self.assertEqual(look.hull_special(0, 0), 35)        # 37 (0x25) is skipped on a small hull
        t = tables()
        t.weapon_rank[0x25] = 99
        look = X.TechLookups(t, players({0: [100 + 0x25, 130]}))
        self.assertEqual(look.hull_special(0, 3), 30)       # weapon 0x25 needs a hull above class 3
        self.assertEqual(look.hull_special(0, 4), 0x25)


class Small(unittest.TestCase):
    def test_monster_structure(self):
        self.assertEqual((X.monster_structure(10, 0), X.monster_structure(10, 1), X.monster_structure(14, 1)), (400, 750, 1500))
        self.assertIsNone(X.monster_structure(15, 0))

    def test_antaran_counters_never_go_below_zero(self):
        c = X.AntaranCounters()
        c.defence_lost(2)
        c.offence_lost(2)
        self.assertEqual((c.a[2], c.b[2], c.c[2]), (0, 0, 0))
        c.b[2] = 3
        c.a[2] = 4
        c.defence_lost(2)
        self.assertEqual((c.a[2], c.b[2]), (4, 2))        # one offence unit changes into a defence unit

    def test_removing_a_ship_returns_its_officer_to_the_pool(self):
        leaders, ships, stars = bytearray(0x43 * 0x3B), bytearray(12 * 0x81), bytearray(4 * 0x71)
        L = 5 * 0x3B
        leaders[L + 0x35:L + 0x37] = (3).to_bytes(2, "little")
        leaders[L + 0x37] = 2
        ships[3 * 0x81 + 0x74:3 * 0x81 + 0x76] = (5).to_bytes(2, "little")
        X.remove_campaign_ship(leaders, ships, stars, 3)
        self.assertEqual(leaders[L + 0x35:L + 0x37], b"\xff\xff")
        self.assertEqual(ships[3 * 0x81 + 0x74:3 * 0x81 + 0x76], b"\xff\xff")
        self.assertEqual((ships[3 * 0x81 + 0x64], ships[3 * 0x81 + 0x65:3 * 0x81 + 0x67]), (5, b"\xff\xff"))

    def test_governor_removal_clears_the_star_slot_and_updates_the_colony(self):
        leaders, ships, stars = bytearray(0x43 * 0x3B), bytearray(12 * 0x81), bytearray(4 * 0x71)
        L = 1 * 0x3B
        leaders[L + 0x23], leaders[L + 0x3A] = 1, 2
        leaders[L + 0x35:L + 0x37] = (3).to_bytes(2, "little")
        calls = []
        X.officer_remove(leaders, ships, stars, 1, calls.append)
        self.assertEqual((stars[3 * 0x71 + 2 + 0x42], leaders[L + 0x39], calls), (0xFF, 0xFE, [2]))

    def test_net_presence_reads_one_bit(self):
        rec = bytearray(0x71)
        rec[0x3F] = 0b100
        self.assertEqual([X.net_present(rec, p) for p in range(4)], [0, 0, 1, 0])


class OracleCheck(unittest.TestCase):
    def test_against_original(self):
        try:
            import unicorn  # noqa: F401
        except ImportError:
            self.skipTest("Unicorn not installed (oracle venv)")
        from oracle import check_callees, check_combat
        exe = check_combat.default_exe()
        if not exe.is_file():
            self.skipTest("1.31 EXE not installed")
        for name, fn in check_callees.CHECKS.items():
            w = check_combat.World(str(exe))
            w.stars = w.o.alloc(check_callees.N_STARS * X.STAR_REC)
            self.assertEqual(fn(w, 20, random.Random(name))[1], [], name)


if __name__ == "__main__":
    unittest.main()
