# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Compare the movement model with recorded turn pairs (issue #132): `before` and `after` saves of the turn harness
(original/tools/turncmp/). The model's movement pass runs on the ships of the before save; every ship that was moving
(mode 1 or 2) is compared with its record in the after save (mode, position, trip field, turns left). Ships the AI orders again in the same turn after the move differ in mode / trip
field / turns left only; the position column tells whether the move itself is equal.

    py -3 -I original/tools/movement_pairs.py BEFORE.GAM AFTER.GAM [more pairs ...] [--turns N] [--json]

Limits: the nebula pictures are not in a save, so the model runs without them (a trip that crosses a nebula can differ,
the report names such ships); orders the AI gives in the same turn before the move are not known. Exit 0 = every
compared ship equal, 1 = a difference.
"""
from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import movement as M  # noqa: E402

SHIP0, NSHIP_OFF, STAR0, NSTAR_OFF, PL0, NPL_OFF, LD0 = 0x21F58, 0x21F56, 0x17AD3, 0x17AD1, 0x1AA0E, 0x1AA0C, 0x19A9B
COL0, NCOL_OFF, PLAN0 = 0x25D, 0x25B, 0x162E9


def load_world(b: bytes) -> M.World:
    """A movement world from a save."""
    u16 = lambda o: b[o] | b[o + 1] << 8  # noqa: E731
    ns = u16(STAR0 - 2)
    return M.World(bytearray(b[PL0:PL0 + 8 * M.REC_PLAYER]), bytearray(b[SHIP0:SHIP0 + 500 * M.REC_SHIP]),
                   bytearray(b[STAR0:STAR0 + 72 * M.REC_STAR]), bytearray(b[LD0:LD0 + 67 * M.REC_LEADER]),
                   bytearray(b[COL0:COL0 + 250 * M.REC_COLONY]), bytearray(b[PLAN0:PLAN0 + 360 * M.REC_PLANET]),
                   u16(NSHIP_OFF), ns, u16(NPL_OFF), u16(NCOL_OFF))


def compare(before: bytes, after: bytes, turns: int = 1) -> dict:
    """Moves the ships of the first save and compares with the second."""
    w = load_world(before)
    moving = [i for i in range(w.n_ships) if w.lb(i, M.S_MODE) in (1, 2)]
    prior = {i: bytes(w.ships[i * M.REC_SHIP:(i + 1) * M.REC_SHIP]) for i in moving}
    for _ in range(turns):
        M.movement_pass(w)
    bad, pos_equal = [], 0
    for i in moving:
        got = after[SHIP0 + i * M.REC_SHIP:SHIP0 + (i + 1) * M.REC_SHIP]
        mine = bytes(w.ships[i * M.REC_SHIP:(i + 1) * M.REC_SHIP])
        keys = (M.S_MODE, M.S_TRIP, M.S_TRIP + 1, M.S_X, M.S_X + 1, M.S_Y, M.S_Y + 1, M.S_LEFT)
        pos_equal += got[M.S_X:M.S_X + 4] == mine[M.S_X:M.S_X + 4]
        if any(got[k] != mine[k] for k in keys):
            bad.append(dict(ship=i, owner=prior[i][M.S_OWNER], speed=prior[i][M.S_SPEED],
                            before=[prior[i][k] for k in keys], model=[mine[k] for k in keys], original=[got[k] for k in keys]))
    return dict(moving=len(moving), equal=len(moving) - len(bad), position_equal=pos_equal, different=bad)


def main(argv=None) -> int:
    a = list(sys.argv[1:] if argv is None else argv)
    js = "--json" in a
    turns = 1
    if "--turns" in a:
        k = a.index("--turns")
        turns = int(a[k + 1])
        del a[k:k + 2]
    a = [x for x in a if x != "--json"]
    if len(a) < 2 or len(a) % 2:
        print(__doc__)
        return 2
    out, rc = [], 0
    for k in range(0, len(a), 2):
        r = compare(Path(a[k]).read_bytes(), Path(a[k + 1]).read_bytes(), turns)
        r["pair"] = [a[k], a[k + 1]]
        out.append(r)
        rc |= 1 if r["different"] else 0
        if not js:
            print(f"{a[k]}: {r['equal']}/{r['moving']} moving ships equal, {r['position_equal']} with equal position")
            for d in r["different"]:
                print("   ", d)
    if js:
        print(json.dumps(out, indent=1))
    return rc


if __name__ == "__main__":
    sys.exit(main())
