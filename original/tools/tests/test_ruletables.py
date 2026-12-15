# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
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
        self.assertEqual(rt.rec_off(h, "1.1", 0, 1, 24), 43 + 24)  # stat block unchanged
        self.assertEqual(rt.rec_off(h, "1.1", 0, 1, 28), 43 + 28 + 7)  # after the pointer slots: inline name

    def test_diff_pair_reports_changed_fields_only(self):
        t = next(t for t in rt.TABLES if t.name == "buildings")
        a = [{"id": 1, "tech": 5, "cost": 60, "upkeep": 1, "f14": 4}, {"id": 2, "tech": 6, "cost": 9, "upkeep": 5, "f14": 0}]
        b = [dict(a[0]), dict(a[1], upkeep=0)]
        self.assertEqual(rt.diff_pair(t, a, b), ["  record 1 (id 2) upkeep: 5 -> 0"])

    def test_read_uses_struct_codes(self):
        t = rt.Table("x", 0, 4, 2, [("a", 0, "<H"), ("b", 2, "<h")], (0, 4))
        data = struct.pack("<HhHh", 1, -2, 3, -4)
        self.assertEqual(rt.read(t, "1.31fr", data, 0), [{"a": 1, "b": -2}, {"a": 3, "b": -4}])

    def test_component_tables_have_consistent_layouts(self):
        names = [t.name for t in rt.TABLES]
        for n in ("ship_specials", "armor", "shields", "weapon_mods", "computers", "engines", "ground_units", "fuel_cells"):
            self.assertIn(n, names)
        for t in rt.TABLES:
            for fname, off, code in t.fields:
                self.assertLessEqual(off + struct.calcsize(code), t.stride, "%s.%s leaves the record" % (t.name, fname))
            a_off, a_len = t.anchor
            if t.name not in ("hulls", "ai_ship_design") and t.name not in ("weapons",):
                self.assertLessEqual(a_off + a_len, t.stride, "%s anchor leaves the record" % t.name)

    def test_read_specials_layout(self):
        t = next(t for t in rt.TABLES if t.name == "ship_specials")
        rec = bytearray(47)
        struct.pack_into("<HH", rec, 4, 3, 23)
        struct.pack_into("<6h", rec, 8, -12, -30, -60, -125, -250, -600)
        struct.pack_into("<6h", rec, 20, 20, 60, 175, 400, 800, 2500)
        rec[44], rec[45] = 4, 50
        r = rt.read(t, "1.31fr", bytes(rec) * 40, 0)[0]
        self.assertEqual((r["id"], r["tech"], r["space0"], r["cost5"], r["effect_kind"], r["effect_value"]),
                         (3, 23, -12, 2500, 4, 50))

    def test_read_hull_layout_issue_41(self):
        # one hull record: cost +0, space +2, hit points +6/+8, class defence modifier +24
        t = next(t for t in rt.TABLES if t.name == "hulls")
        self.assertEqual((t.base, t.stride, t.count), (0x801e, 36, 9))
        rec = bytearray(36)
        struct.pack_into("<hh", rec, 0, 20, 25)
        struct.pack_into("<hh", rec, 6, 4, 4)
        struct.pack_into("<h", rec, 24, 50)
        r = rt.read(t, "1.31fr", bytes(rec) * 9, 0)[0]
        self.assertEqual((r["cost"], r["space"], r["hits_a"], r["hits_b"], r["defence"]), (20, 25, 4, 4, 50))

    def test_component_columns_are_named_by_meaning(self):
        by = {t.name: {f[0] for f in t.fields} for t in rt.TABLES}
        self.assertIn("cost3", by["shields"])
        self.assertIn("space3", by["shields"])
        self.assertIn("cost5", by["computers"])
        self.assertIn("attack_pct", by["computers"])
        self.assertIn("speed_full5", by["engines"])
        self.assertIn("parsecs", by["engines"])
        self.assertIn("hits_pct", by["armor"])
        self.assertIn("cost", by["ground_units"])

    def test_event_and_ai_tables_are_catalogued(self):
        by = {c.name: c for c in rt.CONSTS}
        self.assertEqual(by["event_type_good"].count, 29)
        self.assertEqual(by["ai_race_roll"].count, 140)
        self.assertEqual(rt.read_const(by["event_type_good"], bytes([1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1] + [0] * 9 + [1]),
                                       0)[28], 1)

    def test_find_const_requires_a_unique_pattern(self):
        c = rt.Const("x", "code", bytes([1, 2, 3]), 1, 2, "<B", "")
        self.assertEqual(rt.find_const(c, "t", bytes([9, 8, 1, 2, 3, 7])), 1)  # pre = 1 byte before the pattern
        self.assertIsNone(rt.find_const(c, "t", bytes([1, 2, 3, 0, 1, 2, 3])))  # twice
        self.assertIsNone(rt.find_const(c, "t", bytes([5, 5])))  # missing
        self.assertEqual(rt.read_const(c, bytes([9, 8, 1, 2, 3, 7]), 1), [8, 1])

    def test_diff_const_reports_value_changes(self):
        c = rt.Const("x", "code", b"\0", 0, 2, "<b", "")
        self.assertEqual(rt.diff_const(c, [1, 2], [1, 3]), ["  value 1: 2 -> 3"])
        self.assertEqual(rt.diff_const(c, None, None), [])
        self.assertEqual(rt.diff_const(c, [1, 2], None), ["  (block not located)"])

    def test_find_linear_uses_the_expected_place_or_searches_the_window(self):
        obj = bytes([0] * 10) + bytes(range(1, 101)) + bytes(50)
        self.assertEqual(rt.probe(obj), 10)
        mem = {}

        def read(port, linear, n):
            return bytes(mem.get(linear + k, 0) for k in range(n))

        def place(at):
            mem.clear()
            mem.update({at + k: v for k, v in enumerate(obj)})
        old_window, rt.PROBE_WINDOW = rt.PROBE_WINDOW, 0x10000
        self.addCleanup(setattr, rt, "PROBE_WINDOW", old_window)
        place(0x300000)
        self.assertEqual(rt.find_linear(0, obj, 0x300000, read), 0x300000)
        place(0x308000)  # the object sits 0x8000 higher than expected: found by the window search
        self.assertEqual(rt.find_linear(0, obj, 0x300000, read), 0x308000)
        mem.clear()
        with self.assertRaises(SystemExit):
            rt.find_linear(0, obj, 0x300000, read)

    def test_live_report_classifies_bytes_where_two_builds_differ(self):
        t = rt.Table("x", 0, 4, 2, [("a", 0, "<H"), ("b", 2, "<H")], (0, 4))
        fa = struct.pack("<4H", 1, 25000, 3, 0)   # build A: second value 25000, last 0
        fb = struct.pack("<4H", 1, 15000, 3, 9)   # build B: 15000 and 9
        live = struct.pack("<4H", 1, 15000, 3, 0)  # game holds B's 15000 and A's 0
        lines, nd = rt.live_table_report(t, fa, live, fb)
        self.assertEqual(nd, 2)  # both bytes of 25000 differ from file A
        self.assertIn("live = first build 1, = second build 2, neither 0", lines[-1])

    def test_const_patterns_are_not_empty_and_fit(self):
        for c in rt.CONSTS:
            self.assertTrue(c.pattern)
            self.assertIn(c.where, ("code", "data"))
            self.assertGreaterEqual(c.pre, 0)
            self.assertLessEqual(c.count * struct.calcsize(c.code) - c.pre, len(c.pattern) + 10 ** 3)


if __name__ == "__main__":
    unittest.main()
