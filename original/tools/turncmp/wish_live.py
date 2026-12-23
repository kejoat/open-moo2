#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Live case of the AI wish path in the headless original (issue #125) and its comparison with the model.

  wish_live.py run ID PRESSURES OUT.json   start save, wish pressure of AI 1.. poked (comma list), one turn end up to the
                                           end of the message chooser; snapshots, message bytes and hook counters -> OUT.json
  wish_live.py compare OUT.json            run the model (diplomacy_ai.ai_messages) on the "before" snapshot and compare the
                                           whole table and the random state with the live "after" (needs the oracle venv)

Why the hook: the original recomputes every contact byte (+0x584) from colony range right before the chooser runs
(0xEB192), so contact poked before the turn is wiped and the chooser skips the pair. The entry stub therefore sets the
contact bytes of the human pairs itself, after that recomputation. Instance ids 3, 4, 5 only; saves/dumps under local/tmp.
"""
from __future__ import annotations

import json
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent / 'oracle'))
import chooser_hook as X  # noqa: E402

REC = 0xEA9


def run(iid: int, pressures: list[int], out: Path) -> None:
    """Sets pressures in the running game and records a turn."""
    import session as S
    import turncmp as T
    i = S.load(iid, S.START)
    i.hl('mouse', '--id', iid, 300, 300, 'move')
    time.sleep(1)
    base, n, h, _ = X.setup(i, pressures[0])
    for p in range(1, n):
        i.put(base + p * REC + 0x817 + 2 * h, pressures[min(p - 1, len(pressures) - 1)].to_bytes(2, 'little'))
        X.FORCE.extend([base + p * REC + 0x584 + h, base + h * REC + 0x584 + p])
    X.install(i)
    i.put(T.RNG_ADDR, (0x12345678).to_bytes(4, 'little'))
    i.click(T.TURN_BUTTON, 0.5)
    i.hl('mouse', '--id', iid, 300, 440, 'move')
    T.wait_until(lambda: X.counts(i)[0]['post'] >= 1, 120, 'the chooser', 1.0)
    time.sleep(1)
    g = lambda a: [int.from_bytes(i.mem(a + 0x5000 + 4 * k, 4), 'little') for k in range(4)]  # noqa: E731
    out.write_text(json.dumps(dict(n=n, h=h, counts=X.counts(i)[0], before=i.mem(X.SNAP1, 4692 * 4).hex(),
                                   after=i.mem(X.SNAP2, 4692 * 4).hex(), g1=g(X.SNAP1), g2=g(X.SNAP2), msg=list(i.mem(X.MSG, 64)))))
    print(X.counts(i)[0])
    i.stop()


def compare(path: Path) -> int:
    """Compares a recorded file with the model."""
    import check_diplomacy as C
    import check_diplomacy_talk as K
    import diplomacy_ai as A
    j = json.loads(path.read_text())
    n = j['n']
    before, after = bytes.fromhex(j['before'])[:n * REC], bytes.fromhex(j['after'])[:n * REC]
    d = K.TalkCheck(C.default_exe(), False).model(bytearray(before) + bytearray(8 * REC - len(before)), n, j['g1'][0], j['g1'][1],
                                                  j['g1'][2] & 0xFF, j['g1'][3] & 0xFFFF)
    d.galaxy_size = (j['g1'][2] >> 16) & 0xFF
    A.ai_messages(d)
    bad = [k for k in range(n * REC) if d.t[k] != after[k]]
    print(f"rng model {d.rng.state:#x} live {j['g2'][0]:#x}; differing table bytes: {len(bad)}")
    print('live changed:', [(k // REC, hex(k % REC), before[k], after[k]) for k in range(n * REC) if before[k] != after[k]][:20])
    return 1 if bad or d.rng.state != j['g2'][0] else 0


if __name__ == '__main__':
    if len(sys.argv) >= 5 and sys.argv[1] == 'run':
        run(int(sys.argv[2]), [int(x) for x in sys.argv[3].split(',')], Path(sys.argv[4]))
    elif len(sys.argv) == 3 and sys.argv[1] == 'compare':
        sys.exit(compare(Path(sys.argv[2])))
    else:
        print(__doc__)
        sys.exit(2)
