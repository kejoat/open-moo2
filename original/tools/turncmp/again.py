#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Lets the running original play a recorded turn once more, from the save alone. Runs INSIDE WSL.

    again.py ID SERIES OUT CASE...       CASE = TURN:orders or TURN:turn, for example 48:orders

A turn of a recorded game (human_rec.py) that differs from ours is a fault of ours, or it hangs on something the running game knew and
no save holds: the order of a list, a war declared for the end of the turn. The original loaded fresh tells which: OUT/48-orders.GAM is
its save after the recorded clicks from t048.GAM, OUT/60-turn.GAM the one after TURN and the recorded answers from o060.GAM. Equal to
ours and not to the recording: memory. Equal to the recording and not to ours: look for the fault. OUT/48-orders.txt holds the clicks
it needed on its own. The saves are the player's game data: keep OUT under local/.
"""
from __future__ import annotations

import argparse
import json
import random
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import human_rec as H  # noqa: E402
import longrun as L  # noqa: E402


class Again(H.Human):
    """Answers the windows of a turn as recorded; what the recording does not have is answered as human_rec does."""
    todo: list = []

    def choose(self, rgb: bytes, r: random.Random, count: dict, first: int):
        """The next recorded answer."""
        kind, answer = super().choose(rgb, r, count, first)
        if not self.todo:
            return kind, answer
        wanted = self.todo.pop(0)
        if wanted[0] != kind and {wanted[0], kind} != {'battle', 'tact'}:
            self.log(f'  the screen is {kind}, recorded was {wanted[0]}')
        return kind, wanted[2] if isinstance(wanted[2], str) else tuple(wanted[2])


def play(g: Again, series: Path, out: Path, turn: int, what: str) -> None:
    """One case: loads the save, does the recorded steps, saves."""
    recs = [json.loads(x) for x in (series / 'log.jsonl').read_text(encoding='utf-8').splitlines()]
    rec = next(r for r in reversed(recs) if r['t'] == turn)
    save = series / f'{"t" if what == "orders" else "o"}{turn:03d}.GAM'
    g.boot(save)
    g.load_first(save)
    g.map_hash, g.base = L.MAP_HASH, None
    time.sleep(1)
    own = g.home()                              # on the first day the home star asks for its name
    if what == 'orders':
        for _, steps in rec['orders']:
            for step in steps:
                g.step(tuple(step))
        own = g.home()
    else:
        g.todo = list(rec['answers'])
        own = g.human_turn(turn, random.Random(turn))
    (out / f'{turn}-{what}.txt').write_text(json.dumps(own))
    g.save(out / f'{turn}-{what}.GAM')
    g.log(f'{turn} {what}: saved')


def main(argv: list[str]) -> int:
    """Plays the cases one after the other; 1 when one of them failed."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('id', type=int)
    ap.add_argument('series', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('cases', nargs='+')
    a = ap.parse_args(argv[1:])
    a.out.mkdir(parents=True, exist_ok=True)
    g, failed = Again(a.id, lambda m: print(m, flush=True)), 0
    for case in a.cases:
        turn, _, what = case.partition(':')
        if not turn.isdigit() or what not in ('orders', 'turn'):
            ap.error(f"'{case}': write TURN:orders or TURN:turn")
        try:
            play(g, a.series, a.out, int(turn), what)
        except (L.Stuck, OSError, StopIteration) as e:
            failed += 1
            print(f'{case}: {e!r}', file=sys.stderr)
    g.stop()
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
