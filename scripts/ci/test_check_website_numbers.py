# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_website_numbers.py: the pages of the tree agree with the rules, and a wrong number is found."""
import shutil
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_website_numbers as check  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]


class WebsiteNumbers(unittest.TestCase):
    """The check on the real pages and on changed copies of them."""

    def copy(self) -> Path:
        """The rules and the pages in a folder of their own."""
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        shutil.copytree(ROOT / check.RULES, root / check.RULES)
        shutil.copytree(ROOT / check.DOCS, root / check.DOCS)
        return root

    def change(self, root: Path, page: str, old: str, new: str) -> list[str]:
        """The faults after one change of a page."""
        path = root / check.DOCS / page
        text = path.read_text(encoding="utf-8")
        self.assertIn(old, text)
        path.write_text(text.replace(old, new, 1), encoding="utf-8")
        return check.check(root)

    def test_the_tree_agrees(self):
        self.assertEqual(check.check(ROOT), [])

    def test_raw_distance_value(self):
        faults = self.change(self.copy(), "de/rules/space-battle.mdx", "| ab 22 | 55 |", "| ab 22 | 85 |")
        self.assertEqual(len(faults), 1)
        self.assertIn("distance, harder by", faults[0])

    def test_hull_cost(self):
        faults = self.change(self.copy(), "rules/ships.mdx", "| 3 | 250 |", "| 3 | 260 |")
        self.assertEqual(len(faults), 1)
        self.assertIn("hull cost", faults[0])

    def test_a_table_that_is_gone(self):
        faults = self.change(self.copy(), "rules/leaders.mdx", "| Rank | Points needed |", "| Step | Points needed |")
        self.assertTrue(any("no table 'Rank'" in f for f in faults), faults)

    def test_a_wrong_distance(self):
        faults = self.change(self.copy(), "rules/space-battle.mdx", "| 4 to 6 |", "| 4 to 9 |")
        self.assertEqual(len(faults), 1)
        self.assertIn("distance, cells", faults[0])

    def test_a_row_that_is_gone(self):
        faults = self.change(self.copy(), "rules/ships.mdx", "| Shield |", "| Screen |")
        self.assertTrue(any("no row 'Shield'" in f for f in faults), faults)

    def test_a_row_with_too_few_cells(self):
        faults = self.change(self.copy(), "rules/ships.mdx", "| 3 | 250 | 120 | 30 |", "| 3 | 250 |")
        self.assertTrue(any("hull space" in f for f in faults), faults)

    def test_one_number_by_hand(self):
        for page, old in (("remake/modes.mdx", '<HeldBack what="count" />'),
                          ("de/remake/bug-fixes.mdx", '<HeldBack what="list" />')):
            faults = self.change(self.copy(), page, old, "five")
            # The count stands twice on the page of the modes, so one of them written by hand leaves one use.
            self.assertEqual(len(faults), 1, faults)
            self.assertIn("HeldBack", faults[0])

    def test_no_import(self):
        faults = self.change(self.copy(), "remake/modes.mdx", "import HeldBack ", "import Held ")
        self.assertEqual(len(faults), 1)
        self.assertIn("HeldBack", faults[0])


if __name__ == "__main__":
    unittest.main()
