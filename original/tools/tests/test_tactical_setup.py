# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Unit tests of tactical_setup.read_setup (a stub memory with invented values, no game data)."""
import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import tactical_setup as S  # noqa: E402


class Memory:
    def __init__(self):
        self.m = bytearray(0x1000000)

    def put(self, addr, data):
        """Sets fields of a test record."""
        self.m[addr:addr + len(data)] = data

    def g(self, va, v):
        """Writes a global into the fake memory."""
        self.put(va + S.DS, struct.pack('<h', v))

    def read(self, addr, n):
        """Reads from the fake memory."""
        return bytes(self.m[addr:addr + n])


def battle() -> Memory:
    """A small synthetic battle."""
    mem = Memory()
    mem.g(S.GLOBALS['count'], 2)
    mem.g(S.GLOBALS['attacker'], 0)
    mem.g(S.GLOBALS['viewer'], 0)
    mem.g(S.GLOBALS['view_x'], 9)
    mem.g(S.GLOBALS['view_y'], 25)
    mem.g(S.GLOBALS['tick'], 100)
    mem.g(S.GLOBALS['selected'], 1)
    mem.g(S.GLOBALS['colony'], -1)
    for k, v in zip(S.GLOBALS['layers'], (180, 20, 80, 80, 160, 160)):
        mem.g(k, v)
    ships, players = 0x400000, 0x500000
    mem.put(S.POINTERS['ships'] + S.DS, struct.pack('<I', ships))
    mem.put(S.POINTERS['players'] + S.DS, struct.pack('<I', players))
    rec = bytearray(S.COMBAT_SHIP * 2)
    rec[S.COMBAT_SHIP + 0x20:S.COMBAT_SHIP + 0x26] = bytes([0, 25, 34, 3, 0, 1])
    rec[S.COMBAT_SHIP + 0xC4:S.COMBAT_SHIP + 0xC6] = struct.pack('<h', 7)
    mem.put(ships, bytes(rec))
    mem.put(players + 0x26, bytes([5]))
    return mem


class SetupTest(unittest.TestCase):
    def test_text(self):
        text = S.read_setup(battle().read, hover=(3, 4))
        lines = text.splitlines()
        self.assertIn('view 9 25', lines)
        self.assertIn('layers 180 20 80 80 160 160', lines)
        self.assertIn('hover 3 4', lines)
        self.assertIn('ship 1 0 5 25 34 3 1 7 0', lines)   # owner 0 has colour 5, facing 3, hull 1, picture 7
        self.assertFalse([ln for ln in lines if ln.startswith('planet')])

    def test_tick_override(self):
        self.assertIn('tick 42', S.read_setup(battle().read, tick=42).splitlines())

    def test_no_battle(self):
        mem = battle()
        mem.g(S.GLOBALS['count'], 0)
        with self.assertRaises(ValueError):
            S.read_setup(mem.read)


if __name__ == '__main__':
    unittest.main()
