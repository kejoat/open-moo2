# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of check_mode_questions.py with synthetic sources."""
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_mode_questions as modes  # noqa: E402


class ModeQuestions(unittest.TestCase):
    """What the check finds in one made-up file; the entries nobody uses there are left out."""

    def found(self, text: str, name: str = "src/app.cpp") -> list[str]:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "src" / "app" / name
            path.parent.mkdir(parents=True)
            path.write_text(text, encoding="utf-8")
            return [p for p in modes.check(Path(tmp)) if "asks no more" not in p]

    def test_everybody_may_ask_for_the_program(self):
        self.assertEqual([], self.found("void f(Session& s) {\n    if (s.program_is_classic()) {\n    }\n}\n"))

    def test_the_game_is_asked_only_by_the_listed(self):
        body = "(const Session& session) {\n    return session.game_is_classic() ? 1 : 0;\n}\n"
        self.assertEqual([], self.found("int zoom_of_turn" + body))
        self.assertEqual(1, len(self.found("int new_window" + body)))
        self.assertEqual(1, len(self.found("int zoom_of_turn" + body, "src/other.cpp")))

    def test_the_fields_are_not_read(self):
        for line in ("if (session.game_mode == save::SidecarMode::classic) {", "g(s.program_mode.value_or(x));",
                     "if (session.sidecar->mode == save::SidecarMode::modern) {"):
            with self.subTest(line):
                self.assertEqual(1, len(self.found(f"void f(Session& session) {{\n    {line}\n}}\n")))

    def test_setting_and_the_kind_of_game_are_no_reading(self):
        for line in ("session.game_mode = save::SidecarMode::modern;", "co.mode = state.game_mode;",
                     "if (save::game_mode(*save) == save::GameMode::hotseat) {", "// session.game_mode is the raw field",
                     "row.icon = slot.game_mode;"):
            with self.subTest(line):
                self.assertEqual([], self.found(f"void f(Session& session) {{\n    {line}\n}}\n"))

    def test_an_entry_nobody_needs_is_told(self):
        with tempfile.TemporaryDirectory() as tmp:
            (Path(tmp) / "src" / "app").mkdir(parents=True)
            self.assertEqual(len(modes.GAME_ASKED) + len(modes.FIELD_READ), len(modes.check(Path(tmp))))


if __name__ == "__main__":
    unittest.main()
