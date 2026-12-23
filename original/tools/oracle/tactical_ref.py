# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Reference executor of a played battle (issue #187, docs/re/tactical-ai.md): the original's own code plays the
battle with AUTO for both sides, in Unicorn, from a memory dump of `tactical_capture.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\tactical_ref.py DUMPDIR
        [--rec REC.txt --from I --to J] [--rounds N] [--log] [--out FILE.json]

The dump is mapped 1:1 (DOSBox linear addresses), so the code runs at Ghidra VA + 0x224000 and its relocated data
references stay valid. Only the round loop of the combat routine (0x48afe..0x48d1d, a dozen calls) is written here in
Python; every routine it calls runs as original code. Replaced by no-ops: the screen drawing, page flips, frame
updates, the input poll (nothing pressed), the AUTO toggle (AUTO stays on), sounds, picture reloads, the mouse
picture set-up, the beam effect 0xa8197 at a ship. At a missile or fighter stack the beam effect runs for real: it takes
the units hit off the stack (it saves and restores the random state, so its own draws are not listed).
Result: the draws of the main random stream (n and caller) in order, the battle result and the random state at the
end. With `--rec` the draws are compared with the main stream of a recording (turn_seq_mainstream.py) between the
indices --from and --to; exit 1 on a difference. Verified 2026-12-17: the recorded AUTO battle of two frigates against
one (tacA) is reproduced draw for draw (76 main-stream draws, same end state). The dump is the player's game: keep
dumps and outputs under local/.
"""
from __future__ import annotations

import argparse
import bisect
import csv
import json
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle.check_ai_colonies import SEGMENT_OPS  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn import x86_const as X  # noqa: E402

DC, DD = 0x224000, 0x21E000          # Ghidra VA -> DOSBox linear: code, data
RND = 0x1247A0
BEAM_EFFECT, BEAM_EFFECT_END = 0xA8197, 0xA902A      # its draws are taken back at its end
COMBAT_PTR, MISSILE_PTR, REC = 0x18A864, 0x18AB14, 0x139
# routines replaced by no-ops (Ghidra VA: role); none of them draws from the main random stream or changes a record.
# The beam effect is not one of them (see skip_ship_beams), nor is the screen rebuild 0x2C601: it fills the move grid
# again. What the rebuild draws is in REBUILD_DRAWS: Ghidra VA -> bytes of stack arguments.
NOOP = {
    0x2F4EE: 'combat screen draw', 0x2C6BA: 'full combat screen redraw', 0x2C555: 'screen refresh',
    0x2E2CD: 'weapon list panel', 0x3459E: 'systems panel', 0x1077D: 'page toggle',
    0x124D41: 'page off', 0xFE8BE: 'frame update', 0x1191CA: 'redraw callback', 0x112399: 'play a sound',
    0x147D7: 'play a sound effect', 0xADCFF: 'engine sound start', 0xADD24: 'engine sound end',
    0x12A478: 'picture draw (only the header of a picture is loaded)', 0x46F42: 'mouse pictures', 0x29616: 'AUTO toggle (no input: AUTO stays on)',
    0x249F9: 'text copy from the LBX files (shown only)', 0xA62E0: 'text box set-up (boarding result)',
    0xA5EBF: 'text box (boarding result)', 0xA94A1: 'damage numbers drawn until done', 0xA9223: 'damage numbers drawn', 0x1171AB: 'input poll (nothing pressed)', 0x12C2A0: 'frame timer start', 0x12C2C6: 'frame timer wait',
    0x12B79D: 'palette from a picture', 0x131F7B: 'palette refresh (waits for the display retrace)',
    0x30062: 'one combat record drawn', 0x32B26: 'one ship drawn into a bitmap', 0x12F578: 'picture frame into a bitmap', 0x130098: 'bitmap drawn line by line', 0x1320E9: 'colour remap table set',
}


REBUILD_DRAWS = {0x124D7A: 0, 0x2E98D: 0, 0x128EDE: 8, 0x136A2F: 8}
DAMAGE_NUMBERS_DONE = 0xA929A   # "all damage numbers drawn?": with the drawing replaced the queue never empties: answers 1
TIMER_READ = 0x1484CE            # the time of day through DOS: answers 0 (see TacticalRef._timer)
PICTURE_LOAD = 0x127C27          # loads an LBX picture into a buffer: replaced by a header-only stand-in (see below)


def install_dir() -> Path | None:
    """The installed game whose pictures the header stand-in reads (the player's data, local only)."""
    import os
    root = Path(os.environ.get('MOO2_REPO_ROOT') or HERE.parents[2])
    for name in ('1.31-en', '1.31-de', '1.31-fr', '1.31-es'):
        d = root / 'original' / 'install' / name
        if d.is_dir():
            return d
    return None


def labels() -> tuple[list[int], list[str]]:
    """Addresses and names of docs/re/labels.csv."""
    rows = []
    path = HERE.parents[2] / 'docs' / 're' / 'labels.csv'
    for r in csv.DictReader(open(path, encoding='utf8')):
        rows.append((int(r['address'], 16), r['name']))
    rows.sort()
    return [a for a, _ in rows], [n for _, n in rows]


def skip_ship_beams(o, delta: int = 0) -> None:
    """The beam effect returns at once when its target is a ship (a mere drawing that needs the loaded pictures). At a
    stack (4th stack argument) it runs: the routine itself takes the units hit off the stack and removes an empty one."""
    if getattr(o, 'ship_beams_skipped', False):
        return                           # a second hook would return twice
    o.ship_beams_skipped = True

    def at_entry(uc, _addr, _size, _) -> None:
        esp = uc.reg_read(X.UC_X86_REG_ESP)
        if o.r32(esp + 16) & 0xFFFF == 0:
            uc.reg_write(X.UC_X86_REG_EIP, o.r32(esp))
            uc.reg_write(X.UC_X86_REG_ESP, esp + 20)
    o.uc.hook_add(UC_HOOK_CODE, at_entry, None, BEAM_EFFECT + delta, BEAM_EFFECT + delta)


class TacticalRef:
    """A captured battle in the emulator, ready to call the original's routines."""
    max_insn = 400_000_000           # per call: an endless loop of the original stops here

    def __init__(self, dump: Path) -> None:
        self.o = o = Oracle()
        o.map(0, (dump / 'mem.bin').read_bytes())
        for va, n in SEGMENT_OPS:            # the library's sort (the turn order of the initiative option)
            o.write(va + DC, b'\x90' * n)
        self.draws: list[tuple[int, int]] = []
        self.marks: list[tuple] = []
        self.log = False
        o.uc.hook_add(UC_HOOK_CODE, self._on_rnd, None, RND + DC, RND + DC)
        self.main_draws: int | None = None   # length of the list when a beam effect began
        skip_ship_beams(o, DC)
        for va in (BEAM_EFFECT, BEAM_EFFECT_END):
            o.uc.hook_add(UC_HOOK_CODE, self._on_beam, va == BEAM_EFFECT, va + DC, va + DC)
        for va in NOOP:
            o.replace(va + DC, lambda o, r: 0)
        for va, pop in REBUILD_DRAWS.items():
            o.replace(va + DC, lambda o, r: 0, pop)
        self.data = install_dir()
        self._lbx: dict[str, object] = {}
        o.replace(PICTURE_LOAD + DC, self._picture_header)
        o.replace(DAMAGE_NUMBERS_DONE + DC, lambda o, r: 1)
        o.replace(TIMER_READ + DC, self._timer)
        self.timer_callers: dict[int, int] = {}

    def _timer(self, o, r) -> int:
        """Stand-in of the timer read (a DOS call): only the stack drawing routine 0x3dbd1 reads it, to seed the
        generator inside a saved and restored bracket for its jitter draws; the value does not reach the main stream."""
        ret = o.r32(o.uc.reg_read(X.UC_X86_REG_ESP)) - DC
        self.timer_callers[ret] = self.timer_callers.get(ret, 0) + 1
        return 0

    def _on_beam(self, _uc, _addr, _size, begins: bool) -> None:
        """Drops the draws made inside a generator save and restore."""
        if begins:
            self.main_draws = len(self.draws)
        elif self.main_draws is not None:
            del self.draws[self.main_draws:]     # the generator is put back too

    def _on_rnd(self, uc, _addr, _size, _):
        """Records each draw."""
        self.draws.append((uc.reg_read(X.UC_X86_REG_EAX), self.o.r32(uc.reg_read(X.UC_X86_REG_ESP)) - DC))

    def _picture_header(self, o, r) -> int:
        """Stand-in of the picture loader (archive name EAX, entry EDX, buffer EBX): only the 16-byte header of the
        picture (width, height, frame, frame count, ...) is written to the buffer and the buffer returned. The effects
        read the width (radius) and the frame count from it, and the explosion animation of 0xade18 draws from the game's
        random stream once per frame and ship (docs/re/tactical-ai.md 8): without the real frame count the draws differ.
        Without the player's data (or a bad buffer) it returns 0 like a no-op."""
        buf = r['ebx']
        if self.data is None or not 0x1000 <= buf < (16 << 20) - 16:
            return 0
        name = o.read(r['eax'], 16).split(b'\0')[0].decode('ascii', 'replace')
        if name not in self._lbx:
            import lbx
            path = self.data / name
            self._lbx[name] = lbx.parse_lbx(path.read_bytes(), name) if path.is_file() else None
        arc = self._lbx[name]
        k = r['edx'] & 0xFFFF
        if arc is None or k >= len(arc.entries):
            return 0
        o.write(buf, bytes(arc.entries[k][:16]))
        return buf

    # --- memory by Ghidra data address ----------------------------------------------------------------------
    def g16(self, va: int) -> int:
        return struct.unpack('<h', self.o.read(va + DD, 2))[0]

    def s16(self, va: int, v: int) -> None:
        self.o.w16(va + DD, v)

    def record(self, i: int) -> bytes:
        return self.o.read(self.o.r32(COMBAT_PTR + DD) + i * REC, REC)

    def call(self, va: int, **kw) -> int:
        """Calls a routine of the original; on failure with the stack trace."""
        try:
            return self.o.call(va + DC, max_insn=self.max_insn, **kw).eax
        except OracleError as e:
            starts, names = labels()
            esp, trace = self.o.uc.reg_read(X.UC_X86_REG_ESP), []
            for k in range(0, 0x4000, 4):
                try:
                    v = self.o.r32(esp + k) - DC
                except OracleError:
                    break
                if 0x10000 <= v < 0x170000:
                    j = bisect.bisect_right(starts, v) - 1
                    trace.append(f'{v:06x} (after {names[j]})' if j >= 0 else f'{v:06x}')
            raise RuntimeError(f'routine {va:#x}: {e}\n  return addresses on the stack: ' + ', '.join(trace[:20]))

    # --- the round loop of the combat routine (0x48afe..0x48d1d) ---
    def play(self, max_rounds: int = 100, auto: int = 1) -> tuple[int, int]:
        o = self.o
        initiative = self.g16(0x175853) != 0
        self.s16(0x18AB10, auto)         # AUTO for the attacker and the defender
        self.s16(0x18AB12, auto)
        att, dfd = self.g16(0x1918AC), self.g16(0x19188E)
        first, second = (dfd, att) if dfd == 8 else (att, dfd)
        result = rounds = 0
        while result == 0 and rounds < max_rounds:
            for i in range(self.g16(0x1918C0)):
                if i == 0 and self.g16(0x191878) == -1:
                    continue
                rec = o.r32(COMBAT_PTR + DD) + i * REC
                o.w16(rec + 0x3B, self.call(0x4528F, eax=i))
                o.w16(rec + 0x34, self.call(0x366DD, eax=i, edx=0))
                o.w16(rec + 0x36, self.call(0x35D0D, eax=i, edx=0))
                o.w16(rec + 0x38, self.call(0x35D0D, eax=i, edx=1))
            stacks = o.r32(MISSILE_PTR + DD)
            for k in range(300):
                m = stacks + k * 0x1A
                if struct.unpack('<h', o.read(m, 2))[0] > 0:
                    if o.r16(m + 0x13) == 0:
                        o.w16(m + 0x13, o.r8(m + 0x16) * 20)
                    o.w8(m + 0x19, 1)

            def alive() -> bool:
                return self.call(0x4545B) & 0xFFFF == 0
            self.s16(0x193540, -1)
            if initiative:                   # 0x48beb..0x48c35: one turn for the ships of both sides, run as player 0's
                self.side_turn(0, 0)
                self.call(0x4A5CE, eax=first)
                self.call(0x4A5CE, eax=second)
                self.side_turn(0, 1)
            else:
                self.side_turn(first, 0)
                self.call(0x4545B)
                self.call(0x4A5CE, eax=second)
                if alive():
                    self.s16(0x193540, -1)
                    self.side_turn(second, 0)
                    self.call(0x4545B)
                self.call(0x4A5CE, eax=first)
                if alive():
                    self.s16(0x193540, -1)
                    self.side_turn(first, 1)
                    self.call(0x4A4E4, eax=first)
                if alive():
                    self.s16(0x193540, -1)
                    self.side_turn(second, 1)
                    self.call(0x4A4E4, eax=second)
            result = struct.unpack('<h', struct.pack('<H', self.call(0x4545B) & 0xFFFF))[0]
            self.s16(0x191890, self.g16(0x191890) + 1)
            self.call(0x4A575)
            rounds += 1
            self.mark('round', rounds, result)
        return result, rounds

    def side_turn(self, side: int, phase: int) -> None:
        """Lets one side take its turn."""
        self.call(0x42F7F, eax=side, edx=phase)
        self.mark('turn', side, phase)

    def mark(self, *what) -> None:
        """Notes a step with the number of draws so far."""
        self.marks.append((len(self.draws),) + what)
        if self.log:
            print(len(self.draws), *what, self.ships())

    def ships(self) -> str:
        out = []
        for i in range(self.g16(0x1918C0)):
            r = self.record(i)
            out.append(f'{i}:side {r[0x20]} at ({r[0x21]},{r[0x22]}) facing {r[0x23]} removed {r[0x24]}')
        return '; '.join(out)

    def rng(self) -> int:
        return self.o.r32(0x1B1E34 + DD)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('--rounds', type=int, default=100)
    ap.add_argument('--log', action='store_true')
    ap.add_argument('--rec', type=Path, help='recording to compare the main-stream draws with')
    ap.add_argument('--from', dest='lo', type=int, default=0)
    ap.add_argument('--to', dest='hi', type=int, default=1 << 30)
    ap.add_argument('--out', type=Path)
    a = ap.parse_args()
    r = TacticalRef(a.dump)
    r.log = a.log
    start = r.rng()
    result, rounds = r.play(a.rounds)
    print(f'result {result}, rounds {rounds}, main-stream draws {len(r.draws)}, state {start:08x} -> {r.rng():08x}')
    if r.timer_callers:
        print('timer read from ' + ', '.join(f'{k:06x} x{v}' for k, v in sorted(r.timer_callers.items())))
    if a.out:
        a.out.write_text(json.dumps({'start': start, 'end': r.rng(), 'result': result, 'rounds': rounds,
                                     'draws': r.draws, 'marks': r.marks}))
    if a.rec:
        import turn_seq_mainstream as M
        s, draws = M.load(a.rec)
        main_draws, _ = M.split(s, draws)
        rec = [(n, site) for i, n, site, _v in main_draws if a.lo <= i <= a.hi]
        same = rec == [tuple(d) for d in r.draws]
        k = next((j for j, (x, y) in enumerate(zip(rec, r.draws)) if tuple(x) != tuple(y)), min(len(rec), len(r.draws)))
        print(f'recording: {len(rec)} main-stream draws; {"equal" if same else f"first difference at draw {k}"}')
        return 0 if same else 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
