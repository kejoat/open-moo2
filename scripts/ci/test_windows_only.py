# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The Python job of CI runs on Linux: a test file that skips there must be started by the Windows ctest (#2317)."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WINDOWS_ONLY = re.compile(r'''@unittest\.(?:skipUnless\((?:os\.name == "nt"|sys\.platform == "win32")|skipIf\((?:os\.name != "nt"|sys\.platform != "win32"))''')


class WindowsOnlyTests(unittest.TestCase):
    def test_each_is_started_by_ctest(self):
        cmake = (ROOT / "tests/CMakeLists.txt").read_text(encoding="utf-8")
        found = [p.name for p in sorted((ROOT / "scripts/ci").glob("test_*.py"))
                 if WINDOWS_ONLY.search(p.read_text(encoding="utf-8"))]
        self.assertIn("test_build_ps1.py", found)  # else the pattern finds nothing any more
        for name in found:
            self.assertIn(f"-p {name}", cmake, f"{name} skips on Linux and no ctest starts it")


if __name__ == "__main__":
    unittest.main()
