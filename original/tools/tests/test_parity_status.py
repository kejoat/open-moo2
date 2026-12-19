# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The real parity list parses (every row has an allowed class/state pair) and every difference row has an ID."""
import pathlib
import sys
import unittest

REPO = pathlib.Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO / "scripts"))
import parity_status  # noqa: E402


class ParityFileTest(unittest.TestCase):
    def test_file_parses(self):
        text = parity_status.DEFAULT_FILE.read_text(encoding="utf-8")
        diffs, cov, checklist = parity_status.parse(text)
        self.assertGreater(len(diffs), 20)
        self.assertEqual(len({d["id"] for d in diffs}), len(diffs), "duplicate row id")
        self.assertGreater(len(cov), 5)
        self.assertGreater(len(checklist), 5)


if __name__ == "__main__":
    unittest.main()
