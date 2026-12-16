# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the new-game state comparison tool (synthetic saves, no game files)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import newgame_state_cmp as C  # noqa: E402


class CompareTest(unittest.TestCase):
    def setUp(self):
        self.a = bytearray(C.EXPECTED_SIZE)
        self.b = bytearray(C.EXPECTED_SIZE)

    def test_identical_files(self):
        res = C.compare(bytes(self.a), bytes(self.b))
        self.assertEqual(res["total"], 0)
        self.assertEqual(res["counts"], {})

    def test_regions_and_offsets(self):
        self.b[0x25D + 5 * 0x169 + 1] = 7  # colony 5, byte +1
        self.b[0x25D + 9 * 0x169 + 1] = 7  # colony 9, byte +1
        self.b[0x1AA0E + 0x28] = 1  # player 0, byte +0x28
        self.b[0x31B4C + 3] = 1  # tail
        self.b[0x21F56] = 5  # ship count
        res = C.compare(bytes(self.a), bytes(self.b))
        self.assertEqual(res["regions"]["colony"]["bytes"], 2)
        self.assertEqual(res["regions"]["colony"]["records"], 2)
        self.assertEqual(res["regions"]["colony"]["offsets"][1], [5, 9])
        self.assertEqual(res["regions"]["player"]["offsets"][0x28], [0])
        self.assertEqual(res["regions"]["tail"]["bytes"], 1)
        self.assertEqual(res["counts"], {"ship_count": [0, 5]})
        self.assertEqual(res["total"], 4)
        out = C.text(res, [])
        self.assertIn("colony: 2 differing bytes in 2 of 250 records", out)
        self.assertIn("1(2)", out)
        self.assertIn("31b4f-31b4f", out)

    def test_detail_and_ranges(self):
        self.b[0x17AD3 + 0x33] = 4
        text = C.detail(bytes(self.a), bytes(self.b), "star:0")
        self.assertEqual(text, "star[0]+0x33: original 00 mine 04")
        self.assertEqual(C.ranges([1, 2, 3, 7, 9, 10]), [(1, 3), (7, 7), (9, 10)])
        with self.assertRaises(SystemExit):
            C.detail(bytes(self.a), bytes(self.b), "nonsense")

    def test_exit_codes(self):
        import tempfile
        with tempfile.TemporaryDirectory() as d:
            p, q = Path(d) / "a.GAM", Path(d) / "b.GAM"
            p.write_bytes(bytes(self.a))
            q.write_bytes(bytes(self.b))
            self.assertEqual(C.main([str(p), str(q)]), 0)
            self.b[0x25D] = 1
            q.write_bytes(bytes(self.b))
            self.assertEqual(C.main([str(p), str(q)]), 1)
            self.assertEqual(C.main([str(p), str(Path(d) / "missing.GAM")]), 2)


if __name__ == "__main__":
    unittest.main()
