# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""An older clone of vcpkg is brought to the commit that vcpkg.json names (scripts/vcpkg_commit.sh, Update-Vcpkg in build.ps1),
with small made-up repositories: no network."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_build_ps1  # noqa: E402

SCRIPT = Path(__file__).resolve().parents[1] / "vcpkg_commit.sh"


def git(folder: Path, *words: str) -> str:
    """Runs git with a made-up person and gives back what it prints."""
    who = ["-c", "user.name=test", "-c", "user.email=test@example.invalid", "-c", "commit.gpgsign=false"]
    return subprocess.run(["git", "-C", str(folder), *who, *words], capture_output=True, text=True, check=True).stdout.strip()


class VcpkgCommitTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="openmoo2 vcpkg ", ignore_cleanup_errors=True)
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        self.origin, self.clone, self.file = root / "origin", root / "clone", root / "vcpkg.json"
        self.origin.mkdir()
        git(self.origin, "init", "-q")
        self.old = self.commit("old")
        git(root, "clone", "-q", str(self.origin), str(self.clone))
        self.program = self.clone / ("vcpkg.exe" if os.name == "nt" else "vcpkg")
        self.program.write_text("a program", encoding="utf-8")

    def commit(self, text: str) -> str:
        """One more commit of vcpkg itself; its number."""
        (self.origin / "ports.txt").write_text(text, encoding="utf-8")
        git(self.origin, "add", "ports.txt")
        git(self.origin, "commit", "-q", "-m", text)
        return git(self.origin, "rev-parse", "HEAD")

    def update(self, commit: str) -> None:
        """The step of the build script of this system, in every PowerShell of a Windows computer."""
        self.file.write_text(json.dumps({"name": "x", "builtin-baseline": commit}, indent=2), encoding="utf-8")
        if os.name == "nt":
            for shell in test_build_ps1.SHELLS:
                test_build_ps1.run(shell, f"Update-Vcpkg '{self.clone}' '{commit}'")
        else:
            subprocess.run(["bash", str(SCRIPT), str(self.clone), str(self.file)], check=True, capture_output=True, text=True)

    def test_a_clone_that_knows_the_commit_stays_as_it_is(self):
        newer = self.commit("newer")
        git(self.clone, "pull", "-q")
        self.update(self.old)
        self.assertEqual(git(self.clone, "rev-parse", "HEAD"), newer)
        self.assertTrue(self.program.exists())

    def test_an_older_clone_gets_the_commit_and_a_new_program(self):
        wanted = self.commit("wanted")
        self.commit("later")
        self.update(wanted)
        self.assertEqual(git(self.clone, "rev-parse", "HEAD"), wanted)
        self.assertFalse(self.program.exists())

    def test_a_commit_that_nobody_has_is_an_error(self):
        with self.assertRaises((AssertionError, subprocess.CalledProcessError)):
            self.update("0" * 40)


if __name__ == "__main__":
    unittest.main()
