# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the new-game set-up model (rule file and synthetic picks/designs only, no game files).

The vectors marked "recorded" are the leader draws, races, banners and ruler names of two new games of the original 1.31
(fixed seeds 0x13572468 tutor 5 players and 0x11111111 hard 8 players, human race 5, banner 0; numbers only)."""
import random
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import newgame_sim as N  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

RULES = N.read_rules(HERE.parents[2] / "data" / "rules" / "classic-1.31" / "newgame.rules")


def synthetic_picks() -> list:
    """Random race picks."""
    rnd = random.Random(3)
    return [[rnd.choice((0, 0, 1, 2, 3, -1)) for _ in range(31)] for _ in range(13)]


def synthetic_designs(players: int) -> dict:
    """Made-up designs per player."""
    out = {}
    for p in range(players):
        out[p] = [bytes([0x41 + s] + [0] * 15) + bytes([s]) + bytes(range(1, 83)) for s in range(6)]
    return out


class Rules(unittest.TestCase):
    def test_shapes(self):
        self.assertEqual(len(RULES.skill_mask), 54)
        self.assertEqual(len(RULES.skill_kind), 54)
        self.assertEqual(len(RULES.pick_remap), 31)
        self.assertEqual((len(RULES.race_custom), len(RULES.race_custom[0])), (13, 170))
        self.assertEqual((len(RULES.race_extra), len(RULES.race_extra[0])), (13, 50))
        self.assertEqual(RULES.leader_tech_range, 102)

    def test_skill_pairs_have_distinct_masks(self):
        for j in range(0, 54, 2):
            self.assertNotEqual(RULES.skill_mask[j], RULES.skill_mask[j + 1])


class LeaderDraws(unittest.TestCase):
    def test_recorded(self):
        g = Moo2Rng(0x13572468)
        d = N.leader_init_draws(g, RULES)
        self.assertEqual((d.colony_special, d.officer_special, d.tech_a, d.tech_b), ((66632, 262144), (2625, 2), 39, 154))
        self.assertEqual(g.state, 0x83931C91)
        g = Moo2Rng(0x11111111)
        d = N.leader_init_draws(g, RULES)
        self.assertEqual((d.colony_special, d.officer_special, d.tech_a, d.tech_b), ((554, 4096), (4646, 0), 95, 117))
        self.assertEqual(g.state, 0x2605F622)

    def test_kind_zero_is_common(self):
        for seed in range(50):
            spec, com = N.random_skills(Moo2Rng(seed), RULES, 0, 3, False)
            self.assertEqual(spec, 0)
            self.assertNotEqual(com, 0)

    def test_skills_are_distinct_bits_of_the_kind(self):
        for seed in range(100):
            spec, com = N.random_skills(Moo2Rng(seed), RULES, 2, 5, True)
            self.assertLessEqual(bin(spec).count("1") + bin(com).count("1"), 5)

    def test_flag_changes_the_stream(self):
        a, b = Moo2Rng(5), Moo2Rng(5)
        N.random_skills(a, RULES, 1, 5, True)
        N.random_skills(b, RULES, 1, 5, False)
        self.assertNotEqual(a.state, b.state)


class Players(unittest.TestCase):
    def run_game(self, seed, diff, players):
        """One new game with the given settings."""
        g = Moo2Rng(seed)
        N.leader_init_draws(g, RULES)
        pd = N.draw_players(g, RULES, players, 0, 5, 0, diff, synthetic_picks())
        return pd, g.state

    def test_recorded_tutor(self):
        pd, state = self.run_game(0x13572468, 0, 5)
        self.assertEqual([(d.race, d.banner, d.name_index) for d in pd],
                         [(5, 0, -1), (9, 2, 1), (0, 6, 6), (2, 7, 3), (3, 1, 2)])
        self.assertEqual(state, 0x4233EADA)

    def test_recorded_hard(self):
        pd, state = self.run_game(0x11111111, 3, 8)
        self.assertEqual([(d.race, d.banner, d.name_index) for d in pd],
                         [(5, 0, -1), (0, 1, 5), (10, 3, 6), (4, 7, 3), (1, 6, 1), (9, 2, 7), (8, 4, 3), (2, 5, 5)])
        self.assertEqual(state, 0xB4832D82)

    def test_unique_races_and_banners(self):
        for seed in range(40):
            pd, _ = self.run_game(seed, seed % 5, 8)
            self.assertEqual(len({d.race for d in pd}), 8)
            self.assertEqual(len({d.banner for d in pd}), 8)

    def test_customise_only_on_hard_levels(self):
        picks = synthetic_picks()
        for diff in (0, 1, 2):
            g = Moo2Rng(9)
            a, b = bytearray(31), bytearray(31)
            N.customise(g, RULES, 3, diff, a, b)
            self.assertEqual((bytes(a), bytes(b), g.state), (bytes(31), bytes(31), 9))
        g = Moo2Rng(9)
        a, b = bytearray(31), bytearray(31)
        N.customise(g, RULES, 3, 3, a, b)
        self.assertNotEqual(g.state, 9)
        self.assertTrue(any(a) or any(b))
        self.assertEqual(len(picks), 13)

    def test_remap_keeps_zero_and_first_pick(self):
        blk = bytearray([2, 0, 1, 2, 3, 0, 0, 0, 0, 0] + [0] * 21)
        N.remap(RULES, blk)
        self.assertEqual(blk[0], 2)
        self.assertEqual(blk[1], 0)
        self.assertEqual(blk[2], RULES.pick_remap[3 * 2 + 1] & 0xFF)
        self.assertEqual(blk[4], RULES.pick_remap[3 * 4 + 3] & 0xFF)

    def test_negative_control_other_difficulty(self):
        a, _ = self.run_game(0x11111111, 3, 8)
        b, _ = self.run_game(0x11111111, 0, 8)
        self.assertNotEqual([d.race for d in a], [d.race for d in b])


class Fleets(unittest.TestCase):
    def test_advanced_slots(self):
        self.assertEqual(N.advanced_slots(RULES, 9, False), [3, 3, 0])
        self.assertEqual(N.advanced_slots(RULES, 11, False), [3, 3, 2])
        self.assertEqual(N.advanced_slots(RULES, 11, True), [4, 4, 0])
        self.assertEqual(N.advanced_slots(RULES, 2, False), [0, 0])
        self.assertEqual(N.advanced_slots(RULES, 6, False), [2, 2])
        self.assertEqual(N.advanced_slots(RULES, 5, False), [1, 1, 0])
        self.assertEqual(N.advanced_slots(RULES, 1, False), [0])

    def test_ship_record(self):
        d = synthetic_designs(1)[0][0]
        rec = N.ship_record(RULES, d, 3, 7, 1234, 567)
        self.assertEqual(len(rec), 0x81)
        self.assertEqual(rec[:0x5D], d[:0x5D])
        self.assertEqual((rec[0x5D], rec[0x63], rec[0x64]), (3, 3, 0))
        self.assertEqual(rec[0x65:0x67], (7).to_bytes(2, "little"))
        self.assertEqual(rec[0x67:0x69], (1234).to_bytes(2, "little"))
        self.assertEqual(rec[0x69:0x6B], (567).to_bytes(2, "little"))
        self.assertEqual(rec[0x74:0x76], b"\xff\xff")
        self.assertEqual(rec[0x76:], bytes(0x81 - 0x76))

    def homes(self):
        """The home stars of a generated game."""
        return [N.Home(1, 9, 10, 20), N.Home(0, 4, 30, 40), N.Home(2, 12, 50, 60)]

    def test_average_start_in_home_order_before_monsters(self):
        homes = sorted(self.homes(), key=lambda h: h.star)
        out = N.start_ships(RULES, 1, homes, 2, synthetic_designs(3), {}, {})
        self.assertEqual([s for s, _, _ in out], list(range(9)))
        self.assertEqual([rec[0x63] for _, rec, _ in out], [0, 0, 0, 1, 1, 1, 2, 2, 2])
        self.assertEqual([rec[0x10] for _, rec, _ in out[:3]], [0, 0, 5])
        # name numbers count per hull class: the two ships of slot 0 share a hull (here byte 0x10 = slot)
        self.assertEqual([n for _, _, n in out[:3]], [0, 1, 0])

    def test_same_hull_counts_up(self):
        designs = synthetic_designs(1)
        designs[0][5] = designs[0][5][:0x10] + b"\x00" + designs[0][5][0x11:]
        designs[0][0] = designs[0][0][:0x10] + b"\x00" + designs[0][0][0x11:]
        out = N.start_ships(RULES, 1, [N.Home(0, 1, 2, 3)], 0, designs, {}, {})
        self.assertEqual([n for _, _, n in out], [0, 1, 2])

    def test_pre_warp_has_no_ships(self):
        self.assertEqual(N.start_ships(RULES, 0, self.homes(), 0, synthetic_designs(3), {}, {}), [])

    def test_advanced_start_after_monsters_last_empire_first(self):
        cp = {0: 9, 1: 11, 2: 9}
        out = N.start_ships(RULES, 2, self.homes(), 4, synthetic_designs(3), cp, {})
        self.assertEqual([s for s, _, _ in out], list(range(4, 13)))
        self.assertEqual([rec[0x63] for _, rec, _ in out], [2, 2, 2, 1, 1, 1, 0, 0, 0])
        self.assertEqual([rec[0x10] for _, rec, _ in out[:3]], [3, 3, 0])  # budget = lowest points = 9

    def test_treasury(self):
        self.assertEqual(N.start_treasury(RULES, 0), 200)
        self.assertEqual(N.start_treasury(RULES, -2), 0)
        self.assertEqual(N.start_treasury(RULES, 10), 1200)


if __name__ == "__main__":
    unittest.main()
