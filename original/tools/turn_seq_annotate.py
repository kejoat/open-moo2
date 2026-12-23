#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Annotates a recorded turn (original/tools/turn_seq_record.py) with the step names of docs/re/turn-sequence.md.

  turn_seq_annotate.py REC.txt [--full] [--order] [--check] [--json] [--routines CSV]

Default output: one line per step run of the end-of-turn routine (in call order) with its number of draws, the routines
that drew and the values of n. `--full` prints every draw (index, step, routine, n, caller, state), `--states` the random state when each step starts (the points where a port can be compared), `--order` the
record sequence of every per-record call (players, colonies, ... in the order they were visited; needs the `H` line of
the recording), `--check` verifies (1) the draws chain (every state is the previous one stepped by rnd(n), nothing
lost), (2) every draw lies in a routine of the call tree of the step it happened in, (3) the steps came in the order
of the routine. Exit 0 when all checks pass, 1 otherwise, 2 on bad input. Only addresses and our own names.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from moo2rng import Moo2Rng  # noqa: E402
from turn_seq_steps import BY_SITE, STEPS  # noqa: E402

DEFAULT_ROUTINES = Path(__file__).resolve().parents[2] / 'docs' / 're' / 'turn-sequence-routines.csv'
STRIDE = {'players': 0xEA9, 'colonies': 0x169, 'ships': 0x81, 'stars': 0x71, 'planets': 0x11, 'leaders': 0x3B}
STEP_INDEX = {s.site: n for n, s in enumerate(STEPS, 1)}
# 1.40b23 calls the economy step (31) first of the ten calls 22..31 at the same sites (docs/re/fixes-140b23.md item 12),
# so the step at a site differs: site -> step number
STEP_INDEX_140 = dict(STEP_INDEX)
STEP_INDEX_140.update({STEPS[n - 1].site: m for n, m in zip(range(22, 32), (31, 22, 23, 24, 25, 26, 27, 28, 29, 30))})

# 1.50 (read live from the loaded EXE, 2026-12-15): the same sites, other targets. The player picks restore (4) runs after
# the battle search, the first economy pass (30) comes before the economy step (31), the crew training (27) and the leader
# offer roll (47) are calls into the extension. Site -> step number, in call order.
_ORDER_150 = (1, 2, 3, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 30, 31, 22, 23, 24, 25, 4, 26, 27, 28,
              29, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47, 48, None, 49, 50, 51)
_SITES_150 = (0x136C7, 0x136CC, 0x136E3, 0x136E8, 0x136ED, 0x136F2, 0x136F7, 0x136FC, 0x13701, 0x13706, 0x1370B, 0x13710,
              0x13715, 0x1371A, 0x1371F, 0x13724, 0x13729, 0x1372E, 0x13733, 0x13738, 0x1373D, 0x13742, 0x13747, 0x1374C,
              0x13751, 0x13756, 0x1375B, 0x13760, 0x13765, 0x1376A, 0x1376F, 0x13774, 0x13779, 0x1377E, 0x13783, 0x13788,
              0x1378D, 0x13792, 0x13797, 0x1379C, 0x137A1, 0x137A6, 0x137AB, 0x137B0, 0x137B5, 0x137CC, 0x137D8, 0x137E9,
              0x137EE, 0x137F8, 0x137FD, 0x1381B)
STEP_INDEX_150 = {a: n for a, n in zip(_SITES_150, _ORDER_150) if n}


class Routines:
    """The routine list: names by address."""
    def __init__(self, path: Path) -> None:
        rows = []
        for r in csv.DictReader(open(path, encoding='utf8')):
            rows.append((int(r['start'], 16), int(r['end'], 16), r['label'],
                         {int(x) for x in r['steps'].split()}))
        rows.sort()
        self.rows, self.starts = rows, [r[0] for r in rows]

    def find(self, addr: int):
        """The routine that contains an address."""
        k = bisect.bisect_right(self.starts, addr) - 1
        if k >= 0 and self.rows[k][0] <= addr <= self.rows[k][1]:
            return self.rows[k]
        return None


def parse(path: Path):
    """Reads a recording: start values and events."""
    head, events = {}, []
    for line in open(path):
        p = line.split()
        if not p:
            continue
        if p[0] == 'H':
            head = {'stardate': int(p[2]), 'mode': int(p[4])}
            k0 = 5
            if p[5] == 'rng':
                head['rng'], k0 = int(p[6], 16), 7
            for k in range(k0, len(p) - 2, 3):
                head[p[k]] = (int(p[k + 1], 16), int(p[k + 2]))
        elif p[0] == 'M':
            events.append(('M', int(p[1], 16), int(p[2], 16)))
        elif p[0] == 'R':
            events.append(('R', int(p[1]), int(p[2], 16), int(p[3], 16)))
        elif p[0] == 'S':
            events.append(('S', int(p[1], 16)))
    return head, events


def annotate(head, events, routines: Routines, index=STEP_INDEX):
    """Returns (runs, draws): runs = list of dicts per step run; draws = list of per-draw dicts."""
    runs, draws, cur, last = [], [], None, head.get('rng')
    for ev in events:
        if ev[0] == 'M' and ev[1] in index:
            cur = {'step': index[ev[1]], 'site': ev[1], 'label': STEPS[index[ev[1]] - 1].label, 'arg': ev[2],
                   'draws': 0, 'routines': {}, 'markers': [], 'state_in': last}
            runs.append(cur)
        elif ev[0] == 'M' and cur is not None:
            cur['markers'].append((ev[1], ev[2]))
        elif ev[0] == 'R':
            r = routines.find(ev[2])
            name = r[2] if r else f'unknown_{ev[2]:06x}'
            d = {'i': len(draws), 'step': cur['step'] if cur else 0, 'label': cur['label'] if cur else '-',
                 'routine': name, 'n': ev[1], 'caller': ev[2], 'state': ev[3],
                 'in_tree': bool(r and cur and cur['step'] in r[3]), 'after_turn': False}
            draws.append(d)
            last = ev[3]
            if cur:
                cur['draws'] += 1
                cur['routines'].setdefault(name, []).append(ev[1])
    # draws after the last step run that are in no step's tree belong to what follows the routine (next turn's dialogs)
    for d in reversed(draws):
        if d['step'] == (runs[-1]['step'] if runs else -1) and not d['in_tree']:
            d['after_turn'] = True
            runs[-1]['draws'] -= 1
            runs[-1]['routines'][d['routine']].remove(d['n'])
            if not runs[-1]['routines'][d['routine']]:
                del runs[-1]['routines'][d['routine']]
            runs[-1].setdefault('after', []).append((d['routine'], d['n']))
        else:
            break
    return runs, draws


MAXREC = {'players': 8, 'colonies': 250, 'ships': 500, 'stars': 72, 'planets': 360, 'leaders': 67}
SINGULAR = {'players': 'player', 'colonies': 'colony', 'ships': 'ship', 'stars': 'star', 'planets': 'planet',
            'leaders': 'leader'}


def record_name(head, arg: int):
    """Marker argument as a record number when it points into one of the tables (`end` = one past the last slot)."""
    for t, stride in STRIDE.items():
        if t in head and head[t][0]:
            off = arg - head[t][0]
            if 0 <= off <= stride * MAXREC[t] and off % stride == 0:
                return 'end' if off == stride * MAXREC[t] else f'{SINGULAR[t]}{off // stride}'
    return f'{arg:x}'


def check(head, events, runs, draws) -> list[str]:
    """Checks that the recorded draws follow from each other; returns the breaks."""
    errs = []
    rng, first = Moo2Rng(head.get('rng', 0)), 'rng' not in head
    for ev in events:
        if ev[0] == 'S':
            rng.seed(ev[1])
            first = True
        elif ev[0] == 'R':
            if first:
                rng.state = ev[3]
                first = False
                continue
            before = rng.state
            exp = None
            probe = Moo2Rng(before)
            probe.rnd(ev[1])
            exp = probe.state
            if exp != ev[3]:
                errs.append(f'chain broken at a draw rnd({ev[1]}) from {ev[2]:x}: expected state {exp:08x}, '
                            f'recorded {ev[3]:08x} (lost draws or an unrecorded reseed)')
            rng.state = ev[3]
    for d in draws:
        if not d['in_tree'] and not d['after_turn']:
            errs.append(f"draw {d['i']} rnd({d['n']}) from {d['caller']:x} ({d['routine']}) in step {d['step']} "
                        f"({d['label']}): routine is not in the static call tree of that step")
    last = 0
    for r in runs:
        if r['site'] != 0x137D8 and r['site'] < last:      # sites ascend in the routine (also in 1.40b23)
            errs.append(f"step {r['step']} ({r['label']}) at {r['site']:x} ran after a later call site: order differs from the routine")
        last = max(last, r['site'])
    return errs


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('rec')
    ap.add_argument('--routines', default=str(DEFAULT_ROUTINES))
    ap.add_argument('--full', action='store_true')
    ap.add_argument('--order', action='store_true')
    ap.add_argument('--states', action='store_true', help='random state at the start of every step run')
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--json', action='store_true')
    ap.add_argument('--version', choices=['131', '140b23', '150'], default='131', help='which build recorded the turn')
    a = ap.parse_args()
    try:
        head, events = parse(Path(a.rec))
        runs, draws = annotate(head, events, Routines(Path(a.routines)),
                             {'131': STEP_INDEX, '140b23': STEP_INDEX_140, '150': STEP_INDEX_150}[a.version])
    except (OSError, ValueError, KeyError) as e:
        print(f'error: {e}', file=sys.stderr)
        return 2
    errs = check(head, events, runs, draws) if a.check else []
    if a.json:
        print(json.dumps({'head': head, 'steps': [{k: v for k, v in r.items() if k != 'markers'} for r in runs],
                          'draws': draws if a.full else len(draws), 'errors': errs}, indent=1))
        return 1 if errs else 0
    if a.full:
        for d in draws:
            where = 'after the routine' if d['after_turn'] else f"step {d['step']:2d} {d['label']}"
            print(f"{d['i']:5d} {where:36s} {d['routine']:32s} rnd({d['n']}) from {d['caller']:06x} -> {d['state']:08x}")
    elif a.states:
        for r in runs:
            si = 'start' if r['state_in'] is None else f"{r['state_in']:08x}"
            print(f"{r['step']:2d} {r['label']:28s} state before: {si}  draws {r['draws']}")
    elif a.order:
        for r in runs:
            seq = [(s, record_name(head, arg)) for s, arg in r['markers'] if s not in STEP_INDEX]
            if not seq:
                continue
            print(f"step {r['step']:2d} {r['label']}:")
            prev, line = None, []
            for s, name in seq:
                if (s, name) != prev:
                    line.append(f'{s:x}:{name}')
                prev = (s, name)
            print('   ' + ' '.join(line))
    else:
        total = len(draws)
        print(f"{len(runs)} step runs, {total} draws" + (f", stardate x10 {head['stardate']}" if head else ''))
        for r in runs:
            rs = ', '.join(f"{k} x{len(v)} n={sorted(set(v))}" for k, v in r['routines'].items())
            print(f"{r['step']:2d} {r['label']:28s} {r['draws']:5d}  {rs}")
            if r.get('after'):
                print('   after the routine: ' + ', '.join(f'{k} n={n}' for k, n in r['after']))
    for e in errs:
        print('CHECK:', e)
    if a.check:
        print('check:', 'ok' if not errs else f'{len(errs)} problem(s)')
    return 1 if errs else 0


if __name__ == '__main__':
    sys.exit(main())
