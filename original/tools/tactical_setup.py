#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Writes the set-up text of the tactical combat screen from a running original (issue #185, docs/re/tactical-combat-screen.md).

The original's combat records and screen globals are read through the DOSBox REST API (the instance runs headless, see
original/tools/turncmp/session.py) and turned into the text file `ui::parse_tactical_setup` reads: positions, facings,
hull classes, pictures and the layer offsets, no names and no pictures.

  tactical_setup.py ID OUT.txt [--hover X Y] [--tick N]

`--hover` names the grid cell under the pointer when the capture shows the pointer's box; `--tick` replaces the tick read
from memory (the screen counts ticks while it waits, so the capture's frame can differ by a few: try ticks until the
engine flames and the ring match).
"""
from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path
from typing import Callable

DS = 0x21E000                    # Ghidra data VA -> DOSBox linear (docs/re/rng.md)
COMBAT_SHIP = 0x139
PLAYER_RECORD = 0xEA9
PLAYER_COLOUR = 0x26             # empire colour: the ship picture block of the combat pictures
GLOBALS = dict(colony=0x191878, tick=0x19187A, layers=(0x191880, 0x191882, 0x191886, 0x191884, 0x19188C, 0x19188A),
               attacker=0x1918AC, count=0x1918C0, nebula=0x1918CA, view_x=0x1918F0, view_y=0x1918F2,
               selected=0x1918F8, viewer=0x19199C)
POINTERS = dict(ships=0x18A864, players=0x18FF98, colonies=0x18AB18, planets=0x18B0D4)

Reader = Callable[[int, int], bytes]


def s16(b: bytes, o: int = 0) -> int:
    return struct.unpack_from('<h', b, o)[0]


def read_setup(read: Reader, hover: tuple[int, int] | None = None, tick: int | None = None) -> str:
    """The set-up text of the battle in memory. `read(linear_address, size)` returns bytes (REST API or a test stub)."""
    def g(va: int) -> int:
        return s16(read(va + DS, 2))

    def ptr(va: int) -> int:
        return struct.unpack('<I', read(va + DS, 4))[0]

    count = g(GLOBALS['count'])
    if not 1 <= count <= 200:
        raise ValueError(f'combat ship count {count} is not a battle in progress')
    ships, players = ptr(POINTERS['ships']), ptr(POINTERS['players'])
    attacker, viewer = g(GLOBALS['attacker']), g(GLOBALS['viewer'])
    lines = ['# tactical battle set-up (docs/re/tactical-combat-screen.md), read from the running original',
             f'viewer {viewer}', f'attacker {attacker}', f'view {g(GLOBALS["view_x"])} {g(GLOBALS["view_y"])}',
             'layers ' + ' '.join(str(g(a)) for a in GLOBALS['layers']),
             f'tick {tick if tick is not None else g(GLOBALS["tick"])}', f'nebula {g(GLOBALS["nebula"])}',
             f'selected {g(GLOBALS["selected"])}']
    if hover:
        lines.append(f'hover {hover[0]} {hover[1]}')
    colony = g(GLOBALS['colony'])
    if colony >= 0:
        planet_no = struct.unpack_from('<H', read(ptr(POINTERS['colonies']) + 0x169 * colony, 4), 2)[0]
        rec = read(ptr(POINTERS['planets']) + 0x11 * planet_no, 0x11)
        lines.append(f'planet {rec[8]} {rec[5]}')       # type at +8, size at +5 (docs/re/tactical-combat-screen.md)
    recs = read(ships, COMBAT_SHIP * count)
    for slot in range(count):
        r = recs[slot * COMBAT_SHIP:(slot + 1) * COMBAT_SHIP]
        owner = r[0x20]
        colour = read(players + PLAYER_RECORD * owner + PLAYER_COLOUR, 1)[0] if owner < 8 else 0
        lines.append(f'ship {slot} {owner} {colour} {r[0x21]} {r[0x22]} {r[0x23]} {r[0x25]} {s16(r, 0xC4)} '
                     f'{1 if r[0x24] else 0}')
    return '\n'.join(lines) + '\n'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('id', type=int, help='headless instance id (3, 4 or 5)')
    ap.add_argument('out')
    ap.add_argument('--hover', type=int, nargs=2, metavar=('X', 'Y'))
    ap.add_argument('--tick', type=int)
    a = ap.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'turncmp'))
    import turncmp as T
    inst = T.Instance(a.id, print)
    text = read_setup(inst.mem, tuple(a.hover) if a.hover else None, a.tick)
    Path(a.out).write_text(text, encoding='utf8')
    print(f'wrote {a.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
