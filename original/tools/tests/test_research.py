# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the research model with synthetic tables (no game data). Run: py -3 -I -m unittest discover original/tools/tests"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import research as R  # noqa: E402


class FakeRng:
    """rnd(n) returns the queued values (and checks n)."""
    def __init__(self, *vals):
        self.vals, self.asked = list(vals), []

    def rnd(self, n):
        """Returns the scripted values and records the requests."""
        self.asked.append(n)
        return self.vals.pop(0)


def tables():
    """Chain 1 -> 2 -> 3 -> 0x4B; field 1 has apps 10, 11; field 2 app 12; field 3 apps 13, 14, 15, 16; costs 100/200/300."""
    cost, nxt = [0] * R.N_FIELDS, [0] * R.N_FIELDS
    for f, c, n in ((1, 100, 2), (2, 200, 3), (3, 300, 0x4B), (0x4B, 1000, 0)):
        cost[f], nxt[f] = c, n
    flags = [dict(f6=0xFFFF, flag=1) for _ in range(R.N_APPS)]
    for a, f in ((10, 1), (11, 1), (12, 2), (13, 3), (14, 3), (15, 3), (16, 3), (0xCC, 0x4B)):
        flags[a] = dict(f6=f, flag=1)
    return R.Tables.from_rows([dict(cost=c, f8=n) for c, n in zip(cost, nxt)], flags)


def player(**kw):
    """A player record with the given fields."""
    rec = bytearray(R.REC_SIZE)
    rec[R.OFF_FIELD_STATE + 1] = 2
    for a in (10, 11, 12, 13, 14, 15, 16):
        rec[R.OFF_APP_STATE + a] = 1
    rec[R.OFF_TARGET], rec[R.OFF_TARGET_APP] = 1, 10
    rec[R.OFF_RESEARCH:R.OFF_RESEARCH + 2] = (kw.get("rp", 30)).to_bytes(2, "little", signed=True)
    R.put32(rec, R.OFF_ACC, kw.get("acc", 0))
    return rec


class ChanceTests(unittest.TestCase):
    def test_values(self):
        self.assertEqual(R.breakthrough_chance(100, 100), 0)      # not above the cost: no chance
        self.assertEqual(R.breakthrough_chance(101, 100), 1)      # rounds down to 0, raised to 1
        self.assertEqual(R.breakthrough_chance(150, 100), 50)
        self.assertEqual(R.breakthrough_chance(1000, 100), 100)   # capped
        self.assertEqual(R.breakthrough_chance(50, 0), 0)

    def test_cost_repeatable(self):
        t, rec = tables(), player()
        rec[R.OFF_HYPER + 0x4B] = 3
        self.assertEqual(R.field_cost(rec, t, 0x4B), 1000 + 30000)
        self.assertEqual(R.field_cost(rec, t, 1), 100)
        self.assertEqual(R.field_cost(rec, t, 0), 0)


class BreakthroughTests(unittest.TestCase):
    def test_accumulates_and_draws_every_turn(self):
        t, rec, rng = tables(), player(acc=0), FakeRng(50)
        self.assertFalse(R.check_breakthrough(rec, t, R.Options(), rng))
        self.assertEqual(R.acc_of(rec), 30)
        self.assertEqual(rng.asked, [100])                         # a draw even at chance 0

    def test_completion_non_free_research(self):
        t, rec, rng = tables(), player(acc=95), FakeRng(1)
        self.assertTrue(R.check_breakthrough(rec, t, R.Options(), rng))   # chance (125-100)*100/100 = 25
        self.assertEqual((rec[R.OFF_PENDING], R.acc_of(rec)), (1, 0))     # the surplus is lost
        self.assertEqual(R.fstate(rec, 1), 3)
        self.assertEqual(R.fstate(rec, 2), 2)                      # next field becomes researchable
        self.assertEqual(R.astate(rec, 10), 3)
        self.assertEqual(R.astate(rec, 11), 1)                     # the other app of the field is not given
        self.assertEqual(rec[R.OFF_TARGET], 1)                     # target stays until a new choice

    def test_free_research_gets_every_app(self):
        t, rec = tables(), player(acc=95)
        rec[R.OFF_FREE_RESEARCH] = 1
        R.check_breakthrough(rec, t, R.Options(), FakeRng(25))     # 25 <= 25
        self.assertEqual((R.astate(rec, 10), R.astate(rec, 11)), (3, 3))

    def test_draw_above_chance_fails(self):
        t, rec = tables(), player(acc=95)
        self.assertFalse(R.check_breakthrough(rec, t, R.Options(), FakeRng(26)))
        self.assertEqual(R.acc_of(rec), 125)

    def test_chain_skips_fields_without_selectable_app(self):
        t, rec = tables(), player(acc=0)
        rec[R.OFF_APP_STATE + 12] = 0                              # field 2 has nothing selectable
        R.complete_field(rec, t, R.Options(), FakeRng(), 1, 0, R.Effects())
        self.assertEqual((R.fstate(rec, 1), R.fstate(rec, 2), R.fstate(rec, 3)), (3, 3, 2))

    def test_repeatable_field_counts_up(self):
        t, rec = tables(), player()
        rec[R.OFF_TARGET] = 0x4B
        R.complete_field(rec, t, R.Options(), FakeRng(), 0x4B, 0, R.Effects())
        self.assertEqual(rec[R.OFF_HYPER + 0x4B], 1)

    def test_no_target_no_research(self):
        t, rec = tables(), player(acc=7)
        rec[R.OFF_TARGET] = 0
        self.assertFalse(R.check_breakthrough(rec, t, R.Options(), FakeRng()))
        self.assertEqual(R.acc_of(rec), 7)


class EstimateTests(unittest.TestCase):
    def test_turns(self):
        t, rec = tables(), player(rp=60, acc=0)
        # acc 0 -> 60 -> 120: 2 turns to pass cost 100, then chances (180-100)=80, 140->40.. keep summing to 100
        self.assertEqual(R.turns_until(rec, t), 2 + 2)
        rec = player(rp=0, acc=0)
        self.assertEqual(R.turns_until(rec, t), -1)

    def test_hyper_app_weights(self):
        got = [R.hyper_app(FakeRng(r)) for r in range(1, 21)]
        self.assertEqual(got[0], 0xCC)
        self.assertEqual(got[19], 0xD3)
        self.assertEqual(got[1:6], [0xCD] * 5)



def ai_world():
    """Tables for the AI tests: field 22 (special, tier 1) with app 20, field 1 (tier 2) with app 10, both of kind 5;
    kind 5 has base weight 10, stacking flag 1; tier weights 0, 1, 3."""
    cost, nxt, lvl = [0] * R.N_FIELDS, [0] * R.N_FIELDS, [0] * R.N_FIELDS
    for f, c, n, tier in ((1, 100, 0, 2), (22, 50, 0, 1), (23, 100, 0, 2), (0x4B, 1000, 0, 18)):
        cost[f], nxt[f], lvl[f] = c, n, tier
    flags = [dict(f6=0xFFFF, flag=1, w9=0) for _ in range(R.N_APPS)]
    for a, f in ((10, 1), (20, 22), (30, 23), (0xCC, 0x4B)):
        flags[a] = dict(f6=f, flag=1, w9=5)
    t = R.Tables.from_rows([dict(cost=c, f8=n, level=lv) for c, n, lv in zip(cost, nxt, lvl)], flags)
    ai = R.AiTables(tuple([10] * 42), tuple([1] * 42), tuple([0, 1, 3] + [3] * 20))
    return t, ai


def ai_player(specials_done):
    """A computer player's record."""
    rec = bytearray(R.REC_SIZE)
    for f in (1, 22):
        rec[R.OFF_FIELD_STATE + f] = 2
    for a in (10, 20):
        rec[R.OFF_APP_STATE + a] = 1
    if specials_done:
        for f in R.SPECIAL_FIELDS:
            rec[R.OFF_FIELD_STATE + f] = 3
    rec[R.OFF_RESEARCH:R.OFF_RESEARCH + 2] = (10).to_bytes(2, "little")
    return rec


class AiTests(unittest.TestCase):
    def test_value_scales_with_tier_and_done_field(self):
        t, ai = ai_world()
        rec = ai_player(True)
        o = R.Options()
        self.assertEqual(R.tech_value([rec], 0, 10, t, ai, o), 30)      # base 10 x tier weight 3
        rec[R.OFF_FIELD_STATE + 1] = 3
        self.assertEqual(R.tech_value([rec], 0, 10, t, ai, o), 37)      # field already done: x5/4
        rec[R.OFF_APP_STATE + 10] = 3
        self.assertEqual(R.tech_value([rec], 0, 10, t, ai, o), 0)       # known app

    def test_choice_before_special_fields_only_special_apps(self):
        t, ai = ai_world()
        recs = [ai_player(False)]
        recs[0][R.OFF_FIELD_STATE + 22] = 2
        rng = FakeRng(1)
        self.assertEqual(R.ai_choose_target_app(recs, 0, t, ai, R.Options(), rng), 20)
        self.assertEqual(rng.asked, [33])      # (10 x tier weight 1 + 1) x limit 15 / 5 turns

    def test_candidate_without_weight_hangs_in_original(self):
        t, ai = ai_world()
        rec = ai_player(False)
        rec[R.OFF_FIELD_STATE + 22] = 3
        with self.assertRaises(RuntimeError):
            R.ai_choose_target_app([rec], 0, t, ai, R.Options(), FakeRng())

    def test_no_candidate_uses_repeatable_pick(self):
        t, ai = ai_world()
        rec = ai_player(True)
        rec[R.OFF_APP_STATE + 10] = rec[R.OFF_APP_STATE + 20] = 0
        self.assertEqual(R.ai_choose_target_app([rec], 0, t, ai, R.Options(), FakeRng(7)), 0xCE)

    def test_roulette(self):
        self.assertEqual(R.roulette([0, 3, 4], FakeRng(5)), 2)
        self.assertEqual(R.roulette([0, 3, 4], FakeRng(3)), 1)     # equal to a weight picks that entry
        self.assertEqual(R.roulette([0, 0], FakeRng()), -1)

    def test_personality_threshold_drops_weak_entries(self):
        t, ai = ai_world()
        recs = [ai_player(False)]
        recs[0][R.OFF_FIELD_STATE + 23] = 2
        recs[0][R.OFF_APP_STATE + 30] = 1
        recs[0][R.OFF_PERSONALITY] = 3         # keeps entries with 5 x weight >= 4 x best
        # app 20 (special field, 33 after speed scaling) is much weaker than app 30 (46): only app 30 stays in the draw
        rng = FakeRng(1)
        self.assertEqual(R.ai_choose_target_app(recs, 0, t, ai, R.Options(difficulty=2), rng), 30)
        self.assertEqual(rng.asked, [46])
        rng = FakeRng(1)                       # Tutor level: no threshold, both entries in the draw (33 + 46)
        self.assertEqual(R.ai_choose_target_app(recs, 0, t, ai, R.Options(difficulty=0), rng), 20)
        self.assertEqual(rng.asked, [79])


class HumanChoiceTests(unittest.TestCase):
    def test_first_researchable_field_of_each_chain_and_target_excluded(self):
        t = tables()
        nxt = list(t.next_field)
        nxt[0x12], nxt[1] = 1, 0x4B          # chain of column 1: 0x12 -> 1 -> 0x4B
        t = R.Tables(t.cost, tuple(nxt), t.apps, t.app_field, t.app_flag)
        rec = player()
        rec[R.OFF_FIELD_STATE + 0x12] = 3
        rec[R.OFF_TARGET] = 0
        self.assertEqual(R.human_choices(rec, t), [(1, 1, [10, 11])])
        rec[R.OFF_TARGET] = 1                 # the current target is skipped: the chain goes on to the repeatable field
        rec[R.OFF_FIELD_STATE + 0x4B] = 2
        self.assertEqual(R.human_choices(rec, t), [(1, 0x4B, [0xCC])])
        rec[R.OFF_APP_STATE + 10] = rec[R.OFF_APP_STATE + 11] = 0
        rec[R.OFF_TARGET] = 0
        self.assertEqual(R.human_choices(rec, t), [(1, 1, [0])])   # no selectable app: the placeholder entry


if __name__ == "__main__":
    unittest.main()
