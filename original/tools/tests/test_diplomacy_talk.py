# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the AI talk of the diplomacy model (issue #110): hand-computed cases of docs/re/diplomacy.md section 6.

The model is checked against the original's routines by original/tools/oracle/check_diplomacy_talk.py (needs the owner's
installed game); these tests only restate the rules with small synthetic player tables and a scripted generator.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import diplomacy as D  # noqa: E402
import diplomacy_talk as T  # noqa: E402
import research as R  # noqa: E402
from test_diplomacy_ai import Script, make  # noqa: E402


def tiny_research(fields):
    """Research tables with only the given {app: field} apps; every other app has no field."""
    cost = [dict(cost=1000 * (f + 1), f8=0, level=1) for f in range(83)]
    flags = []
    for a in range(212):
        flags.append(dict(f6=fields.get(a, 0xFFFF), flag=1, w9=0))
    return R.Tables.from_rows(cost, flags)


class TechSwap(unittest.TestCase):
    def test_two_ais_swap_their_best_missing_techs(self):
        d = make(3, human=(0,), rng=Script(1, 1))
        d.stardate, d.difficulty = 35003, 1               # 35003 mod 3 = 2: empire 2 plans
        d.research = (tiny_research({3: 1, 7: 2, 9: 3}), None)
        d.set8(2, D.O_ATT, 1, 10)
        d.set8(2, T.O_APP_STATE, 3, 3)
        d.set8(2, T.O_APP_STATE, 9, 3)                      # empire 2 knows 3 and 9, empire 1 knows 7
        d.set8(1, T.O_APP_STATE, 7, 3)
        T.tech_swap(d)
        self.assertEqual(d.u8(2, T.O_APP_STATE, 7), 3)
        self.assertEqual(d.u8(1, T.O_APP_STATE, 9), 3)       # the dearer field (3) wins over app 3's field (1)
        self.assertEqual(d.u8(1, T.O_APP_STATE, 3), 0)

    def test_no_swap_when_one_side_has_nothing_to_give(self):
        d = make(3, human=(0,), rng=Script(1, 1))
        d.stardate, d.difficulty = 35003, 1
        d.research = (tiny_research({3: 1}), None)
        d.set8(2, D.O_ATT, 1, 10)
        d.set8(2, T.O_APP_STATE, 3, 3)
        T.tech_swap(d)
        self.assertEqual(d.u8(1, T.O_APP_STATE, 3), 0)


class PeacePartner(unittest.TestCase):
    def test_none_before_turn_150_and_for_humans(self):
        d = make(4, human=(0,), rng=Script(1))
        d.stardate = 35149
        self.assertEqual(T.peace_partner(d, 1), -1)
        d.stardate = 35150
        self.assertEqual(T.peace_partner(d, 0), -1)

    def test_largest_free_ai_without_war_is_chosen(self):
        d = make(4, human=(0,), rng=Script(1))
        d.stardate = 35150
        for p, pop in ((0, 3), (1, 5), (2, 20), (3, 40)):
            d.set16(p, D.O_POP, 0, pop)
        d.set8(1, D.O_TREATY, 3, 4)                         # at war with 3: not an option
        for p in range(4):
            for o in range(4):
                d.set8(p, T.O_COUNCIL_VOTE, 0, 0xFF)
        self.assertEqual(T.peace_partner(d, 1), 2)


class Willingness(unittest.TestCase):
    def test_positive_value_gets_100_added(self):
        d = make(3, rng=Script(30))
        d.set8(1, D.O_REP, 2, 0x10)
        # 30 + 16 - 0 + table(personality 2 of empire 2) = 30 + 16 - 20
        self.assertEqual(T.willingness(d, 1, 2), 26 + 100)

    def test_negative_value_becomes_a_small_share_of_10000(self):
        d = make(3, rng=Script(1))
        d.set8(1, D.O_REP, 2, 0xB0)                         # -80
        self.assertEqual(T.willingness(d, 1, 2), D.cdiv(10000, 100 + 99))


class OfferAssembly(unittest.TestCase):
    def setUp(self):
        self.d = make(3, rng=Script(1, 1, 1))
        self.d.research = (tiny_research({}), None)
        self.d.tables = D.Tables(tier_rank=(0,) * 84)

    def test_treaty_offer_kind_follows_the_level(self):
        d = self.d
        self.assertEqual(T.offer_assembly(d, 1, 2, 5, 1, 0, 0, 0), 1)
        self.assertEqual(d.offer_extra, (0xFFFF, 2))
        self.assertEqual(T.offer_assembly(d, 1, 2, 2, 1, 0, 0, 0), 1)
        self.assertEqual(d.offer_extra[1], 1)

    def test_nothing_allowed_gives_no_offer(self):
        self.assertEqual(T.offer_assembly(self.d, 1, 2, 5, 0, 0, 0, 0), 0)
        self.assertEqual(T.offer_assembly(self.d, 1, 2, 0, 1, 1, 1, 1), 0)

    def test_bc_offer_is_rounded_and_capped_by_the_treasury(self):
        d = self.d
        d.t[1 * D.REC + T.O_UPKEEP:1 * D.REC + T.O_UPKEEP + 4] = (20).to_bytes(4, "little")
        d.t[2 * D.REC + T.O_TREASURY:2 * D.REC + T.O_TREASURY + 4] = (12345).to_bytes(4, "little")
        self.assertEqual(T.offer_assembly(d, 1, 2, 4, 0, 0, 1, 0), 1)      # 20 x 40 = 800
        self.assertEqual(d.offer_globals[0], 800)
        self.assertEqual(T.offer_assembly(d, 1, 2, 10, 0, 0, 1, 0), 1)     # 20 x 100 = 2000, treasury ratio: 12345 / 20 / 10 = 61 >= 10
        self.assertEqual(d.offer_globals[0], 2000)
        d.t[2 * D.REC + T.O_TREASURY:2 * D.REC + T.O_TREASURY + 4] = (1500).to_bytes(4, "little")
        self.assertEqual(T.offer_assembly(d, 1, 2, 6, 0, 0, 1, 0), 1)      # treasury 1500 < 1200? 20 x 60 = 1200 stays
        self.assertEqual(d.offer_globals[0], 1200)


class WarTalk(unittest.TestCase):
    def test_a_high_score_offers_something(self):
        d = make(3, human=(0,), rng=Script(1))
        d.set8(1, T.O_V717, 0, 20)
        d.seen_systems = lambda a, b: 1 if (a, b) == (1, 0) else 0
        d.build_offer = lambda eax, edx, ecx, ebx, stack: 1
        T.war_talk(d, 1, 0)
        self.assertEqual(d.u8(1, T.O_MSG, 0), 0x54)
        self.assertEqual(d.u8(1, T.O_V717, 0), 0)
        self.assertIn(("queue_offer", 1, 0), d.effects)

    def test_short_wars_say_nothing(self):
        d = make(3, human=(0,), rng=Script(1))
        d.set8(1, T.O_V717, 0, 9)
        d.seen_systems = lambda a, b: 0
        T.war_talk(d, 1, 0)
        self.assertEqual(d.u8(1, T.O_MSG, 0), 0)
        self.assertEqual(d.u8(1, T.O_V717, 0), 9)


class Wishes(unittest.TestCase):
    def test_gate_closed_during_war(self):
        d = make(3, human=(0,), rng=Script(1))
        d.set8(1, D.O_TREATY, 0, 4)
        self.assertFalse(T.wish_gate(d, 1, 0))

    def test_trade_wish_with_a_low_bar(self):
        d = make(3, human=(0,), rng=Script(1, 12, 12, 12, 300))
        d.set16(1, T.O_V817, 0, 5000)
        T.ai_wish(d, 1, 0)
        self.assertEqual(d.u8(1, T.O_MSG, 0), 0x63)
        self.assertEqual(d.i16(1, T.O_V817, 0), 0)          # the pressure of the pair is reset


class WishNeedsContact(unittest.TestCase):
    """#125: the chooser only looks at pairs with contact, and the original recomputes the contact bytes from colony range
    right before it runs, so a wish needs real range contact (a poked flag is wiped first)."""

    def run_chooser(self, contact):
        """Runs the AI chooser for one contact."""
        import diplomacy_ai as A
        d = make(3, human=(0,), rng=Script(1, 12, 12, 12, 300, 1, 1, 1))
        d.set8(1, D.O_CONTACT, 0, contact)
        d.set16(1, T.O_V817, 0, 32767)
        A.ai_messages(d)
        return d

    def test_pair_with_contact_reaches_the_wish(self):
        d = self.run_chooser(1)
        self.assertEqual(d.i16(1, T.O_V817, 0), 0)          # the wish path ran and reset the pressure

    def test_pair_without_contact_is_skipped(self):
        d = self.run_chooser(0)
        self.assertEqual(d.i16(1, T.O_V817, 0), 32767)
        self.assertEqual(d.u8(1, T.O_MSG, 0), 0)


class AudienceAnswer(unittest.TestCase):
    def test_flat_refusal_picks_the_first_reason_that_rolls(self):
        d = make(3, human=(0,), rng=Script(1))
        d.set8(1, 0x6DF, 0, 1)
        self.assertEqual(T._refusal_message(d, 1, 0), 0x8B)
        d = make(3, human=(0,), rng=Script(2, 2, 2, 2))
        self.assertEqual(T._refusal_message(d, 1, 0), 0x8A)
        d = make(3, human=(0,), rng=Script(2, 2, 2, 1))
        d.set8(1, T.O_V6CF, 0, 3)
        self.assertEqual(T._refusal_message(d, 1, 0), 0x90)

    def test_unknown_proposals_give_no_answer(self):
        d = make(3, human=(0,), rng=Script())
        self.assertEqual(T.audience_answer(d, 1, 0, 5), (0, None, {"kind": 0}))
        self.assertEqual(d.rng.calls, [])


class AskHuman(unittest.TestCase):
    def test_kind_two_adopts_the_stored_war_target_as_plan(self):
        d = make(3, human=(0,), rng=Script(5))
        d.set16(1, T.O_PLAN, 0, -1)
        d.set16(1, T.O_MEMORY_TARGET, 0, 2)
        d.set16(1, T.O_MEMORY_COUNT, 0, 4)
        d.t[REC1 + T.O_MEMORY_VALUE:REC1 + T.O_MEMORY_VALUE + 4] = (500).to_bytes(4, "little")
        T.ask_choice, old = (lambda d_, a, h: (2, 100, 0x45) if a == 1 else (0, None, None)), T.ask_choice
        try:
            T.ai_ask_human(d)
        finally:
            T.ask_choice = old
        self.assertEqual(d.i16(1, T.O_PLAN), 2)
        self.assertEqual(d.u8(1, T.O_PLAN_REASON), 0x45)
        self.assertEqual(d.u8(1, T.O_ASK_TIMER), 25)         # draw 5 + 20

    def test_busy_war_with_a_human_blocks_asking_and_clears_an_idle_plan(self):
        d = make(3, human=(0,), rng=Script())
        d.set8(1, D.O_TREATY, 0, 5)
        d.set16(1, T.O_PLAN, 0, 2)
        T.ai_ask_human(d)
        self.assertEqual(d.i16(1, T.O_PLAN), -1)             # timer 0: the plan is dropped


REC1 = D.REC


if __name__ == "__main__":
    unittest.main()
