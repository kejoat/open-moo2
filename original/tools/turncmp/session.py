#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Step-by-step driver for one-action experiments with the original 1.31 (issue #40), built on turncmp.py.

Keeps a headless instance running between calls, so an agent can look at a screenshot (Read tool), click, look again
and finally save "before" (state right after the action) and "after" (one turn later). Saves and screenshots stay in
git-ignored folders (local/tmp/savefields/runs, original/capture/headless-N). Instance ids 3, 4, 5 only.

  session.py load  ID SAVE.GAM            boot, load the save through the load screen (RNG state = the saved one)
  session.py click ID X Y [WAIT]          one left click in 640x480 game pixels (move away with `move`)
  session.py move  ID X Y                 park the pointer without clicking
  session.py snap  ID NAME                screenshot -> original/capture/headless-ID/NAME.png (can lag one UI step)
  session.py fin   ID NAME [SEED]         pin the RNG state, save slot 4 -> NAME-before, end a turn, slot 5 -> NAME-after
  session.py exp   ID NAME "x,y,wait;..." load the start save, run the clicks, then `fin`
  session.py stop  ID

Verified click positions (2026-12-13, English 1.31): first click after a load or screen change is sometimes lost, so
move the pointer first and check with `snap`; COLONIES (60,446); colony row (30,47); colony screen RETURN (590,468);
colony list RETURN (560,458); CHANGE production (540,132); clicking a pop icon moves it to the next job.
"""
from __future__ import annotations

import os
import shutil
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import turncmp as T  # noqa: E402

OUT = T.REPO / 'local' / 'tmp' / 'savefields' / 'runs'
DEFAULT_SEED = 0x12345678
START = T.REPO / 'local' / 'tmp' / 'savefields' / 'saves' / 'start-3500.1.GAM'


def load(n: int, save: Path) -> T.Instance:
    """Starts a fresh instance, loads the save and waits for the map."""
    i = T.Instance(n, print)
    i.stop()
    i.hl('start', '--id', n, '--fresh')
    shutil.copyfile(save, i.slot_file(1))
    i.hl('boot', '--id', n, 'session-menu', timeout=240)
    time.sleep(2)
    i.click(T.MAIN_LOAD, 2.5)
    i.click((300, T.LOAD_SLOT1_Y), 1)
    i.click(T.LOAD_BUTTON, 0.5)
    saved = int.from_bytes(Path(save).read_bytes()[0x257:0x25B], 'little')
    if os.environ.get('MOO2_SKIP_RNG_WAIT'):         # 1.50 reseeds the stream while loading: wait for the map instead
        time.sleep(25)
    else:
        T.wait_until(lambda: i.rng() == saved, 40, 'the load')
    time.sleep(3)
    print(f'loaded, rng 0x{i.rng():08x}')
    return i


def end_turn(i: T.Instance) -> None:
    """Ends one turn and waits until the new date is shown."""
    w, rgb = i.snap('session-t0')
    t0, d0 = T.crop_hash(rgb, w, T.TITLE_BOX), T.crop_hash(rgb, w, T.STARDATE_BOX)
    i.click(T.TURN_BUTTON, 0.5)
    i.hl('mouse', '--id', i.id, 300, 440, 'move')

    def done():
        w, rgb = i.snap('session-t1')
        t, d = T.crop_hash(rgb, w, T.TITLE_BOX), T.crop_hash(rgb, w, T.STARDATE_BOX)
        if t == t0 and d != d0:
            time.sleep(1.5)
            w2, r2 = i.snap('session-t1')
            return T.crop_hash(r2, w2, T.STARDATE_BOX) == d
        return False
    T.wait_until(done, 120, 'the turn to finish', 1.0)


def fin(i: T.Instance, name: str, seed: int = DEFAULT_SEED) -> None:
    """Fixes the generator state and saves the game before the action under test."""
    OUT.mkdir(parents=True, exist_ok=True)
    i.hl('mouse', '--id', i.id, 300, 300, 'move')
    time.sleep(1)
    i.put(T.RNG_ADDR, seed.to_bytes(4, 'little'))
    T.save_slot(i, T.BEFORE_SLOT, print)
    shutil.copyfile(i.slot_file(T.BEFORE_SLOT), OUT / f'{name}-before.GAM')
    end_turn(i)
    time.sleep(6)                  # saving right after the turn sometimes misses the menu click
    T.save_slot(i, T.AFTER_SLOT, print)
    shutil.copyfile(i.slot_file(T.AFTER_SLOT), OUT / f'{name}-after.GAM')
    print('done', name)


def main(argv: list[str]) -> int:
    if len(argv) < 3:
        print(__doc__)
        return 2
    cmd, n = argv[1], int(argv[2])
    i = T.Instance(n, print)
    try:
        if cmd == 'load':
            load(n, Path(argv[3]))
        elif cmd == 'click':
            i.click((int(argv[3]), int(argv[4])), float(argv[5]) if len(argv) > 5 else 1.5)
        elif cmd == 'move':
            i.hl('mouse', '--id', n, argv[3], argv[4], 'move')
        elif cmd == 'snap':
            i.snap(argv[3])
            print(i.capture / f'{argv[3]}.png')
        elif cmd == 'fin':
            fin(i, argv[3], int(argv[4], 0) if len(argv) > 4 else DEFAULT_SEED)
        elif cmd == 'exp':
            i = load(n, START)
            i.hl('mouse', '--id', n, 300, 300, 'move')
            time.sleep(1)
            for st in argv[4].split(';'):
                p = st.strip().split(',')
                if len(p) >= 2:
                    i.click((int(p[0]), int(p[1])), float(p[2]) if len(p) > 2 else 1.5)
            fin(i, argv[3])
        elif cmd == 'stop':
            i.stop()
        else:
            print(f'session: unknown command {cmd!r}', file=sys.stderr)
            return 2
    except T.HarnessError as e:
        print(f'session: {e}', file=sys.stderr)
        return e.code
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
