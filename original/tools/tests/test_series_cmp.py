# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of original/tools/turncmp/series_cmp.py on made-up saves.
Run: py -3 -I -m unittest discover original/tools/tests"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'turncmp'))
import series_cmp as S  # noqa: E402

SIZE = 208000
COLONY, LEADER, PLAYER, TAIL = 0x25D, 0x19A9B, 0x1AA0E, 0x31B4C


def changed(*offsets: int) -> list:
    """The differences after changing bytes at the offsets."""
    a = bytes(SIZE)
    b = bytearray(a)
    for o in offsets:
        b[o] = 1
    return S.differences(a, bytes(b))


class SeriesCmpTest(unittest.TestCase):
    def test_differences_name_table_record_and_offset(self):
        self.assertEqual(changed(), [])
        self.assertEqual(changed(COLONY + 2 * 0x169 + 5, TAIL + 7), [('colony', 2, [5]), ('tail', 0, [7])])

    def test_answers_and_screen_marks_are_not_listed(self):
        self.assertEqual(S.rules_only(changed(0x257, 0x10, LEADER + 0x39, PLAYER + 0x5A1, PLAYER + 0xEA9 + 0x657,
                                              TAIL + 0x47C, TAIL + 0xCF2, COLONY + 0x115)), [])

    def test_the_same_fields_of_a_computer_empire_are_listed(self):
        self.assertEqual(S.rules_only(changed(PLAYER + 0xEA9 + 0x5A1)), [('player', 1, [0x5A1])])
        self.assertEqual(S.rules_only(changed(TAIL + 0x4A0)), [('tail', 0, [0x4A0])])     # an event slot

    def test_show(self):
        self.assertEqual(S.show([('ship', 3, list(range(10)))]), 'ship3:0,1,2,3,4,5,6,7+2')


if __name__ == '__main__':
    unittest.main()
