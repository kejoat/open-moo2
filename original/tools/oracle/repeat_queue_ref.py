# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""REPEAT BUILD behind a building, asked of the original's own code (#2271): what stands in the queue after the turn?

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\repeat_queue_ref.py OUTDIR SAVE.GAM [...]
        [--data GAMEDIR] [--items 11,37,44,48] [--turns N] [--control]

Takes the first colony of a human whose star has two more planets, writes the queue "item, repeat, building 7" with the
full price as stored production, knows every technology, and prepares the planets of the star: free ones for building
11 (none, one, two), asteroids or gas giants for 48, the planet's type for 17 and 44. Then the whole end-of-turn
routine runs as in turn_steps_ref.py, with the real "add building" (0x13FD9) and the real "can build" (0xE11BC): neither
is a stand-in. Printed per case: what 0xE11BC answered while the production was applied (0xE36DF), whether the
building's byte stood at that moment, and the queue after the turn. --turns plays on from the result (nobody uses a
finished building 11). --control takes the byte away before the question: building 11 then goes on while a planet is free. OUTDIR gets the files the C++ test tests/sim/turn_steps_test.cpp compares. Local data only,
never commit the output.
"""
from __future__ import annotations

import argparse
import logging
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import economy as E  # noqa: E402
from ai_buildings import BUILDING_TECH  # noqa: E402
from lbx import parse_lbx  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import REGS  # noqa: E402
from oracle.turn_steps_ref import TurnRunner  # noqa: E402
from save_layout import TABLES  # noqa: E402

log = logging.getLogger("repeat_queue_ref")
ASKED_FROM, CALL_SIZE = 0xE3987, 5              # after "add building" (0x13FD9): the call of "can build" (0xE11BC)
REPEAT, EMPTY, BEHIND = -10, -1, 7
C_QUEUE, C_PROGRESS, C_CARRY, C_BUILDINGS, C_TYPE = 0x115, 0x125, 0x12C, 0x136, 0xE2
HUMAN = 100                                     # personality byte of a player at the computer
FREE, BELT = 3, 1                               # kind of a body: planet, asteroids


def at(table: str, k: int) -> int:
    """File offset of record k of a table."""
    return TABLES[table][0] + TABLES[table][1] * k


def s16(b: bytes, off: int) -> int:
    return struct.unpack_from("<h", b, off)[0]


def find_colony(save: bytes) -> tuple[int, list[int]] | None:
    """A colony of a human whose star has at least two more bodies, and those bodies."""
    for c in range(s16(save, TABLES["colony"][5])):
        co = at("colony", c)
        if save[co] >= 8 or save[co + 6] or save[co + 0xA] < 2 or save[at("player", save[co]) + E.P_KIND] != HUMAN:
            continue
        planet = s16(save, co + 2)
        star = save[at("planet", planet) + 2]
        others = [p for p in struct.unpack_from("<5h", save, at("star", star) + 0x4A) if p not in (-1, planet)]
        others = [p for p in others if s16(save, at("planet", p)) == -1]
        if len(others) >= 2:
            return c, others
    return None


def prepared(save: bytes, colony: int, others: list[int], item: int, free: int, belts: int, kind: int) -> bytes:
    """The save with the queue "item, repeat, 7" one step before its end; `free` planets and `belts` at the star."""
    b = bytearray(save)
    co = at("colony", colony)
    po, owner = at("planet", s16(b, co + 2)), at("player", b[co])
    for tech in BUILDING_TECH[1:]:
        b[owner + E.P_TECH + tech] = 3
    b[co + C_BUILDINGS + item] = 0
    b[co + C_BUILDINGS + BEHIND] = 0
    struct.pack_into("<7h", b, co + C_QUEUE, item, REPEAT, BEHIND, EMPTY, EMPTY, EMPTY, EMPTY)
    struct.pack_into("<h", b, co + C_PROGRESS, E.BUILDING_COST[item] + 1000 if item == 44 else E.BUILDING_COST[item])
    struct.pack_into("<h", b, co + C_CARRY, 0)
    for k, p in enumerate(others):              # the rest of the bodies is a gas giant without use for 11 and 48
        b[at("planet", p) + 4] = FREE if k < free else BELT if k < free + belts else 0
    if kind >= 0:
        b[po + 8] = b[co + C_TYPE] = kind
    return bytes(b)


class Watch:
    """Notes what "can build" answers inside the production step, and the building's byte at that moment. `clear`: the
    counter-check, which takes the byte away right before the question."""

    def __init__(self, run: TurnRunner, colony: int, item: int, clear: bool):
        self.o, self.colony, self.item, self.clear = run.o, colony, item, clear
        self.answers: list[tuple[int, int]] = []
        self.byte = 0
        for address, seen in ((ASKED_FROM, self._asked), (ASKED_FROM + CALL_SIZE, self._answered)):
            run.o.uc.hook_add(UC_HOOK_CODE, seen, None, address, address)

    def _mine(self) -> int | None:
        """The address of the building's byte, when slot 0 of the asked colony is the watched one."""
        record = self.o.r32(TABLES["colony"][3]) + TABLES["colony"][1] * self.colony
        frame = self.o.uc.reg_read(REGS["ebp"])
        return record + C_BUILDINGS + self.item if self.o.r32(frame - 0x64) == record else None

    def _asked(self, uc, address, size, _):
        """The call of the real "can build" is next."""
        at_byte = self._mine()
        if at_byte is not None:
            if self.clear:
                self.o.w8(at_byte, 0)
            self.byte = self.o.r8(at_byte)

    def _answered(self, uc, address, size, _):
        if self._mine() is not None:
            self.answers.append((uc.reg_read(REGS["eax"]) & 0xFF, self.byte))


def cases(items: list[int], room: int) -> list[tuple[int, int, int, int]]:
    """(item, free planets, asteroid belts, planet type; -1 = as it is) of every case that says something."""
    out = []
    for item in items:
        if item == 11:
            out += [(11, n, 0, -1) for n in range(min(room, 3) + 1)]
        elif item == 48:
            out += [(48, 0, n, -1) for n in range(1, min(room, 3) + 1)]
        elif item in (17, 44):
            out += [(item, 0, 0, t) for t in ((8,) if item == 17 else (3, 5, 7))]
        else:
            out.append((item, 0, 0, -1))
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--data", type=Path, default=None, help="folder of the installed game, for the nebula pictures")
    ap.add_argument("--items", default="11,37,44,48,17,6,12", help="building ids, each in runs of its own")
    ap.add_argument("--control", action="store_true",
                    help="counter-check: the building's byte is taken away right before the question")
    ap.add_argument("--turns", type=int, default=1)
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    a.out.mkdir(parents=True, exist_ok=True)
    pictures = None
    if a.data:
        entries = parse_lbx((a.data / "STARBG.LBX").read_bytes()).entries
        pictures = [bytes(entries[9 + 4 * kind]) for kind in range(12)]
    done = 0
    for path in a.saves:
        save = path.read_bytes()
        found = find_colony(save)
        if found is None:
            log.info("%s: no colony of a human with two more free bodies at its star", path.stem)
            continue
        colony, others = found
        for item, free, belts, kind in cases([int(x) for x in a.items.split(",")], len(others)):
            state = prepared(save, colony, others, item, free, belts, kind)
            run = TurnRunner(a.exe or default_exe(), state, pictures)
            watch = Watch(run, colony, item, a.control)
            for turn in range(a.turns):
                name = f"{path.stem}_i{item}_f{free}b{belts}k{max(kind, 0)}_t{turn}"
                (a.out / f"{name}.GAM").write_bytes(state)
                with open(a.out / f"{name}.neb", "w", encoding="ascii", newline="\n") as out:
                    for x, y, pic in run.nebulae(state):
                        w, h = struct.unpack_from("<HH", pic)
                        out.write(f"{x} {y} {w} {h} {pic[0x10:0x10 + w * h].hex()}\n")
                watch.answers = []
                with open(a.out / f"{name}.steps", "w", encoding="ascii", newline="\n") as out:
                    after = bytearray(run.turn(state, 1, 51, out))
                co = at("colony", colony)
                queue = [q for q in struct.unpack_from("<7h", after, co + C_QUEUE) if q != EMPTY]
                log.info("%s colony %d item %2d, %d free, %d belts, type %d, turn %d: (answer, byte) %s, queue %s, "
                         "byte after the turn %d", path.stem, colony, item, free, belts, kind, turn, watch.answers, queue, after[co + C_BUILDINGS + item])
                struct.pack_into("<I", after, 0x29, struct.unpack_from("<I", state, 0x29)[0] + 1)
                state = bytes(after)
                done += 1
    return 0 if done else 1


if __name__ == "__main__":
    sys.exit(main())
