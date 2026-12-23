#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Builds docs/re/turn-sequence-routines.csv: every routine that draws random numbers directly (steps = the steps whose call tree contains it, empty
for routines outside the turn such as the news screen of the next turn; plus the routines the end-of-turn routine calls), with its address range, our label and the steps whose call tree contains it.

  turn_seq_tables.py CALLGRAPH.csv [-o docs/re/turn-sequence-routines.csv]

CALLGRAPH.csv comes from the Ghidra helper original/tools/ghidra/CallGraph.java (entry, min, max, callees); it stays
local (it is derived from the game's code). The output holds only addresses and our own names. Routines without a
label are called `routine_<address>`.
"""
from __future__ import annotations

import argparse
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from turn_seq_steps import NOISE, STEPS, TURN_END_SEQUENCE  # noqa: E402

RND = 0x1247A0
LABELS = Path(__file__).resolve().parents[2] / 'docs' / 're' / 'labels.csv'


def load_graph(path: Path) -> dict[int, tuple[int, int, list[int]]]:
    """Reads the call graph: address, end and called addresses."""
    cg = {}
    for line in open(path):
        a, lo, hi, calls = line.rstrip('\n').split(',')
        cg[int(a, 16)] = (int(lo, 16), int(hi, 16), [int(x.split('x')[0], 16) for x in calls.split()])
    return cg


def closure(cg, root: int) -> set[int]:
    """Every routine reachable from root."""
    seen, todo = set(), [root]
    while todo:
        a = todo.pop()
        if a in seen or a not in cg:
            continue
        seen.add(a)
        todo += [t for t in cg[a][2] if t not in NOISE and t != RND]
    return seen


# 1.50 extension code (no call graph of it): the leader offer shuffle draws at 0x229536 (turn_seq_record.py, #152)
EXTENSION_150 = (0x229500, 0x229580, 'v150_leader_offer_shuffle', '47')


def build(cg) -> list[tuple[int, int, str, str]]:
    """Rows of the table of drawing routines with the steps that reach them."""
    labels = {}
    for r in csv.DictReader(open(LABELS, encoding='utf8')):
        labels[int(r['address'], 16)] = r['name']
    per_step = {}
    for n, s in enumerate(STEPS, 1):
        per_step.setdefault(n, closure(cg, s.target))
    rows = []
    wanted = {a for a, (_, _, c) in cg.items() if RND in c} | {s.target for s in STEPS} | {TURN_END_SEQUENCE}
    for a in sorted(wanted):
        lo, hi, _ = cg[a]
        steps = ' '.join(str(n) for n in per_step if a in per_step[n])
        rows.append((lo, hi, labels.get(a, f'routine_{a:06x}'), steps))
    rows.append(EXTENSION_150)
    return rows


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('callgraph')
    ap.add_argument('-o', '--out', default=str(Path(__file__).resolve().parents[2] / 'docs' / 're' /
                                                'turn-sequence-routines.csv'))
    a = ap.parse_args()
    rows = build(load_graph(Path(a.callgraph)))
    with open(a.out, 'w', newline='\n') as f:
        f.write('start,end,label,steps\n')
        for lo, hi, name, steps in rows:
            f.write(f'0x{lo:06x},0x{hi:06x},{name},{steps}\n')
    print(f'{len(rows)} routines -> {a.out}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
