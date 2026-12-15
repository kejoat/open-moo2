"""Tests of gen_techtree_rules.py with synthetic rows (no game files). Run: py -3 -I -m unittest discover original/tools/tests"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import gen_techtree_rules as G  # noqa: E402


class TechtreeRulesTest(unittest.TestCase):
    def rows(self):
        cost = [dict(cost=10 * i, f8=(i + 1) % 83, level=i % 5) for i in range(83)]
        flags = [dict(f6=0xFFFF if a % 3 == 0 else a % 83, flag=a % 2) for a in range(212)]
        return cost, flags

    def test_render_has_every_table_with_its_shape(self):
        text = G.render(*self.rows())
        self.assertIn("table techtree.field 83 3\n  0 1 0\n  10 2 1\n", text)
        self.assertIn("table techtree.app 212 2\n  -1 0\n", text)  # 0xFFFF becomes -1
        self.assertIn("table techtree.chain_start 1 8\n  18 55 57 29 7 22 28 10\n", text)
        self.assertIn("table techtree.column_order 1 8\n  4 2 6 8 7 1 3 5\n", text)
        self.assertIn("table techtree.special_fields 1 6\n  22 23 28 29 55 57\n", text)
        self.assertIn("value techtree.first_repeat_field 75\n", text)
        self.assertIn("value techtree.repeat_step 10000\n", text)
        self.assertTrue(text.startswith("# Tech tree rule values"))

    def test_wrong_row_counts_are_refused(self):
        cost, flags = self.rows()
        with self.assertRaises(ValueError):
            G.render(cost[:82], flags)
        with self.assertRaises(ValueError):
            G.render(cost, flags[:211])


if __name__ == "__main__":
    unittest.main()
