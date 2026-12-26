# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the packaging files and of build.ps1 that need no package: values that must agree between two files, and the
script's behaviour in Windows PowerShell 5.1 (those run on Windows only)."""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
ISS = (ROOT / "packaging/windows/openmoo2.iss").read_text(encoding="utf-8-sig")
# Build number of the Windows 10 versions a document may name as the oldest one (Microsoft's release list)
WINDOWS_BUILDS = {"1809": 17763, "1903": 18362, "1909": 18363, "2004": 19041}


def notices() -> str:
    return (ROOT / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")


class SetupScriptTest(unittest.TestCase):
    def test_oldest_windows_is_the_documented_one(self):
        for doc in ("packaging/README.txt", "docs/installation.md"):
            text = (ROOT / doc).read_text(encoding="utf-8")
            version = re.search(r"Windows 10 \(?version (\d{4})", text)
            self.assertIsNotNone(version, doc)
            self.assertIn(f"\nMinVersion=10.0.{WINDOWS_BUILDS[version[1]]}\n", ISS, doc)

    def test_folder_page_is_always_shown(self):
        self.assertIn("\nDisableDirPage=no\n", ISS)

    def test_portable_mode_is_checked_where_it_is_chosen(self):
        code = ISS[ISS.index("[Code]"):]
        self.assertIn("CurPageID <> wpSelectTasks", code)
        # A plain MsgBox waits for a click in an unattended setup.
        self.assertIsNone(re.search(r"(?<!Suppressible)\bMsgBox\(", code))

    def test_every_own_message_exists_in_both_languages(self):
        en, de = (set(re.findall(rf"^{lang}\.(\w+)=", ISS, re.M)) for lang in ("en", "de"))
        self.assertEqual(en, de)
        used = set(re.findall(r"\{cm:(\w+)\}", ISS)) | set(re.findall(r"Problem := '(\w+)'", ISS))
        self.assertLessEqual(used, en)

    def test_update_clears_every_rule_folder(self):
        for folder in (ROOT / "data/rules").iterdir():
            self.assertIn(f'Type: files; Name: "{{app}}\\data\\rules\\{folder.name}\\*.rules"', ISS)


class LicenceTest(unittest.TestCase):
    def test_own_licence_copies_are_in_the_notices(self):
        files = list((ROOT / "packaging/licenses").glob("*/*.txt"))
        self.assertGreaterEqual(len(files), 2)
        for f in files:
            self.assertIn(f"licenses/{f.name}", notices())

    def test_runtime_licences_belong_to_the_pinned_runtime(self):
        script = (ROOT / "packaging/linux/build-appimage.sh").read_text(encoding="utf-8")
        release = re.search(r"type2-runtime/releases/download/(\d+)/", script)[1]
        self.assertIn(f"release {release}", (ROOT / "packaging/licenses/linux/appimage-runtime.txt").read_text(encoding="utf-8"))
        self.assertIn(f"type2-runtime/tree/{release}", notices())


@unittest.skipUnless(sys.platform == "win32" and shutil.which("powershell"), "Windows PowerShell 5.1 only")
class BuildScriptTest(unittest.TestCase):
    """`build.ps1 clean` in a source folder without git history (a downloaded archive)."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="openmoo2 build ")
        self.addCleanup(self.tmp.cleanup)
        self.repo = Path(self.tmp.name)
        shutil.copy(ROOT / "build.ps1", self.repo)
        self.build = self.repo / "local/build/windows-debug"
        self.build.mkdir(parents=True)
        self.file = self.build / "openmoo2.exe"
        self.file.write_bytes(b"x")

    def clean(self) -> subprocess.CompletedProcess:
        env = {k: v for k, v in os.environ.items() if k.upper() not in ("OPENMOO2_LOCAL_DIR", "PSMODULEPATH")}
        env["GIT_CEILING_DIRECTORIES"] = str(self.repo.parent)
        return subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File",
                               str(self.repo / "build.ps1"), "clean"], capture_output=True, text=True, errors="replace",
                              env=env, creationflags=subprocess.CREATE_NO_WINDOW)

    def test_without_git_history(self):
        r = self.clean()
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("git-common-dir not available", r.stdout + r.stderr)
        self.assertFalse(self.build.exists())

    def test_a_file_in_use_is_an_error(self):
        with open(self.file, "rb"):  # Python opens without the right to delete, like a running program
            r = self.clean()
        self.assertNotEqual(r.returncode, 0, r.stdout)
        self.assertNotIn("removed", r.stdout)
        self.assertTrue(self.file.exists())


if __name__ == "__main__":
    unittest.main()
