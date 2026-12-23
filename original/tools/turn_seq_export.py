#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Exports a recorded turn (original/tools/turn_seq_record.py) as a plain draw log for the C++ turn loop test (#141).

  turn_seq_export.py REC.txt OUT.draws

Format (text, one item per line; numbers only, our own routine labels, no game data):
  turn STARDATE_X10 START_RNG_HEX
  step N                  one line per step run of the end-of-turn routine, in call order
  d N STATE_HEX ROUTINE   one draw rnd(N) of that step run, the generator state after it, the routine that drew
Draws after the last step (the next turn's dialogs) are left out. A recording without the start state (`H ... rng`)
cannot be exported (exit 2). The test `tests/sim/turn_parity_test.cpp` replays the draws of the steps that are not
ported yet and compares the draws of the ported ones.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import turn_seq_annotate as A  # noqa: E402


def export(rec: Path, routines: Path = A.DEFAULT_ROUTINES) -> str:
    """The draw log of a recording as text."""
    head, events = A.parse(rec)
    if 'rng' not in head:
        raise ValueError(f'{rec}: the recording has no start state')
    runs, draws = A.annotate(head, events, A.Routines(routines))
    out = [f"turn {head['stardate']} {head['rng']:08x}"]
    # annotate() numbers the draws by step, the runs in call order: emit run by run
    by_run: list[list[dict]] = [[] for _ in runs]
    k = -1
    idx = 0
    for ev in events:
        if ev[0] == 'M' and ev[1] in A.BY_SITE:
            k += 1
        elif ev[0] == 'R':
            d = draws[idx]
            idx += 1
            if k >= 0 and not d['after_turn']:
                by_run[k].append(d)
    for r, ds in zip(runs, by_run):
        out.append(f"step {r['step']}")
        out.extend(f"d {d['n']} {d['state']:08x} {d['routine']}" for d in ds)
    return '\n'.join(out) + '\n'


def main(argv: list[str]) -> int:
    if len(argv) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        Path(argv[2]).write_text(export(Path(argv[1])), encoding='utf8')
    except (OSError, ValueError, KeyError) as e:
        print(f'error: {e}', file=sys.stderr)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
