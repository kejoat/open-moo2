# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Whose event is it after a colony has changed hands? Asked of the original's own routines (issue #2125).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_event_owner.py SAVE.GAM [--exe PATH]
                                                                                           [-n 200] [--seed 1]

The game is that of the save. Per case a comet, a plague or a population boom runs at a colony of empire A. The colony goes to empire B (0xECF41), then
the event step runs (0x206A2). Expected: the slot names A before and after, A still counts as having a bad event and B
does not (0x230B6; a boom is no bad one). Exit code 0 = every case was so.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import events as EV  # noqa: E402
from economy import Game  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.check_events import A, SLOTS, CaseHooks, Check, default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402

CHANGE_OWNER = 0xECF41
COLONY_BYTES = 0x169
COMET, PLAGUE, BOOM = 2, 16, 17
RUNNING, DONE = 2, 3


def world_of(save: bytes, rng: random.Random) -> EV.Ev:
    """The game of the save as the event code sees it, with other random numbers."""
    w = EV.Ev(Game.from_save(save))
    w.num_stars = struct.unpack_from("<H", save, 0x17AD1)[0]
    w.hooks = CaseHooks(rng.getrandbits(32))
    w.stardate, w.difficulty, w.opt_events, w.opt_invaders, w.mode = 35300, 2, 1, 1, 0
    w.last_event, w.delay = 35290, 5
    w.rng = Moo2Rng(rng.getrandbits(32))
    return w


def main() -> int:
    """Runs the cases and counts what differs from the expectation."""
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("-n", type=int, default=200)
    ap.add_argument("--seed", type=int, default=1)
    args = ap.parse_args()
    check = Check(args.exe, args.save.read_bytes(), False)
    rng = random.Random(args.seed)
    ran, wrong, ended = 0, 0, 0
    for i in range(args.n):
        w = world_of(check.save, rng)
        g = w.g
        alive = [p for p in range(g.num_players) if g.players.u8(p, EV.P_ELIM) == 0]
        if len(alive) < 2:
            continue
        kind = rng.choice((COMET, PLAGUE, BOOM))
        colony = rng.choice([c for c in range(g.num_colonies) if g.colonies.u8(c, EV.COL_OWNER) < g.num_players])
        old = g.colonies.u8(colony, EV.COL_OWNER)
        new = rng.choice([p for p in alive if p != old])
        for k in range(EV.KINDS):  # only this event
            g.events.w8(k, 1, 0)
            g.events.w8(k, 0, 0xFF)
        for at, value in ((0, old), (1, RUNNING), (2, 4)):
            g.events.w8(kind, at, value)
        for at, value in ((3, colony), (5, 5000), (7, 5000)):
            g.events.w16(kind, at, value)
        check.poke(w)
        o = check.o
        try:
            o.call(CHANGE_OWNER, eax=check.st.base["colony"] + colony * COLONY_BYTES, edx=new, ebx=0)
            owner = o.r8(check.st.base["colony"] + colony * COLONY_BYTES)
            after = o.r8(SLOTS + 9 * kind)
            bad = [o.call(A["bad_event"], eax=p).eax & 0xFFFF for p in (old, new)]
            o.call(A["turn"])
        except OracleError as e:
            print(f"case {i}: {e}")
            wrong += 1
            continue
        told, state = o.r8(SLOTS + 9 * kind), o.r8(SLOTS + 9 * kind + 1)
        ran += 1
        ended += state in (DONE, 5)
        if owner != new or after != old or told != old or bad != [int(kind != BOOM), 0]:
            wrong += 1
            print(f"case {i}: event {kind}, {old} -> {new}: owner {owner}, slot {after} then {told}, bad events {bad}")
    print(f"{ran} cases, {wrong} not as expected; {ended} events ended in that step")
    return 1 if wrong or not ran else 0


if __name__ == "__main__":
    sys.exit(main())
