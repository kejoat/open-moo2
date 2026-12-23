# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_empire_codes.py with single lines and a small tree."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_empire_codes  # noqa: E402


class CheckEmpireCodesTest(unittest.TestCase):
    def found(self, line: str) -> bool:
        """Whether the check reports the line."""
        return bool(check_empire_codes.check_text(line))

    def test_raw_codes_are_found(self):
        for line in ("if (owner < 8) {", "if (o >= 0 && o < 8) {", "if (attacker == 0xA) {", "return p < 15 ? 0 : 1;",
                     "if (s_.defender_player > 8) {", "if (S.u8(i, sf::owner) > 9) {", "if (sh.i8(i, kShOwner) >= 8) {",
                     "if ((w & 0xF) == 9) {", "side = 8;", "if ((w & kPopRace) < 8) {", "v |= 1 << (owner & 7);",
                     "arr[p & 7U]"):
            with self.subTest(line):
                self.assertTrue(self.found(line))

    def test_other_numbers_pass(self):
        for line in ("if (lay.special(owner)) {", "for (int p = 0; p < 8; ++p) {", "if (turns < 10) {",
                     "if (owner == 3) {", "if (owner < 80) {", "x = bits >> (star & 7);", "// owner < 8 is an empire",
                     "if (race == 7) {  // not an empire: a menu row"):
            with self.subTest(line):
                self.assertFalse(self.found(line))

    def test_tree(self):
        with tempfile.TemporaryDirectory() as tmp:
            for name, text in {"src/sim/src/a.cpp": "int x;\nif (owner < 8) {}\n", "src/ui/src/b.cpp": "owner < 8\n",
                               "src/sim/include/empire_layout.hpp": "owner < 8\n"}.items():
                path = Path(tmp) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            problems = check_empire_codes.check(Path(tmp))
        self.assertEqual(len(problems), 1)
        self.assertTrue(problems[0].startswith("src/sim/src/a.cpp:2:"))

    def test_this_repository(self):
        self.assertEqual(check_empire_codes.check(Path(__file__).resolve().parents[2]), [])


if __name__ == "__main__":
    unittest.main()
