# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The combat rule file (data/rules/classic-1.31/combat.rules) against the constants of the model (issue #120)."""
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import combat as C  # noqa: E402
import combat_rules as R  # noqa: E402


class CombatRulesTest(unittest.TestCase):
    def test_tables_equal_the_model_constants(self):
        t = R.parse_tables()
        self.assertEqual(t["combat.range_to_hit"][0], list(C.RANGE_TO_HIT))
        self.assertEqual(t["combat.range_damage"][0], list(C.RANGE_DAMAGE))
        self.assertEqual([tuple(r) for r in t["combat.crew"]], list(C.CREW_TABLE))

    def test_shapes_and_reader(self):
        rules, ground, armour = R.read_rules()
        self.assertEqual(len(rules.weapons), 46)
        self.assertEqual(len(rules.component_kind), 39)
        self.assertEqual(len(rules.hull_hp), 9)
        self.assertEqual(len(armour), 7)
        self.assertEqual(len(ground.armour_tech), 7)
        self.assertEqual(len(ground.rifle_tech), 6)

    def test_only_numbers_and_comments(self):
        for line in R.DEFAULT.read_text(encoding="utf-8").splitlines():
            body = line.split("#", 1)[0].split()
            if body and body[0] not in ("openmoo2-rules", "ruleset", "table"):
                self.assertTrue(all(tok.lstrip("-").isdigit() for tok in body), line)


if __name__ == "__main__":
    unittest.main()
