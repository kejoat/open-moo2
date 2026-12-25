# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_game_rules.py with single statements, a small tree and the project itself."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_game_rules  # noqa: E402

SCREEN = "src/app/src/screen.cpp"
HEADER = "src/sim/include/openmoo2/sim/x.hpp"


class GameRules(unittest.TestCase):
    def refused(self, text: str, name: str = SCREEN) -> bool:
        return bool(check_game_rules.check_text(name, text))

    def all_refused(self, name: str, *texts: str) -> None:
        for text in texts:
            with self.subTest(text):
                self.assertTrue(self.refused(text, name))
                self.assertFalse(self.refused(text + "  // raw rules: a test of the check", name))
                self.assertTrue(self.refused(text + "  // raw rules:", name))

    def all_pass(self, name: str, *texts: str) -> None:
        for text in texts:
            with self.subTest(text):
                self.assertEqual(check_game_rules.check_text(name, text), [])

    def test_raw_tables(self) -> None:
        self.all_refused(SCREEN, '#include "openmoo2/content/rule_set.hpp"', "const content::GameRules& raw = tables;",
                         "auto rules = content::load_game_rules(root);",
                         "sim::apply_rule_fixes(combat, active_rule_options(session));",
                         'log("see https://x"); sim::apply_rule_fixes(rules, ids);')
        for folder in ("campaign", "scripting", "mods", "ui", "save", "sim"):
            self.all_refused(f"src/{folder}/src/x.cpp", "auto r = content::load_game_rules(root);",
                             "const content::GameRules& r = x;")
        for folder in ("campaign", "scripting", "mods", "ui", "save", "app"):
            self.all_refused(f"src/{folder}/src/x.cpp", "sim::apply_rule_fixes(rules, ids);",
                             "run->options = sim::tactical_options_from(ids);", "const auto v = sim::view_options_from(ids);")

    def test_a_part_without_its_pointer(self) -> None:
        self.all_refused(SCREEN, "const sim::LeaderRules& rules = play_rules(session)->leaders;",
                         "const sim::ResearchRules& rules =\n    play_rules(session)->research;",
                         "const auto& rules = *play_rules(session);",
                         "const auto* design = &play_rules(session)->design;",
                         "run->a_long_name_of_a_member =\n    &play_rules(at.session)->design;",
                         "const sim::Economy economy(*state, play_rules(session)->economy);",
                         "sim::Research research(state,\n    play_rules(session)->research);",
                         "for (const auto& w : play_rules(session)->design.weapon) {",
                         "const std::span<const int> costs = play_rules(session)->research.field_cost;",
                         "const sim::LeaderRules& f(const Session& s) { return play_rules(s)->leaders; }",
                         "const auto& row = new_game_rules(session)->design.weapon[3];")

    def test_views(self) -> None:
        self.all_refused(SCREEN, "auto v = sim::galaxy_view(*state, viewer, {});",
                         "auto v = save::to_leaders_view(\n    save, viewer, a(b, c), name, -1, waiting, {});",
                         "auto v = sim::galaxy_view(*state, viewer, sim::ViewOptions{});", "const sim::ViewOptions none;")
        self.all_refused(HEADER, "GalaxyView galaxy_view(const GameState& s, const ViewOptions& options = {});",
                         "GalaxyView galaxy_view(const GameState& s, PlayerId v, const ViewOptions& = {});",
                         "GalaxyView galaxy_view(const GameState& s, PlayerId v, ViewOptions options = {});",
                         "TacticalBattle(TacticalState& s, const TacticalOptions& options =\n    TacticalOptions{});")
        self.all_pass(SCREEN, "auto v = sim::galaxy_view(*state, viewer, session_view_options(session));",
                      "auto v = to_leaders_view_after(save, viewer, rules, {}, name, -1, w, options);",
                      "auto v = sim::galaxy_view(*state, all, {});  // raw rules: everything is seen",
                      "auto v = sim::galaxy_view(\n    *state, all, {});  // raw rules: everything is seen",
                      "auto v = sim::galaxy_view(  // raw rules: everything is seen\n    *state, all, {});")
        self.all_pass(HEADER, "GalaxyView galaxy_view(const GameState& s, const ViewOptions& options);",
                      "struct Env {\n    TacticalOptions options{};\n};")

    def test_right_ways(self) -> None:
        self.all_pass(SCREEN, "const auto rules = play_rules(session);",
                      "const sim::LeaderRules rules = play_rules(session)->leaders;",
                      "return sim::plan_move(*state, *play_rules(session), session.viewer, ships, star);",
                      "const auto left = sim::Economy(*state, play_rules(session)->economy).officer_level(3);",
                      "const sim::ResearchRules& rules = held->research;",
                      "const sim::NewGameRules& start = rules->new_game;",
                      "const auto& name = play_rules(session)->options.front();",
                      "gs.options = sim::galaxy_options_from(chosen);")
        self.all_pass(HEADER, "void apply_rule_fixes(TurnRules& rules, std::span<const std::string> enabled);")
        self.all_pass("src/content/src/rule_set.cpp", "Expected<GameRules, std::string> load_game_rules(")
        self.all_pass("src/app/src/rules_of_game.cpp", "std::shared_ptr<const content::GameRules> tables;")

    def test_comments_and_texts(self) -> None:
        self.all_pass(SCREEN, "// content::GameRules stay behind the accessor", "/* content::GameRules stay there */",
                      "/*\n   apply_rule_fixes() is called by rules_of_game.cpp\n*/",
                      'OPENMOO2_LOG_INFO("app", "no GameRules here");', 'const auto text = R"(GameRules "and" more)";')
        # A quotation mark in a number or a character hides nothing behind it.
        self.all_refused(SCREEN, "int n = 1'000; sim::apply_rule_fixes(rules, ids);",
                         "char c = '\"'; sim::apply_rule_fixes(rules, ids);")
        self.assertEqual(check_game_rules.check_text(SCREEN, "/*\n*/\nint a;\n\napply_rule_fixes(a, b);")[0][0], 5)

    def test_the_marker_is_for_its_statement(self) -> None:
        text = "GameRules a;  // raw rules: this one\nGameRules b;\n"
        self.assertEqual([n for n, _, _ in check_game_rules.check_text(SCREEN, text)], [2])

    def test_tree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            for name, text in {SCREEN: "int x;\nsim::apply_rule_fixes(a, b);\n", "tests/app/a.cpp": "GameRules g;\n",
                               "src/app/src/fine.cpp": "const auto r = play_rules(session);\n"}.items():
                path = Path(tmp) / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
            problems = check_game_rules.check(Path(tmp))
            self.assertEqual(len(problems), 1)
            self.assertIn(f"{SCREEN}:2: ", problems[0])

    def test_project(self) -> None:
        self.assertEqual(check_game_rules.check(Path(__file__).resolve().parents[2]), [])


if __name__ == "__main__":
    unittest.main()
