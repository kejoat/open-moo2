# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of scripts/parity_status.py (synthetic parity lists, no repository files)."""
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent))
import parity_status as ps  # noqa: E402

HEAD = "| ID | Area | Difference | Class | State | Evidence |\n|---|---|---|---|---|---|\n"
COV = ("| Area | Evidence for 1.0 | State | Exists | Missing |\n|---|---|---|---|---|\n"
       "| files | round trip | {c1} | a | b |\n| rng | draws | {c2} | a | b |\n")
CHECK = "## Release checklist\n\n- [{a}] first\n- [{b}] second\n- [ ] owner go\n"


def doc(rows, c1="met", c2="met", a="x", b="x"):
    """A parity file with the given rows."""
    return "# T\n\n" + HEAD + rows + "\n" + COV.format(c1=c1, c2=c2) + "\n" + CHECK.format(a=a, b=b)


class ParityStatusTest(unittest.TestCase):
    def run_doc(self, text):
        """The summary made from it."""
        return ps.summarise(*ps.parse(text))

    def test_counts_and_closed(self):
        s = self.run_doc(doc("| B1 | a | d | Blocker | fixed | e |\n| S1 | a | d | Should | known issue | e |\n"
                             "| A1 | a | d | Accepted | approved | e |\n"))
        self.assertEqual(s["counts"]["Blocker"], {"fixed": 1})
        self.assertTrue(s["list_closed"])
        self.assertTrue(s["ready"])

    def test_open_blocker_and_pending(self):
        s = self.run_doc(doc("| B1 | a | d | Blocker | open | e |\n| A1 | a | d | Accepted | pending | e |\n"))
        self.assertEqual(s["open_blockers"], ["B1"])
        self.assertEqual(s["accepted_pending"], ["A1"])
        self.assertFalse(s["list_closed"])
        self.assertFalse(s["ready"])

    def test_coverage_and_checklist_block_ready(self):
        s = self.run_doc(doc("| B1 | a | d | Blocker | fixed | e |\n", c2="partial", a=" "))
        self.assertEqual(s["coverage"], {"met": 1, "partial": 1, "missing": 0})
        self.assertEqual(s["coverage_not_met"], ["rng"])
        self.assertEqual(s["checklist_open"], ["first"])
        self.assertTrue(s["list_closed"])
        self.assertFalse(s["ready"])

    def test_bad_state_is_an_error(self):
        with self.assertRaises(ps.ParityError):
            ps.parse(doc("| B1 | a | d | Blocker | approved | e |\n"))
        with self.assertRaises(ps.ParityError):
            ps.parse(doc("| B1 | a | d | Nope | open | e |\n"))

    def test_missing_table_is_an_error(self):
        with self.assertRaises(ps.ParityError):
            ps.parse("# nothing\n")

    def test_render_and_main(self):
        text = doc("| B1 | a | d | Blocker | open | e |\n")
        out = ps.render(self.run_doc(text))
        self.assertIn("Open Blockers:   B1", out)
        self.assertIn("Ready for the owner's release decision: NO", out)
        self.assertEqual(ps.main(["--file", "does-not-exist.md"]), 2)


if __name__ == "__main__":
    unittest.main()
