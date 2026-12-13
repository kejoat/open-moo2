"""Tests for ruletables.py with synthetic data only (no game files). Run: py -3 -I -m unittest discover original/tools/tests"""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import ruletables as rt  # noqa: E402


class RuleTablesTest(unittest.TestCase):
    def test_pick_cost_labels(self):
        self.assertEqual(rt.pick_cost_label(0), "Population Growth level 1")
        self.assertEqual(rt.pick_cost_label(44), "Creative")
        self.assertEqual(rt.pick_cost_label(37), "Poor Home World")
        self.assertEqual(rt.pick_cost_label(53), "unused slot 53")

    def test_record_offsets_follow_the_layout_variant(self):
        w = next(t for t in rt.TABLES if t.name == "weapons")
        self.assertEqual(rt.rec_off(w, "1.31fr", 100, 2, 8), 100 + 2 * 28 + 8)
        self.assertEqual(rt.rec_off(w, "1.1", 100, 2, 8), 100 + 2 * 24 + 8 - 4)  # one pointer slot less in 1.1
        h = next(t for t in rt.TABLES if t.name == "hulls")
        self.assertEqual(rt.rec_off(h, "1.1", 0, 1, 12), 43 + 12 + 7)  # inline name

    def test_diff_pair_reports_changed_fields_only(self):
        t = next(t for t in rt.TABLES if t.name == "buildings")
        a = [{"id": 1, "tech": 5, "cost": 60, "upkeep": 1, "f14": 4}, {"id": 2, "tech": 6, "cost": 9, "upkeep": 5, "f14": 0}]
        b = [dict(a[0]), dict(a[1], upkeep=0)]
        self.assertEqual(rt.diff_pair(t, a, b), ["  record 1 (id 2) upkeep: 5 -> 0"])

    def test_read_uses_struct_codes(self):
        t = rt.Table("x", 0, 4, 2, [("a", 0, "<H"), ("b", 2, "<h")], (0, 4))
        data = struct.pack("<HhHh", 1, -2, 3, -4)
        self.assertEqual(rt.read(t, "1.31fr", data, 0), [{"a": 1, "b": -2}, {"a": 3, "b": -4}])


if __name__ == "__main__":
    unittest.main()
