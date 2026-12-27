# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Runs the original's whole tactical combat routine (0x47939: set-up, round loop with AUTO for both sides, end of
combat) on a save in the routine oracle and writes test cases for the C++ port (issue #187 part 5,
docs/re/tactical-ai.md section 13).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\tactical_setup_ref.py OUTDIR SAVE.GAM [...]
        [--fights N] [--seed S] [--viewer attacker|defender|other|random]
        [--monsters] [--initiative] [--devices] [--mods] [--specials] [--officers]

Per case: OUTDIR/NAME.GAM (the save the battle starts from: the input with ships moved to a star, colony defences and
treaties changed), OUTDIR/NAME.after.GAM (the same save with the tables and globals as the routine left them) and
OUTDIR/NAME.case (text): the fight (`fight ATTACKER DEFENDER STAR COLONY AI_RETREAT`, `fa N ships...`, `fd N
ships...`, `viewer P`, `settings` = the option bytes 0x191C90..94 and 0x191BE9), the outcome (`result R`, `rounds N`,
`shortcut 0|1`: the battle was decided without the screen), the stand-in calls, then `=== setup` and the battle state
at the loop head (docs/tools/tactical-state.md) and `=== end` and the state when the loop has ended (both absent for a
shortcut).

A battle that does not end within the instruction budget (--max-insn) keeps only its set-up (`result none`, no
after-save). The routine runs as original code with everything it calls, except: the screen (pictures, palettes, music, fades, the
mouse, the film of the extra star, message boxes, frame updates; the LBX loader returns the entry of the player's
installed data in a block of its own, the picture loader writes only the header of the asked picture from it like
oracle/tactical_ref.py; per round the random state is written as `round_rng N STATE`) and these logged stand-ins, which the C++ port turns into hooks: the colony destruction (0xDCDAC), the removal of a defence
building (0x145EA: the building byte is cleared, it keeps the caller's ECX like the original), the monster update
(0xF9711) and the Antaran counters (0x646F9, 0x6474B). The ship picture loader runs (record +0xC6 = a pointer into the
oracle's heap: the ship drawing draws the shaking of ships near an explosion from the game's stream, so it runs too) and
the planet slot's name (0x77B42, screen text) stays empty.
At the loop head both AUTO words (0x18AB10, 0x18AB12) are set to 1, as oracle/tactical_ref.py does. Nothing of the
game leaves the machine: the cases hold the player's data and stay under local/.
"""
from __future__ import annotations

import argparse
import logging
import random
import struct
import sys
from pathlib import Path

from unicorn import UC_HOOK_CODE

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import tactical_cases  # noqa: E402
import tactical_data  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.fleet_harness import MEMMOVE_SEGMENT_OPS  # noqa: E402
from oracle.save_state import TABLES, TAIL, TAIL_START, SaveState  # noqa: E402
from save_layout import save_offset  # noqa: E402
from oracle.tactical_ref import NOOP as LOOP_NOOP  # noqa: E402
from oracle.tactical_ref import skip_ship_beams  # noqa: E402
from unicorn.x86_const import UC_X86_REG_EAX  # noqa: E402

log = logging.getLogger("tactical_setup_ref")

F_COMBAT, LOOP_HEAD, LOOP_EXIT, END_CALL = 0x47939, 0x48AFE, 0x48D22, 0x48D52
RNG_STATE, G_PLAYER_NUM, G_GAME_TYPE = 0x1B1E34, 0x19199C, 0x191F3A
G_AUTO_A, G_AUTO_D = 0x18AB10, 0x18AB12
SETTINGS = (0x191C90, 0x191C91, 0x191C92, 0x191C93, 0x191C94, 0x191BE9)
F_ALLOC_FIRST, F_ALLOC_NEXT, F_LBX, F_PICTURE = 0x110CEE, 0x110D3C, 0x126B42, 0x127C27
F_HEAP_MARK, F_HEAP_RELEASE = 0x1112EC, 0x1113CC
F_GLASS, F_BITMAP_SIZE = 0x132065, 0x12DAA4
F_VANISH = 0x12E550                              # a picture dissolved to a percentage (the teleport animation)
F_REMOVE_BUILDING, F_DESTROY_COLONY = 0x145EA, 0xDCDAC
F_PLANET_NAME, G_NAME_BUFFER = 0x77B42, 0x187F78
F_NUMBERS_DONE, F_BLOCK_SPACE = 0xA929A, 0x111499
G_COLONIES_PTR, REC_COLONY, REC_SHIP = 0x18AB18, 0x169, 0x81
DD = tactical_cases.DD
# screen, sound, film and timing routines of the set-up and the end: nothing to simulate (Ghidra VA: role)
NOOP = {
    0xC657B: "film of the extra star", 0xFE8BE: "frame update", 0x58F1E: "text copy", 0x131F7B: "palette refresh",
    0x77423: "message box", 0x107AF: "callback get", 0x107BA: "callback set", 0x128BE7: "window reset",
    0x2496C: "combat music", 0x11C2F0: "clear fields", 0x119281: "auto function off", 0x1196F7: "help list off",
    0x123E6C: "mouse list", 0x8A159: "fleet box palette", 0xC5BB9: "fade out", 0xC5B94: "fade percent",
    0x1205E6: "palette load", 0x13209C: "glass remap save", 0x1320E9: "glass remap restore", 0x49F99: "ship palette",
    0x34286: "darken map", 0xA7518: "beam pictures", 0xA75C3: "beam colours", 0x131ACB: "glass remap colour", 0x1319E4: "palette gradient",
    0x1318D4: "palette changes", 0x133237: "glass remap update", 0x12B79D: "palette draw",
0x465D0: "click fields", 0x1191CA: "auto function set",
    0x112C96: "sound fade", 0x2484F: "background music", 0x8A4C4: "ship icons", 0x8F1C4: "fade into screen",
    0x82348: "screen segment", 0x124DEC: "page copy", 0x11E718: "screen timer", 0x1172D4: "frame wait",
    0x128EDE: "screen area", 0x12C2C6: "frame timer wait (the tick never moves here)",
    0x124E36: "page copy", 0x138CE0: "screen blit", 0x1112EC: "picture heap mark", 0x1113CC: "picture heap release",
    0x12DFB2: "picture flip", 0xA93AA: "damage number added", 0xA9867: "damage numbers drawn",
    0x3DBD1: "fighter stack drawn (restores the random state)", 0x2D1ED: "ship portrait drawn", 0x2F445: "crew level stars",
}
# The screen rebuild runs for real: it fills the move grid again for the current ship, which is not always a repetition
# (after a monster took over a ship). What it draws is replaced, as is the drawing of the wavy beam (no draws); the page
# helper and the beam take their two stack arguments along.
SCREEN_REBUILD = 0x2C601
SCREEN_REBUILD_STUBS = {a: b"\xB8\0\0\0\0\xC3" for a in (0x124D7A, 0x2E98D)} | {
    a: b"\xB8\0\0\0\0\xC2\x08\0" for a in (0x128EDE, 0x136A2F)}
# stand-ins whose calls are logged: address -> (name, argument registers)
LOGGED = {0xF9711: ("monster_update", ("eax", "edx", "ebx"))}
# logged and run: the counters of side 8's ships
WATCHED = {0x646F9: "antaran_defence", 0x6474B: "antaran_offence"}


def s16(v: int) -> int:
    """Signed views of 16 and 32 bit values."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class Runner:
    """The original's battle set-up and fight in the emulator, from a save."""
    def __init__(self, exe: Path, save: bytes, colony_real: bool = False):
        self.colony_real = colony_real
        o = self.o = Oracle.from_exe(str(exe))
        patch_segment_ops(o)
        for addr, n in MEMMOVE_SEGMENT_OPS:
            o.write(addr, b"\x90" * n)
        self.st = SaveState(o, save)
        o.map(0, b"", 0x1000)                   # the BIOS data area: the screen's timer reads its tick (0x46C) there
        o._heap = self.st.nebula + 0x10000
        self.blocks = [o.alloc(0x30000) for _ in range(40)]
        self.dummy = o.alloc(0x20000)
        self.fleets = o.alloc(0x1000)
        self.calls: list[tuple] = []
        self.used, self.marks = 0, []            # blocks handed out, the marks of the effects that return theirs
        self.snap: dict[str, str] = {}
        self.keep = None
        self.heads = 0
        self.rounds = 0
        self.pictures = {k: tactical_data.effect_picture(*v) for k, v in tactical_cases.EFFECTS.items()}
        self._lbx: dict[str, object] = {}
        self._loaded: dict[tuple[str, int], int] = {}
        self.round_rng: list[int] = []
        self._stubs()
        for a in (LOOP_HEAD, LOOP_EXIT):
            o.uc.hook_add(UC_HOOK_CODE, self._on_mark, None, a, a)

    @classmethod
    def attach(cls, o: Oracle) -> "Runner":
        """The player's data (LBX entries, picture headers) and the marks of the round loop for the oracle of another
        runner, which calls the combat routine from the original's own code (battle_search_ref.py --combat real)."""
        t = cls.__new__(cls)
        t.o, t.calls, t.snap, t.keep, t.heads, t.rounds, t.round_rng = o, [], {}, None, 0, 0, []
        t.pictures = {k: tactical_data.effect_picture(*v) for k, v in tactical_cases.EFFECTS.items()}
        t._lbx, t._loaded = {}, {}
        for a in (LOOP_HEAD, LOOP_EXIT):
            o.uc.hook_add(UC_HOOK_CODE, t._on_mark, None, a, a)
        t._const(F_NUMBERS_DONE, 1)
        return t

    def attach_stubs(self) -> None:
        self.o.replace(F_LBX, self._lbx_load)
        self.o.replace(F_PICTURE, self._picture_header)
        self.o.replace(F_VANISH, self._vanish)

    def _vanish(self, o, r) -> None:
        """A picture partly dissolved: one draw picks the start of its pattern."""
        if 0 < s16(r["ebx"]) < 100:
            self.rnd(1000)

    def _read(self, linear: int, n: int) -> bytes:
        """state_text reads globals at Ghidra VA + DD (the DOSBox layout) and tables through their pointers; here the
        globals sit at their VA and the tables on the oracle's heap (far above 16 MB)."""
        return self.o.read(linear - DD if linear < 0x1000000 else linear, n)

    def _on_mark(self, uc, address, size, _):
        if address == LOOP_HEAD:
            if self.heads == 0:
                self.snap["setup"], self.keep = tactical_cases.state_text(self._read, self.pictures)
                self.o.w16(G_AUTO_A, 1)
                self.o.w16(G_AUTO_D, 1)
            else:
                self.rounds += 1
                self.round_rng.append(self.o.r32(RNG_STATE))
            self.heads += 1
        elif address == LOOP_EXIT:
            self.snap["end"], _ = tactical_cases.state_text(self._read, None, self.keep)

    def _const(self, addr: int, value: int) -> None:
        """Patches `mov eax, value; ret` over the routine in the emulator's memory (the EXE file is not touched): a code
        hook per replaced routine would slow every instruction down."""
        self.o.write(addr, b"\xB8" + struct.pack("<I", value & 0xFFFFFFFF) + b"\xC3")

    def _stubs(self) -> None:
        """Replaces what needs a screen."""
        o = self.o
        for a in list(NOOP) + list(LOOP_NOOP):
            if a not in (F_PICTURE, SCREEN_REBUILD, F_HEAP_MARK, F_HEAP_RELEASE):
                self._const(a, 0)
        skip_ship_beams(o)
        for a, code in SCREEN_REBUILD_STUBS.items():
            o.write(a, code)
        for a, (name, regs) in LOGGED.items():
            def fn(oo, r, name=name, regs=regs):
                self.calls.append((name, *[s32(r[x]) for x in regs]))
            o.replace(a, fn)
        for a, name in WATCHED.items():
            o.uc.hook_add(UC_HOOK_CODE, lambda uc, _a, _n, name: self.calls.append(
                (name, s32(uc.reg_read(UC_X86_REG_EAX)))), name, a, a)

        def alloc(oo, r):
            if self.used >= len(self.blocks):
                raise RuntimeError("out of heap blocks")
            a = self.blocks[self.used]
            self.used += 1
            oo.write(a, bytes(0x30000))
            return a
        o.replace(F_ALLOC_FIRST, alloc)
        o.replace(F_ALLOC_NEXT, alloc)
        o.replace(F_HEAP_MARK, lambda oo, r: self.marks.append(self.used))

        def release(oo, r):
            if self.marks:
                self.used = self.marks.pop()
        o.replace(F_HEAP_RELEASE, release)
        o.replace(F_LBX, self._lbx_load)
        self._const(F_GLASS, self.dummy)
        self._const(F_BITMAP_SIZE, 0x100)
        self._const(F_BLOCK_SPACE, 0x100000)        # room for every ship picture
        o.replace(F_PICTURE, self._picture_header)
        o.replace(F_VANISH, self._vanish)
        self._const(F_NUMBERS_DONE, 1)              # the damage numbers on the screen have run out

        def planet_name(oo, r):            # the planet slot's name (text of the screen): left empty
            oo.w8(G_NAME_BUFFER, 0)
            return G_NAME_BUFFER
        o.replace(F_PLANET_NAME, planet_name)

        def building(oo, r):
            colony, kind = s16(r["eax"]), s16(r["edx"])
            oo.w8(oo.r32(G_COLONIES_PTR) + colony * REC_COLONY + 0x136 + kind, 0)
            self.calls.append(("building_lost", colony, kind))
        if self.colony_real:
            self._real_colony()
            return
        o.replace(F_REMOVE_BUILDING, building)       # keeps the caller's ECX like the original

        def destroy(oo, r):
            self.calls.append(("destroy_colony", (r["eax"] - oo.r32(G_COLONIES_PTR)) // REC_COLONY, s32(r["edx"])))
        o.replace(F_DESTROY_COLONY, destroy)

    def rnd(self, n: int) -> int:
        """The game's random routine (0x1247A0) on its state: 1..n."""
        q = 0xFFFFFFFF // n
        while True:
            state = (self.o.r32(RNG_STATE) * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
            self.o.w32(RNG_STATE, state)
            if state < q * n:
                return state // q + 1

    def _real_colony(self) -> None:
        """The removal of a building (0x145EA) and what it recalculates run for real, with the start-up tables and the
        stand-ins of the battle search runner (screens; the routines of other areas only logged)."""
        from oracle import battle_search_ref as B
        o = self.o
        B.build_field_apps(o)
        B.start_up_tables(o)
        for a in B.NOOP:
            if not any(a <= b < a + 6 for b in (*NOOP, *LOOP_NOOP)):      # the patch is six bytes long
                self._const(a, 0)
        for a, (name, regs, nstack) in B.LOGGED.items():
            if a in NOOP or a in LOGGED or a in WATCHED or a in LOOP_NOOP:
                continue

            def fn(oo, r, name=name, regs=regs):
                self.calls.append((name, *[s32(r[x]) for x in regs]))
            o.replace(a, fn, ret_pop=4 * nstack)

    def _archive(self, name: str):
        """An LBX archive of the player's data, cached."""
        if name not in self._lbx:
            import lbx
            data = tactical_data.install_dir()
            path = data / name if data is not None else None
            self._lbx[name] = lbx.parse_lbx(path.read_bytes(), name) if path is not None and path.is_file() else None
        return self._lbx[name]

    def _lbx_load(self, o, r) -> int:
        """The LBX loader (archive name EAX, entry EDX): the entry of the player's installed data in a block of its
        own (some rules read picture headers, e.g. frame counts); a zeroed block without the data."""
        name = o.read(r["eax"], 16).split(b"\0")[0].decode("ascii", "replace").upper()
        key = (name, r["edx"] & 0xFFFF)
        if key not in self._loaded:
            arc = self._archive(name)
            body = bytes(arc.entries[key[1]]) if arc is not None and key[1] < len(arc.entries) else b""
            addr = o.alloc(len(body) + 0x100)
            o.write(addr, body)
            self._loaded[key] = addr
        return self._loaded[key]

    def _picture_header(self, o, r) -> int:
        """The picture loader (archive name EAX, entry EDX, buffer EBX) writes only the 16-byte header of the asked
        picture (the explosion frame counts are rules, oracle/tactical_ref.py) into the buffer and returns it; the
        buffers of the screen are not allocated here, so a null buffer gets a block of its own. 0 without the data."""
        name = o.read(r["eax"], 16).split(b"\0")[0].decode("ascii", "replace").upper()
        arc = self._archive(name)
        k = r["edx"] & 0xFFFF
        if arc is None or k >= len(arc.entries):
            return 0
        buf = r["ebx"]
        if buf < 0x1000:
            key = ("header " + name, k)
            if key not in self._loaded:
                self._loaded[key] = o.alloc(0x100)
            buf = self._loaded[key]
        o.write(buf, bytes(arc.entries[k][:16]))
        return buf

    def run(self, save: bytes, fight: dict, max_insn: int = 3_000_000_000) -> tuple[bytes, dict]:
        """Sets up and plays one battle and returns the state after it."""
        o = self.o
        self.st.load(save)
        o.w8(0x191F0D, 0)                       # no nebula pictures (not in a save)
        o.w8(G_GAME_TYPE, 0)
        o.w32(RNG_STATE, struct.unpack_from("<I", save, 0x257)[0])
        o.w16(G_PLAYER_NUM, fight["viewer"])
        for a, v in zip(SETTINGS, fight["settings"]):
            o.w8(a, v)
        self.calls, self.snap, self.keep, self.heads, self.rounds, self.used = [], {}, None, 0, 0, 0
        self.marks = []
        self.round_rng = []
        fa, fd = fight["fa"], fight["fd"]
        o.write(self.fleets, struct.pack(f"<{len(fa)}h", *fa))
        o.write(self.fleets + 0x800, struct.pack(f"<{len(fd)}h", *fd))
        seed = o.r32(RNG_STATE)
        try:
            r = o.call(F_COMBAT, eax=self.fleets, edx=len(fa), ebx=self.fleets + 0x800, ecx=len(fd),
                       stack=(fight["star"], fight["colony"] & 0xFFFF, fight["ai_retreat"]), max_insn=max_insn)
        except OracleError as e:
            if "setup" not in self.snap:
                raise
            # the battle did not end within the budget (or ran into a path the stand-ins break): the set-up stands
            return save, dict(seed=seed, end=0, result=None, rounds=self.rounds, shortcut=0, calls=list(self.calls),
                              snap=dict(self.snap), error=str(e))
        after = bytearray(save)
        for name, (off, size, n, _ptr, cnt, cnt_off) in TABLES.items():
            after[off:off + size * n] = self.st.read_table(name)
            if cnt:
                after[cnt_off:cnt_off + 2] = o.read(cnt, 2)
        off = TAIL_START
        for dest, size in TAIL:
            after[off:off + size] = o.read(self.st.nebula if dest == "nebula" else dest, size)
            off += size
        after[0x257:0x25B] = struct.pack("<I", o.r32(RNG_STATE))
        info = dict(seed=seed, end=o.r32(RNG_STATE), result=s16(r.eax), rounds=self.rounds, round_rng=self.round_rng,
                    shortcut=0 if self.heads else 1, calls=list(self.calls), snap=dict(self.snap))
        return bytes(after), info


# colony building ids (+0x136 + id) the set-up reads: the three orbital stations 40, 8, 41; the beam, missile and
# fighter defences 27, 26, 47; building 42 (one more planet weapon); the three planetary shields 28, 23, 24
DEFENCES = (40, 8, 41, 27, 26, 47, 42, 28, 23, 24)


HOME_COUNTS, DIFFICULTY = save_offset(0x19117A), save_offset(0x191CB0)     # ships at the extra star by hull class


def make_home_fight(save: bytes, rng: random.Random, viewer: str) -> tuple[bytes, dict] | None:
    """An empire's big ships at the extra star (number = star count, side 8): its ships by hull class and the ships
    built for attacks elsewhere are drawn, as is the difficulty (the ships there get one more special above 2)."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    star = struct.unpack_from("<H", b, TABLES["star"][5])[0]
    so, sto = TABLES["ship"][0], TABLES["star"][0]
    ships_of: dict[int, list[int]] = {}
    for i in range(n_ships):
        r = so + i * REC_SHIP
        if b[r + 0x64] < 3 and b[r + 0x63] < n_players:
            ships_of.setdefault(b[r + 0x63], []).append(i)
    if not ships_of:
        return None
    strong = rng.random() < 0.6                  # ships that can win: biggest hull, best shields, computer and armour
    a = rng.choice(sorted(ships_of))
    pool = sorted(i for v in ships_of.values() for i in v) if strong else ships_of[a]
    fa = rng.sample(pool, min(len(pool), rng.choice((12, 16, 24) if strong else (2, 4, 6, 9))))
    for i in fa:
        r = so + i * REC_SHIP
        b[r + 0x63], b[r + 0x64] = a, 0
        struct.pack_into("<h", b, r + 0x65, star)
        struct.pack_into("<h", b, r + 0x67, struct.unpack_from("<h", b, sto + star * 0x71 + 0xF)[0])
        struct.pack_into("<h", b, r + 0x69, struct.unpack_from("<h", b, sto + star * 0x71 + 0x11)[0])
        b[r + 0x10] = rng.randint(2, 5)
        b[r + 0x60] = max(b[r + 0x60], 12)
        if strong:
            b[r + 0x10], b[r + 0x12], b[r + 0x15], b[r + 0x16], b[r + 0x60] = 5, 5, 5, 6, 20
        for k in range(2):
            n = 99 if strong else rng.randint(10, 60)
            struct.pack_into("<hBBBHB", b, r + 0x1C + 8 * k, rng.choice((5, 9, 10, 11)), n, n, 15, 0, 0)
        if rng.random() < 0.5:               # a special weapon, some of which turn or hold the target
            struct.pack_into("<hBBBHB", b, r + 0x1C + 16, rng.choice((32, 34, 35, 37, 38, 39, 45)), 2, 2, 15, 0, 0)
    for k in range(9):
        struct.pack_into("<h", b, HOME_COUNTS + 2 * k, rng.choice((0, 0, 0, 1) if strong else (0, 0, 1, 1, 2))
                         if k < 5 else 0)
        struct.pack_into("<h", b, HOME_COUNTS + 0x12 + 2 * k, rng.choice((0, 0, 1)) if k < 5 else 0)
        struct.pack_into("<h", b, HOME_COUNTS + 0x24 + 2 * k, 0)
    b[DIFFICULTY] = rng.randrange(5)
    v = next((p for p in range(n_players) if p != a), a) if viewer == "other" or (
        viewer == "random" and rng.random() < 0.5) else a
    settings = [rng.randrange(2) for _ in range(5)] + [0]
    return bytes(b), dict(attacker=a, defender=8, star=star, colony=-1, ai_retreat=rng.randrange(2), fa=fa, fd=[],
                          viewer=min(v, 7), settings=settings)


# the design routines of the monster sides (9 = the guardian of star 0): EAX = design record, EDX = 1 roaming, 0 guard
MONSTER_DESIGNS = {9: 0x57F2C, 10: 0x57C0B, 11: 0x57E1B, 12: 0x57A02, 13: 0x57D14, 14: 0x57B1C}
DESIGN_SIZE, SHIP_SLOTS = 0x63, 500


def place(b: bytearray, i: int, star: int) -> None:
    """Puts campaign ship i into orbit of the star."""
    r, st = TABLES["ship"][0] + i * REC_SHIP, TABLES["star"][0] + star * 0x71
    b[r + 0x64] = 0
    struct.pack_into("<h", b, r + 0x65, star)
    b[r + 0x67:r + 0x6B] = b[st + 0xF:st + 0x13]


def add_monster(runner: Runner, b: bytearray, side: int, roaming: bool, star: int) -> int:
    """A new ship of a monster side with the original's own design at the star."""
    i = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    if i >= SHIP_SLOTS:
        raise ValueError("no free ship slot for a monster")
    buf = runner.fleets + 0x400
    runner.o.write(buf, bytes(DESIGN_SIZE))
    runner.o.call(MONSTER_DESIGNS[side], eax=buf, edx=int(roaming))
    r = TABLES["ship"][0] + i * REC_SHIP
    b[r:r + REC_SHIP] = runner.o.read(buf, DESIGN_SIZE) + bytes(REC_SHIP - DESIGN_SIZE)
    b[r + 0x5D] = b[r + 0x63] = side
    struct.pack_into("<h", b, r + 0x74, -1)                  # no officer
    struct.pack_into("<H", b, TABLES["ship"][5], i + 1)
    place(b, i, star)
    return i


def make_monster_fight(runner: Runner, save: bytes, rng: random.Random, viewer: str) -> tuple[bytes, dict] | None:
    """A fleet of an empire against one to five monsters of one kind: the monsters guard a star, or they roam and attack
    the fleet or a colony with a defence. Most fleets get better hulls and weapons, so that monsters die as well."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    n_colonies = struct.unpack_from("<H", b, TABLES["colony"][5])[0]
    so, co, plo = (TABLES[k][0] for k in ("ship", "colony", "planet"))
    pool = [i for i in range(n_ships) if b[so + i * REC_SHIP + 0x64] < 3 and b[so + i * REC_SHIP + 0x63] < n_players]
    side = rng.choice(sorted(MONSTER_DESIGNS))
    attacks = side != 9 and rng.random() < 0.45
    star, colony = rng.randrange(1, struct.unpack_from("<H", b, TABLES["star"][5])[0]), -1
    a = rng.randrange(n_players)
    owned = [c for c in range(n_colonies) if b[co + c * REC_COLONY] < n_players]
    if attacks and owned and rng.random() < 0.5:
        colony = rng.choice(owned)
        c = co + colony * REC_COLONY
        a = b[c]
        star = b[plo + struct.unpack_from("<h", b, c + 2)[0] * 0x11 + 2]
        for k in DEFENCES:
            b[c + 0x136 + k] = 0
        for k in rng.sample(sorted(DEFENCES), rng.choice((1, 1, 2))):
            b[c + 0x136 + k] = 1
    fleet = rng.sample(pool, min(len(pool), rng.choice((1, 2, 3, 5, 8))))
    for i in fleet:
        r = so + i * REC_SHIP
        b[r + 0x63] = a
        struct.pack_into("<h", b, r + 0x74, -1)              # the officers stay out of it
        place(b, i, star)
        b[r + 0x60] = max(b[r + 0x60], 12)
        if rng.random() < 0.8:
            b[r + 0x10], b[r + 0x12], b[r + 0x15] = rng.randint(1, 5), rng.randint(0, 5), rng.randint(1, 5)
            for k in range(2):
                n = rng.randint(2, 30)
                struct.pack_into("<hBBBHB", b, r + 0x1C + 8 * k,
                                 rng.choice((2, 5, 9, 10, 11) if k == 0 else (5, 14, 16, 18, 29, 31)), n, n, 15, 0, 5)
    monsters = [add_monster(runner, b, side, attacks, star) for _ in range(rng.choice((1, 1, 2, 3, 5)))]
    v = a if viewer != "other" and rng.random() < 0.8 else (a + 1) % n_players
    fa, fd = (monsters, fleet) if attacks else (fleet, monsters)
    return bytes(b), dict(attacker=side if attacks else a, defender=a if attacks else side, star=star, colony=colony,
                          ai_retreat=rng.randrange(2), fa=fa, fd=fd, viewer=min(v, 7),
                          settings=[rng.randrange(2) for _ in range(5)] + [0])


# cloaks 6 and 23, the extra turn 34, the drives 17 and 18, teleporters 33 and 22, the blast 24, beam and missile
# helpers 10, 12, 16
DEVICES = (6, 23, 34, 34, 17, 18, 33, 22, 24, 10, 12, 16)
DEVICE_WEAPONS = (14, 16, 18, 28, 29, 31, 32, 34, 35, 37, 38, 39, 42, 43, 45)


def add_devices(save: bytes, fight: dict, rng: random.Random) -> bytes:
    """Devices and special weapons for the empires' ships of both fleets (what the ship initiative option changes: cloaks
    that wear off, ships with an extra turn, lasting damage, ships held by the weapon that destroys)."""
    b = bytearray(save)
    for i in fight["fa"] + fight["fd"]:
        r = TABLES["ship"][0] + i * REC_SHIP
        if b[r + 0x63] >= 8:
            continue
        b[r + 0x60] = max(b[r + 0x60], rng.randint(8, 20))
        b[r + 0x10] = max(b[r + 0x10], rng.randint(0, 4))
        for s in rng.sample(DEVICES, rng.choice((0, 1, 1, 2, 3))):
            b[r + 0x17 + (s >> 3)] |= 1 << (s & 7)
        for k in rng.sample((1, 2), rng.choice((0, 1, 2))):
            n = rng.randint(1, 5)
            struct.pack_into("<hBBBHB", b, r + 0x1C + 8 * k, rng.choice(DEVICE_WEAPONS), n, n, 15, 0, 5)
    return bytes(b)


DESIGN_RULES = HERE.parents[2] / "data" / "rules" / "classic-1.31" / "design.rules"
ARCS = (1, 2, 4, 8, 16)                          # forward, forward extended, back extended, back, 360 degrees
MISSILES = (14, 15, 16, 17, 18, 19, 20)          # missiles and torpedoes, whose modifiers are others than the beams'
LEADERS, REC_LEADER, OFFICERS = 0x19A9B, 59, 65  # the ordinary leaders; the last two of the table join by themselves


def rule_table(name: str) -> list[list[int]]:
    """One table of the ship design's rules (data/rules), row by row."""
    lines = DESIGN_RULES.read_text(encoding="utf-8").splitlines()
    head = next(k for k, line in enumerate(lines) if line.startswith(f"table {name} "))
    rows = int(lines[head].split()[2])
    return [[int(v) for v in line.split()] for line in lines[head + 1:head + 1 + rows]]


def empire_ships(b: bytearray, fight: dict) -> list[int]:
    """Offsets of the ship records of both fleets, without monsters."""
    records = [TABLES["ship"][0] + i * REC_SHIP for i in fight["fa"] + fight["fd"]]
    return [r for r in records if b[r + 0x63] < 8]


def add_mods(save: bytes, fight: dict, rng: random.Random) -> bytes:
    """Every beam with one arc and up to three of the modifiers it may have in the first slot, a missile or torpedo with
    its own in the second."""
    b = bytearray(save)
    allowed = [row[2] for row in rule_table("design.weapon_flags")]

    def pick(weapon: int, most: int) -> int:
        bits = [1 << k for k in range(15) if allowed[weapon] >> k & 1]
        if 2 in bits and 4 in bits:                      # a mount is one of the two
            bits.remove(rng.choice((2, 4)))
        return sum(rng.sample(bits, min(len(bits), rng.randint(0, most))))
    for r in empire_ships(b, fight):
        b[r + 0x10] = max(b[r + 0x10], rng.randint(1, 4))
        b[r + 0x60] = max(b[r + 0x60], 12)
        beam, missile, n, m = rng.randint(1, 12), rng.choice(MISSILES), rng.randint(2, 20), rng.randint(1, 5)
        struct.pack_into("<hBBBHB", b, r + 0x1C, beam, n, n, rng.choice(ARCS), pick(beam, 3), 0)
        if rng.random() < 0.6:
            struct.pack_into("<hBBBHB", b, r + 0x24, missile, m, m, 16, pick(missile, 3), 5)
    return bytes(b)


def add_specials(save: bytes, fight: dict, rng: random.Random) -> bytes:
    """One to four ship systems of all the design screen offers, never two that exclude each other."""
    b = bytearray(save)
    table = rule_table("design.special")
    for r in empire_ships(b, fight):
        b[r + 0x60] = max(b[r + 0x60], 12)
        b[r + 0x10] = max(b[r + 0x10], rng.randint(1, 4))
        b[r + 0x17:r + 0x1C] = bytes(5)
        taken: set[int] = set()
        for s in rng.sample(range(1, 39), rng.randint(1, 4)):
            if taken & {x for x in table[s][13:18] if x}:
                continue
            taken.add(s)
            b[r + 0x17 + (s >> 3)] |= 1 << (s & 7)
    return bytes(b)


def add_officers(save: bytes, fight: dict, rng: random.Random) -> bytes:
    """Officers nobody has hired yet on some of the empires' ships, of every level."""
    b = bytearray(save)
    free = [k for k in range(OFFICERS) if b[LEADERS + k * REC_LEADER + 35] == 0 and b[LEADERS + k * REC_LEADER + 57] == 0xFF]
    rng.shuffle(free)
    for r in empire_ships(b, fight):
        if not free or struct.unpack_from("<h", b, r + 0x74)[0] >= 0 or rng.random() < 0.4:
            continue
        k = free.pop()
        p = LEADERS + k * REC_LEADER
        struct.pack_into("<H", b, p + 36, rng.choice((0, 60, 150, 300, 500)))
        struct.pack_into("<h", b, p + 53, (r - TABLES["ship"][0]) // REC_SHIP)
        b[p + 55], b[p + 57], b[p + 58] = 0, 1, b[r + 0x63]
        struct.pack_into("<h", b, r + 0x74, k)
    return bytes(b)


def make_fight(save: bytes, rng: random.Random, viewer: str, bombs: bool = False,
               spheres: bool = False) -> tuple[bytes, dict] | None:
    """A battle at a random colony (or between two fleets at a star): ships of the attacker and the defender moved
    into orbit there, war between them, colony defences toggled at random. With `bombs` always at a colony, which has
    one or two defences (without any the battle is over at once), and the attacker's ships are big, can move and carry
    bombs or biological weapons besides a strong first weapon, so that hits reach the colony. With `spheres` the ships of both sides can move and
    carry a sphere weapon (13, 36, 44) and missiles, torpedoes or fighters."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    n_colonies = struct.unpack_from("<H", b, TABLES["colony"][5])[0]
    n_stars = struct.unpack_from("<H", b, TABLES["star"][5])[0]
    so, po, co, plo, sto = (TABLES[k][0] for k in ("ship", "player", "colony", "planet", "star"))
    owned = [c for c in range(n_colonies) if b[co + c * REC_COLONY] < n_players]
    ships_of: dict[int, list[int]] = {}
    for i in range(n_ships):
        r = so + i * REC_SHIP
        if b[r + 0x64] < 3 and b[r + 0x63] < 15:
            ships_of.setdefault(b[r + 0x63], []).append(i)
    players = [p for p in range(n_players) if ships_of.get(p)]
    if not players:
        return None
    a = rng.choice(players)
    colony = -1
    if owned and (bombs or rng.random() < 0.65):
        cands = [c for c in owned if b[co + c * REC_COLONY] != a]
        if not cands:
            return None
        colony = rng.choice(cands)
        d = b[co + colony * REC_COLONY]
        planet = struct.unpack_from("<h", b, co + colony * REC_COLONY + 2)[0]
        star = b[plo + planet * 0x11 + 2]
        for k in DEFENCES:
            b[co + colony * REC_COLONY + 0x136 + k] = 1 if not bombs and rng.random() < 0.25 else 0
        if bombs:
            for k in rng.sample(sorted(DEFENCES), rng.choice((1, 1, 2))):
                b[co + colony * REC_COLONY + 0x136 + k] = 1
    else:
        others = [p for p in ships_of if p != a]
        if not others:
            return None
        d = rng.choice(others)
        star = rng.randrange(n_stars)
    for x, y in ((a, d), (d, a)):
        if x < n_players and y < n_players:
            b[po + x * 0xEA9 + 0x627 + y] = rng.choice((4, 5, 6))
            b[po + x * 0xEA9 + 0x80E + y] = 0

    def move(i: int) -> None:
        r = so + i * REC_SHIP
        b[r + 0x64] = 0
        struct.pack_into("<h", b, r + 0x65, star)
        struct.pack_into("<h", b, r + 0x67, struct.unpack_from("<h", b, sto + star * 0x71 + 0xF)[0])
        struct.pack_into("<h", b, r + 0x69, struct.unpack_from("<h", b, sto + star * 0x71 + 0x11)[0])
    fa = rng.sample(ships_of[a], min(len(ships_of[a]), rng.choice((4, 6, 8) if bombs else (1, 1, 2, 3, 5, 8))))
    pool = ships_of.get(d, [])
    fd = rng.sample(pool, min(len(pool), rng.choice((0, 0, 1) if bombs else (0, 1, 2, 4) if colony >= 0
                                                  else (1, 2, 3, 5))))
    if not fd and colony < 0:
        return None
    for i in fa + fd:
        move(i)
    if bombs:
        for i in fa + fd:
            b[so + i * REC_SHIP + 0x60] = max(b[so + i * REC_SHIP + 0x60], 16)  # speed 0: the original's end hangs
        for i in fa:
            b[so + i * REC_SHIP + 0x10] = rng.randint(2, 4)
            n = rng.randint(8, 25)          # one salvo takes the last defence and goes on at the colony
            struct.pack_into("<hBBBHB", b, so + i * REC_SHIP + 0x1C, rng.choice((2, 5, 9, 10)), n, n, 15, 0, 0)
            for k in range(1, 3):       # weapon ids 21..26: bombs and biological weapons; 10 loads
                n = rng.randint(1, 20)
                struct.pack_into("<hBBBHB", b, so + i * REC_SHIP + 0x1C + 8 * k, rng.randint(21, 26), n, n, 15, 0, 10)
    if spheres:
        for i in fa + fd:
            r = so + i * REC_SHIP
            b[r + 0x60] = max(b[r + 0x60], 12)
            b[r + 0x10] = rng.randint(1, 4)
            n, m = rng.randint(1, 4), rng.randint(1, 6)
            struct.pack_into("<hBBBHB", b, r + 0x1C + 8, rng.choice((13, 13, 36, 44)), n, n, 15, 0, 0)
            struct.pack_into("<hBBBHB", b, r + 0x1C + 16, rng.choice((14, 15, 16, 17, 18, 28, 29, 30)), m, m, 15, 0, 5)
    if viewer == "random":
        viewer = rng.choice(("attacker", "defender", "other"))
    v = a if viewer == "attacker" else d if viewer == "defender" else next(
        (p for p in range(n_players) if p not in (a, d)), a)
    settings = [rng.randrange(2) for _ in range(5)] + [0]
    fight = dict(attacker=a, defender=d, star=star, colony=colony, ai_retreat=rng.randrange(2), fa=fa, fd=fd,
                 viewer=min(v, 7), settings=settings)
    return bytes(b), fight


def write_case(out: Path, name: str, before: bytes, after: bytes, fight: dict, info: dict) -> None:
    """Writes the files of one case."""
    (out / f"{name}.GAM").write_bytes(before)
    if info["result"] is not None:
        (out / f"{name}.after.GAM").write_bytes(after)
    f = fight
    lines = ["# tactical set-up case (original 0x47939 in the routine oracle; local data, never commit)",
             f"fight {f['attacker']} {f['defender']} {f['star']} {f['colony']} {f['ai_retreat']}",
             f"fa {len(f['fa'])} " + " ".join(map(str, f["fa"])), f"fd {len(f['fd'])} " + " ".join(map(str, f["fd"])),
             f"viewer {f['viewer']}", "settings " + " ".join(map(str, f["settings"])),
             f"seed {info['seed']:#010x}", f"end_rng {info['end']:#010x}",
             f"result {'none' if info['result'] is None else info['result']}", f"rounds {info['rounds']}",
             f"shortcut {info['shortcut']}"]
    lines += [f"round_rng {k + 1} {v:#010x}" for k, v in enumerate(info.get("round_rng", []))]
    lines += ["call " + " ".join(str(x) for x in c) for c in info["calls"]]
    text = "\n".join(lines) + "\n"
    for key in ("setup", "end"):
        if key in info["snap"]:
            text += f"=== {key}\n" + info["snap"][key]
    (out / f"{name}.case").write_text(text, encoding="ascii", newline="\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--fights", type=int, default=4, help="battles per save")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--viewer", choices=("attacker", "defender", "other", "random"), default="random")
    ap.add_argument("--max-insn", type=int, default=1_500_000_000, help="instruction budget of one battle")
    ap.add_argument("--bombs", action="store_true", help="battles at weak colonies, the attacker's ships carry bombs")
    ap.add_argument("--spheres", action="store_true",
                    help="the ships of both sides carry a sphere weapon and missiles, torpedoes or fighters")
    ap.add_argument("--home", action="store_true", help="battles at the extra star against its own ships")
    ap.add_argument("--monsters", action="store_true", help="battles of an empire against monsters of every kind")
    ap.add_argument("--initiative", action="store_true", help="the ship initiative option is on")
    ap.add_argument("--devices", action="store_true", help="cloaks, extra turns and special weapons for both fleets")
    ap.add_argument("--mods", action="store_true",
                    help="every beam and missile with random arcs and the modifiers it may have, for both fleets")
    ap.add_argument("--specials", action="store_true", help="every ship system of the design screen, for both fleets")
    ap.add_argument("--officers", action="store_true", help="officers of every level on the ships of both fleets")
    ap.add_argument("--colony-real", action="store_true",
                    help="run the removal of a building with its recalculations instead of clearing its byte")
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    exe = a.exe or default_exe()
    a.out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(a.seed)
    for sp in a.saves:
        save = sp.read_bytes()
        runner = Runner(exe, save, a.colony_real)
        k = tries = 0
        while k < a.fights and tries < a.fights * 10:
            tries += 1
            made = (make_home_fight(save, rng, a.viewer) if a.home
                    else make_monster_fight(runner, save, rng, a.viewer) if a.monsters
                    else make_fight(save, rng, a.viewer, a.bombs, a.spheres))
            if made is None:
                continue
            before, fight = made
            if a.devices:
                before = add_devices(before, fight, rng)
            for wanted, change in ((a.mods, add_mods), (a.specials, add_specials), (a.officers, add_officers)):
                if wanted:
                    before = change(before, fight, rng)
            fight["settings"][5] = int(a.initiative)
            name = f"{sp.stem}-s{a.seed}-{k}"
            try:
                after, info = runner.run(before, fight, a.max_insn)
            except OracleError as e:
                log.warning("%s: the original did not finish: %s", name, e)
                runner = Runner(exe, save, a.colony_real)           # the emulator is left in an unusable state
                k += 1
                continue
            write_case(a.out, name, before, after, fight, info)
            if info["result"] is None:
                log.info("%s: set-up only, the battle did not end: %s", name, info["error"].splitlines()[0])
                runner = Runner(exe, save, a.colony_real)
                k += 1
                continue
            log.info("%s: %s, result %d after %d rounds%s", name,
                     f"{fight['attacker']} vs {fight['defender']} colony {fight['colony']}", info["result"],
                     info["rounds"], " (shortcut)" if info["shortcut"] else "")
            k += 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
