# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Tests of the recorder of whole turns (oracle/turn_steps_ref.py) against the original's own code (#1025): the stand-in
for the question whom to attack does what the routine does, and steps 3 and 46 run when the turn routine calls them.

Synthetic save (empty tables), no game data. Needs Unicorn (oracle venv) and the owner's 1.31 EXE, skips without them.
Run: oracle-venv python -I -m unittest discover original/tools/tests -p test_turn_steps_ref.py
"""
import struct
import sys
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(TOOLS))
import save_layout as layout  # noqa: E402
from turn_seq_steps import STEPS  # noqa: E402

EXE = None
try:
    from unicorn import UC_HOOK_CODE
    from oracle import battle_search_ref as BS
    from oracle import turn_steps_ref as T
    from oracle.check_rnd import default_exe
    EXE = default_exe()
except (ImportError, SystemExit, OSError):
    pass

TURN_END = 0x136B3
SCREEN = (0x124D41, 0x84E9D, 0x124DEC, 0x1077D, 0x8A4C4)    # what the question draws before its window opens
F_WINDOW, F_TREATY_WARNING = 0xC9676, 0xE7B79
STAR_COUNT, STAR, ASKED, SEATED = 36, 3, 2, 5


def empty_save() -> bytes:
    """A save without anything but the counts and a generator state."""
    b = bytearray(208000)
    for name, count in (("star", STAR_COUNT), ("player", 6)):
        struct.pack_into("<H", b, layout.TABLES[name][5], count)
    struct.pack_into("<I", b, layout.STARDATE_OFFSET, 35100)
    struct.pack_into("<I", b, layout.SEED_OFFSET, 1)
    struct.pack_into("<H", b, layout.save_offset(BS.G_PLAYER_NUM), SEATED)
    return bytes(b)


@unittest.skipUnless(EXE and Path(EXE).exists(), "needs unicorn (oracle venv) and the 1.31 install")
class TurnStepsTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.save = empty_save()
        cls.runner = T.TurnRunner(EXE, cls.save)
        cls.out = cls.runner.o.alloc(16)

    def ask(self, real: bool, star: int, colonies: int, sides: int, answer: int) -> tuple:
        """One question, by the routine itself with `answer` as the choice in its window or by the stand-in: side, colony,
        the human at the computer, his flag and the star's visit byte."""
        o = self.runner.o
        self.runner.prepare(self.save)
        o.w16(BS.G_TARGET_COLONIES, colonies)
        o.w16(BS.G_TARGET_SIDES, sides)
        if real:
            o.unreplace(BS.F_HUMAN_TARGET)
            for a in SCREEN:
                o.replace(a, lambda oo, r: 0)
            o.replace(F_WINDOW, lambda oo, r: answer & 0xFFFFFFFF)
            o.replace(F_TREATY_WARNING, lambda oo, r: 1)
        elif answer != -1:
            o.replace(BS.F_HUMAN_TARGET, BS.battle_question(lambda c: None, lambda oo, s, p: (answer, -1)))
        o.w32(self.out, 0x77777777)
        o.call(BS.F_HUMAN_TARGET, eax=star, edx=ASKED, ebx=self.out, ecx=self.out + 2, max_insn=1_000_000)
        return (BS.s16(o.r16(self.out)), BS.s16(o.r16(self.out + 2)), o.r16(BS.G_PLAYER_NUM), o.r8(BS.G_INTERESTING + ASKED),
                o.r8(o.r32(BS.G_STARS) + star * BS.REC_STAR + 0x33))

    def test_question_seats_the_human_it_asks(self):
        want = {(STAR, 1, 0, -1): (-1, -1, ASKED, 1, 1 << ASKED),           # a target, he does not attack
                (STAR, 0, 1, 4): (4, -1, ASKED, 1, 1 << ASKED),             # he attacks a fleet
                (STAR, 0, 0, -1): (-1, -1, SEATED, 0, 0),                   # no target: no question
                (STAR_COUNT, 0, 0, -1): (8, -1, SEATED, 0, 0),              # the extra star needs none
                (STAR_COUNT, 1, 1, -1): (8, -1, SEATED, 0, 0)}
        for case, result in want.items():
            with self.subTest(case=case):
                self.assertEqual(self.ask(True, *case), result, "the original's routine")
                self.assertEqual(self.ask(False, *case), result, "the stand-in")

    def test_seat_is_in_the_image(self):
        self.ask(False, STAR, 1, 0, -1)
        image = self.runner.image(self.save)
        self.assertEqual(struct.unpack_from("<H", image, layout.save_offset(BS.G_PLAYER_NUM))[0], ASKED)

    def test_steps_run_when_the_turn_routine_calls_them(self):
        o = self.runner.o
        self.runner.prepare(self.save)
        for s in STEPS:
            o.replace(s.target, lambda oo, r: 0)
        sites = {s.site: k for k, s in enumerate(STEPS, 1)}
        called: set = set()
        hook = o.uc.hook_add(UC_HOOK_CODE, lambda uc, a, size, _: called.add(sites.get(a)), begin=TURN_END, end=0x13870)
        try:
            for mode, invaders, stopped, suppressed in ((0, 1, 0, 0), (1, 1, 0, 0), (2, 0, 0, 0), (0, 1, 1, 0), (0, 0, 0, 1)):
                with self.subTest(mode=mode, invaders=invaders, stopped=stopped, suppressed=suppressed):
                    for a, v in ((BS.G_GAME_TYPE, mode), (T.G_INVADERS_OPTION, invaders), (T.G_INVADERS_STOPPED, stopped),
                                 (T.G_END_SUPPRESSED, suppressed)):
                        o.w8(a, v)
                    want = {k for k in range(2, 52) if T.step_runs(o, k)}
                    called.clear()
                    o.call(TURN_END, max_insn=1_000_000)
                    self.assertEqual(called - {None, 1}, want)      # step 1 only sets a screen callback
        finally:
            o.uc.hook_del(hook)
            for s in STEPS:
                o.unreplace(s.target)
            o.w8(T.G_END_SUPPRESSED, 0)


if __name__ == "__main__":
    unittest.main()
