# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the offsets of a save (save_layout.py) and that the tools read the options there (#1026). No game data.

Run: py -3 -I -m unittest discover original/tools/tests
"""
import json
import subprocess
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
sys.path.insert(0, str(TOOLS / "turncmp"))
import economy  # noqa: E402
import save_layout as layout  # noqa: E402
import savecmp  # noqa: E402


class LayoutTest(unittest.TestCase):
    def test_options(self):
        """The options of a new game at the places the live checks found (docs/re/formats/save.md)."""
        got = [layout.save_offset(a) for a in (0x191BDE, 0x191CAF, 0x191CB0, 0x191CB1, 0x191CB2, 0x191CB4, 0x191CB5)]
        self.assertEqual(got, [0x30, 0x101, 0x102, 0x103, 0x104, 0x106, 0x107])
        self.assertEqual((layout.OPT_EVENTS, layout.OPT_INVADERS, layout.OPT_GALAXY), (0x30, 0x101, 0x104))

    def test_header_and_counts(self):
        got = [layout.save_offset(a) for a in (0x18AFD8, 0x191F3A, 0x1B1E34, 0x19199A, 0x191998)]
        self.assertEqual(got, [0x29, 0x2D, 0x257, 0x17AD1, 0x1AA0C])

    def test_globals_behind_the_ships(self):
        """The list behind the ship table agrees with the regions savecmp.py knows and ends at the reserved block."""
        self.assertEqual(layout.TAIL_START, savecmp.SHIP.end)
        self.assertEqual(layout.save_offset(0x19199C), savecmp.GALAXY.start)
        self.assertEqual(layout.save_offset(0x192BA4), savecmp.EVENT.start)
        self.assertEqual(layout.save_offset(0x192BA4), economy.EVENT_OFF)
        self.assertEqual(layout.COUNCIL_SESSION, savecmp.COUNCIL.start)
        self.assertEqual(layout.save_offset(0x1911B0), savecmp.INVADERS.start + 0x3C)
        self.assertEqual(layout.save_offset(0x191990) + 2, savecmp.MAP_VIEW.end)

    def test_not_in_a_save(self):
        for a in (0x1920E0, 0x192BF6 + 0x1000, 0x191BDB, 0x191BDC + 0x229):
            with self.assertRaises(KeyError):
                layout.save_offset(a)


class LeadersCasesTest(unittest.TestCase):
    """The case writer hands the models the options of the save, not other bytes of it."""

    @staticmethod
    def inputs(change) -> dict:
        """What the stages get for an empty save with the bytes of `change` set. In a process of its own: the case writer
        imports modules that replace routines of the models, which would change the other tests."""
        code = ("import json, sys; sys.path.insert(0, sys.argv[1]); import leaders_save_cases as leaders\n"
                f"data = bytearray({economy.SAVE_SIZE})\n"
                "for at, value in json.loads(sys.argv[2]): data[at] = value\n"
                "print(json.dumps(leaders.inputs(bytes(data))))")
        run = subprocess.run([sys.executable, "-I", "-c", code, str(TOOLS), json.dumps(list(change.items()))],
                             capture_output=True, text=True, check=True)
        return json.loads(run.stdout)

    def test_options(self):
        got = self.inputs({0x30: 1, 0x104: 3, 0x2D: 1, 0x32840: 2, 0x32842: 0xFF, 0x32843: 0xFF})
        self.assertEqual(got, dict(opt_events=1, opt_invaders=0, galaxy_size=3, mode=1, session=2, next_turn=-1, winner=-1))

    def test_not_the_bytes_of_before(self):
        """The places the tool read before #1026: messages, the number of players, the marks of the turn summary."""
        old = self.inputs({0x3233C: 1, 0x3240D: 1, 0x103: 7, 0x3283E: 5})
        self.assertEqual(old, dict(self.inputs({}), winner=-1))
        self.assertEqual(self.inputs({0x101: 1})["opt_invaders"], 1)


if __name__ == "__main__":
    unittest.main()
