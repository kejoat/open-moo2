# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_no_game_data.py: pictures, sounds and fonts (#64), files that stay local."""
import subprocess
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import check_no_game_data as guard  # noqa: E402

NONE: frozenset[str] = frozenset()


class WebsiteMediaTest(unittest.TestCase):
    def test_own_art_is_allowed(self):
        self.assertIsNone(guard.check_media("website/public/favicon.svg", ".svg", NONE))
        self.assertIsNone(guard.check_media("website/src/assets/art/logo.svg", ".svg", NONE))

    def test_other_pictures_in_website_fail(self):
        self.assertIn("own-art", guard.check_media("website/src/assets/shot.png", ".png", NONE))
        self.assertIn("own-art", guard.check_media("website/public/x.webp", ".webp", NONE))

    def test_fonts_and_sounds_in_website_fail(self):
        self.assertIsNotNone(guard.check_media("website/public/font.woff2", ".woff2", NONE))
        self.assertIsNotNone(guard.check_media("website/src/a.wav", ".wav", NONE))

    def test_screenshots_must_be_listed(self):
        self.assertIsNotNone(guard.check_media("docs/screenshots/map.png", ".png", NONE))
        self.assertIsNone(guard.check_media("docs/screenshots/map.png", ".png", frozenset({"map.png"})))

    def test_the_rule_holds_in_the_whole_tree(self):
        # What `openmoo2-tool image export` and `sound export` write, in folders a contributor may choose.
        for path in ("docs/re/title.png", "tests/data/SOUND_001.wav", "src/ui/a.JPG", "out/menu/MAINMENU_0000_049.png"):
            self.assertIsNotNone(guard.check_path(path), path)
        self.assertIsNotNone(guard.check_path("out/text/ESTRINGS_000.txt"))  # and its text dumps
        self.assertIsNone(guard.check_path("packaging/icon/openmoo2.png"))

    def test_code_and_text_are_not_media(self):
        self.assertIsNone(guard.check_media("website/src/components/StarMap.astro", ".astro", NONE))
        self.assertIsNone(guard.check_media("docs/re/formats/lbx.md", ".md", NONE))


class LocalFilesTest(unittest.TestCase):
    # paths .gitignore names; `git add -f` gets past .gitignore, the guard must not let them through
    LOCAL = ("ORIGIN.md", "CLAUDE.md", "STATUS.md", ".mcp.json", ".ignore", "local/x.txt", ".claude/x.md", "a/SAVE1.GAM")

    def test_files_that_stay_local_fail(self):
        for path in self.LOCAL:
            self.assertIsNotNone(guard.check_path(path), path)

    def test_gitignore_names_the_same(self):
        root = Path(__file__).resolve().parents[2]
        out = subprocess.run(["git", "check-ignore", "--no-index", "--stdin"], input="\n".join(self.LOCAL).encode(), cwd=root,
                             capture_output=True).stdout.decode()
        self.assertEqual(set(self.LOCAL) - set(out.split("\n")), set())

    def test_similar_names_are_allowed(self):
        self.assertIsNone(guard.check_path("docs/re/ORIGIN.md"))  # .gitignore names only the one in the root


if __name__ == "__main__":
    unittest.main()
