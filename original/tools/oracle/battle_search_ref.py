# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Runs the original's battle search of turn step 25 (0xE9D62) on a save in the routine oracle and writes the result
as a test case for the C++ port (issue #187 part 4, docs/re/turn-sequence.md section 9).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\battle_search_ref.py OUTDIR SAVE.GAM [...]
        [--variants N] [--seed S] [--tactical on|off|save] [--fight real|stub] [--bombard drawn|real] [--arm]
        [--home] [--monsters] [--mines] [--combat drawn|real] [--initiative] [--max-insn N]

Per case: OUTDIR/NAME.GAM (the save the step starts from, a variant of the input when --variants > 0),
OUTDIR/NAME.after.GAM (the same save with the tables and globals as the original left them after the step) and
OUTDIR/NAME.case (text: settings, the answers of the stand-ins, every draw `rnd(n)` and the log of the stand-in calls).

The step runs for real with everything it calls, except the screen and these stand-ins (their arguments are logged, the
C++ port must make the same calls with the same arguments):
- the human's choice in the select-combat dialog (0xE7CDB): an answer drawn by this tool (skip, the first enemy fleet or
  the first enemy colony) and written to the case, the C++ test replays it;
- the tactical battle (0x47939, a human with Tactical Combat on): a result drawn by this tool, no table changes; with
  --combat real the original's whole routine with AUTO for both sides (as in tactical_setup_ref.py: the player's picture
  headers, random option bytes, `settings`), the first set-up written to OUTDIR/NAME.state;
- the human attacker's choice over a beaten colony (the popups 0xCA6A6 and 0xCAB21 of 0xE87D2): an answer drawn by
  this tool among the options the situation allows, written to the case (`colony_answer`), the C++ test replays it;
- the bombardment with Tactical Combat on (0x42781, the tactical fire routine against the planet): drawn bomb and
  biological hits written to the record and to the case (`tactical_bombardment`), replayed by the test; with
  --bombard real it runs for real (its screen and picture calls do nothing) and the case lists its results
  (`bombard_result`: colony, bomb flag, bombs, biological flag, biological hits, random state);
- message queue entries (0xEF629), popups, screens and clips (bombing results 0xB4D02, the ground combat screen 0xB7491,
  captured technologies 0x10D0DA, two clips), the colony recalculation of a governor (0xE2D72), the monster wrapper
  (0xF9711), the end-of-combat message (0x40D40), the Antaran
  counter 0x6485F (0x646F9 and 0x6474B run and are logged), the elimination of an empire (0xE45FF, 0x233AB);
What a winner does to a beaten colony (0xE87D2: bombing, invasion, ownership change, colony destruction) and the
removal of a defence building with its colony recalculation (0x145EA) run for real.
- with --fight stub also the auto-resolve battle 0x40148 itself (a drawn result, no table changes).
The variants move ships to other stars and set treaties (fleet_harness.mutate_fleets), so that battles happen. The AI data pass of
step 5 (0xD3D34) runs first, as in a turn (the AI's target choice reads its tables); the case covers both steps. Nothing
of the game leaves the machine: the cases hold the player's data and stay under local/.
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
from lbx import parse_lbx  # noqa: E402
from lbxtext import diplomacy_header  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.check_ai_colonies import patch_segment_ops  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.fleet_harness import MEMMOVE_SEGMENT_OPS, mutate_fleets  # noqa: E402
from oracle.save_state import TABLES, TAIL, TAIL_START, SaveState  # noqa: E402
from oracle.tactical_ref import NOOP as TACTICAL_NOOP  # noqa: E402
from oracle.tactical_ref import skip_ship_beams  # noqa: E402
from oracle import tactical_setup_ref  # noqa: E402
from oracle.tactical_setup_ref import NOOP as SETUP_NOOP  # noqa: E402
from save_layout import save_offset  # noqa: E402

log = logging.getLogger("battle_search_ref")

F_SEARCH, F_DATA_PASS = 0xE9D62, 0xD3D34
F_RANDOM, RNG_STATE = 0x1247A0, 0x1B1E34
G_TACTICAL_OFF, G_GAME_TYPE, G_PLAYER_NUM = 0x191CB4, 0x191F3A, 0x19199C
G_TARGET_COLONIES, G_TARGET_SIDES, G_SIDES, G_COLONIES = 0x1A238A, 0x1A23AA, 0x1A238C, 0x1A2380
# screen and timing routines: nothing to simulate
NOOP = {0x107AF: "auto_get", 0x1191CA: "auto_set", 0x107BA: "callback_set", 0x8A4C4: "ship_icons",
        0xFE8BE: "frame", 0xFE8BD: "frame2", 0x8A159: "fleet_palette", 0x84E9D: "mini_map", 0x1077D: "page_flip",
        0x1112EC: "heap_reset", 0xC5C7F: "colony_palette_fade"}
# stand-ins whose calls are logged: address -> (name, argument registers, stack words)
LOGGED = {0x77423: ("message_box", (), 0), 0x3FDAA: ("message_box_titled", (), 0),
          0xC97DB: ("attacked_popup", (), 0),
          0xC6650: ("orion_flic", (), 0), 0x98282: ("orion_popup", (), 0),
          0xE4AB3: ("surrender", ("eax",), 0),
          0xB4D02: ("bombing_screen", (), 0), 0xB7491: ("ground_screen", (), 0),
          0x10D0DA: ("captured_tech_screen", ("edx", "ebx"), 0), 0xC64AB: ("monster_flic", (), 0),
          0xC6513: ("planet_destroyed_flic", (), 0),
          0x980DB: ("orion_leader", ("eax",), 0),
          0xE2D72: ("colony_recalc", ("eax",), 0), 0xF9711: ("monster_update", ("eax", "edx", "ebx"), 0),
          0x40D40: ("combat_message", ("eax", "edx", "ebx", "ecx"), 1),
          0x6485F: ("antaran_restock", ("eax",), 0),
          0xE45FF: ("eliminate", ("eax",), 0), 0x233AB: ("eliminated_event", ("eax",), 0)}
# The scene before a planned attack (0x1AFA0, #870): its draws are made here, as recorded in the running original
# (rnd(3) for the tune, twice rnd(wordings)); it changes nothing else.
FRAMED = (0x48, 0x4A)
F_SPEECH, G_PLAYERS_PTR, REC_PLAYER, PLAN_REASON = 0x1AFA0, 0x18FF98, 0xEA9, 0x7C9
# routines that run and are logged too: the counters of the invaders' ships
WATCHED = {0x646F9: "antaran_defence", 0x6474B: "antaran_offence"}
F_HUMAN_TARGET, F_DRAGON_POPUP, F_TACTICAL, F_STRATEGIC = 0xE7CDB, 0xCC735, 0x47939, 0x40148
F_MESSAGE, F_ALLOC_FIRST, F_ALLOC_NEXT = 0xEF629, 0x110CEE, 0x110D3C
F_COLONY_POPUP, F_BOMBING_POPUP, F_APPLY_BOMB_HITS = 0xCA6A6, 0xCAB21, 0xDD2F2
F_TACTICAL_BOMBARDMENT, BOMBARD_DONE = 0x42781, 0x429DF    # the routine, its first instruction after the results
F_HEAP_MARK, F_HEAP_RELEASE, F_LBX, F_PICTURE, F_PLANET_NAME = 0x1112EC, 0x1113CC, 0x126B42, 0x127C27, 0x77B42
F_GLASS, F_BITMAP_SIZE, F_BLOCK_SPACE, G_NAME_BUFFER = 0x132065, 0x12DAA4, 0x111499, 0x187F78
TRAMPOLINE = 0x7E80000                  # a page of own code between the heap and the stack
F_FIELD_APPS, F_APP_FIELD = 0x17590E, 0x17607F    # research fields (0x17 bytes, apps from +0) and apps (0xD bytes)
HULL_NAMES = 0x17803A                              # name pointers of the hull classes (36-byte records)
G_INTERESTING, G_STARS, G_COLONIES_PTR, REC_STAR, REC_COLONY = 0x1A3124, 0x18B06C, 0x18AB18, 0x71, 0x169
TABLE_FILE_OFF = {name: v[0] for name, v in TABLES.items()}
# routines whose calls are counted per case (which paths of the colony attack a case covers)
COVER = {0xE87D2: "colony_beaten", 0xDCDAC: "destroy_colony", 0x145EA: "remove_building", 0x4257E: "bomb_strategic",
         0x42781: "bomb_tactical", 0xDD2F2: "bomb_hits", 0xDCEBD: "bomb_hit", 0xDD13E: "bio_hit", 0xCF26E: "invade_test",
         0xCF34C: "ai_invades", 0xED48B: "invade", 0xECF41: "ownership", 0xC622A: "mind_control_test",
         0xE4A09: "surrender_test", 0x524FB: "peace", 0xEC97C: "pop_limits", 0x4B11E: "bio_penalty",
         0xE4204: "gain_tech", 0x6485F: "antaran_restock", 0xECB65: "new_home"}


def build_field_apps(o: Oracle) -> None:
    """The app list of every research field, which the original's start-up builds (docs/re/research.md section 2):
    apps in ascending id order into the field's first free slot, without field 0, -1 and 0x4A. The EXE image holds
    the empty lists; a technology gain of a Random-research empire reads them."""
    for f in range(83):
        for k in range(4):
            o.w16(F_FIELD_APPS + f * 0x17 + 2 * k, 0)
    for a in range(212):
        f = s16(o.r16(F_APP_FIELD + a * 0xD))
        if f in (0, -1, 0x4A):
            continue
        base = F_FIELD_APPS + f * 0x17
        k = next((k for k in range(4) if o.r16(base + 2 * k) == 0), None)
        if k is None:
            raise OracleError(f"field {f} has more than four apps")
        o.w16(base + 2 * k, a)


def battle_question(log_call, answer, answers: list | None = None):
    """The stand-in for the original's question whom to attack (0xE7CDB), the only one for every tool that runs step 25.

    `answer(oo, star, player)` gives (side, colony), -1 for none. Everything else is what the routine does itself (checked
    by tests/test_turn_steps_ref.py against the routine): at the extra star it answers side 8 without a question; without
    a target it only answers "nobody"; with one it sets the empire's flag and the star's visit bit and makes the human it
    asks the one at the computer. That seat stays: the marks of the stars made after steps 25 and 29 and the events
    of step 26 follow it (docs/re/hotseat.md). Every call goes to `log_call`, the answers into `answers` (a case's text)."""
    answers = [] if answers is None else answers

    def asked(oo, r):
        star, player = s16(r["eax"]), s16(r["edx"])
        side, colony = -1, -1
        if star == s16(oo.r16(TABLES["star"][4])):
            side = 8
            answers.append(("human_home", star, player))
        elif s16(oo.r16(G_TARGET_COLONIES)) > 0 or s16(oo.r16(G_TARGET_SIDES)) > 0:
            oo.w8(G_INTERESTING + player, 1)
            visited = oo.r32(G_STARS) + star * REC_STAR + 0x33
            oo.w8(visited, oo.r8(visited) | (1 << player))
            oo.w16(G_PLAYER_NUM, player)
            side, colony = answer(oo, star, player)
            answers.append(("human_answer", star, player, side, colony))
        oo.w16(r["ebx"], side & 0xFFFF)
        oo.w16(r["ecx"], colony & 0xFFFF)
        log_call(("human_target", star, player, side, colony))
    return asked


def hull_name(k: int) -> bytes:
    """Neutral stand-ins for the hull class names (the player's texts; the C++ test uses the same strings)."""
    return bytes(97 + (k * 3 + i) % 26 for i in range(3 + k))


def start_up_tables(o: Oracle) -> None:
    """What else the program sets up at start that a technology captured with a colony reads (the design refresh):
    the technology type bytes (as check_ship_design.py) and the hull class name pointers (neutral names)."""
    import ship_design as S
    for tech, typ in enumerate(S.tech_types(S.read_rules())):
        o.w8(0x176085 + 13 * tech, typ)
    for k in range(9):
        a = o.alloc(32)
        o.write(a, hull_name(k) + b"\0")
        o.w32(HULL_NAMES + 36 * k, a)


def s16(v: int) -> int:
    """Signed views of 16 and 32 bit values."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def wordings(exe: Path, message: int) -> int:
    """How many wordings the diplomacy texts beside the program have for a message; only this number is used."""
    if message in FRAMED:                      # they use the text of the message before them (diplomacy-audience.md)
        message -= 1
    header = diplomacy_header(parse_lbx((exe.parent / "DIPLOMSE.LBX").read_bytes()).entries[message])
    return header[1] if header else 0


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


class Runner:
    """The original's battle search in the emulator, with stubs that log what it would show and draws counted."""
    def __init__(self, exe: Path, save: bytes, bombard: str = "drawn", combat: str = "drawn",
                 max_insn: int = 4_000_000_000):
        self.max_insn, self.exe_path = max_insn, Path(exe)                # the texts lie beside the program
        o = self.o = Oracle.from_exe(str(exe))
        patch_segment_ops(o)
        for addr, n in MEMMOVE_SEGMENT_OPS:
            o.write(addr, b"\x90" * n)
        self.st = SaveState(o, save)
        build_field_apps(o)
        o._heap = self.st.nebula + 0x10000
        self.blocks = [o.alloc(0x30000) for _ in range(100)]
        start_up_tables(o)
        self.fleets = o.alloc(0x1000)           # scratch memory of tactical_setup_ref.add_monster
        self.initiative = 0
        self.draws: list[int] = []
        self.calls: list[tuple] = []
        o.uc.hook_add(UC_HOOK_CODE, self._on_random, None, F_RANDOM, F_RANDOM)
        o.uc.mem_map(TRAMPOLINE, 0x1000)
        code = b"\xE8" + struct.pack("<i", F_APPLY_BOMB_HITS - (TRAMPOLINE + 5))   # call 0xDD2F2 (EAX = record)
        code += b"\xA1" + struct.pack("<I", TRAMPOLINE + 0x100) + b"\xC2\x0C\x00"   # mov eax,[answer]; ret 0xC
        o.uc.mem_write(TRAMPOLINE, code)
        self.popup_answer = None
        self.bombard_real = bombard == "real" or combat == "real"
        if self.bombard_real:
            self.dummy = o.alloc(0x20000)
            o.uc.hook_add(UC_HOOK_CODE, self._on_bombard_done, None, BOMBARD_DONE, BOMBARD_DONE)
            # patched in memory instead of hooked: the fire routine calls them often
            for a in set(TACTICAL_NOOP) | set(SETUP_NOOP):
                if a not in NOOP and a not in LOGGED and a not in (F_HEAP_MARK, F_HEAP_RELEASE, F_PICTURE,
                                                                   tactical_setup_ref.SCREEN_REBUILD):
                    self._const(a, 0)
            skip_ship_beams(o)
            for a, code in tactical_setup_ref.SCREEN_REBUILD_STUBS.items():
                o.write(a, code)
            self._const(F_GLASS, self.dummy)
            self._const(F_BITMAP_SIZE, 0x100)
            self._const(F_BLOCK_SPACE, 0x100000)
        self.combat = None
        if combat == "real":
            o.map(0, b"", 0x1000)               # the BIOS data area: the screen's timer reads its tick there
            self.combat = tactical_setup_ref.Runner.attach(o)
            o.uc.hook_add(UC_HOOK_CODE, self._on_combat, None, F_TACTICAL, F_TACTICAL)
        o.uc.hook_add(UC_HOOK_CODE, self._on_bombing_popup, None, F_BOMBING_POPUP, F_BOMBING_POPUP)
        for a in WATCHED:
            o.uc.hook_add(UC_HOOK_CODE, self._on_watched, None, a, a)
        self.cover: dict[int, int] = {}
        for a in COVER:
            o.uc.hook_add(UC_HOOK_CODE, self._on_cover, None, a, a)

    def _on_combat(self, uc, address, size, _):
        """A tactical battle starts: the next loop head is its set-up."""
        if "setup" in self.combat.snap:
            self.first_setup = self.first_setup or self.combat.snap["setup"]
        self.combat.heads = 0
        self.calls.append(("tactical_start", len(self.draws)))

    def _on_bombing_popup(self, uc, address, size, _):
        """Answers the bombing question the original would ask the player."""
        from unicorn import x86_const as X
        regs = {n: uc.reg_read(getattr(X, f"UC_X86_REG_{n.upper()}")) for n in ("eax", "edx", "ebx", "ecx", "esp")}
        self.o.w32(TRAMPOLINE + 0x100, self.popup_answer(regs) & 0xFFFFFFFF)
        uc.reg_write(X.UC_X86_REG_EIP, TRAMPOLINE)

    def _const(self, addr: int, value: int) -> None:
        """Makes a routine return a constant."""
        self.o.write(addr, b"\xB8" + struct.pack("<I", value & 0xFFFFFFFF) + b"\xC3")

    def _on_bombard_done(self, uc, address, size, _):
        """Records the outcome of a bombardment."""
        from unicorn import x86_const as X
        o, rec = self.o, uc.reg_read(X.UC_X86_REG_ESI)
        self.answers.append(("bombard_result", o.r8(rec + 1), o.r8(rec + 2), s16(o.r16(rec + 3)), o.r8(rec + 5),
                             s16(o.r16(rec + 6)), f"{o.r32(RNG_STATE):#010x}"))

    def _on_watched(self, uc, address, size, _):
        """Records a call of a watched routine."""
        from unicorn import x86_const as X
        self.calls.append((WATCHED[address], s32(uc.reg_read(X.UC_X86_REG_EAX))))

    def _on_cover(self, uc, address, size, _):
        self.cover[address] = self.cover.get(address, 0) + 1

    def trace(self, addrs: list[int]) -> None:
        """Debug aid: every call of these routines is logged with the number of draws so far."""
        def on(uc, address, size, _):
            from unicorn import x86_const as X
            self.calls.append(("trace", hex(address), len(self.draws), s32(uc.reg_read(X.UC_X86_REG_EAX)),
                               s32(uc.reg_read(X.UC_X86_REG_EDX))))
        for a in addrs:
            self.o.uc.hook_add(UC_HOOK_CODE, on, None, a, a)

    def _on_random(self, uc, address, size, _):
        self.draws.append(uc.reg_read(__import__("unicorn").x86_const.UC_X86_REG_EAX))

    def speech(self, o, r) -> None:
        """The leader of a computer empire says why it attacks: the scene's three draws, logged with the wordings."""
        empire = s32(r["eax"]) & 0xFFFF
        message = o.r8(o.r32(G_PLAYERS_PTR) + empire * REC_PLAYER + PLAN_REASON)
        words = wordings(self.exe_path, message)
        self.calls.append(("sneak_attack_popup", words, empire, message))
        if words:
            rng = Moo2Rng(o.r32(RNG_STATE))
            for n in (3, words, words):
                rng.rnd(n)
                self.draws.append(n)
            o.w32(RNG_STATE, rng.state)

    def _stubs(self, rng: random.Random, fight: str, answers: list) -> None:
        """Replaces screen and sound calls and logs the others."""
        o = self.o
        for a in NOOP:
            o.replace(a, lambda oo, r: None)
        for a, (name, regs, nstack) in LOGGED.items():
            def fn(oo, r, name=name, regs=regs, nstack=nstack):
                self.calls.append((name, *[s32(r[x]) for x in regs],
                                   *[s32(oo.r32(r["esp"] + 4 * (k + 1))) for k in range(nstack)]))
            o.replace(a, fn, ret_pop=4 * nstack)
        o.replace(F_SPEECH, self.speech)
        used = {"n": 0}
        marks: list[int] = []

        def alloc(oo, r):
            if used["n"] >= len(self.blocks):
                raise RuntimeError("out of heap blocks")
            a = self.blocks[used["n"]]
            used["n"] += 1
            oo.write(a, bytes(0x30000))
            return a
        o.replace(F_ALLOC_FIRST, alloc)
        o.replace(F_ALLOC_NEXT, alloc)
        if self.bombard_real:
            self.answers = answers
            o.replace(F_HEAP_MARK, lambda oo, r: marks.append(used["n"]))

            def release(oo, r):
                if marks:
                    used["n"] = marks.pop()
            o.replace(F_HEAP_RELEASE, release)
            o.replace(F_LBX, lambda oo, r: self.dummy)
            o.replace(F_PICTURE, lambda oo, r: r["ebx"] if r["ebx"] >= 0x1000 else self.dummy)

            def planet_name(oo, r):
                oo.w8(G_NAME_BUFFER, 0)
                return G_NAME_BUFFER
            o.replace(F_PLANET_NAME, planet_name)

        def message(oo, r):
            sp = r["esp"]
            self.calls.append(("message", *[oo.r32(sp + 4 * k) for k in range(1, 7)]))
        o.replace(F_MESSAGE, message, ret_pop=0x18)

        def colony_choice(oo, r, first: bool):
            # The human attacker's choice over a beaten colony (the popup, a screen): drawn among the options the
            # situation allows (hypothesis: the popup offers these): -1 leave it, 1 destroy the planet (a stellar
            # converter in orbit), 2 bomb (bombs or biological hits), 3 invade (troops in orbit), 4 mind control
            # (an attacker with the race pick +0x8B8); after a bombing (the second popup) bombing is not offered again.
            sp = r["esp"]
            if first:
                block, colony, bombs, converter = r["eax"], s16(r["ecx"]), s16(oo.r32(sp + 4)), oo.r32(sp + 8) & 0xFF
            else:
                block, colony, bombs, converter = r["edx"], s16(oo.r32(sp + 4)), 0, oo.r32(sp + 12) & 0xFF
            attacker = s16(oo.r16(block))
            troops = s16(oo.r16(block + 0xC))
            mind = oo.r8(oo.r32(0x18FF98) + attacker * 0xEA9 + 0x8B8) if 0 <= attacker < 8 else 0
            options = [-1] + ([1] if converter else []) + ([2] if bombs > 0 and first else []) + \
                ([3] if troops > 0 else []) + ([4] if mind else [])
            choice = rng.choice(options)
            answers.append(("colony_answer", colony, 1 if first else 2, choice))
            self.calls.append(("colony_popup", colony, 1 if first else 2, *options, choice))
            return choice
        o.replace(F_COLONY_POPUP, lambda oo, r: colony_choice(oo, r, True), ret_pop=8)

        def tactical_bombardment(oo, r):
            # Tactical Combat on: ten volleys of the tactical fire routine at the planet (not ported): a drawn
            # result written to the record (+2 flag, +3 bomb hits, +5 flag, +6 biological hits) and to the case.
            rec = r["ebx"]
            bombs = rng.choice((0, 0, 1, 2, 3, 5, 8, 12))
            bio = rng.choice((0, 0, 0, 1, 2))
            f2, f5 = (1 if bombs or bio else 0), (1 if bio else 0)
            oo.w8(rec + 2, f2)
            oo.w16(rec + 3, bombs)
            oo.w8(rec + 5, f5)
            oo.w16(rec + 6, bio)
            answers.append(("tactical_bombardment", oo.r8(rec + 1), f2, bombs, f5, bio))
            self.calls.append(("tactical_bombardment", oo.r8(rec), oo.r8(rec + 1), s16(r["edx"]), bombs, bio))
        if not self.bombard_real:
            o.replace(F_TACTICAL_BOMBARDMENT, tactical_bombardment)
        # The bombing popup applies the bomb and biological hits one by one while it animates them (with draws for
        # the explosions that the remake does not reproduce): the stand-in applies them like 0xDD2F2 (a trampoline
        # calls it with the record in EAX) and then returns the next choice.
        self.popup_answer = lambda r: colony_choice(o, r, False)

        def human(oo, star, player):
            choice = rng.choice(["skip", "side", "side", "colony", "colony"])
            if choice == "side" and s16(oo.r16(G_TARGET_SIDES)) > 0:
                return s16(oo.r16(G_SIDES)), -1
            if choice == "colony" and s16(oo.r16(G_TARGET_COLONIES)) > 0:
                return -1, s16(oo.r16(G_COLONIES))
            return -1, -1
        o.replace(F_HUMAN_TARGET, battle_question(lambda c: self.calls.append(c), human, answers))

        def dragon(oo, r):
            self.calls.append(("dragon_popup", s16(r["eax"]), s16(r["edx"])))
            return 0xFFFFFFFF
        o.replace(F_DRAGON_POPUP, dragon)

        def fleet(oo, ptr, n):
            return [s16(oo.r16(ptr + 2 * k)) for k in range(max(0, s16(n)))]

        def tactical(oo, r):
            res = rng.choice([-2, -1, 1, 2])
            sp = r["esp"]
            fa, fd = fleet(oo, r["eax"], r["edx"]), fleet(oo, r["ebx"], r["ecx"])
            answers.append(("tactical_result", res))
            self.calls.append(("tactical", s32(oo.r32(sp + 4)), s32(oo.r32(sp + 8)), s32(oo.r32(sp + 12)),
                               len(fa), *fa, len(fd), *fd, res))
            return res
        if self.combat is None:
            o.replace(F_TACTICAL, tactical, ret_pop=12)
        else:
            self.combat.attach_stubs()
        if fight == "stub":
            def strategic(oo, r):
                res = rng.choice([-2, -1, 0, 1, 2])
                answers.append(("strategic_result", res))
                self.calls.append(("strategic", res))
                return res
            o.replace(F_STRATEGIC, strategic, ret_pop=0x10)

    def run(self, save: bytes, rng: random.Random, tactical: str, fight: str) -> tuple[bytes, dict]:
        """Runs the search on one save and returns the state after it."""
        o = self.o
        self.st.load(save)
        o.w8(0x191F0D, 0)                       # no nebula pictures (not in a save)
        o.w8(G_GAME_TYPE, 0)
        o.w32(RNG_STATE, struct.unpack_from("<I", save, 0x257)[0])
        if tactical != "save":
            o.w8(G_TACTICAL_OFF, 1 if tactical == "off" else 0)
        settings = [0] * 6
        if self.combat is not None:
            settings = [rng.randrange(2) for _ in range(5)] + [self.initiative]
            for a, v in zip(tactical_setup_ref.SETTINGS, settings):
                o.w8(a, v)
        self.first_setup = None
        self.draws, self.calls, self.cover = [], [], {}
        answers: list = []
        self._stubs(rng, fight, answers)
        seed = o.r32(RNG_STATE)
        o.call(F_DATA_PASS, max_insn=3_000_000_000)    # turn step 5: the AI tables the target choice reads
        self.calls.append(("step", 25))
        o.call(F_SEARCH, max_insn=self.max_insn)
        after = bytearray(save)
        for name, off in TABLE_FILE_OFF.items():
            after[off:off + TABLES[name][1] * TABLES[name][2]] = self.st.read_table(name)
            cnt = TABLES[name][4]
            if cnt:
                after[TABLES[name][5]:TABLES[name][5] + 2] = o.read(cnt, 2)
        off = TAIL_START
        for dest, size in TAIL:
            after[off:off + size] = o.read(self.st.nebula if dest == "nebula" else dest, size)
            off += size
        after[0x257:0x25B] = struct.pack("<I", o.r32(RNG_STATE))
        info = dict(seed=seed, end=o.r32(RNG_STATE), tactical_off=o.r8(G_TACTICAL_OFF), answers=answers,
                    settings=settings, setup=self.first_setup or (self.combat.snap.get("setup") if self.combat else None),
                    draws=list(self.draws), calls=list(self.calls), cover=dict(self.cover))
        return bytes(after), info


# colony building ids (+0x136 + id) that defend a colony (tactical_setup_ref.DEFENCES)
DEFENCES = (40, 8, 41, 27, 26, 47, 42, 28, 23, 24)
MINEFIELD = 3   # and the building of a minefield: 0x3868F strikes the attackers before the battle


def provoke_battles(save: bytes, rng: random.Random, weaken: bool = False, arm: bool = False) -> bytes:
    """Moves warships of every empire to a star with a colony of another empire and sets war between the two. With
    `weaken` the target colony loses defences and ground troops at random and transports of the attacker join; with
    `arm` the moved warships get random weapons of every kind and some colonies a planetary shield."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    n_colonies = struct.unpack_from("<H", b, TABLES["colony"][5])[0]
    so, po, co, plo, sto = (TABLES[k][0] for k in ("ship", "player", "colony", "planet", "star"))
    colonies = [c for c in range(n_colonies) if b[co + c * 0x169] < n_players]
    for p in range(n_players):
        targets = [c for c in colonies if b[co + c * 0x169] != p]
        if not targets:
            continue
        c = rng.choice(targets)
        q = b[co + c * 0x169]
        planet = struct.unpack_from("<h", b, co + c * 0x169 + 2)[0]
        star = b[plo + planet * 0x11 + 2]
        for x, y in ((p, q), (q, p)):
            b[po + x * 0xEA9 + 0x627 + y] = rng.choice((4, 5, 6))
            b[po + x * 0xEA9 + 0x80E + y] = 0
        if weaken:
            cr = co + c * 0x169
            for k in DEFENCES:
                if rng.random() < 0.7:
                    b[cr + 0x136 + k] = 0
            for off in (0x130, 0x132):
                if rng.random() < 0.7:
                    struct.pack_into("<h", b, cr + off, rng.choice((0, 0, 1, 2, 4)))
            if rng.random() < 0.3 and b[cr + 10] > 1:
                b[cr + 10] = rng.randint(1, b[cr + 10])
        if arm and rng.random() < 0.3:
            b[co + c * 0x169 + 0x136 + rng.choice((28, 23, 24))] = 1
        if weaken and rng.random() < 0.15:
            b[po + p * 0xEA9 + 0x8B8] = 1        # the race pick +0x8B8 (mind control)
        for i in range(n_ships):
            r = so + i * 0x81
            kinds = (0, 2) if weaken else (0,)
            if b[r + 0x63] == p and b[r + 0x11] in kinds and b[r + 0x64] < 3 and rng.random() < 0.5:
                b[r + 0x64] = 0
                struct.pack_into("<h", b, r + 0x65, star)
                struct.pack_into("<h", b, r + 0x67, struct.unpack_from("<h", b, sto + star * 0x71 + 0xF)[0])
                struct.pack_into("<h", b, r + 0x69, struct.unpack_from("<h", b, sto + star * 0x71 + 0x11)[0])
                if arm and b[r + 0x11] == 0 and rng.random() < 0.6:
                    for k in range(rng.randint(1, 4)):
                        # every weapon id, bombs (21..24) and biological weapons (25, 26) more often
                        w = rng.randint(1, 0x2D) if rng.random() < 0.6 else rng.randint(21, 26)
                        struct.pack_into("<hBBBHB", b, r + 0x1C + 8 * k, w, (n := rng.randint(1, 6)), n,
                                         15, rng.choice((0, 0, 1, 8, 0x10, 0x20, 0x40, 0x80, 0x100)), rng.randint(1, 12))
                human = b[po + p * 0xEA9 + 0x28] == 0x64
                if weaken and b[r + 0x11] == 0 and rng.random() < (0.4 if human else 0.1):
                    struct.pack_into("<H", b, r + 0x1C, 0x26)   # the planet-destroying weapon in slot 0
                elif weaken and human and b[r + 0x11] == 0 and rng.random() < 0.4:
                    b[r + 0x11] = 2                             # a human transport (the human's invasion)
    if weaken and colonies:
        for i in range(n_ships):     # monsters (sides 10..14) visit a colony now and then
            r = so + i * 0x81
            if 10 <= b[r + 0x63] <= 14 and b[r + 0x64] < 3 and rng.random() < 0.5:
                if rng.random() < 0.3:
                    b[r + 0x63] = 8                   # an Antaran raider instead
                c = rng.choice(colonies)
                planet = struct.unpack_from("<h", b, co + c * 0x169 + 2)[0]
                star = b[plo + planet * 0x11 + 2]
                b[r + 0x64] = 0
                struct.pack_into("<h", b, r + 0x65, star)
                struct.pack_into("<h", b, r + 0x67, struct.unpack_from("<h", b, sto + star * 0x71 + 0xF)[0])
                struct.pack_into("<h", b, r + 0x69, struct.unpack_from("<h", b, sto + star * 0x71 + 0x11)[0])
    return bytes(b)


def monster_guests(runner: Runner, save: bytes, rng: random.Random) -> bytes:
    """One to three monsters of every kind but the guardian, guards or roaming ones, at stars where empires have ships in
    orbit (the original's own designs)."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    n_stars = struct.unpack_from("<H", b, TABLES["star"][5])[0]
    so = TABLES["ship"][0]
    stars = sorted({struct.unpack_from("<h", b, so + i * 0x81 + 0x65)[0] for i in range(n_ships)
                    if b[so + i * 0x81 + 0x63] < n_players and b[so + i * 0x81 + 0x64] == 0} & set(range(1, n_stars)))
    for star in rng.sample(stars, min(len(stars), rng.randint(2, 5))):
        side, roaming = rng.randint(10, 14), rng.random() < 0.5
        for _ in range(rng.choice((1, 1, 2, 3))):
            tactical_setup_ref.add_monster(runner, b, side, roaming, star)
    return bytes(b)


def minefields(save: bytes) -> bytes:
    """Every colony with the minefield building (3) and the mark of its owner at the star, as the building's completion sets it."""
    b = bytearray(save)
    co, plo, sto = (TABLES[k][0] for k in ("colony", "planet", "star"))
    for c in range(struct.unpack_from("<H", b, TABLES["colony"][5])[0]):
        r = co + c * REC_COLONY
        if b[r] < 8 and b[r + 6] == 0:
            b[r + 0x136 + MINEFIELD] = 1
            b[sto + b[plo + struct.unpack_from("<h", b, r + 2)[0] * 0x11 + 2] * REC_STAR + 0x3F] |= 1 << b[r]
    return bytes(b)


HOME_COUNTS = save_offset(0x19117A)     # ships at the extra star by hull class, then the ones built and sent for attacks


def home_fight(save: bytes, rng: random.Random) -> bytes:
    """Sends warships of one or two empires to the extra star (number = star count); the fleet that defends it and
    the ships built for attacks are drawn."""
    b = bytearray(save)
    n_players = struct.unpack_from("<H", b, TABLES["player"][5])[0]
    n_ships = struct.unpack_from("<H", b, TABLES["ship"][5])[0]
    star = struct.unpack_from("<H", b, TABLES["star"][5])[0]
    so, sto = TABLES["ship"][0], TABLES["star"][0]
    strong = rng.random() < 0.5
    for p in rng.sample(range(n_players), min(n_players, rng.choice((1, 1, 2)))):
        for i in range(n_ships):
            r = so + i * 0x81
            if b[r + 0x63] != p or b[r + 0x11] != 0 or b[r + 0x64] >= 3 or rng.random() > (0.9 if strong else 0.5):
                continue
            b[r + 0x64] = 0
            struct.pack_into("<h", b, r + 0x65, star)
            b[r + 0x67:r + 0x6B] = b[sto + star * 0x71 + 0xF:sto + star * 0x71 + 0x13]
            if strong:
                b[r + 0x10] = rng.randint(3, 5)
    for k in range(9):
        home = rng.choice((0, 0, 1) if strong else (0, 1, 2)) if k < 5 else 0
        struct.pack_into("<h", b, HOME_COUNTS + 2 * k, home)
        struct.pack_into("<h", b, HOME_COUNTS + 0x12 + 2 * k, rng.choice((0, 0, 1)) if k < 5 else 0)
        struct.pack_into("<h", b, HOME_COUNTS + 0x24 + 2 * k, 0)
    return bytes(b)


def write_case(out: Path, name: str, before: bytes, after: bytes, info: dict, fight: str, bombard: str,
               combat: str = "drawn") -> None:
    """Writes the files of one case."""
    (out / f"{name}.GAM").write_bytes(before)
    (out / f"{name}.after.GAM").write_bytes(after)
    if info["setup"]:
        (out / f"{name}.state").write_text(info["setup"], encoding="ascii", newline="\n")
    lines = ["# battle search case (original 0xE9D62 in the routine oracle; local data, never commit)",
             f"tactical_off {info['tactical_off']}", f"fight {fight}", f"seed {info['seed']:#010x}",
             f"end {info['end']:#010x}", f"bombard {bombard}", "settings " + " ".join(map(str, info["settings"])),
             f"combat {combat}"]
    lines += [" ".join(str(x) for x in a) for a in info["answers"]]
    lines += [f"draw {n}" for n in info["draws"]]
    lines += ["call " + " ".join(str(x) for x in c) for c in info["calls"]]
    lines += [f"cover {COVER[a]} {n}" for a, n in sorted(info["cover"].items())]
    (out / f"{name}.case").write_text("\n".join(lines) + "\n", encoding="ascii")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--variants", type=int, default=0, help="mutated variants per save (0: the save as it is)")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--tactical", choices=("on", "off", "save"), default="off")
    ap.add_argument("--fight", choices=("real", "stub"), default="real")
    ap.add_argument("--bombard", choices=("drawn", "real"), default="drawn",
                    help="with --tactical on: the bombardment of a beaten colony drawn or by the original's routine")
    ap.add_argument("--combat", choices=("drawn", "real"), default="drawn",
                    help="with --tactical on: a human's battle drawn or fought by the original's routine with AUTO")
    ap.add_argument("--max-insn", type=int, default=4_000_000_000, help="instruction budget of the step")
    ap.add_argument("--provoke", action="store_true", help="also move warships to enemy colonies and set war")
    ap.add_argument("--weaken", action="store_true",
                    help="with --provoke: weaker target colonies and transports of the attacker in orbit")
    ap.add_argument("--arm", action="store_true",
                    help="with --provoke: random weapons of every kind on the moved warships, planetary shields")
    ap.add_argument("--home", action="store_true", help="warships of one or two empires at the extra star")
    ap.add_argument("--monsters", action="store_true", help="monsters at stars with ships of the empires")
    ap.add_argument("--mines", action="store_true", help="a minefield at every colony (#808)")
    ap.add_argument("--initiative", action="store_true", help="with --combat real: the ship initiative option is on")
    ap.add_argument("--trace", default="", help="debug: hex addresses whose calls are logged with the draw count")
    ap.add_argument("--verbose", action="store_true")
    a = ap.parse_args()
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.INFO, format="%(message)s")
    exe = a.exe or default_exe()
    a.out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(a.seed)
    fights = 0
    for sp in a.saves:
        save = sp.read_bytes()
        def new_runner() -> Runner:
            r = Runner(exe, save, a.bombard, a.combat, a.max_insn)
            r.initiative = int(a.initiative)
            return r

        runner = new_runner()
        if a.trace:
            runner.trace([int(x, 16) for x in a.trace.split(",")])
        for k in range(max(1, a.variants + (0 if a.variants else 1))):
            before = save if a.variants == 0 else mutate_fleets(save, rng)
            if a.provoke:
                before = provoke_battles(before, rng, a.weaken, a.arm)
            if a.home:
                before = home_fight(before, rng)
            if a.monsters:
                before = monster_guests(runner, before, rng)
            if a.mines:
                before = minefields(before)
            tag = ("w" if a.weaken else "p") if a.provoke else "h" if a.home else ""
            tag += "c" if a.combat == "real" else ""
            tag += ("m" if a.monsters else "") + ("i" if a.initiative else "")
            tag += ("b" if a.bombard == "real" else "") + ("a" if a.arm else "") + ("n" if a.mines else "")
            name = f"{sp.stem}-{a.tactical}-{a.fight}-{a.seed}{tag}-{k}"
            try:
                after, info = runner.run(before, rng, a.tactical, a.fight)
            except OracleError as e:
                log.warning("%s: the original did not finish: %s", name, e)
                runner = new_runner()          # a stopped run leaves the emulator's stack behind
                if a.trace:
                    runner.trace([int(x, 16) for x in a.trace.split(",")])
                continue
            n_fight = sum(1 for c in info["calls"] if c[0] in ("strategic", "tactical", "tactical_start", "combat_message"))
            fights += n_fight
            write_case(a.out, name, before, after, info, a.fight, "real" if a.combat == "real" else a.bombard, a.combat)
            if a.combat == "real":
                runner = new_runner()      # the side modes outlive a battle (original-bugs.md Q12): zero as at a start
            log.info("%s: %d draws, %d calls (%d battles)", name, len(info["draws"]), len(info["calls"]), n_fight)
    log.info("battles in all cases: %d", fights)
    return 0


if __name__ == "__main__":
    sys.exit(main())
