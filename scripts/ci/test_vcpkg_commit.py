# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""An older clone of vcpkg is brought to the commit that vcpkg.json names (scripts/vcpkg_commit.sh, Update-Vcpkg in build.ps1),
with small made-up repositories: no network."""
import json
import os
import shutil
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
        self.root = Path(tmp.name)
        self.origin, self.first = self.root / "origin", self.root / "first"
        self.origin.mkdir()
        git(self.origin, "init", "-q")
        self.old = self.commit("old")
        git(self.root, "clone", "-q", str(self.origin), str(self.first))

    def commit(self, text: str) -> str:
        """One more commit of vcpkg itself; its number."""
        (self.origin / "ports.txt").write_text(text, encoding="utf-8")
        git(self.origin, "add", "ports.txt")
        git(self.origin, "commit", "-q", "-m", text)
        return git(self.origin, "rev-parse", "HEAD")

    def update(self, clone: Path, commit: str, shell: str) -> None:
        """The step of the build script of this system."""
        if os.name == "nt":
            test_build_ps1.run(shell, f"Update-Vcpkg '{clone}' '{commit}'")
            return
        file = self.root / "vcpkg.json"
        file.write_text(json.dumps({"name": "x", "builtin-baseline": commit}, indent=2), encoding="utf-8")
        subprocess.run([shell, str(SCRIPT), str(clone), str(file)], check=True, capture_output=True, text=True)

    def clones(self):
        """A clone of its own with a program in it for every shell of this computer, one after the other."""
        for shell in test_build_ps1.SHELLS if os.name == "nt" else ["bash"]:
            clone = self.root / f"clone {shell}"
            shutil.copytree(self.first, clone)
            program = clone / ("vcpkg.exe" if os.name == "nt" else "vcpkg")
            program.write_text("a program", encoding="utf-8")
            with self.subTest(shell=shell):
                yield shell, clone, program

    def test_a_clone_that_is_newer_stays_as_it_is(self):
        newer = self.commit("newer")
        git(self.first, "pull", "-q")
        for shell, clone, program in self.clones():
            self.update(clone, self.old, shell)
            self.assertEqual(git(clone, "rev-parse", "HEAD"), newer)
            self.assertTrue(program.exists())

    def test_an_older_clone_gets_the_commit_and_a_new_program(self):
        wanted = self.commit("wanted")
        self.commit("later")
        for shell, clone, program in self.clones():
            self.update(clone, wanted, shell)
            self.assertEqual(git(clone, "rev-parse", "HEAD"), wanted)
            self.assertFalse(program.exists())

    def test_an_update_that_stopped_halfway_is_taken_up_again(self):
        wanted = self.commit("wanted")
        for shell, clone, program in self.clones():
            (clone / "ports.txt").write_text("changed by hand", encoding="utf-8")
            with self.assertRaises((AssertionError, subprocess.CalledProcessError)):
                self.update(clone, wanted, shell)  # fetched, but the files of the commit cannot be put there
            self.assertEqual(git(clone, "rev-parse", "HEAD"), self.old)
            git(clone, "checkout", "-q", "ports.txt")
            self.update(clone, wanted, shell)
            self.assertEqual(git(clone, "rev-parse", "HEAD"), wanted)
            self.assertFalse(program.exists())

    def test_a_commit_that_nobody_has_is_an_error(self):
        for shell, clone, _ in self.clones():
            with self.assertRaises((AssertionError, subprocess.CalledProcessError)):
                self.update(clone, "0" * 40, shell)


if __name__ == "__main__":
    unittest.main()
