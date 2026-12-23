#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Stops the original 1.31 (English, headless DOSBox) at the start of the round loop of a played battle and dumps the
whole emulated memory, the input of the reference executor `oracle/tactical_ref.py` (issue #187, docs/re/tactical-ai.md).

    tactical_capture.py ID SAVE.GAM OUTDIR [X,Y ...]

ID is a turn harness instance (3, 4 or 5). The save is loaded, two bytes `EB FE` (a jump to itself) are written over
the first instruction of the round loop of the combat routine (0x48afe), the turn is ended and the clicks are made
(default: the fleet icon of the select-combat dialog, 172,351). The game builds the battle and then spins at the loop
head: no ship has moved, no round has started, the random state is the one the first round begins with. The tool waits
until the CPU is there, writes OUTDIR/mem.bin (16 MB, the original two bytes put back) and OUTDIR/cpu.json, and stops
the instance. The dump holds the player's own game (records, tables, code): keep it under local/ (git-ignored).
Tactical combat must be switched on in the save (file byte 0x106 = 0).
"""
from __future__ import annotations

import json
import sys
import time
import urllib.request
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'turncmp'))
import turncmp as T  # noqa: E402
import session as S  # noqa: E402

CODE_DELTA = 0x224000                # Ghidra VA -> DOSBox linear (code), docs/re/rng.md
LOOP_HEAD = 0x48AFE                  # first instruction of the round loop of the combat routine 0x47939
MEMORY = 16 << 20                    # the DOSBox machine's memory


def cpu_eip(inst: T.Instance) -> int:
    """Instruction pointer of the emulated CPU."""
    st = json.loads(urllib.request.urlopen(f'http://127.0.0.1:{inst.port}/api/v1/cpu/state', timeout=5).read())
    return int(st['registers']['eip'])


def capture(n: int, save: Path, out: Path, clicks: list[tuple[int, int]], timeout: float = 90) -> int:
    """Loads the save, clicks into the battle and dumps memory at the start of its round loop."""
    out.mkdir(parents=True, exist_ok=True)
    i = S.load(n, save)
    try:
        head = LOOP_HEAD + CODE_DELTA
        orig = i.mem(head, 2)
        i.put(head, b'\xeb\xfe')
        i.click(T.TURN_BUTTON, 0.5)
        i.hl('mouse', '--id', n, 300, 440, 'move')
        time.sleep(10)
        for xy in clicks:
            i.click(xy, 4)
            i.hl('mouse', '--id', n, 300, 440, 'move')
        end = time.time() + timeout
        while cpu_eip(i) != head:
            if time.time() > end:
                print(f'the game did not reach the round loop within {timeout:.0f} s (eip {cpu_eip(i):#x}); '
                      'check the save (tactical combat on, a battle at the end of the turn) and the clicks', file=sys.stderr)
                return 1
            time.sleep(1)
        st = urllib.request.urlopen(f'http://127.0.0.1:{i.port}/api/v1/cpu/state', timeout=5).read()
        (out / 'cpu.json').write_bytes(st)
        mem = bytearray()
        for off in range(0, MEMORY, 1 << 20):
            mem += i.mem(off, 1 << 20)
        mem[head:head + 2] = orig
        (out / 'mem.bin').write_bytes(bytes(mem))
        print(f'{out / "mem.bin"}: {len(mem)} bytes, random state {i.rng():08x}')
        return 0
    finally:
        i.stop()


def main() -> int:
    if len(sys.argv) < 4:
        print(__doc__, file=sys.stderr)
        return 2
    clicks = [tuple(int(v) for v in a.split(',')) for a in sys.argv[4:]] or [(172, 351)]
    return capture(int(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3]), clicks)


if __name__ == '__main__':
    sys.exit(main())
