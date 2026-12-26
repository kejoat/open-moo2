# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of check_no_game_data.py: pictures, sounds and fonts (#64), names of files with passwords or keys (#1372), files that stay local."""
import subprocess
import sys
import tempfile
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


class SecretNamesTest(unittest.TestCase):
    """Only names, made up from the patterns of .gitignore; every file made here is empty."""

    def git(self, *args: str):
        """One git command in the made-up repository."""
        subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.org", "-c", "commit.gpgsign=false", *args],
                       cwd=self.folder, check=True, capture_output=True)

    def guard(self) -> tuple[int, str]:
        """Exit code and output of the guard in that repository."""
        done = subprocess.run([sys.executable, "-I", guard.__file__], cwd=self.folder, capture_output=True, text=True)
        return done.returncode, done.stdout

    def commit(self, name: str):
        """Adds one empty file."""
        (self.folder / name).touch()
        self.git("add", "-f", name)
        self.git("commit", "-q", "-m", "add")

    def remove(self, name: str):
        """Removes it again in a commit of its own."""
        self.git("rm", "-q", name)
        self.git("commit", "-q", "-m", "remove")

    def setUp(self):
        folder = tempfile.TemporaryDirectory(ignore_cleanup_errors=True)
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.git("init", "-q")
        self.commit("readme.md")
        refused, self.allowed = guard.secret_names()
        self.names = [pattern.replace("*", "made-up") for pattern in refused]

    def test_names(self):
        self.assertGreaterEqual(len(self.names), 10)  # the list of .gitignore was found as a whole
        self.assertEqual(len(self.allowed), 1)
        for name in self.names:
            for path in (name, f"tools/{name}", name.upper(), f"{name}/readme.md"):
                self.assertIsNotNone(guard.check_path(path), path)
        for path in (*self.allowed, "docs/keys.md", "src/key.hpp"):
            self.assertIsNone(guard.check_path(path), path)

    def test_a_clean_repository_passes(self):
        self.commit(self.allowed[0])
        code, text = self.guard()
        self.assertEqual(code, 0, text)

    def test_a_file_in_the_tree_is_named_once(self):
        self.commit(self.names[-1])
        code, text = self.guard()
        self.assertEqual((code, text.count(self.names[-1])), (1, 1), text)

    def test_a_file_that_a_later_commit_removes_is_still_found(self):
        self.commit(self.names[-1])
        self.remove(self.names[-1])
        code, text = self.guard()
        self.assertEqual(code, 1, text)
        self.assertIn(f"{self.names[-1]}: in commit ", text)

    def test_a_file_on_a_merged_branch_is_found(self):
        self.git("checkout", "-q", "-b", "side")
        self.commit(self.names[-1])
        self.remove(self.names[-1])
        self.git("checkout", "-q", "-")
        self.commit("other.md")
        self.git("merge", "-q", "--no-ff", "-m", "merge", "side")
        self.assertIn(f"{self.names[-1]}: in commit ", self.guard()[1])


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
