"""Tests of the AI's ship design routines (issue #131, docs/re/ship-design.md sections 9 and 10).

The model is checked against the original's routines by original/tools/oracle/check_ship_design_ai.py and against a running
game by original/tools/turncmp/design_live.py (both need the owner's installed game); these tests restate the rules with
small synthetic worlds from the rule file and need no game data.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import ship_design as S  # noqa: E402
import ship_design_ai as A  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from test_ship_design import all_known, world  # noqa: E402

RULES = S.read_rules()


def ai_world(**kw):
    w = all_known()
    w.p[0 * S.PLAYER_REC + S.P_CONTROL] = 100                     # empire 0 is the human (the rival of every AI)
    for p in range(1, 8):
        w.p[p * S.PLAYER_REC + S.P_EMPIRE_FLAG] = 1
    w.globals.update(kw)
    return w


class TechTypeTest(unittest.TestCase):
    def test_types_follow_the_component_tables(self):
        types = S.tech_types(RULES)
        weapon_tech = RULES["design.weapon"][3][0]
        self.assertEqual(types[weapon_tech], 3)
        self.assertEqual(types[RULES["design.shield"][2][0]], 2)
        self.assertEqual(types[RULES["design.armour"][2][0]], 7)
        self.assertEqual(types[RULES["design.drive"][2][0]], 5)
        self.assertEqual(types[RULES["design.computer"][2][0]], 8)

    def test_fighter_weapon_is_never_miniaturized(self):
        # the live case that found the missing type table: the fighter of weapon id 31 must keep its full space
        w = all_known()
        tech = RULES["design.weapon"][31][0]
        self.assertEqual(S.mini_category(w, tech), 2)
        full = RULES["design.weapon"][31][2]
        self.assertEqual(S.weapon_space(w, 0, 31, 1, 0x10, 1, 0), max(full, 1))


class ModBitTest(unittest.TestCase):
    def test_masks_per_weapon_kind(self):
        w = world()
        beam = next(i for i, r in enumerate(RULES["design.weapon"]) if r[1] == 0 and i > 0)
        missile = next(i for i, r in enumerate(RULES["design.weapon"]) if r[1] == 1)
        torpedo = next(i for i, r in enumerate(RULES["design.weapon"]) if r[1] == 2)
        bomb = next(i for i, r in enumerate(RULES["design.weapon"]) if r[1] == 3)
        self.assertEqual([b for b in range(15) if A.mod_bit_allowed(w, beam, b)], [1, 2, 3, 4, 5, 6, 7, 8])
        self.assertEqual([b for b in range(15) if A.mod_bit_allowed(w, missile, b)], [9, 10, 11, 12, 13])
        self.assertEqual([b for b in range(15) if A.mod_bit_allowed(w, torpedo, b)], [5, 8, 10, 13, 14])
        self.assertEqual([b for b in range(15) if A.mod_bit_allowed(w, bomb, b)], [])
        self.assertFalse(A.mod_bit_allowed(w, None, 3))


class RefitTest(unittest.TestCase):
    def test_price_is_the_larger_of_a_quarter_hull_and_twice_the_difference(self):
        w = world()
        quarter = RULES["design.hull"][2][0] // 4
        self.assertEqual(A.refit_price(w, 2, 100, 100), quarter)                  # no difference: a quarter of the hull
        self.assertEqual(A.refit_price(w, 2, 1000, 400), 1200)                    # twice the extra cost
        self.assertEqual(A.refit_price(w, 2, 50, 400), quarter)                   # a cheaper design costs the quarter too


class StackTest(unittest.TestCase):
    def test_stacks_fill_slots_and_the_counter_runs_on(self):
        d = bytearray(0x100)
        ctr = [6]
        used = A.fill_stack(d, ctr, 250, 99, lambda i: None)
        # slots 6 and 7 take 99 each; the rest finds no slot, the counter still moves past the end
        self.assertEqual(used, 198)
        self.assertEqual(ctr[0], 9)
        self.assertEqual((d[A.SLOT0 + 8 * 6 + 2], d[A.SLOT0 + 8 * 7 + 2]), (99, 99))

    def test_small_stack_takes_one_slot(self):
        d = bytearray(0x100)
        ctr = [0]
        self.assertEqual(A.fill_stack(d, ctr, 17, 99, lambda i: None), 17)
        self.assertEqual((ctr[0], d[A.SLOT0 + 2], d[A.SLOT0 + 3]), (1, 17, 17))


class DesignTest(unittest.TestCase):
    def test_design_fits_the_hull_and_is_repeatable(self):
        w = ai_world()
        for hull in range(5):
            outs = []
            for _ in range(2):
                d = bytearray(0x100)
                A.ai_design_ship(w, Moo2Rng(12345), 3, d, hull, 0, 2, [b"x"] * 6)
                outs.append(bytes(d))
            self.assertEqual(outs[0], outs[1])                               # same state, same design
            d = outs[0]
            self.assertEqual(d[0x10], hull)
            self.assertEqual(d[0x5D], 3)
            self.assertLessEqual(sum(1 for i in range(8) if d[A.SLOT0 + 8 * i + 2]), 8)
            cost, _ = S.cost_of_design(w, 3, d[:S.DESIGN_REC])
            self.assertEqual(int.from_bytes(d[0x5E:0x60], "little"), cost & 0xFFFF)

    def test_no_design_marker_gives_the_stock_kind(self):
        w = ai_world()
        d = bytearray(0x100)
        rg = Moo2Rng(777)
        A.ai_design_ship(w, rg, 2, d, 1, -1000, 2, None)                     # global -1000: kind 7 (plain weapons)
        self.assertEqual(d[0], 0)                                            # the stock text replaces the name

    def test_hull_five_takes_the_hull_name_and_fixed_picture(self):
        w = ai_world()
        d = bytearray(0x100)
        A.ai_design_ship(w, Moo2Rng(5), 3, d, 5, 0, 2, [b""] * 5 + [b"abc"])
        self.assertEqual((bytes(d[:4]), d[0x5C]), (b"abc\0", 0x2B))


if __name__ == "__main__":
    unittest.main()
