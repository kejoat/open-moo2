# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the research rule file reader (no game data: the committed rule file holds numbers only)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import research_rules as RR  # noqa: E402


class ResearchRulesTest(unittest.TestCase):
    def test_committed_file_loads(self):
        t, ai = RR.load()
        self.assertEqual(len(t.cost), 83)
        self.assertEqual(len(t.app_field), 212)
        self.assertEqual(len(ai.kind_weight), 42)
        self.assertEqual(len(ai.tier_factor), 23)
        self.assertEqual(t.cost[0x4B], 15000)

    def test_render_parse_roundtrip(self):
        fields = [(i, i % 83, i % 20) for i in range(83)]
        apps = [(-1 if i % 7 == 0 else i % 83, i % 2, i % 42) for i in range(212)]
        kinds = [(i, i % 2) for i in range(42)]
        tiers = list(range(23))
        parsed = RR.parse(RR.render(fields, apps, kinds, tiers))
        self.assertEqual(parsed["research.field"], [list(f) for f in fields])
        self.assertEqual(parsed["research.app"], [list(a) for a in apps])
        self.assertEqual(parsed["research.hyper_step"], [[10000]])

    def test_bad_row_width(self):
        with self.assertRaises(ValueError):
            RR.parse("table research.kind 1 2\n  1 2 3\n")


if __name__ == "__main__":
    unittest.main()
