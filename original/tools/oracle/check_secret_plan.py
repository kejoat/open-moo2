# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Shows in the original's own turn steps what becomes of the plan of a provoked computer empire (docs/re/diplomacy.md 6.9).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_secret_plan.py SAVE.GAM [...] [--timer N] [--jobs 6] [--exe PATH]

In each save every computer empire without a plan that has met a person, is not at war and has noted one of their planets (worth 200 or
more) gets three reasons for anger and a new event. Then step 44, in which the empires speak, step 45 and the diplomacy
steps 6 to 9 of the next turn run. Printed per empire: the plan and its timer after step 44, and what is left of it. --timer plays each
save a second time with that timer written after step 44, as a comparison. Exit 0 = at least one plan was made. Prints numbers only; nothing is written.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import io
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import diplomacy as D  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402
from oracle.turn_steps_ref import STARDATE, TurnRunner  # noqa: E402

PLAYERS_PTR, G_PLAYERS = 0x18FF98, 0x191998
PLAN, AGAINST, TIMER, TARGET, WORTH = 0x7C7, 0x7CA, 0x816, 0x837, 0x857
HUMAN = 100


class Case:
    """One save in the emulator with a look at the players' records."""

    def __init__(self, exe: Path, save: bytes):
        self.r, self.save = TurnRunner(exe, save), save
        self.o = self.r.o

    def at(self, empire: int, offset: int) -> int:
        """The address of a field of an empire's record."""
        return self.o.r32(PLAYERS_PTR) + empire * D.REC + offset

    def word(self, empire: int, offset: int) -> int:
        """A signed 16-bit field."""
        return struct.unpack("<h", self.o.read(self.at(empire, offset), 2))[0]

    def provoke(self) -> list[tuple[int, int]]:
        """Gives every fitting pair of computer empire and person its reasons; returns the pairs."""
        o, pairs = self.o, []
        for a in range(o.r16(G_PLAYERS)):
            if o.r8(self.at(a, D.O_CTL)) == HUMAN or o.r8(self.at(a, D.O_ELIM)) or self.word(a, PLAN) != -1:
                continue
            for b in range(o.r16(G_PLAYERS)):
                worth = struct.unpack("<i", o.read(self.at(a, WORTH + 4 * b), 4))[0]
                if o.r8(self.at(b, D.O_CTL)) != HUMAN or o.r8(self.at(a, D.O_CONTACT + b)) != 1 or worth < 200 \
                        or o.r8(self.at(a, D.O_TREATY + b)) >= 4 or self.word(a, TARGET + 2 * b) == -1:
                    continue
                o.w8(self.at(a, D.O_REFUSALS + b), 3)
                o.w16(self.at(a, D.O_EV_AMT + 2 * b), -100 & 0xFFFF)
                o.w8(self.at(a, D.O_EV_KIND + b), 1)
                o.w8(self.at(a, D.O_EV_POOL + b), 0)
                pairs.append((a, b))
        return pairs


def follow(exe: Path, file: Path, timer: int | None) -> tuple[int, list[str]]:
    """Runs the steps on one save; returns how many plans there were and the lines about them."""
    save, lines = file.read_bytes(), [file.name + ("" if timer is None else f", timer {timer} written")]
    c = Case(exe, save)
    c.r.prepare(save)
    pairs = c.provoke()
    image = c.r.turn(save, 44, 44, io.StringIO(), keep=True)
    plans = {a: b for a, b in pairs if c.word(a, PLAN) != -1}
    lines.append(f"  {len(pairs)} provoked, {len(plans)} plans")
    for a in plans:
        lines.append(f"  empire {a}: after step 44 plan {c.word(a, PLAN)}, timer {c.o.r8(c.at(a, TIMER))}, against {c.o.r8(c.at(a, AGAINST))}")
        if timer is not None:
            c.o.w8(c.at(a, TIMER), timer)
    image = c.r.turn(image, 45, 45, io.StringIO(), keep=True)
    left = dict(plans)
    for step in (6, 7, 8, 9):  # diplomacy at the start of the next turn; the fleets of the computer empires go in step 14
        image = c.r.turn(image, step, step, io.StringIO(), keep=True)
        for a in list(left):
            if c.word(a, PLAN) == -1:
                lines.append(f"  empire {a}: gone in step {step} of the next turn, timer {c.o.r8(c.at(a, TIMER))}")
                del left[a]
    for a in left:
        lines.append(f"  empire {a}: plan {c.word(a, PLAN)} stands after step 9 of the next turn, timer {c.o.r8(c.at(a, TIMER))}")
    return len(plans), lines


def main() -> int:
    """The command line."""
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("saves", nargs="+", type=Path)
    ap.add_argument("--timer", type=int, help="write this timer after step 44 (a comparison)")
    ap.add_argument("--jobs", type=int, default=6, help="saves played side by side")
    ap.add_argument("--exe", type=Path, default=default_exe())
    a = ap.parse_args()
    made = 0
    with concurrent.futures.ProcessPoolExecutor(a.jobs) as pool:
        for file, run in [(f, pool.submit(follow, a.exe, f, t)) for f in a.saves for t in dict.fromkeys((None, a.timer))]:
            try:
                plans, lines = run.result()
                made += plans
                print("\n".join(lines), flush=True)
            except (OracleError, ValueError) as e:
                print(f"{file.name}\n  left out: {e}")
    print(f"{made} plans")
    return 0 if made else 1


if __name__ == "__main__":
    sys.exit(main())
