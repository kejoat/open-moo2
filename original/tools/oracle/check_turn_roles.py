# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Oracle check of the small routines of a turn whose effect is not in a save file (issue #172).

Runs the real routines of `ORION2.EXE` in the emulator on your own save and compares what they write with small models:

    py -3 -I original/tools/oracle/check_turn_roles.py SAVE.GAM [-n 300] [--seed 1] [--control] [--exe ORION2.EXE]

Covered (docs/re/turn-sequence.md section 3c): step 2 (the message space of every empire), step 18 (reports and flags
cleared), step 24 (a mark of the memory pool released), step 48 (the event messages of a turn), step 49 (the marks of
stranded leaders: changes nothing) and the pick of a council speech. `--control` changes the models: the check must fail.
Needs the venv of the oracle (README.md here). Prints numbers only.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle import battle_search_ref as BS  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.save_state import TABLES  # noqa: E402
from oracle.turn_steps_ref import EVENT_REC, EVENTS, TurnRunner  # noqa: E402

SPACE, REPORTS, MARK_POP, MESSAGES, STRANDED, SPEECH = 0xEEB3A, 0xFD81C, 0xD574D, 0xEF827, 0x92C87, 0x16BFC
# step 2: first slot, number of used slots and capacity of every empire's part of the message list (bytes)
SPACE_FIRST, SPACE_USED, SPACE_SIZE = 0x1A240C, 0x1A2B1C, 0x1A2B24
MESSAGE_SLOTS = 100
# step 18: (address, size) of what it clears
CLEARED = ((BS.G_INTERESTING, 8), (0x1A3502, 2), (0x1A3504, 9), (0x1A350D, 1), (0x1A350E, 1), (0x1A350F, 1))
MARK_COUNT, MARKS = 0x17C378, 0x1A56C4              # step 24: number of marks; 8 bytes each (block, saved end)
SPEECHES, SPEECH_USED, LANGUAGE, F_SPEECH_TEXT = 14, 0x1920A0, 0x191CAE, 0x126C91
STARDATE, F_TIME, F_LOCALTIME = 0x18AFD8, 0x13C905, 0x13C985
APRIL_STARDATE = 0x88CF                             # 3502.3
# step 48: event slot -> kind byte of a colony message (type 0: planet, kind); a slot counts in the states 2, 4 and 6,
# its word at +3 is the place
FLUX_SLOT, COLONY_SLOTS, STAR_SLOT = 9, ((16, 6), (17, 7), (2, 8)), 25
COLONY_MESSAGE, FLUX_MESSAGE, STAR_MESSAGE, APRIL_MESSAGE = 0, 8, 0x10, 0x15
RUNNING = (2, 4, 6)


class Check:
    """Compares single turn routines on one save."""
    def __init__(self, exe: Path, save: bytes, control: bool):
        self.r, self.save, self.control = TurnRunner(exe, save), save, control
        self.tm = self.r.o.alloc(0x40)
        self.count: dict[str, int] = {}
        self.seen: dict[str, int] = {}
        self.bad: list[str] = []

    def compare(self, name: str, ours, original) -> None:
        self.count[name] = self.count.get(name, 0) + 1
        if ours != original:
            self.bad.append(f"{name}: model {ours} original {original}")

    def reach(self, what: str, n: int = 1) -> None:
        """Counts coverage."""
        self.seen[what] = self.seen.get(what, 0) + n

    def players(self, rng: random.Random) -> tuple[int, list[int]]:
        """Random number of empires, some of them out of the game: (number, living ones)."""
        o = self.r.o
        n = rng.randint(1, 8)
        base, size = o.r32(TABLES["player"][3]), TABLES["player"][1]
        o.w16(0x191998, n)
        gone = [rng.random() < 0.25 for _ in range(n)]
        if all(gone):
            gone[rng.randrange(n)] = False
        for p in range(n):
            o.w8(base + size * p + 0x24, int(gone[p]))
        return n, [p for p in range(n) if not gone[p]]

    def space(self, rng: random.Random) -> None:
        """The space counters of the empires."""
        o = self.r.o
        self.r.prepare(self.save)
        _n, living = self.players(rng)
        for a in (SPACE_FIRST, SPACE_USED, SPACE_SIZE):
            o.write(a, rng.randbytes(8))
        o.unreplace(SPACE)
        o.call(SPACE)
        first, size = [0] * 8, [0] * 8
        for k, p in enumerate(living):
            first[p] = MESSAGE_SLOTS * k // len(living)
            size[p] = MESSAGE_SLOTS * (k + 1) // len(living) - first[p] + int(self.control)
        self.compare("2 message space", (first, [0] * 8, size),
                     tuple(list(o.read(a, 8)) for a in (SPACE_FIRST, SPACE_USED, SPACE_SIZE)))

    def reports(self, rng: random.Random) -> None:
        """The reports of the turn."""
        o = self.r.o
        self.r.prepare(self.save)
        for a, size in CLEARED:
            o.write(a, rng.randbytes(size))
        before = self.r.image(self.save)
        o.call(REPORTS)
        self.compare("18 reports clear", [bytes(s + int(self.control)) for _a, s in CLEARED],
                     [bytes(o.read(a, s)) for a, s in CLEARED])
        after = self.r.image(self.save)
        changed = sum(x != y for x, y in zip(before, after, strict=True))
        self.reach("18: changed bytes of the save image", changed)

    def mark_pop(self, rng: random.Random) -> None:
        """The last mark goes and its block ends again where it ended when the mark was set."""
        o = self.r.o
        self.r.prepare(self.save)
        depth = rng.randint(1, 6)
        block = o.alloc(0x40) + 0x20
        ends = [rng.getrandbits(32) for _ in range(depth)]
        for k, end in enumerate(ends):
            o.write(MARKS + 8 * k, struct.pack("<II", block, end))
        o.w32(MARK_COUNT, depth)
        o.w32(block - 0xC, rng.getrandbits(32))
        before = self.r.image(self.save)
        o.unreplace(MARK_POP)
        o.call(MARK_POP)
        self.compare("24 mark released", (depth - 1 - int(self.control), ends[-1], True),
                     (o.r32(MARK_COUNT), o.r32(block - 0xC), self.r.image(self.save) == before))

    def stranded(self, rng: random.Random) -> None:
        """Step 49 on leaders in every state and marked stars: no byte of the game state changes."""
        o = self.r.o
        self.r.prepare(self.save)
        stars, star_size, n = o.r32(TABLES["star"][3]), TABLES["star"][1], o.r16(TABLES["star"][4])
        leaders, size, slots = o.r32(TABLES["leader"][3]), TABLES["leader"][1], TABLES["leader"][2]
        for s in range(n):
            o.w8(stars + star_size * s + 0x28, rng.choice((0, 0, 0x50, rng.randrange(256))))
        for k in range(slots):
            if rng.random() < 0.5:
                o.w8(leaders + size * k + 0x39, rng.choice((0, 1, 4, 5, 5, 5, 0xFE, 0xFF)))
                o.w16(leaders + size * k + 0x35, rng.choice((0xFFFF, rng.randrange(n))))
        before = self.r.image(self.save)
        o.call(STRANDED)
        after = self.r.image(self.save)
        self.compare("49 stranded marks", int(self.control), sum(x != y for x, y in zip(before, after, strict=True)))

    def messages(self, rng: random.Random) -> None:
        """The messages of the turn."""
        o = self.r.o
        self.r.prepare(self.save)
        n = o.r16(0x191998)
        stars = o.r16(TABLES["star"][4])
        colonies, size, count = o.r32(TABLES["colony"][3]), TABLES["colony"][1], o.r16(TABLES["colony"][4])
        state, place = {}, {}
        for slot in (FLUX_SLOT, STAR_SLOT, *(s for s, _t in COLONY_SLOTS)):
            state[slot] = rng.choice((0, 1, 2, 2, 4, 5, 6))
            place[slot] = rng.randrange(stars if slot == STAR_SLOT else count)
            o.w8(EVENTS + EVENT_REC * slot + 1, state[slot])
            o.w16(EVENTS + EVENT_REC * slot + 3, place[slot])
        if rng.random() < 0.3:
            o.w8(colonies + size * rng.randrange(count), 0xFF)   # a free colony slot gets no message
        date = rng.choice((APRIL_STARDATE, APRIL_STARDATE, APRIL_STARDATE + 1, 35100))
        month, day = rng.choice((3, 3, 4)), rng.choice((1, 1, 2))
        o.w32(STARDATE, date)
        o.write(self.tm, struct.pack("<9i", 0, 0, 0, day, month, 100, 0, 0, 0))
        o.replace(F_TIME, lambda oo, r: 0)
        o.replace(F_LOCALTIME, lambda oo, r: self.tm)
        sent = []

        def message(oo, r):
            at = r["esp"] + 4
            kind = oo.r8(at)
            sent.append((kind, oo.r8(at + 2), oo.r8(at + 3) if kind == COLONY_MESSAGE else 0,
                         BS.s16(oo.r32(at + 0x14))))
        o.replace(BS.F_MESSAGE, message, ret_pop=0x18)
        o.call(MESSAGES)
        expect = []
        everyone = range(n - 1, -1, -1)
        if state[FLUX_SLOT] in RUNNING:
            expect += [(FLUX_MESSAGE, 0, 0, p) for p in everyone]
        for c in range(count - 1, -1, -1):
            owner = struct.unpack("<b", o.read(colonies + size * c, 1))[0]
            for slot, kind in COLONY_SLOTS:
                if owner >= 0 and state[slot] in RUNNING and place[slot] == c:
                    expect.append((COLONY_MESSAGE, o.r8(colonies + size * c + 2), kind, owner))
        if state[STAR_SLOT] in RUNNING:
            expect += [(STAR_MESSAGE, place[STAR_SLOT], 0, p) for p in everyone]
        if date == APRIL_STARDATE and (month, day) == (3, 1 + int(self.control)):
            expect += [(APRIL_MESSAGE, 0, 0, p) for p in everyone]
        for kind, _place, sub, _p in expect:
            self.reach(f"48: message type {kind:#x}" + (f" kind {sub}" if sub else ""))
        self.compare("48 event messages", expect, sent)

    def speech(self, rng: random.Random) -> None:
        """The council's speech: rnd(14) until a speech not used yet comes up."""
        o = self.r.o
        self.r.prepare(self.save)
        used = [k if rng.random() < 0.5 else 0xFF for k in range(SPEECHES)]
        used[rng.randrange(SPEECHES)] = 0xFF
        o.write(SPEECH_USED, bytes(used))
        o.w32(BS.RNG_STATE, rng.randrange(1, 1 << 32))
        language = rng.randrange(6)
        o.w8(LANGUAGE, language)
        entries = []
        o.replace(F_SPEECH_TEXT, lambda oo, r: entries.append(BS.s16(r["edx"])), ret_pop=8)
        values: list[int] = []
        seed = o.r32(BS.RNG_STATE)
        while not values or used[values[-1] - 1] != 0xFF:
            values.append(BS.s16(o.call(BS.F_RANDOM, eax=SPEECHES).eax))
        end = o.r32(BS.RNG_STATE)
        o.w32(BS.RNG_STATE, seed)
        self.r.draws = []
        o.call(SPEECH)
        used[values[-1] - 1] = values[-1] - 1 + int(self.control)
        self.reach("council speech: draws", len(values))
        self.compare("council speech", (used, len(values), end, [SPEECHES * language + values[-1] - 1]),
                     (list(o.read(SPEECH_USED, SPEECHES)), len(self.r.draws), o.r32(BS.RNG_STATE), entries))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("save", type=Path)
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("-n", "--count", type=int, default=300)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true", help="change the models: the check must fail")
    a = ap.parse_args()
    c = Check(a.exe or default_exe(), a.save.read_bytes(), a.control)
    rng = random.Random(a.seed)
    checks = (c.space, c.reports, c.mark_pop, c.stranded, c.messages, c.speech)
    for _ in range(a.count):
        for check in checks:
            check(rng)
    for name, n in sorted(c.count.items()):
        wrong = sum(b.startswith(name + ":") for b in c.bad)
        print(f"{name:22s} {n:6d} cases, {wrong} different")
    for name, n in sorted(c.seen.items()):
        print(f"  reached {name:40s} {n:6d}")
    for e in c.bad[:8 if not a.control else 0]:
        print("  ", e[:300])
    if a.control:
        ok = len(c.bad) >= len(checks)
        print("control: the changed models differ, as they must" if ok else "CONTROL DID NOT FAIL")
        return 0 if ok else 1
    return 1 if c.bad else 0


if __name__ == "__main__":
    sys.exit(main())
