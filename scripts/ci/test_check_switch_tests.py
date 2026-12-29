# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""check_switch_tests.py on a made-up tree: each of its three questions finds its fault (#2317)."""
import tempfile
import unittest
from pathlib import Path

import check_switch_tests as checker

REGISTRY = '''{"fix.ui.shown", F, false, true, "a"},
{"fix.ui.stub", F, false, false, "b"},
'''
APP = 'bool shown(const Session& s) { return rule_option_on(s, "fix.ui.shown"); }\n'
FIXES = 'rules.small.fix_shown = on("fix.ui.shown");\n'


class SwitchTests(unittest.TestCase):
    def faults(self, files: dict[str, str], unnamed=None, unasked=None) -> list[str]:
        tree = {checker.REGISTRY: REGISTRY, "src/app/src/app.cpp": APP,
                "tests/app/screen_test.cpp": 'choose(s, {"fix.ui.shown"});\n', **files}
        with tempfile.TemporaryDirectory() as folder:
            for name, text in tree.items():
                path = Path(folder) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            return checker.check(Path(folder), unnamed or {}, unasked or {})

    def test_a_named_and_asked_switch_is_fine(self):
        self.assertEqual(self.faults({}), [])

    def test_a_list_or_a_comment_names_nothing(self):
        found = self.faults({"tests/app/screen_test.cpp": '// "fix.ui.shown"\n',
                             "tests/sim/rule_options_test.cpp": '"fix.ui.shown"\n'})
        self.assertEqual(len(found), 1)
        self.assertIn("no test names it", found[0])

    def test_a_test_with_game_data_names_nothing(self):
        case = 'TEST_CASE("a { b (needs MOO2_LBX_DIR)", "[app][data]") {\n    choose(s, {"fix.ui.shown"});\n}\n'
        for files in ({"tests/app/screen_test.cpp": case},
                      {"tests/app/screen_test.cpp": "\n",
                       "tests/app/screen_data_test.cpp": 'choose(s, {"fix.ui.shown"});\n'}):
            self.assertIn("no test names it", self.faults(files)[0])
        both = case + 'TEST_CASE("c", "[app]") {\n    choose(s, {"fix.ui.shown"});\n}\n'
        self.assertEqual(self.faults({"tests/app/screen_test.cpp": both}), [])

    def test_a_screen_switch_needs_a_screen_test(self):
        files = {"tests/app/screen_test.cpp": "\n", "tests/sim/flag_test.cpp": 'with({"fix.ui.shown"});\n'}
        self.assertIn("no test of app, ui or campaign", self.faults(files)[0])
        self.assertEqual(self.faults(files, unasked={"fix.ui.shown": "why"}), [])

    def test_a_flag_that_nobody_reads(self):
        files = {checker.FIXES: FIXES, "src/sim/include/s.hpp": "bool fix_shown = false;\n"}
        self.assertIn("nothing reads it", self.faults(files)[0])
        in_a_text = {**files, "src/app/src/log.cpp": 'log("fix.ui.fix_shown");\n'}
        self.assertIn("nothing reads it", self.faults(in_a_text)[0])
        for read in ("if (rules.small.fix_shown) {}\n", "bool f() { return fix_shown || other; }\n"):
            self.assertEqual(self.faults({**files, "src/sim/src/turn.cpp": read}), [])

    def test_an_entry_that_is_not_needed_is_a_fault(self):
        found = self.faults({}, unnamed={"fix.ui.shown": "why", "fix.ui.gone": "why"})
        self.assertEqual(len(found), 2)


if __name__ == "__main__":
    unittest.main()
