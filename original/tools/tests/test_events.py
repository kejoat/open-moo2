# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the event model (issue #109): hand-computed cases of the rules in docs/re/events.md.

The model is checked against the original's routines by original/tools/oracle/check_events.py (needs the owner's
installed game); these tests only restate the rules with a small synthetic galaxy.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import events as EV  # noqa: E402
from economy import Game, Table  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


def make(players=3, colonies=3, stars=8):
    """A small synthetic game."""
    def tab(size, n):
        return Table(bytearray(size * n), size, n)

    g = Game(tab(0x169, 250), tab(0x11, 360), tab(0x71, 72), tab(0x3B, 67), tab(0xEA9, 8), tab(9, 36), tab(0x81, 500),
             colonies, players, 0, 0)
    w = EV.Ev(g)
    w.num_stars = stars
    for p in range(players):
        g.players.w16(p, EV.P_POP, 100 * (p + 1))
    for c in range(colonies):          # colony c on planet c of star c, owner c % players
        g.colonies.w8(c, EV.COL_OWNER, c % players)
        g.colonies.w16(c, EV.COL_PLANET, c)
        g.planets.w16(c, EV.PL_COLONY, c)
        g.planets.w8(c, EV.PL_STAR, c)
        g.stars.w16(c, EV.STAR_ORBIT, c)
        for k in range(1, 5):
            g.stars.w16(c, EV.STAR_ORBIT + 2 * k, 0xFFFF)
    EV.reset_slots(w)
    w.stardate = 35100
    return w


def put(w, kind, state, subject=0xFF, timer=0xFF, target=0xFFFF, a=0xFFFF, b=0xFFFF):
    """Sets fields of a test record."""
    ev = w.g.events
    ev.w8(kind, 0, subject)
    ev.w8(kind, 1, state)
    ev.w8(kind, 2, timer)
    ev.w16(kind, 3, target)
    ev.w16(kind, 5, a)
    ev.w16(kind, 7, b)


class Slots(unittest.TestCase):
    def test_empty_record(self):
        w = make()
        self.assertEqual(bytes(w.g.events.data[:9]).hex(), "ff0000ffffffffffff")

    def test_periodic_reset_only_when_full_and_on_a_multiple_of_20(self):
        w = make()
        for k in range(EV.KINDS):
            put(w, k, 3)
        w.stardate = 35100
        EV.periodic_reset(w)
        self.assertEqual(w.st(5), 0)
        put(w, 5, 3)
        w.stardate = 35101
        EV.periodic_reset(w)
        self.assertEqual(w.st(5), 3)
        w.stardate = 35120
        put(w, 6, 0)
        EV.periodic_reset(w)
        self.assertEqual(w.st(5), 3)

    def test_state_machine_per_turn(self):
        w = make()
        put(w, 28, 5)
        put(w, 29, 4)
        put(w, 6, 1, subject=0, target=50)
        w.g.players.data[w.g.players.off(0, EV.P_TREASURY):w.g.players.off(0, EV.P_TREASURY) + 4] = (1000).to_bytes(4, "little")
        EV.turn_effects(w)
        self.assertEqual(w.st(28), 3)         # finished news -> finished
        self.assertEqual(w.st(29), 5)         # message-only kinds: running -> announcement due again
        self.assertEqual(w.st(6), 5)          # gift kind: effect run, announcement due
        self.assertEqual(EV.p_i32(w, 0, EV.P_TREASURY), 1050)

    def test_monster_slot_19_news_becomes_finished(self):
        w = make()
        put(w, 19, 4, target=1)
        EV.turn_effects(w)
        self.assertEqual(w.st(19), 3)


class Effects(unittest.TestCase):
    def test_richness_changes_are_capped(self):
        w = make()
        w.g.planets.w8(1, EV.PL_RICH, 1)
        put(w, 11, 1, subject=0, target=1)
        put(w, 12, 1, subject=0, target=2)
        w.g.planets.w8(2, EV.PL_RICH, 3)
        EV.turn_effects(w)
        self.assertEqual(w.g.planets.u8(1, EV.PL_RICH), 0)
        self.assertEqual(w.g.planets.u8(2, EV.PL_RICH), 4)
        self.assertIn(("recalc", 1), w.effects)

    def test_research_gift_is_capped_by_the_stock(self):
        w = make()
        EV.p_w32(w, 0, EV.P_RESEARCH_ACC, 30)
        put(w, 3, 1, subject=0)
        EV.turn_effects(w)
        self.assertEqual(w.g.events.i16(3, 3), 30)
        self.assertEqual(EV.p_i32(w, 0, EV.P_RESEARCH_ACC), 0)

    def test_boom_runs_up_to_20_turns_and_waits_one_turn_when_new(self):
        w = make()
        put(w, 17, 1, subject=0, timer=0, target=0)
        w.rng = Moo2Rng(5)
        EV.turn_effects(w)
        self.assertEqual(w.st(17), 6)         # new this turn: no effect yet, timer untouched
        self.assertEqual(w.timer(17), 0)
        w.rng = Moo2Rng(5)
        EV.turn_effects(w)
        self.assertEqual(w.st(17), 2)
        self.assertEqual(w.timer(17), 1)
        self.assertEqual(w.effects.count(("recalc", 0)), 1)
        put(w, 17, 2, subject=0, timer=21, target=0)
        EV.turn_effects(w)
        self.assertEqual(w.st(17), 5)

    def test_pirate_strength_scales_with_difficulty(self):
        w = make()
        w.g.stars.w8(0, EV.STAR_MASK, 1)
        w.g.players.w16(0, EV.P_STRENGTH, 100)
        got = []
        for d in range(6):
            w.difficulty = d
            got.append(EV.pirate_strength(w, 0))
        self.assertEqual(got, [20, 40, 60, 100, 80, 100])
        w.g.players.w16(0, EV.P_STRENGTH, 4)
        w.difficulty = 3
        self.assertEqual(EV.pirate_strength(w, 0), 0)      # below 5 counts as nothing

    def test_colony_gone_ends_its_events(self):
        w = make()
        put(w, 16, 2, subject=0, target=1)
        put(w, 25, 2, subject=0, target=1)
        w.g.stars.w8(1, EV.STAR_MASK, 2)
        EV.clear_events_of_colony(w, 1)
        self.assertEqual((w.st(16), w.subj(16)), (3, 0xFF))
        self.assertEqual((w.st(25), w.subj(25)), (3, 0xFF))   # only one empire sees the star


class Creation(unittest.TestCase):
    def test_chance_scales_by_difficulty_and_waits_for_the_delay(self):
        w = make()
        w.last_event = w.stardate - 300
        w.delay = 5
        got = []
        for d in range(5):
            w.difficulty = d
            got.append(EV.trigger_chance(w))
        self.assertEqual(got, [150, 200, 225, 240, 250])
        w.delay = 2
        self.assertEqual(EV.trigger_chance(w), 0)
        self.assertEqual(w.delay, 3)

    def test_event_luck_divisor(self):
        w = make()
        got = []
        for ev in (1, 0):
            for inv in (0, 1):
                w.opt_events, w.opt_invaders = ev, inv
                got.append(EV.event_luck_divisor(w))
        self.assertEqual(got, [6, 8, 10, 12])

    def test_bad_events_spare_empires_that_already_suffer_one(self):
        w = make()
        put(w, 2, 2, subject=1)                     # a running bad event on empire 1
        self.assertTrue(EV.player_has_bad_event(w, 1))
        self.assertFalse(EV.player_has_bad_event(w, 0))
        put(w, 0, 2, subject=0)                     # good kinds do not count
        self.assertFalse(EV.player_has_bad_event(w, 0))

    def test_victim_of_a_bad_event_is_never_the_smallest_empire(self):
        w = make(players=3)
        seen = set()
        for seed in range(1, 60):
            w.rng = Moo2Rng(seed)
            seen.add(EV.pick_victim(w, 0))
        self.assertEqual(seen, {1, 2})              # empire 0 has the smallest population

    def test_monster_event_sets_kind_by_monster_type(self):
        w = make()
        EV.monster_event(w, 12, 5, 2)
        self.assertEqual((w.st(21), w.tgt(21), w.subj(21)), (4, 5, 2))
        EV.monster_event(w, 12, -1, -1)
        self.assertEqual(w.timer(21), 0x14)


if __name__ == "__main__":
    unittest.main()
