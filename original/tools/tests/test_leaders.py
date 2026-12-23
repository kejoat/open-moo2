# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the leader model (issue #112): hand-computed cases of the rules in docs/re/leaders.md.

The model is checked against the original's routines by original/tools/oracle/check_leaders.py (needs the owner's
installed game); these tests restate the rules with small synthetic worlds and scripted random numbers.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diplomacy as D  # noqa: E402
import leaders as L  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402


class Script(Moo2Rng):
    """Generator that answers from a list (checks the asked ranges) and records them."""

    def __init__(self, values=(), seed=1):
        super().__init__(seed)
        self.values = list(values)
        self.asked = []

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        self.asked.append(n)
        if self.values:
            v = self.values.pop(0)
            assert 1 <= v <= n, (v, n)
            return v
        return super().rnd(n)


def make(n=3, values=(), stardate=35100):
    """A small synthetic game."""
    t = bytearray(D.SLOTS * D.REC)
    for p in range(n):
        t[p * D.REC + L.O_PENDING_OFFER] = 0xFF
        t[p * D.REC + L.O_CONTROL] = 3
    d = D.Dip(t, n, Script(values))
    leaders = bytearray(L.LEADERS * L.LREC)
    for lid in range(L.LEADERS):
        r = lid * L.LREC
        leaders[r + L.L_STATUS] = 0xFF
        leaders[r + L.L_EMPLOYER] = 0xFF
        leaders[r + L.L_ASSIGNED:r + L.L_ASSIGNED + 2] = b"\xff\xff"
    ships = bytearray(4 * 0x81)
    for i in range(4):
        ships[i * 0x81 + 0x74:i * 0x81 + 0x76] = b"\xff\xff"
    stars = bytearray(4 * 0x71)
    for i in range(4):
        stars[i * 0x71 + 0x42:i * 0x71 + 0x4A] = b"\xff" * 8
    return L.World(d, leaders, ships, stars, 4, stardate)


def put(w, lid, **kw):
    """Sets fields of a test record."""
    offs = dict(kind=L.L_KIND, status=L.L_STATUS, employer=L.L_EMPLOYER, timer=L.L_TIMER)
    for k, v in kw.items():
        if k == "exp":
            w.set_l16(lid, L.L_EXP, v)
        elif k == "skills":
            w.leaders[lid * L.LREC + L.L_SKILLS:lid * L.LREC + L.L_SKILLS + 4] = v.to_bytes(4, "little")
        elif k == "assigned":
            w.set_l16(lid, L.L_ASSIGNED, v & 0xFFFF)
        else:
            w.set_lb(lid, offs[k], v)


class Levels(unittest.TestCase):
    def test_thresholds(self):
        self.assertEqual([L.level_of_exp(e, False) for e in (0, 59, 60, 149, 150, 299, 300, 499, 500, 999, 1000)],
                         [0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 4])
        self.assertEqual(L.level_of_exp(1000, True), 5)
        self.assertEqual(L.level_of_exp(0x8000, True), 0)     # experience is a signed 16-bit value

    def test_experience_grows_and_caps(self):
        w = make()
        put(w, 5, status=0, employer=1, exp=59, kind=0)
        L.experience_pass(w)
        self.assertEqual(w.l16(5, L.L_EXP), 60)
        self.assertEqual(w.lb(5, L.L_LEVEL_CHANGED), 1)       # level 0 -> 1
        put(w, 6, status=1, employer=0, exp=29999, kind=0)
        L.add_experience(w, 0, 6, 5)
        self.assertEqual(w.l16(6, L.L_EXP), 30000)

    def test_colony_leader_level_up_recalculates_its_star(self):
        w = make()
        put(w, 7, status=1, employer=2, exp=149, kind=1, assigned=3)
        L.experience_pass(w)
        self.assertEqual(w.effects, [("recalc_star", 3, 2)])

    def test_release_resets_experience_to_next_level(self):
        w = make()
        put(w, 8, status=0, employer=1, exp=100, kind=0)       # level 1 -> next level starts at 150
        L.release(w, 8)
        self.assertEqual(w.l16(8, L.L_EXP), 150)
        self.assertEqual((w.lb(8, L.L_STATUS), w.lb(8, L.L_EMPLOYER)), (0xFF, 0xFF))


class Offers(unittest.TestCase):
    def test_no_chance_in_first_four_turns(self):
        w = make(stardate=35004)
        self.assertEqual(L.offer_chance(w, 0), 0)

    def test_chance_is_turns_since_last_offer_over_leaders_plus_one(self):
        w = make(stardate=35100)
        self.assertEqual(L.offer_chance(w, 0), 101)            # no earlier offer: 100 turns + 1
        w.set_p16(0, L.O_LAST_HIRE, 35090)
        self.assertEqual(L.offer_chance(w, 0), 11)
        put(w, 3, status=0, employer=0, kind=0)
        self.assertEqual(L.offer_chance(w, 0), 5)               # 11 / (1 + 1), truncated
        w.set_pb(0, L.O_PICK_BIG, 1)
        self.assertEqual(L.offer_chance(w, 0), 8)               # (11 + 5) / 2
        w.set_pb(0, L.O_PICK_SMALL, 1)
        self.assertEqual(L.offer_chance(w, 0), 3)               # (11 + 5 - 10) / 2

    def test_famous_bit_raises_the_chance(self):
        w = make(stardate=35100)
        w.set_p16(0, L.O_LAST_HIRE, 35090)
        put(w, 3, status=0, employer=0, kind=0, skills=L.SKILL_FAMOUS_B, exp=100)   # level 1: (1 + 1) x 15 / 10 = 3
        self.assertEqual(L.offer_chance(w, 0), (11 + 3) // 2)

    def test_pick_range_and_candidates(self):
        w = make(n=3, values=[5], stardate=35100)               # range = 100 / 5 + 10 + 3 = 33; draw 5 -> record 4
        self.assertEqual(L.offer_pick(w, 0), 4)
        self.assertEqual(w.d.rng.asked, [33])

    def test_reserved_records_are_never_picked(self):
        w = make(n=2, values=[0x42, 0x43] + [1] * 3, stardate=35005)   # range = 1 + 10 + 2 = 13 -> clamp not needed
        w.d.rng.values = [3, 1]
        self.assertFalse(L.offer_candidate(w, 0x41))
        self.assertFalse(L.offer_candidate(w, 0x42))
        put(w, 5, employer=1)
        self.assertFalse(L.offer_candidate(w, 5))

    def test_roll_marks_the_leader_for_the_empire(self):
        w = make(n=2, values=[1, 4], stardate=35100)            # 1 % roll, then candidate 3
        L.offer_roll(w, 1)
        self.assertEqual(w.pb(1, L.O_PENDING_OFFER), 3)
        self.assertEqual(w.sb(3, L.L_EMPLOYER), 1)
        self.assertEqual(w.lb(3, L.L_STATUS), 0xFF)             # still not offered until the empire decides
        self.assertEqual(w.p16(1, L.O_LAST_HIRE), 35100)

    def test_no_roll_with_eight_leaders(self):
        w = make(n=2, values=[1], stardate=35100)
        for lid in range(8):
            put(w, lid, status=0, employer=0, kind=lid % 2)
        L.offer_roll(w, 0)
        self.assertEqual(w.d.rng.asked, [])


class Hiring(unittest.TestCase):
    def test_hire_brings_gift_technologies(self):
        w = make()
        put(w, 9, status=0xFF, kind=0)
        w.leaders[9 * L.LREC + L.L_GIFT:9 * L.LREC + L.L_GIFT + 3] = bytes([3, 4, 0])
        L.commit(w, 9, 0, True)
        self.assertEqual((w.lb(9, L.L_STATUS), w.sb(9, L.L_EMPLOYER)), (0, 0))
        self.assertEqual(w.effects, [("gain_tech", 0, 3), ("gain_tech", 0, 4)])     # a zero id is skipped

    def test_offer_status_four_and_limit_four_per_kind(self):
        w = make()
        for lid in range(4):
            put(w, lid, status=4, employer=0, kind=0, timer=lid)   # timers 0, 1, 2, 3
        put(w, 10, status=0xFF, kind=0)
        L.commit(w, 10, 0, False)
        self.assertEqual(w.lb(10, L.L_STATUS), 4)
        self.assertEqual(w.lb(3, L.L_STATUS), 0xFF)              # the oldest offer (timer 3) made room
        self.assertEqual(w.lb(0, L.L_STATUS), 4)

    def test_nothing_happens_when_four_are_hired(self):
        w = make()
        for lid in range(4):
            put(w, lid, status=0, employer=0, kind=0)
        put(w, 10, status=0xFF, kind=0)
        L.commit(w, 10, 0, True)
        self.assertEqual(w.lb(10, L.L_STATUS), 0xFF)

    def test_cost_and_famous_discount(self):
        w = make()
        put(w, 12, status=0xFF, kind=0, exp=100)                 # level 1
        w.set_l16(12, L.L_HIRE_VALUE, 7)
        self.assertEqual(L.officer_cost(w, 0, 12), 7 * 2 * 10)
        put(w, 13, status=0, employer=0, kind=0, skills=L.SKILL_FAMOUS_A, exp=0)   # level 0: (0 + 1) x 60
        self.assertEqual(L.officer_cost(w, 0, 12), 140 - 60)

    def test_ai_takes_wanted_leader_when_it_can_pay(self):
        w = make(n=2)
        put(w, 14, status=0xFF, employer=1, kind=1, skills=0x100)           # wealth skill: wanted, cost doubled
        w.set_l16(14, L.L_HIRE_VALUE, 3)                                     # level 0: 3 x 10 x 2 = 60
        w.d.t[1 * D.REC + L.O_PENDING_OFFER] = 14
        w.d.t[1 * D.REC + L.O_TREASURY:1 * D.REC + L.O_TREASURY + 4] = (200).to_bytes(4, "little")
        L.ai_offers(w)
        self.assertEqual(w.lb(14, L.L_STATUS), 0)
        self.assertEqual(int.from_bytes(w.d.t[D.REC + L.O_TREASURY:D.REC + L.O_TREASURY + 4], "little"), 140)
        self.assertEqual(w.pb(1, L.O_PENDING_OFFER), 0xFF)

    def test_ai_leaves_a_leader_it_cannot_pay_as_an_offer(self):
        w = make(n=2)
        put(w, 14, status=0xFF, employer=1, kind=1, skills=0x100)
        w.set_l16(14, L.L_HIRE_VALUE, 3)
        w.d.t[1 * D.REC + L.O_PENDING_OFFER] = 14
        w.d.t[1 * D.REC + L.O_TREASURY:1 * D.REC + L.O_TREASURY + 4] = (100).to_bytes(4, "little")  # 60 + 50 >= 100
        L.ai_offers(w)
        self.assertEqual(w.lb(14, L.L_STATUS), 4)


class Timers(unittest.TestCase):
    def test_offer_expires_after_29_turns(self):
        w = make()
        put(w, 20, status=4, employer=0, kind=0, timer=29)
        put(w, 21, status=4, employer=0, kind=0, timer=3)
        L.timers(w)
        self.assertEqual(w.lb(20, L.L_STATUS), 0xFF)
        self.assertEqual((w.lb(21, L.L_STATUS), w.lb(21, L.L_TIMER)), (4, 4))

    def test_travel_countdown_and_arrival(self):
        w = make()
        put(w, 22, status=1, employer=0, kind=1, timer=1, assigned=2)
        L.timers(w)
        self.assertEqual(w.lb(22, L.L_TIMER), 0)
        self.assertEqual(w.effects, [("recalc_star", 2, 0)])


class Assignment(unittest.TestCase):
    def test_colony_leader_replaces_the_previous_one(self):
        w = make()
        put(w, 30, status=0, employer=1, kind=1)
        put(w, 31, status=1, employer=1, kind=1, assigned=2)
        w.stars[2 * 0x71 + 0x42 + 1] = 31
        L.assign_colony(w, 1, 30, 2, 5)
        self.assertEqual((w.lb(30, L.L_STATUS), w.lb(30, L.L_TIMER), w.stars[2 * 0x71 + 0x43]), (1, 5, 30))
        self.assertEqual((w.lb(31, L.L_STATUS), w.l16(31, L.L_ASSIGNED)), (0, 0xFFFF))

    def test_officer_on_ship_and_death(self):
        w = make()
        put(w, 32, status=0, employer=1, kind=0)
        L.assign_ship(w, 32, 2, 3)
        self.assertEqual(w.ship16(2, 0x74), 32)
        L.die(w, 32)
        self.assertEqual((w.lb(32, L.L_STATUS), w.ship16(2, 0x74)), (0xFE, 0xFFFF))


class NewGame(unittest.TestCase):
    def test_two_offers_each_and_one_with_the_pick(self):
        w = make(n=3)
        w.set_pb(1, L.O_PICK_SMALL, 1)
        L.initial_offers(w)
        offered = {p: [l for l in range(L.LEADERS) if w.lb(l, L.L_STATUS) == 4 and w.sb(l, L.L_EMPLOYER) == p] for p in range(3)}
        self.assertEqual([len(offered[p]) for p in range(3)], [2, 1, 2])
        self.assertEqual(len(set(sum(offered.values(), []))), 5)       # all different


if __name__ == "__main__":
    unittest.main()
