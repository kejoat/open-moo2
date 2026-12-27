# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""How often the original's own routine draws an empire as the victim of an event, by its lead in people (#1793).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_large_empires.py SAVE.GAM [--exe PATH] [-n 400]

Three living empires; the lead of the second over the first is fixed, that of the third grows. A bad event weighs the
square of the lead, so the third should be drawn the more often the larger it is. The routine keeps 16 bits of the
square: at a lead of 256 the third is never drawn. The model of events.py runs beside it and has to agree in every
case. Exit code 0 = the model agrees and the fault shows.
"""
from __future__ import annotations

import argparse
import random
import sys
from collections import Counter
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE))
import check_events as CE  # noqa: E402
import events as EV  # noqa: E402

SMALLEST, SECOND = 10, 138   # people of the first two empires
LEADS = (129, 200, 255, 256, 257, 300, 400, 512)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=CE.default_exe())
    ap.add_argument("-n", type=int, default=400)
    a = ap.parse_args()
    CE.Check.trace_rnd = False
    chk = CE.Check(a.exe, a.save.read_bytes(), False)
    chk.verbose = False
    rng = random.Random(1)
    if chk.world(rng).g.num_players < 3:
        print("the save needs three empires or more")
        return 2
    share = {}
    for lead in LEADS:
        drawn: Counter = Counter()

        def world(w, r, lead=lead):
            """Three empires without bad events or lucky races."""
            for p in range(w.g.num_players):
                w.g.players.w8(p, EV.P_ELIM, 0 if p < 3 else 1)
                w.g.players.w8(p, EV.P_EVENT_LUCK_PICK, 0)
            for p, people in enumerate((SMALLEST, SECOND, SMALLEST + lead)):
                w.g.players.w16(p, EV.P_POP, people)
            for k in range(EV.KINDS):
                w.g.events.w8(k, 1, 0)
            return dict(addr="victim", conv=CE.s16c, eax=0)

        def model(w, k, drawn=drawn):
            v = EV.pick_victim(w, k["eax"])
            drawn[v] += 1
            return v

        chk.run(f"lead {lead}", model, world, rng, a.n)
        total = sum(drawn.values())
        share[lead] = 100 * drawn[2] / total if total else -1.0
        right = 100 * lead ** 2 / (lead ** 2 + (SECOND - SMALLEST) ** 2)
        print(f"lead {lead}: the largest of three is drawn in {share[lead]:.0f} of 100 cases, by its lead it were {right:.0f}")
    print("MISMATCHES:", len(chk.bad))
    return 0 if not chk.bad and share[255] > 50 and share[256] == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
