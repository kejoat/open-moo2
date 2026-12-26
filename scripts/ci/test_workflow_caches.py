# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The caches of the server's workflows: a changed recipe of a library (cmake/vcpkg-ports) needs a new cache."""
import re
import unittest
from pathlib import Path

WORKFLOWS = Path(__file__).resolve().parents[2] / ".github" / "workflows"


class WorkflowCachesTest(unittest.TestCase):
    def test_keys_of_the_library_caches_know_our_recipes(self):
        keys = [(file.name, line.strip()) for file in sorted(WORKFLOWS.glob("*.yml"))
                for line in file.read_text(encoding="utf-8").splitlines() if re.match(r"\s*key: vcpkg-", line)]
        self.assertGreater(len(keys), 0)
        for name, key in keys:
            with self.subTest(workflow=name, key=key):
                self.assertIn("hashFiles('vcpkg.json', 'cmake/**')", key)


if __name__ == "__main__":
    unittest.main()
