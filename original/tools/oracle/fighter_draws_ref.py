# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Random draws that the pictures of a fighter attack leave behind (docs/re/original-bugs.md Q8, #235).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\fighter_draws_ref.py DUMPDIR COUNT OUT.txt [--seed S]

Calls the attack animation 0x3e1a4 of the original alone, in the memory of a captured battle (tactical_capture.py; its view
stays), with made-up stacks: weapon of the fighters' beam, number, facing, odd or even stardate, places of stack and target.
One line per call: those eight numbers (places relative to the view) and the steps the random state went on. The numbers are
invented, so lines may be copied into tests/sim/tactical_fighters_test.cpp, which also reads a whole file named by
OPENMOO2_FIGHTER_DRAWS.
"""
from __future__ import annotations

import argparse
import collections
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle.tactical_ref import DD, MISSILE_PTR, TacticalRef  # noqa: E402

RNG, STARDATE, BEAM_WEAPONS, FAST, FRAMES = 0x1B1E34, 0x18AFD8, 0x191254, 0x19187E, 0x17A473
WEAPONS = (1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 27, 40, 41, 42, 43, 46)
STACK, SIDE, MOST = 3, 1, 60


def steps(first: int, last: int) -> int:
    """Number of generator steps from one state to another (at most MOST)."""
    n = 0
    while first != last and n < MOST:
        first = (first * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
        n += 1
    return n


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('count', type=int)
    ap.add_argument('out', type=Path)
    ap.add_argument('--seed', type=int, default=5)
    a = ap.parse_args(argv[1:])
    r, rnd = TacticalRef(a.dump), random.Random(a.seed)
    o = r.o
    record = o.r32(MISSILE_PTR + DD) + STACK * 0x1A
    view = r.g16(0x1918F0) * 20, r.g16(0x1918F2) * 20
    ship = next(i for i in range(1, r.g16(0x1918C0)) if r.record(i)[0x24] == 0)
    lines, found = [], collections.Counter()
    while len(lines) < a.count:
        weapon, number, facing, odd = rnd.choice(WEAPONS), rnd.randrange(1, 44), rnd.randrange(16), rnd.randrange(2)
        x, y = rnd.randrange(40, 600), rnd.randrange(40, 310)
        near = len(lines) % 3 != 0
        tx = x + rnd.randrange(-110, 111) if near else rnd.randrange(640)
        ty = y + rnd.randrange(-110, 111) if near else rnd.randrange(350)
        if not (0 <= tx < 640 and 0 <= ty < 350):
            continue
        k = bytearray(0x1A)
        struct.pack_into('<4h', k, 0, 28, SIDE, 1, ship)
        struct.pack_into('<2h', k, 9, view[0] + x, view[1] + y)
        struct.pack_into('<h', k, 0xF, number)
        k[0x15], k[0x17], k[0x19] = facing, 1, 1
        o.write(record, bytes(k))
        r.s16(BEAM_WEAPONS + 2 * SIDE, weapon)
        r.s16(FAST, len(lines) % 5 == 0)       # the faster flight changes nothing here
        r.s16(FRAMES, 0)
        o.w32(STARDATE + DD, 35000 + odd)
        seed = rnd.getrandbits(32)
        o.w32(RNG + DD, seed)
        r.call(0x3E1A4, eax=STACK, edx=view[0] + tx, ebx=view[1] + ty, ecx=0, stack=(0,))
        n = steps(seed, o.r32(RNG + DD))
        found[n] += 1
        lines.append(f'{weapon} {number} {facing} {odd} {x} {y} {tx} {ty} {n}')
    a.out.write_text('\n'.join(lines) + '\n', encoding='ascii')
    print(f'{len(lines)} attacks; steps left behind: {dict(sorted(found.items()))}')
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
