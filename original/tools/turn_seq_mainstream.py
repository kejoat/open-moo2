#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Splits the draws of a recorded turn (turn_seq_record.py) into the game's main random stream and the draws that
happen inside a seed save / restore bracket (issue #187, docs/re/tactical-ai.md).

    turn_seq_mainstream.py REC.txt [--from INDEX] [--to INDEX] [--list]

Effect routines of the tactical screen (the lightning-bolt line 0x13bec4, the beam effect 0xa8197) read the random
state at their start and write it back at their end, so their draws do not change the stream the game rules use. A
draw that does not continue the state of the draw before it continues an older state: the draws in between were
inside such a bracket. A bracket may also start with a new seed: the stack drawing routine 0x3dbd1 seeds the
generator from the timer for its two `rnd(3)` jitter draws and then restores the saved state. Prints the number of main-stream draws per caller site (`--list`: every main-stream draw as
`index:site:n=value`). Exit 2 when a reseeded bracket never returns to the earlier stream. Only addresses
and random values, no game data.
"""
from __future__ import annotations

import argparse
import collections
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from moo2rng import Moo2Rng  # noqa: E402


def load(path: Path) -> tuple[int, list[tuple[int, int, int]]]:
    """(start state, [(n, caller site, state after)]) of a recording."""
    start, draws = 0, []
    for line in path.read_text(encoding='utf8').splitlines():
        p = line.split()
        if not p:
            continue
        if p[0] == 'H':
            start = int(p[p.index('rng') + 1], 16)
        elif p[0] == 'R':
            draws.append((int(p[1]), int(p[2], 16), int(p[3], 16)))
    return start, draws


def _chains(state: int, n: int, after: int) -> tuple[bool, int]:
    """Whether drawing rnd(n) from "state" gives "after"; also returns the value."""
    r = Moo2Rng(state)
    v = r.rnd(n)
    return r.state == after, v


def split(start: int, draws: list[tuple[int, int, int]]) -> tuple[list[tuple[int, int, int, int]], int]:
    """Main-stream draws as (index, n, site, value) and the number of restores found. A draw that continues no earlier
    state starts a bracket whose seed was set to a new value (the stack drawing routine 0x3dbd1 seeds the generator
    from the timer, draws, and restores the saved state); it is accepted when a later draw continues a state from before
    it. Raises ValueError when such a bracket never returns to the earlier stream."""
    before = [start] + [d[2] for d in draws]
    inside = [False] * len(draws)
    values = [0] * len(draws)
    restores = 0
    reseed = -1                         # oldest draw of a reseeded bracket not yet closed
    for i, (n, _site, after) in enumerate(draws):
        ok, v = _chains(before[i], n, after)
        if ok:
            values[i] = v
            continue
        for j in range(i - 1, -1, -1):
            ok, v = _chains(before[j], n, after)
            if ok:
                for k in range(j, i):
                    inside[k] = True
                values[i] = v
                restores += 1
                if j <= reseed:
                    reseed = -1
                break
        else:
            inside[i] = True
            if reseed < 0:
                reseed = i
    if reseed >= 0:
        raise ValueError(f'draw {reseed} (rnd({draws[reseed][0]}) from {draws[reseed][1]:06x}) continues no earlier state '
                         'and the stream never returns to the state before it')
    return [(i, d[0], d[1], values[i]) for i, d in enumerate(draws) if not inside[i]], restores


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('rec', type=Path)
    ap.add_argument('--from', dest='lo', type=int, default=0, help='first draw index to show')
    ap.add_argument('--to', dest='hi', type=int, default=1 << 30, help='last draw index to show')
    ap.add_argument('--list', action='store_true')
    a = ap.parse_args()
    start, draws = load(a.rec)
    try:
        main_draws, restores = split(start, draws)
    except ValueError as e:
        print(f'{a.rec}: {e}', file=sys.stderr)
        return 2
    sel = [d for d in main_draws if a.lo <= d[0] <= a.hi]
    print(f'draws {len(draws)}, main stream {len(main_draws)}, restores {restores}, shown {len(sel)}')
    if a.list:
        print(' '.join(f'{i}:{site:06x}:{n}={v}' for i, n, site, v in sel))
    else:
        for site, k in collections.Counter(d[2] for d in sel).most_common():
            print(f'{site:06x} {k}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
