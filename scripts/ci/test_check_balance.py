# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_balance.py: this repository has no fault, and each kind of forgotten row or mark is found."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_balance as bal  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PAIR = {"en": "a", "de": "b"}


def row(**changes) -> dict:
    """A complete row of the switch fix.ai.one."""
    r = {"id": "fix.ai.one", "you": "easier", "how": "games", "issues": [1], **{name: PAIR for name in bal.TEXTS}}
    return {**r, **changes}


def entry(**changes) -> dict:
    """The entry of the switch fix.ai.one, as far as this check reads it."""
    return {"id": "fix.ai.one", "state": "switch", "built": "2026-12-20", "difficulty": "shifts", **changes}


def switch(recommended: bool = False) -> dict:
    """What the program says about a switch."""
    return {"recommended": recommended, "implemented": True, "en": "a", "de": "b", "held_back": False}


class Balance(unittest.TestCase):
    """Rows, marks and switches."""

    def look(self, rows: list, entries: list, registry: dict | None = None) -> tuple[str, str]:
        """Faults and notes as two texts."""
        bad, notes = bal.check(rows, {"fixes": entries}, {"fix.ai.one": switch()} if registry is None else registry)
        return " / ".join(bad), " / ".join(notes)

    def test_this_repository(self):
        self.assertEqual(bal.run(ROOT)[0], [])

    def test_complete(self):
        self.assertEqual(self.look([row()], [entry()]), ("", ""))

    def test_mark_without_row(self):
        self.assertIn("has no row", self.look([], [entry()])[0])

    def test_row_without_mark(self):
        self.assertIn("has a row, but", self.look([row()], [entry(difficulty="same")])[0])
        without = entry()
        del without["difficulty"]
        self.assertIn("has a row, but", self.look([row()], [without])[0])
        self.assertIn("needs an entry", self.look([row()], [])[0])

    def test_both_languages(self):
        for name in bal.TEXTS:
            self.assertIn(f"'{name}' needs", self.look([row(**{name: {"en": "a", "de": " "}})], [entry()])[0])

    def test_words(self):
        self.assertIn("'you'", self.look([row(you="kinder")], [entry()])[0])
        self.assertIn("'how'", self.look([row(how="guess")], [entry()])[0])
        self.assertIn("'issues'", self.look([row(issues=[])], [entry()])[0])
        self.assertIn("'difficulty' must", self.look([], [entry(difficulty="maybe")])[0])
        self.assertIn("twice", self.look([row(), row()], [entry()])[0])

    def test_new_switch_must_say(self):
        new = entry(built=bal.FIRST_DAY)
        del new["difficulty"]
        self.assertIn("says nothing about the difficulty", self.look([], [new])[0])
        self.assertEqual(self.look([], [{**new, "difficulty": "same"}])[0], "")
        self.assertIn("nobody has measured", self.look([], [{**new, "difficulty": "unknown"}])[1])
        self.assertEqual(self.look([], [{**new, "built": "2026-12-28"}])[0], "")

    def test_no_such_switch(self):
        self.assertIn("is no switch", self.look([row()], [], {})[0])
        self.assertIn("needs its 'title'", self.look([row(coming=True)], [], {})[0])
        self.assertEqual(self.look([row(coming=True, title=PAIR)], [], {})[0], "")

    def test_choice_without_an_entry(self):
        def look(**changes) -> str:
            registry = {"opt.ai.one": switch()}
            return " / ".join(bal.check([row(id="opt.ai.one", **changes)], {"fixes": [], "no_repair": ["opt.ai.*"]}, registry)[0])
        self.assertEqual(look(title=PAIR, recommended=False), "")
        self.assertIn("'title'", look(recommended=False))
        self.assertIn('"recommended": false', look(title=PAIR))
        self.assertIn('"recommended": false', look(title=PAIR, recommended=True))

    def test_coming_switch_has_come(self):
        unmarked = entry()
        del unmarked["difficulty"]
        bad = self.look([row(coming=True, title=PAIR)], [unmarked])[0]
        self.assertIn("take 'coming' out", bad)
        self.assertIn("has a row, but", bad)
        self.assertIn("take 'coming' out", self.look([row(coming=True, title=PAIR)], [entry()])[0])

    def test_rule_change_without_an_entry_and_a_row(self):
        registry = {"fix.ai.one": switch(), "opt.ai.new": switch(recommended=True), "opt.galaxy.big": switch()}
        bad = bal.check([row()], {"fixes": [entry()], "no_repair": ["opt.ai.new", "opt.galaxy.*"]}, registry, ["opt.galaxy.*"])[0]
        self.assertEqual(len(bad), 1)
        self.assertIn("opt.ai.new: has no entry", bad[0])

    def test_not_in_classic(self):
        self.assertIn("Classic", self.look([row()], [entry()], {"fix.ai.one": switch(recommended=True)})[0])


if __name__ == "__main__":
    unittest.main()
