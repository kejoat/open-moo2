# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Runs the original's whole end-of-turn routine (0x136B3) on saves in the routine oracle and records the state after
every step, for the step-by-step comparison with the C++ turn loop (issues #192, #210; docs/re/turn-sequence.md).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\turn_steps_ref.py OUTDIR SAVE.GAM [...]
        [--data GAMEDIR] [--chain N [--keep]] [--steps FIRST LAST] [--inject KIND[,KIND...]] [--vary N --change WHAT] [--seed N] [--bombard real]
        [--trace ADDR[,ADDR...]]

Per save: OUTDIR/NAME.GAM (the save the turn starts from), OUTDIR/NAME.neb (the nebula pictures, with --data) and
OUTDIR/NAME.steps (text):
    init                      then `b OFFSET HEX` lines: what the load routine changed in the save image
    step N STATE              step N ran; STATE is the generator state after it, followed by
    d N                       every rnd(N) of the step in order,
    c NAME ARG...             the calls of the stand-ins (human_target STAR PLAYER SIDE COLONY: whom to attack?) and
    b OFFSET HEX              the bytes of the save image the step changed (file offsets of the 1.31 save)
    end                       the turn finished
The C++ test (tests/sim/turn_steps_test.cpp) runs the same turn, compares tables, counts and draws after every step and
takes the original's state over before the next step, so every step of every turn is checked on its own.

Nobody answers dialogs here: the human does nothing (select-combat dialog: no attack, but the human asked is from then on
the one at the computer, as in the game; popups, screens, clips and messages are stand-ins). Steps 3 and 46 run under the
conditions of the turn routine (`step_runs`): no council in a game of several humans. A battle with a human side while
Tactical Combat is on is not played (`c tactical`): such a step is not comparable. A computer's bombardment of a colony is
a stand-in with drawn hits then, not comparable either; --bombard real lets the original's routine run (#410). The
player's texts are not loaded: name pointers point to neutral strings.
--data reads the nebula pictures from the installed game; without it the turn has no nebulae and galaxies with nebulae
take another course than in the game. --steps runs only that range of steps (others are skipped; the AI tables of step 5 need step 5). --inject writes event
slots of these kinds (one per run, named NAME_kNN; a random colony, star, ship or empire that fits) before the steps
run: the effects of the event kinds that rarely occur (#210; usually with --steps 28 28). --vary runs every save N times (named
NAME_vNN), each time changed at random so that a part of the turn has something to do (--change, see --help).
--chain plays N turns in a row from each save (NAME_tNNN, half a second per turn): whole games of the original's code in
which nobody acts for the human. Every turn starts from the save image of the turn before, as after a load; with --keep
the emulator's memory goes on instead, as in a running game (its AI tables are never made again). Local data
only, never commit the output.
"""
from __future__ import annotations

import argparse
import logging
import random
import re
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE
from unicorn import x86_const as X

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle import battle_search_ref as BS  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import STACK_BASE, STACK_SIZE, OracleError  # noqa: E402
from lbx import parse_lbx  # noqa: E402
from save_layout import OPT_CIV, OPT_DIFFICULTY, OPT_INVADERS, TABLES, TAIL, TAIL_OFF  # noqa: E402
from turn_seq_steps import STEPS  # noqa: E402

log = logging.getLogger("turn_steps_ref")
MAX_INSN = 8_000_000_000
ICON = 33
# stand-ins of the battle reference that must run for real in a whole turn
# (0x646F9 ..: invader ships lost and sent home; 0x8A4C4: the owner marks of the stars, without the fleet icons;
# 0xE4AB3: a star given up in a battle changes hands;
# 0x980DB: what the beaten guardian of the special star leaves;
# 0xF9711: a roaming monster beaten, gone or bombing, in its event slot)
REAL = (0xE2D72, 0xE45FF, 0x233AB, 0x646F9, 0x6474B, 0x6485F, 0x8A4C4, 0xE4AB3, 0x980DB, 0xF9711)
NO_EFFECT = {0x1191CA: "progress callback", 0xEEB3A: "progress bar", 0xD574D: "frame pop", 0x123E6C: "mouse fields",
             0xA0305: "fleet icons", 0xA07C8: "fleet icons 2"}
EVENTS, EVENT_REC = 0x192BA4, 9
# The text pointers the program fills at start from the player's text files: they get neutral strings (`tHHH`, the low
# bits of the pointer's address); the C++ test uses the same for the texts that reach a record.
TEXT_POINTERS = range(0x18A630, 0x18A844, 4)
# text table entries 0x2A and 0x48: the ship name formats (name and number, with and without a space)
F_TEXT_ENTRY, F_MESSAGE_COPY, F_SPRINTF = 0xCDF5C, 0x58F1E, 0x1265F2   # sprintf: the C library's uses far pointers the emulator cannot load
F_SHIP_NAME = 0x6C897                           # reads the ship name list from an archive: neutral names `nINDEX`
# The names of the colony ship, transport and outpost ship designs: 16 bytes per language in the program.
DESIGN_NAMES = {0x174FEE: b"colony", 0x17504E: b"transport", 0x17510E: b"outpost"}
LANGUAGES = 6
# The names of the five invader designs, and the cost and maximum tables the invader routine changes in place (they last
# until the program ends; every run starts with the first values).
INVADER_NAMES = {0x170EA0: 7, 0x170EA7: 9, 0x170EB0: 9, 0x170EB9: 12, 0x170EC5: 10}   # address: size
INVADER_TABLES, INVADER_TABLES_SIZE = 0x179734, 18
INVADER_CUT = 0x19389A
NEBULA_COUNT, NEBULA_GRIDS = 0x191F0D, 0x1882A4   # number of nebulae; 4 x 16 bytes, first dword = the loaded picture
# The economy remembers the job values of the last colony (food, industry, research: colony pointer + empire byte); a run
# starts without one, so a reference does not depend on the runs before it.
JOB_MEMORY = (0x17B568, 0x17B56D, 0x17B572)
F_CLOCK = 0x13C905                              # the C library's clock (DOS call)
NAME_FORMATS = {0x2A: b"%s %d", 0x48: b"%s%d"}
# The council's meeting: only its rules run (candidates and voters, the votes, the count, the answer), not the screen.
COUNCIL_SCREENS = {0x15BE9: 0, 0x153A0: 0, 0x169C9: 0, 0x120DED: 0, 0x120BB5: 0, 0x120EB9: 0, 0x120E24: 0, 0x249F9: 0,
                   0x11C2F0: 0, 0x119281: 0, 0x24E08: 0, 0x24DF0: 0, 0x24D4C: 0, 0x24D30: 0}
F_COUNCIL, COUNCIL_SETUP = 0x15239, (0x15764, 0x159BA)
COUNCIL_VOTES, COUNCIL_COUNT, COUNCIL_ANSWER, COUNCIL_SESSION, COUNCIL_TALLY = 0x15EBC, 0x15DF8, 0x1660B, 0x1920E2, 0x1920C8
COUNCIL_TEXT = 0x1920C4
F_COUNCIL_DIALOG, COUNCIL_STATE, COUNCIL_RESULT = 0x11C4C1, 0x1920DE, 4
# What the turn routine (0x136B3) itself asks before a call (#1025, tests/test_turn_steps_ref.py): step 3 needs the option
# for race 13 and the invaders' stop byte at 0, step 46 a game of one human (mode 0; 1 = several humans at one
# computer, 2 and 3 = network) and no word against the end of the game.
G_INVADERS_OPTION, G_INVADERS_STOPPED, G_END_SUPPRESSED = 0x191CAF, 0x1911B0, 0x1A4E74


def step_runs(o, step: int) -> bool:
    """Whether the turn routine calls this step (1..51) in the emulator's present state."""
    if step == 3:
        return o.r8(G_INVADERS_OPTION) != 0 and o.r8(G_INVADERS_STOPPED) == 0
    if step == 46:
        return o.r8(BS.G_GAME_TYPE) == 0 and o.r8(G_END_SUPPRESSED) == 0
    return True


class TurnRunner(BS.Runner):
    """One emulator: `turn` loads a save and runs the steps."""

    def __init__(self, exe: Path, save: bytes, pictures: list[bytes] | None = None, bombard: str = "drawn"):
        super().__init__(exe, save, bombard)
        o = self.o
        self.pictures = pictures                # the 12 smallest nebula pictures of the player's data, None = no nebulae
        self.grids = [o.alloc(0x10 + max(len(p) for p in pictures)) for _ in range(4)] if pictures else []
        self.entry_text = o.alloc(0x100)
        self.council_text = o.alloc(0x100)
        self.council_answers: random.Random | None = None
        block = o.alloc(0x2000)
        for k, a in enumerate(TEXT_POINTERS):
            if o.r32(a) == 0:
                text = f"t{a & 0xFFF:03x}".encode()
                o.write(block + 16 * k, text + b"\0")
                o.w32(a, block + 16 * k)
        for a, text in DESIGN_NAMES.items():
            for k in range(LANGUAGES):
                o.write(a + 16 * k, text + b"\0")
        for k, (a, size) in enumerate(INVADER_NAMES.items()):
            o.write(a, (b"size%d" % k).ljust(size, b"\0"))
        self.invader_tables = bytes(o.read(INVADER_TABLES, INVADER_TABLES_SIZE))

    def image(self, save: bytes) -> bytes:
        """The save file image of the emulator's present state."""
        o = self.o
        b = bytearray(save)
        for name, (off, size, n, _ptr, cnt, cnt_off) in TABLES.items():
            b[off:off + size * n] = self.st.read_table(name)
            if cnt:
                b[cnt_off:cnt_off + 2] = o.read(cnt, 2)
        for dest, size in TAIL:
            off = TAIL_OFF[dest]
            b[off:off + size] = o.read(self.st.nebula if dest == "nebula" else dest, size)
        b[0x257:0x25B] = struct.pack("<I", o.r32(BS.RNG_STATE))
        return bytes(b)

    def nebulae(self, save: bytes) -> list[tuple[int, int, bytes]]:
        """Corner and picture of every nebula of the save (none without the player's pictures)."""
        if not self.pictures:
            return []
        at, n = TAIL_OFF["nebula"], save[TAIL_OFF[NEBULA_COUNT]]
        return [(*struct.unpack_from("<HH", save, at + 5 * k), self.pictures[save[at + 5 * k + 4]]) for k in range(n)]

    def _empire_minus_one(self) -> None:
        """An empire's planner may declare war on "empire -1", the owner of a target that belongs to nobody any more: the
        original then reads and writes in front of the empire table. Zeros stand there (in the game: unknown memory)."""
        first = self.o.r32(0x18FF98) - 0xEA9
        page = first & ~0xFFF
        try:
            self.o.write(first, bytes(0xEA9))
        except OracleError:
            self.o.uc.mem_map(page, (self.o.r32(0x18FF98) & ~0xFFF) - page)
            self.o.write(first, bytes(0xEA9))

    def prepare(self, save: bytes) -> None:
        """Puts a save into the emulator the way the turn routine expects it."""
        o = self.o
        o.write(STACK_BASE, bytes(STACK_SIZE))  # unset stack bytes (the defence planner reads some) are 0, not a leftover
        self.st.load(save)
        self._empire_minus_one()
        for k, (_x, _y, pic) in enumerate(self.nebulae(save)):
            o.write(self.grids[k], pic)
            o.w32(NEBULA_GRIDS + 16 * k, self.grids[k])
        if not self.pictures:
            o.w8(NEBULA_COUNT, 0)               # the pictures are not in a save: without them the nebulae are left out
        o.w16(0x19196E, ICON)                   # the largest star icon as a loaded game has it (a monster's arrival)
        o.w16(0x191954, ICON)
        o.w32(BS.RNG_STATE, struct.unpack_from("<I", save, 0x257)[0])
        for a in JOB_MEMORY:
            o.write(a, bytes(5))
        o.write(INVADER_TABLES, self.invader_tables)
        o.w8(INVADER_CUT, 0)
        self.draws, self.calls, self.cover = [], [], {}
        self._stubs(random.Random(1), "real", [])
        for a in REAL:
            o.unreplace(a)
        for a in NO_EFFECT:
            o.replace(a, lambda oo, r: None)

        def text_entry(oo, r):
            k = r["eax"] & 0xFFFF
            at = self.entry_text + 32 * (1 + list(NAME_FORMATS).index(k) if k in NAME_FORMATS else 0)
            oo.write(at, NAME_FORMATS.get(k, b"text") + b"\0")
            return at
        o.replace(F_TEXT_ENTRY, text_entry)
        o.replace(F_MESSAGE_COPY, lambda oo, r: oo.write(r["edx"], b"scout\0"))    # the first design's name

        def ship_name(oo, r):                   # (race, hull class, picture, out): record of the ship name list
            k = BS.s16(r["eax"]) * 48 + BS.s16(r["edx"]) * 8 + BS.s16(r["ebx"])
            oo.write(r["ecx"], f"n{k}".encode() + b"\0")
        o.replace(F_SHIP_NAME, ship_name)
        o.replace(F_CLOCK, lambda oo, r: 0)

        def text_at(a: int) -> bytes:
            return o.read(a, 256).split(b"\0")[0]

        def sprintf(oo, r):
            sp = r["esp"]
            fmt, args = text_at(oo.r32(sp + 8)).decode("latin-1"), iter(range(3, 20))

            def one(m):
                if m[0] == "%%":
                    return "%"
                v = oo.r32(sp + 4 * next(args))
                if m[0][-1] == "s":
                    return text_at(v).decode("latin-1")
                return chr(v & 0xFF) if m[0][-1] == "c" else m[0].replace("l", "") % BS.s32(v)
            text = re.sub(r"%[-0-9]*l?[%sdcuxX]", one, fmt)
            oo.write(oo.r32(sp + 4), text.encode("latin-1") + b"\0")
            return len(text)
        o.replace(F_SPRINTF, sprintf)

        # the select-combat dialog: no attack
        o.replace(BS.F_HUMAN_TARGET, BS.battle_question(lambda c: self.calls.append(c), lambda oo, star, player: (-1, -1)))
        for a, pop in COUNCIL_SCREENS.items():
            o.replace(a, lambda oo, r: 0, ret_pop=pop)
        o.replace(F_COUNCIL, lambda oo, r: self.calls.append(("council",)))

        def council_dialog(oo, r):              # the human abstains and refuses a ruling, or what --council draws
            vote = oo.r8(COUNCIL_STATE) != COUNCIL_RESULT
            given = 2 if vote else 1
            if self.council_answers is not None:
                given = self.council_answers.randrange(3 if vote else 2)
            self.calls.append(("council_vote" if vote else "council_answer", given))
            return given
        o.replace(F_COUNCIL_DIALOG, council_dialog, ret_pop=0x28)

    def council(self) -> None:
        """The meeting without its screen, in the order of the original's loop."""
        o = self.o
        o.w32(COUNCIL_TEXT, self.council_text)
        o.run(*COUNCIL_SETUP)
        o.w16(COUNCIL_SESSION, 1)
        o.w8(COUNCIL_STATE, 0)
        o.w32(COUNCIL_TALLY, 0)
        o.call(COUNCIL_VOTES, max_insn=MAX_INSN)
        o.call(COUNCIL_COUNT, max_insn=MAX_INSN)
        o.w8(COUNCIL_STATE, COUNCIL_RESULT)     # the screen's loop does this
        o.call(COUNCIL_ANSWER, max_insn=MAX_INSN)

    def turn(self, save: bytes, first: int, last: int, out, keep: bool = False) -> bytes:
        """Runs the steps and returns the save image after them; `keep`: from the memory as it is, not from the save."""
        o = self.o
        if keep:
            o.w32(STARDATE, struct.unpack_from("<I", save, 0x29)[0])
        else:
            self.prepare(save)
        prev = save
        prev = self._emit(out, "init", save, prev)
        players = o.r16(0x191998)
        for k, s in enumerate(STEPS, 1):
            if k < first or k > last or not step_runs(o, k):
                continue
            self.draws, self.calls = [], []
            args = range(players) if k == 47 else (0,)
            try:
                for a in args:
                    if s.target not in NO_EFFECT:
                        o.call(s.target, eax=a, max_insn=MAX_INSN)
                if ("council",) in self.calls:
                    self.council()
            except OracleError as e:
                out.write(f"error step {k}: {e}\n")
                raise OracleError(f"step {k} ({s.label}): {e}; callers {self.callers()}") from e
            prev = self._emit(out, f"step {k} {o.r32(BS.RNG_STATE):#010x}", save, prev)
        out.write("end\n")
        return prev

    def callers(self) -> str:
        """The return addresses on the stack (words that follow a call instruction), innermost first."""
        o = self.o
        esp, found = o.uc.reg_read(X.UC_X86_REG_ESP), []
        for k in range(400):
            try:
                v = o.r32(esp + 4 * k)
                if 0x10000 < v < 0x160000 and o.r8(v - 5) == 0xE8:
                    found.append(f"{v:#x}")
            except OracleError:
                break
        return " ".join(found[:14])

    def _emit(self, out, head: str, save: bytes, prev: bytes) -> bytes:
        """Writes the draws, calls and changes of one step."""
        now = self.image(save)
        out.write(head + "\n")
        for n in self.draws:
            out.write(f"d {n}\n")
        for c in self.calls:
            out.write("c " + " ".join(str(x) for x in c) + "\n")
        i, n = 0, len(now)
        while i < n:                            # runs of changed bytes; equal 4 KB blocks are skipped fast
            if now[i:i + 4096] == prev[i:i + 4096]:
                i += 4096
                continue
            end = min(n, i + 4096)
            while i < end:
                if now[i] == prev[i]:
                    i += 1
                    continue
                j = i
                while j < n and now[j] != prev[j]:
                    j += 1
                out.write(f"b {i:#x} {now[i:j].hex()}\n")
                i = j
        return now


STARDATE = 0x18AFD8

EVENT_OFF, EVENT_KINDS, VIEW_SCALE_OFF = TAIL_OFF[EVENTS], 36, TAIL_OFF[0x191992]


def inject(save: bytes, kind: int, rng: random.Random) -> bytes | None:
    """The save with only one event slot in use, of `kind`, set so that its effect happens this turn; None when the
    save has nothing the event could hit. The map zoom (it changes where a monster appears) is drawn too."""
    b = bytearray(save)

    def rows(name):
        off, size, n, _ptr, _cnt, cnt_off = TABLES[name]
        n = struct.unpack_from("<h", b, cnt_off)[0] if cnt_off else n
        return [(k, b[off + size * k:off + size * (k + 1)]) for k in range(n)]

    cols = [(k, r) for k, r in rows("colony") if r[0] < 8 and r[0xA] > 0]
    ships = [(k, r) for k, r in rows("ship") if r[0x63] < 8 and r[0x64] in (0, 1)]
    if not cols or not ships:
        return None
    col, rec = rng.choice(cols)
    planet = struct.unpack_from("<h", rec, 2)[0]
    p_off, p_size = TABLES["planet"][:2]
    star = b[p_off + p_size * planet + 2]
    ship, srec = rng.choice([x for x in ships if x[1][0x64] == 1] or ships)
    owner = rec[0]
    other = rng.choice([p for p in range(struct.unpack_from("<h", b, TABLES["player"][5])[0]) if p != owner])
    running, new = 2, 1
    state, timer, target, x, y = new, 0, -1, 0, 0
    if kind == 2:
        state, timer, target, x, y = running, 1, col, 3000, 3000
    elif kind in (7, 16, 17):
        target, x, y = col, 3000, 3000
    elif kind in (1, 10, 11, 12):
        target = planet
    elif kind in (4, 5):
        target = other
    elif kind == 6:
        target = 300
    elif kind in (8, 27):
        owner, target = srec[0x63], ship
    elif kind == 14:
        target, x, y = star, 200, 200
    elif kind == 15:
        target, x = star, 40
    elif 19 <= kind <= 23:
        target, x = star, -1
    elif kind == 24:
        state, timer, target, x, y = running, 1, star, 30000, 30000
    elif kind == 25:
        target = star
    elif kind == 26:
        state, owner = running, srec[0x63]
    b[EVENT_OFF:EVENT_OFF + EVENT_KINDS * EVENT_REC] = bytes(EVENT_KINDS * EVENT_REC)
    struct.pack_into("<BBBhhh", b, EVENT_OFF + EVENT_REC * kind, owner, state, timer, target, x, y)
    whole = struct.unpack_from("<H", b, 0x31BE4)[0]
    struct.pack_into("<H", b, VIEW_SCALE_OFF, rng.choice((10, 15, 20, 30, whole)))
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary(save: bytes, rng: random.Random) -> bytes:
    """The save with a random changed state for the small passes (steps 32, 33, 38, 39 and 43): damaged ships with old
    drives, wars, pops on their way, pops not yet integrated, hold marks at stars and a star closed by an event."""
    b = bytearray(save)

    def table(name):
        off, size, n, _ptr, _cnt, cnt_off = TABLES[name]
        if cnt_off:
            n = min(n, struct.unpack_from("<h", b, cnt_off)[0])
        return [off + size * k for k in range(n)]
    empires, planets, stars = table("player"), table("planet"), table("star")
    for at in table("ship"):
        if b[at + 0x63] >= len(empires) or b[at + 0x64] > 1 or rng.random() < 0.4:
            continue
        b[at + 0x13], b[at + 0x60] = rng.randrange(1, 7), rng.randrange(10, 30)
        for k in (0x6E, 0x6F, 0x70, 0x76, 0x77, 0x78, 0x79, 0x7A, 0x7B, 0x7D):
            b[at + k] = rng.randrange(0, 50)
        for k in range(8):
            b[at + 0x1F + 8 * k] = rng.randrange(0, b[at + 0x1E + 8 * k] + 1)
    for p, at in enumerate(empires):
        for q in range(p):
            b[at + 0x627 + q] = b[empires[q] + 0x627 + p] = rng.choice((0, 0, 2, 3, 4, 5, 5, 6))
            b[at + 0x584 + q] = b[empires[q] + 0x584 + p] = 1
        n = rng.randrange(0, 9)
        own = [k for k, pl in enumerate(planets) if 0 <= struct.unpack_from("<h", b, pl)[0] < 0x168
               and b[TABLES["colony"][0] + 0x169 * struct.unpack_from("<h", b, pl)[0]] == p]
        struct.pack_into("<H", b, at + 0x40, n)
        for k in range(n):
            dest = rng.choice(own) if own and rng.random() < 0.8 else rng.randrange(len(planets))
            race = rng.choice((p, p, rng.randrange(len(empires)), 8, 9))
            struct.pack_into("<I", b, at + 0x42 + 4 * k,
                             0xFA | dest << 8 | race << 16 | rng.choice((1, 1, 1, 3)) << 20 | rng.randrange(3) << 24)
    for at in table("colony"):
        if b[at] >= len(empires) or b[at + 6]:
            continue
        if rng.random() < 0.5:
            b[at + 0x12F], b[at + 0x137] = rng.randrange(0, 5), rng.randrange(0, 2)
            for k in range(b[at + 0xA]):
                if rng.random() < 0.7:
                    w = struct.unpack_from("<I", b, at + 0xC + 4 * k)[0]
                    race = rng.randrange(len(empires))
                    struct.pack_into("<I", b, at + 0xC + 4 * k, w & ~0xF | race | 0x400)
    for at in stars:
        b[at + 0x36] = rng.randrange(1 << len(empires))
    struct.pack_into("<BBBhhh", b, EVENT_OFF + EVENT_REC * 25, 0, 2, 1, rng.randrange(len(stars)), 0, 0)
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary_invaders(save: bytes, rng: random.Random) -> bytes:
    """The save with a random invader state for step 3: level, civilization, date, pools, ships and a counter that often
    makes the attack certain."""
    b = bytearray(save)
    civilization = rng.randrange(3)
    b[OPT_INVADERS], b[OPT_DIFFICULTY], b[OPT_CIV] = 1, rng.randrange(5), civilization
    turn = (200, 100, 0)[civilization] + rng.choice((rng.randrange(1, 12) * 25, rng.randrange(1, 300)))
    struct.pack_into("<I", b, 0x29, 35000 + turn)
    built = [rng.choice((0, 0, 1, 2, 4)) for _ in range(5)] + [0] * 4
    sent = [rng.randrange(0, n + 1) if rng.random() < 0.4 else 0 for n in built]
    home = [0, 0, rng.randrange(4), rng.randrange(3), rng.randrange(8)] + [0] * 4
    struct.pack_into("<3h27hBI", b, TAIL_OFF[0x191174], rng.choice((0, 5, 199, 250)), rng.randrange(0, 260),
                     rng.randrange(0, 200), *home, *built, *sent, 0, 0)
    for k in range(struct.unpack_from("<h", b, TABLES["player"][5])[0]):
        at = TABLES["player"][0] + TABLES["player"][1] * k
        b[at + 0x8B9] = rng.randrange(0, 2)
    whole = struct.unpack_from("<H", b, 0x31BE4)[0]
    struct.pack_into("<H", b, VIEW_SCALE_OFF, rng.choice((10, 15, 20, 30, whole)))
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary_roles(save: bytes, rng: random.Random) -> bytes:
    """The save with a random state for the steps 4, 7, 16 and 49 (issue #172): a difficulty that lets the computer
    empires store war targets, contacts, gathered fleets, old target words, the pick change of tech #62 in all its
    stages (second pick block, flags +0x8DD and +0x8DE), and leaders that wait at marked stars."""
    b = bytearray(save)

    def table(name):
        off, size, n, _ptr, _cnt, cnt_off = TABLES[name]
        if cnt_off:
            n = min(n, struct.unpack_from("<h", b, cnt_off)[0])
        return [off + size * k for k in range(n)]
    empires, stars, ships = table("player"), table("star"), table("ship")
    b[OPT_DIFFICULTY] = rng.choice((0, 1, 2, 2, 3, 3, 4, 4))
    blocks = [bytes(b[at + 0x8BE:at + 0x8DD]) for at in empires]
    for p, at in enumerate(empires):
        for q in range(p):
            b[at + 0x627 + q] = b[empires[q] + 0x627 + p] = rng.choice((0, 0, 1, 2, 4, 5, 6))
            near = rng.random()
            for o, limit in ((0x584, 0.95), (0x595, 0.85)):
                b[at + o + q] = b[empires[q] + o + p] = near < limit
        for q in range(len(empires)):
            struct.pack_into("<h", b, at + 0x837 + 2 * q, rng.choice((-1, 3, 17)))
            struct.pack_into("<h", b, at + 0x847 + 2 * q, rng.randrange(0, 9))
            struct.pack_into("<i", b, at + 0x857 + 4 * q, rng.randrange(0, 900))
        b[at + 0x155] = rng.choice((1, 3, 3))
        b[at + 0x8DD], b[at + 0x8DE] = rng.choice(((0, 0), (1, 0), (1, 1)))
        b[at + 0x8BE:at + 0x8DD] = rng.choice(blocks)
        own = [x for x in ships if b[x + 0x63] == p and b[x + 0x64] == 0 and b[x + 0x11] == 0]
        if own and rng.random() < 0.7:          # the warships in orbit meet at the star of one of them
            star = b[rng.choice(own) + 0x65]
            for x in own:
                struct.pack_into("<h", b, x + 0x65, star)
        if b[at + 0x28] == 100 and rng.random() < 0.5:  # a human without defence buildings
            for c in table("colony"):
                if b[c] == p:
                    b[c + 0x136:c + 0x136 + 49] = bytes(49)
    leaders = table("leader")
    for k, at in enumerate(stars):
        if rng.random() < 0.3:
            b[at + 0x28] = rng.choice((8, 0x50, 0x50 + rng.randrange(len(empires))))
            if rng.random() < 0.5:
                who = rng.choice(leaders)
                b[who + 0x39] = 5
                struct.pack_into("<h", b, who + 0x35, k)
    if rng.random() < 0.1:
        struct.pack_into("<BBBhhh", b, EVENT_OFF + EVENT_REC * 9, 0, 2, 5, 0, 0, 0)
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary_talks(save: bytes, rng: random.Random) -> bytes:
    """vary_roles plus random values of the diplomacy between the empires (relations, treaties, wars of some length,
    broken promises, tributes, personalities), a later date and leaders in the empires' service, for the steps 6 to 10
    and 42 to 47: the talks ask the galaxy tables (fleets at colonies, systems to offer, officers)."""
    b = bytearray(vary_roles(save, rng))
    off, size, _n, _ptr, _cnt, cnt_off = TABLES["player"]
    n = struct.unpack_from("<h", b, cnt_off)[0]
    if rng.random() < 0.7:
        struct.pack_into("<I", b, 0x29, 35000 + rng.randrange(100, 900))
    for p in range(n):
        at = off + size * p
        if b[at + 0x28] != 100:
            b[at + 0x27], b[at + 0x28] = rng.randrange(6), rng.randrange(5)
            b[at + 0x60E] = rng.choice((0, 0, 1, 2))
            struct.pack_into("<h", b, at + 0x7EC, rng.choice((0, 0, 5, 40)))
        for q in range(n):
            if q == p:
                continue
            other = off + size * q
            b[at + 0x584 + q], b[at + 0x595 + q] = 1, 1
            b[at + 0x617 + q] = rng.randrange(-100, 101) & 0xFF
            b[at + 0x61F + q] = rng.randrange(-100, 101) & 0xFF
            b[at + 0x6D7 + q] = rng.randrange(-60, 61) & 0xFF
            b[at + 0x71F + q] = rng.choice((0, 0, 1, 3, 8))
            b[at + 0x717 + q] = rng.choice((0, 5, 10, 14, 30, 80))
            b[at + 0x7EE + q] = rng.choice((0, 0, -10, -50, 20)) & 0xFF
            b[at + 0x7F6 + q] = rng.choice((0xFF, rng.randrange(n)))
            b[at + 0x88F + q] = rng.choice((0, 10, 60, 200))
            b[at + 0x6CF + q] = rng.choice((0, 0, 1, 2, 5))
            b[at + 0x727 + q] = rng.choice((0, 0, 1))
            if q < p:
                treaty = rng.choice((0, 0, 1, 2, 4, 4, 5, 5))
                trade, science = rng.randrange(2), rng.randrange(2)
                for x, y in ((at, q), (other, p)):
                    b[x + 0x627 + y], b[x + 0x62F + y], b[x + 0x637 + y] = treaty, trade, science
    officers(b, rng, n)
    return bytes(b)


def officers(b: bytearray, rng: random.Random, n: int) -> None:
    """Some leaders serve a random empire (in the pool, at a star of it or on a mission)."""
    off, size, count, *_rest = TABLES["leader"]
    stars = struct.unpack_from("<h", b, TABLES["star"][5])[0]
    for k in range(count - 1):
        if rng.random() < 0.3:
            at = off + size * k
            b[at + 0x3A], b[at + 0x39] = rng.randrange(n), rng.choice((0, 0, 1))
            struct.pack_into("<h", b, at + 0x35, rng.randrange(stars) if b[at + 0x39] else -1)
            b[at + 0x37] = 0
            struct.pack_into("<H", b, at + 0x24, rng.randrange(0, 600))


def vary_spies(save: bytes, rng: random.Random) -> bytes:
    """vary_talks plus spies of every empire at the others with random orders and strong spy picks, for step 21."""
    b = bytearray(vary_talks(save, rng))
    off, size, _n, _ptr, _cnt, cnt_off = TABLES["player"]
    n = struct.unpack_from("<h", b, cnt_off)[0]
    for p in range(n):
        at = off + size * p
        struct.pack_into("<b", b, at + 0x8A8, rng.choice((-10, 0, 10, 20)))
        b[at + 0x8B8] = rng.choice((0, 0, 40))
        for q in range(n):
            b[at + 0xE57 + q] = rng.choice((0, 1, 3, 10, 30)) | rng.randrange(3) << 6
    if rng.random() < 0.3:                              # a star closed by an event: its leaders do not count
        stars = struct.unpack_from("<h", b, TABLES["star"][5])[0]
        struct.pack_into("<BBBhhh", b, EVENT_OFF + EVENT_REC * 25, 0, 2, 3, rng.randrange(stars), 0, 0)
    return bytes(b)


def vary_falls(save: bytes, rng: random.Random) -> bytes:
    """vary_talks plus empires that fall: one loses every colony to another empire, one serves a master, some systems
    are marked for a hand-over (steps 23 and 25: hand-over, absorption and elimination of an empire)."""
    b = bytearray(vary_talks(save, rng))
    off, size, _n, _ptr, _cnt, cnt_off = TABLES["player"]
    n = struct.unpack_from("<h", b, cnt_off)[0]
    fallen, heir = rng.sample(range(n), 2)
    c_off, c_size, *_rest = TABLES["colony"]
    if rng.random() < 0.6:
        for k in range(struct.unpack_from("<h", b, TABLES["colony"][5])[0]):
            at = c_off + c_size * k
            if b[at] == fallen and (b[at + 6] == 0 or rng.random() < 0.5):
                b[at] = heir
        b[off + size * fallen + 0x204] = rng.choice((0xFF, heir))
    if rng.random() < 0.6:
        servant, master = rng.sample(range(n), 2)
        b[off + size * servant + 0xE72] = master
    s_off, s_size, *_rest = TABLES["star"]
    for k in range(struct.unpack_from("<h", b, TABLES["star"][5])[0]):
        at = s_off + s_size * k
        for p in range(n):
            if b[at + 0x38] >> p & 1 and rng.random() < 0.05:
                b[at + 0x67 + p] = rng.choice([q for q in range(n) if q != p])
    return bytes(b)


def vary_bases(save: bytes, rng: random.Random) -> bytes:
    """AI empires with building 11 at stars they hold, some of them without a free planet (step 15: a new
    colony, or half the cost of the building back)."""
    b = bytearray(save)
    (c_off, c_size), (p_off, p_size), (s_off, s_size) = (TABLES[k][:2] for k in ("colony", "planet", "star"))
    owners = []
    for k in range(struct.unpack_from("<h", b, TABLES["colony"][5])[0]):
        at = c_off + c_size * k
        planet = struct.unpack_from("<h", b, at + 2)[0]
        if b[at] >= 8 or b[at + 6] or planet < 0 or rng.random() < 0.4:
            continue
        star = s_off + s_size * b[p_off + p_size * planet + 2]
        b[at + 0x141], b[star + 0x37] = 1, b[at]
        owners.append(b[at])
        if rng.random() < 0.6:
            for o in range(5):
                q = struct.unpack_from("<h", b, star + 0x4A + 2 * o)[0]
                if q >= 0 and struct.unpack_from("<h", b, p_off + p_size * q)[0] == -1:
                    struct.pack_into("<h", b, star + 0x4A + 2 * o, -1)
    free = [k for k in range(TABLES["colony"][2]) if struct.unpack_from("<h", b, c_off + c_size * k + 2)[0] == -1]
    for i, k in enumerate(free):                # the slots step 40 reserves for the new colonies
        b[c_off + c_size * k + 1] = owners[i % len(owners)] if owners else 0xFF
    return bytes(b)


# The nine amounts a race can choose, -> data/rules newgame.pick_remap, and the abilities that exclude each other.
PICK_AMOUNTS = ((-50, 50, 100), (-1, 2, 4), (-1, 1, 2), (-1, 1, 2), (-1, 1, 2), (-20, 25, 50), (-20, 20, 50),
                (-10, 10, 20), (-10, 10, 20))
PICK_PAIRS = ((10, 11), (17, 18), (19, 20), (21, 22))
PICK_HOME, PICK_FIRST_ABILITY, PICKS = 15, 10, 31


def vary_picks(save: bytes, rng: random.Random) -> bytes:
    """Another race for every empire (#1827): a government, some of the nine amounts and any abilities, also the two ways
    of research, all-seeing, cloaked and fast ships and veteran crews, in both pick blocks."""
    b = bytearray(save)
    off, size, _n, _ptr, _cnt, cnt_off = TABLES["player"]
    for p in range(struct.unpack_from("<h", b, cnt_off)[0]):
        picks = [rng.choice((0, 2, 4, 6))]
        picks += [rng.choice(amounts) if rng.random() < 0.4 else 0 for amounts in PICK_AMOUNTS]
        picks += [int(rng.random() < 0.3) for _ in range(PICK_FIRST_ABILITY, PICKS)]
        picks[PICK_HOME] = rng.choice((-1, 0, 0, 1))
        for one, other in PICK_PAIRS:
            if picks[one] and picks[other]:
                picks[rng.choice((one, other))] = 0
        for block in (0x89F, 0x8BE):
            struct.pack_into(f"<{PICKS}b", b, off + size * p + block, *picks)
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary_council(save: bytes, rng: random.Random) -> bytes:
    """A council is due (#1827): every empire knows the others, and the peoples of some empires are small, so that the
    human is a candidate in some meetings and an ordinary voter in others, and somebody is elected in some."""
    b = bytearray(save)
    off, size, _n, _ptr, _cnt, cnt_off = TABLES["player"]
    n = struct.unpack_from("<h", b, cnt_off)[0]
    turn = max(struct.unpack_from("<I", b, 0x29)[0] - 35000, 30)
    struct.pack_into("<I", b, 0x29, 35000 + turn)
    struct.pack_into("<H", b, TAIL_OFF[COUNCIL_SESSION], rng.choice((0, 1, 1)))
    struct.pack_into("<H", b, TAIL_OFF[COUNCIL_SESSION] + 2, turn)
    for p in range(n):
        for q in range(n):
            if p != q:
                b[off + size * p + 0x584 + q] = 1
                b[off + size * p + 0x617 + q] = rng.randrange(-100, 101) & 0xFF
    big = rng.randrange(n) if rng.random() < 0.6 else None      # one empire that can be elected
    small = [p for p in range(n) if (rng.random() < 0.4 if big is None else p != big)]
    c_off, c_size = TABLES["colony"][:2]
    for k in range(struct.unpack_from("<h", b, TABLES["colony"][5])[0]):
        at = c_off + c_size * k
        if b[at] in small and b[at + 0xA] > 1:
            b[at + 0xA] = max(1, b[at + 0xA] // (rng.choice((2, 4)) if big is None else 8))
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


def vary_late(save: bytes, rng: random.Random) -> bytes:
    """A game around turn 350, where the lists of its history are full (#1827)."""
    b = bytearray(save)
    struct.pack_into("<I", b, 0x29, 35000 + rng.randrange(344, 356))
    struct.pack_into("<I", b, 0x257, rng.randrange(1, 1 << 32))
    return bytes(b)


VARIATIONS = {"bases": vary_bases, "council": vary_council, "falls": vary_falls, "invaders": vary_invaders,
              "late": vary_late, "picks": vary_picks, "roles": vary_roles, "small": vary, "spies": vary_spies,
              "talks": vary_talks}


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--data", type=Path, default=None,
                    help="folder of the player's installed game: the nebula pictures (without it the turn runs without "
                         "nebulae, which changes the moves and travel times of galaxies that have them)")
    ap.add_argument("--steps", type=int, nargs=2, default=(1, 51), metavar=("FIRST", "LAST"))
    ap.add_argument("--inject", default="", help="event kinds to inject, each in a run of its own (NAME_kNN)")
    ap.add_argument("--vary", type=int, default=0, metavar="N",
                    help="N runs per save from a random changed state for the small passes, or for the invaders with "
                         "--steps 3 3 (NAME_vNN)")
    ap.add_argument("--change", choices=sorted(VARIATIONS), default="",
                    help="what --vary changes: small (steps 32 to 43), invaders (step 3), roles (steps 4, 7, 16 and 49), "
                         "talks (the diplomacy steps 6 to 10 and 42 to 47), spies (step 21), falls (steps 23 and 25), "
                         "bases (step 15), picks (other races), council (a meeting is due), late (turn 350); "
                         "default: invaders with "
                         "--steps 3 3, else small")
    ap.add_argument("--council", action="store_true",
                    help="the human votes and answers a ruling by chance (else abstains and refuses)")
    ap.add_argument("--seed", type=int, default=1, help="seed of the injected slots and the changed states")
    ap.add_argument("--chain", type=int, default=0, metavar="N", help="play N turns in a row from each save")
    ap.add_argument("--keep", action="store_true", help="with --chain: go on in memory instead of loading every turn")
    ap.add_argument("--bombard", choices=("drawn", "real"), default="drawn",
                    help="with Tactical Combat on: a computer's bombardment of a colony by a stand-in (not comparable) or for real")
    ap.add_argument("--trace", default="", help="debug: hex addresses whose calls are logged with the draw count")
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    exe = a.exe or default_exe()
    a.out.mkdir(parents=True, exist_ok=True)
    pictures = None
    if a.data:
        entries = parse_lbx((a.data / "STARBG.LBX").read_bytes()).entries
        pictures = [bytes(entries[9 + 4 * kind]) for kind in range(12)]
    runner = None
    bad = 0
    rng = random.Random(a.seed)
    jobs = []
    for sp in a.saves:
        save = sp.read_bytes()
        if not a.inject and not a.vary:
            jobs.append((sp.stem, save))
        for kind in [int(x) for x in a.inject.split(",") if x]:
            changed = inject(save, kind, rng)
            if changed is not None:
                jobs.append((f"{sp.stem}_k{kind:02d}", changed))
        change = VARIATIONS[a.change or ("invaders" if a.steps[1] == 3 else "small")]
        jobs += [(f"{sp.stem}_v{k:02d}", change(save, rng)) for k in range(a.vary)]
    for name, save in jobs:
        for k in range(max(1, a.chain)):
            keep = a.keep and k > 0
            if runner is None:
                runner = TurnRunner(exe, save, pictures, a.bombard)
                runner.council_answers = rng if a.council else None
                if a.trace:
                    runner.trace([int(x, 16) for x in a.trace.split(",")])
            turn = f"{name}_t{k:03d}" if a.chain else name
            (a.out / f"{turn}.GAM").write_bytes(save)
            with open(a.out / f"{turn}.neb", "w", encoding="ascii", newline="\n") as out:
                for x, y, pic in runner.nebulae(save):
                    w, h = struct.unpack_from("<HH", pic)
                    out.write(f"{x} {y} {w} {h} {pic[0x10:0x10 + w * h].hex()}\n")
            with open(a.out / f"{turn}.steps", "w", encoding="ascii", newline="\n") as out:
                try:
                    after = bytearray(runner.turn(save, a.steps[0], a.steps[1], out, keep))
                    log.info("%s: ok", turn)
                except OracleError as e:
                    bad += 1
                    log.warning("%s: the original did not finish: %s", turn, e)
                    runner = None               # a stopped run leaves the emulator's stack behind
                    break
            struct.pack_into("<I", after, 0x29, struct.unpack_from("<I", save, 0x29)[0] + 1)
            save = bytes(after)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
