#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Compares the remake with a recorded long game of the original (longrun.py), every byte of every turn.

    series_cmp.py EXE GAMEDIR SERIES OUTDIR [--from A] [--to B] [--rules DIR] [--jobs N]

For every save SERIES/tNNN.GAM the program (openmoo2, headless, Classic without fixes) plays one turn; its save is compared
with SERIES/tNNN+1.GAM. One line per turn that differs, as `table+record:offsets`. The game was recorded without
anybody playing, but the script had to answer boxes, so two kinds of differences are no differences of the rules and are counted
apart:
  screen marks   places of the map's boxes, marks of news already shown, unused bytes of message and spy records, the
                 text of the save slot
  answers        an officer sent away, a research target chosen, an empire's message listened to (the generator moves
                 on), a colony screen opened (the empty queue of a colony becomes trade goods, +0x115)
A turn whose only other trace is an audience the script clicked through is listed: look at it.
Exit code 0 when no turn is listed. The saves are the player's game data: keep them and OUTDIR under local/.
"""
from __future__ import annotations

import argparse
import os
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from newgame_state_cmp import REGIONS  # noqa: E402

SLOT_TEXT = range(0x04, 0x29)
OPTIONS = {*range(0x2E, 0x3C), *range(0x3F, 0x44), *range(0xE2, 0xE7)} - {0x30}   # switches of the player, volumes, slot of the last save
GENERATOR = range(0x257, 0x25B)
# offsets behind the ship table (0x31B4C): boxes, a picture number nothing uses, spy records, report marks, message queue, shown marks, a
# news mark
MARKS = (range(0, 0x96), range(0x9C, 0x9D), range(0xC4, 0x48E), range(0x5D2, 0xCDA), range(0xCF2, 0xCF4), range(0xD45, 0xD46))
ANSWER_HUMAN = {0x30, 0x321, 0x322, 0x5A1}      # research target, officer's offer


def differences(ours: bytes, theirs: bytes) -> list[tuple[str, int, list[int]]]:
    """(table, record, offsets inside it) of everything that is not equal."""
    out = []
    for name, off, size, count in REGIONS:
        if name == 'tail':
            size, count = size * count, 1
        for i in range(count):
            a, b = ours[off + i * size:off + (i + 1) * size], theirs[off + i * size:off + (i + 1) * size]
            if a != b:
                out.append((name, i, [j for j, (x, y) in enumerate(zip(a, b)) if x != y]))
    return out


def rules_only(found: list[tuple[str, int, list[int]]]) -> list[tuple[str, int, list[int]]]:
    """The differences left without screen marks and answers."""
    def drop(name: str, record: int, j: int) -> bool:
        """Whether a differing byte is one that is never compared (screen marks, generator state, options)."""
        if name == 'header':
            return j in SLOT_TEXT or j in GENERATOR or j in OPTIONS
        if name == 'tail':
            return any(j in r for r in MARKS)
        if name == 'leader':
            return j == 0x39
        if name == 'player':
            return j in ANSWER_HUMAN if record == 0 else j == 0x657
        return name == 'colony' and j == 0x115
    left = [(name, i, [j for j in js if not drop(name, i, j)]) for name, i, js in found]
    return [x for x in left if x[2]]


def show(found: list[tuple[str, int, list[int]]]) -> str:
    """The first differing records and bytes, short form."""
    return ' '.join(f'{n}{i}:' + ','.join(f'{j:x}' for j in js[:8]) + (f'+{len(js) - 8}' if len(js) > 8 else '')
                    for n, i, js in found)


def one_turn(exe: Path, data: Path, rules: Path | None, save: Path, out: Path) -> str:
    """Lets the remake run one turn from a save; returns an error text or ""."""
    out.unlink(missing_ok=True)
    cmd = [str(exe), '--headless', '--classic', '--mute', '--skip-intro', '--data', str(data), '--load', str(save),
           '--turns', '1', '--frames', '2', '--save-to', str(out)]
    if rules:
        cmd += ['--rules', str(rules)]
    r = subprocess.run(cmd, capture_output=True, text=True, errors='replace')
    if r.returncode:
        return f'the program ended with code {r.returncode}: {(r.stdout + r.stderr)[-300:]}'
    return '' if out.exists() else (r.stdout + r.stderr)[-300:] or 'no save written'


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe', type=Path)
    ap.add_argument('data', type=Path)
    ap.add_argument('series', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--from', dest='first', type=int, default=0)
    ap.add_argument('--to', dest='last', type=int, default=9999)
    ap.add_argument('--rules', type=Path)
    ap.add_argument('--jobs', type=int, default=4)
    a = ap.parse_args(argv[1:])
    os.environ['SDL_VIDEODRIVER'], os.environ['SDL_AUDIODRIVER'] = 'offscreen', 'dummy'
    a.out.mkdir(parents=True, exist_ok=True)
    turns = [k for k in range(a.first, a.last + 1)
             if (a.series / f't{k:03d}.GAM').exists() and (a.series / f't{k + 1:03d}.GAM').exists()]
    if not turns:
        print(f'no pair of saves tNNN.GAM in {a.series}', file=sys.stderr)
        return 2
    with ThreadPoolExecutor(a.jobs) as ex:
        errors = list(ex.map(lambda k: one_turn(a.exe, a.data, a.rules, a.series / f't{k:03d}.GAM',
                                                a.out / f't{k:03d}.GAM'), turns))
    same = clean = 0
    for k, err in zip(turns, errors):
        if err:
            print(k, 'FAILED', err)
            continue
        found = differences((a.out / f't{k:03d}.GAM').read_bytes(), (a.series / f't{k + 1:03d}.GAM').read_bytes())
        left = rules_only(found)
        same += not found
        clean += not left
        if left:
            print(k, show(left))
    print(f'turns {len(turns)}: every byte equal {same}, equal but for answers and screen marks {clean - same}, '
          f'listed {len(turns) - clean}')
    return 0 if clean == len(turns) else 1


if __name__ == '__main__':
    sys.exit(main(sys.argv))
