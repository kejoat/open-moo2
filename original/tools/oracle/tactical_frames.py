# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""The pictures of a played battle, frame by frame (issue #252, docs/re/tactical-animations.md): the original's own code
draws a flight, a turn, a shot or a launch in Unicorn, from a memory dump of `tactical_capture.py`, and every picture it
would show on the screen is kept.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\tactical_frames.py DUMPDIR OUTDIR
        [--set ADDR=VALUE ...] [--record SLOT:OFFSET:SIZE=VALUE ...] [--pointer X,Y] [--view X,Y] [--png N,N..|all]
        [--as-is] [--before ACTION,ARG,...] [--special NAME,...]
        {move SHIP X Y | turn SHIP X Y | fire SHIP TARGET | stacks SIDE | raid SHIP TARGET MARINES |
         capture SHIP TARGET MARINES | cloak SHIP CHANGE | call ADDR [REG=VALUE ...]}

The dump is mapped as in `tactical_ref.py`, but here the drawing, the page flips and the picture loader run: the
loader is fed from the player's installed data. A "frame" is the off page (640 x 480, one byte per pixel) at the moment
the original copies it to the display, with the palette of that moment. Waits answer at once and are listed (the ticks
the original would wait since the last time mark), sounds are listed with their entry number. OUTDIR gets frames.json
(one entry per frame: hash, ticks, sounds, random state), the chosen frames of the action (counted from 0) as PNG, and
state.txt, the battle before the action in the form of docs/tools/tactical-state.md; the printed `anim` line is a case
for the screen's animation test. `--before`: an action that happens before the state is taken (a launch before the
stacks fly on). `--as-is`: the dump was taken in the middle of a battle (no rebuild, its own pointer). ADDR is a data address as in
labels.csv, values are words. Dumps and outputs hold game data: keep them under local/.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import struct
import sys
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import lbx  # noqa: E402
import tactical_cases as TC  # noqa: E402
import tactical_data  # noqa: E402
from oracle.check_ai_colonies import SEGMENT_OPS  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.tactical_ref import COMBAT_PTR, DC, DD, REC, TIMER_READ, install_dir  # noqa: E402
from unicorn import x86_const as X  # noqa: E402

W, H = 640, 480
POINTER_X, POINTER_Y, VIEWER = 0x1B3A38, 0x1B3A36, 0x19199C
OFF_PAGE, PALETTE, SCREEN_TICK, RNG = 0x1B390C, 0x1B3358, 0x19187A, 0x1B1E34
DISPLAY_COPIES = (0x1255DF, 0x12567F, 0x125814)       # whole, masked and partial copy of the off page to the display
TIME_MARK, TIME_WAIT = 0x12C2A0, 0x12C2C6
PLAY_SOUND, STOP_SOUNDS = 0x147D7, {0x112C96: 'fade', 0x112CD9: 'pitch'}
PALETTE_REFRESH, ARCHIVE_OPEN = 0x131F7B, 0x17C576
COLOUR_OUT = 0x132F27
LOADERS = (0x126CEB, 0x12816C)                        # archive name EAX, entry EDX, buffer EBX -> picture
SILENT = {0x145719: 'pointer', 0x12435C: 'pointer', 0x145850: 'pointer', 0x138C34: 'memory bank of the display',
          0x138C58: 'memory bank of the display', 0xFE8BE: 'music and frame update', 0x138C87: 'display page switch',
          0x1171AB: 'input poll', 0x114177: 'field under the pointer', 0x112399: 'library sound call'}
BOX_INPUT = 0xA644D                                   # waits until a text box is closed
# Parts of the battle's start: the glass of blasts and of the special devices; the cloak.
LOAD_SPECIALS, LOAD_CLOAK = (0x4864A, 0x489CD), (0x48585, 0x485A9)
SPECIAL_FLAGS = {'tractor': 0x4A, 'hole': 0x1A, 'web': 0x16}        # its local switches, from its frame pointer
FIRST_PAGE_DRAW, GLASS_RESTORE, SHIELD_GLASS = 0x12B65C, 0x1320E9, 0x18A950
CLOAK = 0xACB4A
RAID, CAPTURE = 0x37308, 0x37DA8                      # a raid, a boarding to take the ship, with their boxes
DRAW_STATE = {0x1918F6: 1}                            # combat effects on


def png(page: bytes, palette: bytes) -> bytes:
    """A 640 x 480 PNG; the 6 bit colours are widened as DOSBox captures show them (round(v * 255 / 63))."""
    def chunk(kind: bytes, data: bytes) -> bytes:
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    rows = b''.join(b'\0' + page[y * W:(y + 1) * W] for y in range(H))
    plte = bytes((min(v, 63) * 255 + 31) // 63 for v in palette)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 3, 0, 0, 0)) + chunk(b'PLTE', plte)
            + chunk(b'IDAT', zlib.compress(rows, 6)) + chunk(b'IEND', b''))


class FileOracle(Oracle):
    """The emulator with the file calls of DOS (open, close, read, seek) on the player's data, read only."""

    data: Path | None = None
    files: dict[int, list]

    def _on_intr(self, uc, intno, _):
        """Serves the file calls of the program from the player's data."""
        eax, ebx, ecx, edx = (uc.reg_read(r) for r in (X.UC_X86_REG_EAX, X.UC_X86_REG_EBX, X.UC_X86_REG_ECX,
                                                        X.UC_X86_REG_EDX))
        what, handle = (eax >> 8) & 0xFF, ebx & 0xFFFF
        if intno != 0x21 or self.data is None:
            return super()._on_intr(uc, intno, _)
        self.files = getattr(self, 'files', {})
        result = None
        if what == 0x3D:
            name = self.read(edx, 64).split(b'\0')[0].decode('ascii', 'replace').replace('\\', '/').split('/')[-1]
            path = self.data / name
            if path.is_file():
                result = 0x40 + len(self.files)
                self.files[result] = [path.read_bytes(), 0]
        elif what == 0x3E:
            result = 0
        elif what == 0x3F and handle in self.files:
            blob, at = self.files[handle]
            part = blob[at:at + ecx]
            self.write(edx, part)
            self.files[handle][1] += len(part)
            result = len(part)
        elif what == 0x42 and handle in self.files:
            blob, at = self.files[handle]
            offset = struct.unpack('<i', struct.pack('<I', (ecx & 0xFFFF) << 16 | edx & 0xFFFF))[0]
            at = {0: 0, 1: at, 2: len(blob)}[eax & 0xFF] + offset
            self.files[handle][1] = at
            uc.reg_write(X.UC_X86_REG_EDX, at >> 16)
            result = at & 0xFFFF
        elif what == 0x44:                            # a file, not a device
            uc.reg_write(X.UC_X86_REG_EDX, 0)
            result = 0
        else:
            self._error = f'DOS call {eax & 0xFFFF:#x} (handle {handle}) at eip={uc.reg_read(X.UC_X86_REG_EIP):#x}'
            uc.emu_stop()
            return None
        flags = uc.reg_read(X.UC_X86_REG_EFLAGS)
        uc.reg_write(X.UC_X86_REG_EFLAGS, flags | 1 if result is None else flags & ~1)
        uc.reg_write(X.UC_X86_REG_EAX, 2 if result is None else result)
        return None


class Frames:
    """Runs a captured battle in the emulator and records the screen pictures of one action."""
    max_insn = 2_000_000_000

    def __init__(self, dump: Path, data: Path | None = None) -> None:
        self.o = o = FileOracle()
        o.map(0, (dump / 'mem.bin').read_bytes())
        for va, n in SEGMENT_OPS:
            o.write(va + DC, b'\x90' * n)
        self._flat_segments()
        self.data = data or install_dir()
        if self.data is None:
            raise SystemExit('no installed game found (original/install, or MOO2_REPO_ROOT)')
        o.data = self.data
        o.w8(ARCHIVE_OPEN + DD, 0)                    # no archive is open: the handles of the dump are gone
        self.frames: list[dict] = []
        self.pages: list[tuple[bytes, bytes]] = []
        self.waits: list[int] = []
        self.sounds: list[list] = []
        self.loads: list[str] = []
        self._lbx: dict[str, object] = {}
        self._handle = 0
        self.box_closed = False
        for va in DISPLAY_COPIES:
            o.replace(va + DC, self._frame)
        for va in SILENT:
            o.replace(va + DC, lambda o, r: 0)
        for va in LOADERS:
            o.replace(va + DC, self._load)
        o.replace(TIME_MARK + DC, lambda o, r: None)
        o.replace(TIME_WAIT + DC, lambda o, r: self.waits.append(r['eax']))
        o.replace(PLAY_SOUND + DC, self._sound)
        for va, what in STOP_SOUNDS.items():
            o.replace(va + DC, lambda o, r, what=what: self.sounds.append([what, r['eax'], r['edx']]) or 0)
        o.replace(PALETTE_REFRESH + DC, self._palette_taken)
        o.replace(COLOUR_OUT + DC, self._colour_out)
        o.replace(TIMER_READ + DC, lambda o, r: 0)
        o.replace(BOX_INPUT + DC, self._box)
        for va, v in DRAW_STATE.items():
            o.w16(va + DD, v)

    def _flat_segments(self) -> None:
        """Every selector is a flat 4 GB data segment, so the library's `push ds / pop es` and its stored selectors work."""
        uc, n = self.o.uc, 0x2000
        table = self.o.alloc(8 * n)
        self.o.write(table, bytes.fromhex('ffff000000f3cf00') * n)
        self.o.write(table + 16, bytes.fromhex('ffff00000093cf00'))     # the stack segment: the CPU's own level
        uc.reg_write(X.UC_X86_REG_GDTR, (0, table, 8 * n - 1, 0))
        uc.reg_write(X.UC_X86_REG_LDTR, (0x18, table, 8 * n - 1, 0x8200))
        uc.reg_write(X.UC_X86_REG_SS, 0x10)
        for reg in (X.UC_X86_REG_DS, X.UC_X86_REG_ES, X.UC_X86_REG_FS, X.UC_X86_REG_GS):
            uc.reg_write(reg, 0x23)

    def _sound(self, o, r) -> int:
        """Records a sound call."""
        self._handle += 1
        self.sounds.append(['play', r['eax'] & 0xFFFF, r['edx'] & 0xFFFF, self._handle])
        return self._handle

    def _palette_taken(self, o, r) -> None:
        for k in range(256):
            o.w8(PALETTE + DD + 4 * k, 0)

    def _colour_out(self, o, r) -> None:
        """One colour that goes straight to the display: index, red, green, blue."""
        o.write(PALETTE + DD + 4 * (r['eax'] & 0xFF) + 1, bytes(r[k] & 0xFF for k in ('edx', 'ebx', 'ecx')))

    def _load(self, o, r) -> int:
        """Serves an LBX entry from the player's data."""
        name = o.read(r['eax'], 16).split(b'\0')[0].decode('ascii').upper()
        if name not in self._lbx:
            self._lbx[name] = lbx.parse_lbx((self.data / name).read_bytes(), name)
        entry = bytes(self._lbx[name].entries[r['edx'] & 0xFFFF])
        self.loads.append(f"{name}:{r['edx'] & 0xFFFF}")
        at = o.alloc(len(entry) + 64)
        o.write(at, entry)
        return at

    def palette(self) -> bytes:
        """The current palette as RGB triples."""
        p = self.o.read(PALETTE + DD, 1024)
        return b''.join(p[4 * k + 1:4 * k + 4] for k in range(256))

    def _box(self, o, r) -> int:
        """A text box is on the off page: one frame, then it is closed. What follows is the battle's next picture."""
        self._frame(o, r)
        self.box_closed = True
        return 0

    def _frame(self, o, r) -> int:
        """Records one picture of the screen."""
        if self.box_closed:
            return 0
        page = o.read(o.r32(OFF_PAGE + DD), W * H)
        palette = self.palette()
        self.frames.append({'n': len(self.frames), 'tick': self.g16(SCREEN_TICK), 'rng': f'{o.r32(RNG + DD):08x}',
                            'waits': self.waits, 'sounds': self.sounds, 'hash': hashlib.sha1(page).hexdigest()[:12]})
        self.pages.append((page, palette))
        self.waits, self.sounds = [], []
        return 0

    # --- memory by Ghidra data address ---
    def g16(self, va: int) -> int:
        return struct.unpack('<h', self.o.read(va + DD, 2))[0]

    def record(self, slot: int) -> int:
        return self.o.r32(COMBAT_PTR + DD) + slot * REC

    def call(self, va: int, **kw) -> int:
        """Calls a routine of the original; on failure with the stack trace."""
        try:
            return self.o.call(va + DC, max_insn=self.max_insn, **kw).eax
        except OracleError as e:
            esp, trace = self.o.uc.reg_read(X.UC_X86_REG_ESP), []
            for k in range(0, 0x3000, 4):
                try:
                    v = self.o.r32(esp + k) - DC
                except OracleError:
                    break
                if 0x10000 <= v < 0x150000:
                    trace.append(f'{v:06x}')
            raise SystemExit(f'routine {va:#x}: {e}\n  code words on the stack: {" ".join(trace[:24])}')

    def load_specials(self, names: set[str]) -> None:
        """What the battle's start loads only when a ship has such a device: pictures and glass of its effects."""
        uc, frame = self.o.uc, self.o.alloc(0x200)
        palette = self.o.read(PALETTE + DD, 1024)     # the colours of the screen as the battle's start left them
        for name, at in SPECIAL_FLAGS.items():
            self.o.w16(frame + at, int(name in names))
        parts = [(LOAD_SPECIALS, 0)]
        if 'cloak' in names:
            parts.append((LOAD_CLOAK, 1))
        for (start, until), esi in parts:
            self.call(FIRST_PAGE_DRAW)                # any routine: a clean stack and registers
            uc.reg_write(X.UC_X86_REG_EBP, frame)
            uc.reg_write(X.UC_X86_REG_ESI, esi)
            uc.reg_write(X.UC_X86_REG_EDI, int('converter' in names))
            uc.reg_write(X.UC_X86_REG_ESP, self.o.alloc(0x4000) + 0x3F00)
            uc.emu_start(start + DC, until + DC, count=self.max_insn)
            if uc.reg_read(X.UC_X86_REG_EIP) != until + DC:
                raise SystemExit(f'loading {sorted(names)}: stopped at {uc.reg_read(X.UC_X86_REG_EIP) - DC:#x}')
        self.call(GLASS_RESTORE, eax=self.o.r32(SHIELD_GLASS + DD), edx=0)
        self.o.write(PALETTE + DD, palette)

    # --- actions ---
    def rebuild(self) -> None:
        """Every layer of the screen again (a dump of `tactical_capture.py` was taken before the first picture)."""
        self.call(0x2C601)

    def legal_cells(self, ship: int) -> None:
        """Marks the cells the ship may fly to."""
        self.call(0x46CC8, eax=ship)

    def move(self, ship: int, x: int, y: int) -> None:
        self.call(0x3EE0F, eax=ship, edx=x, ebx=y)

    def turn(self, ship: int, x: int, y: int) -> None:
        self.call(0x3FA61, eax=ship, edx=x, ebx=y)

    def fire(self, ship: int, target: int) -> None:
        """Plays a shot of one ship at another."""
        a, t = self.record(ship), self.record(target)
        r8 = self.o.r8
        self.call(0x38B5E, eax=ship, edx=r8(a + 0x21) * 20, ebx=r8(a + 0x22) * 20, ecx=target,
                  stack=(r8(t + 0x21) * 20, r8(t + 0x22) * 20, 0))

    def stacks(self, side: int) -> None:
        """The missiles and fighters of the turn of a side fly on."""
        self.call(0x44EA4, eax=side)

    def raid(self, ship: int, target: int, marines: int) -> None:
        """So many marines of a ship raid another one; the marines were taken off the ship before."""
        count = self.o.alloc(16)
        self.o.w16(count, marines)
        self.call(RAID, eax=ship, edx=target, ebx=count)

    def cloak(self, ship: int, change: int) -> None:
        """A ship gets dark (1) or bright again (2), goes out of sight (4) or comes back dark (5)."""
        self.call(CLOAK, eax=ship, edx=change)

    def capture(self, ship: int, target: int, marines: int) -> None:
        """Plays a capture."""
        t = self.record(target)
        self.call(CAPTURE, eax=ship, edx=target, ebx=marines, ecx=self.o.r8(t + 0x21) * 20,
                  stack=(self.o.r8(t + 0x22) * 20,))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--set', action='append', default=[], metavar='ADDR=VALUE')
    ap.add_argument('--record', action='append', default=[], metavar='SLOT:OFFSET:SIZE=VALUE')
    ap.add_argument('--pointer', default='320,470')
    ap.add_argument('--as-is', action='store_true')
    ap.add_argument('--view', default='', metavar='X,Y', help='the cell in the middle of the view')
    ap.add_argument('--before', default='', metavar='ACTION,ARG,...')
    ap.add_argument('--png', default='')
    ap.add_argument('--special', default='', metavar='NAME,...', help='tractor, hole, web, converter, cloak: a ship of the battle has one')
    ap.add_argument('--data', type=Path)
    ap.add_argument('action', nargs='+')
    a = ap.parse_args()
    f = Frames(a.dump, a.data)
    if not a.as_is:
        px, py = (int(v) for v in a.pointer.split(','))
        f.o.w16(POINTER_X + DD, px)
        f.o.w16(POINTER_Y + DD, py)
    for s in a.set:
        va, v = s.split('=')
        f.o.w16(int(va, 16) + DD, int(v, 0))
    for s in a.record:
        where, v = s.split('=')
        slot, off, size = (int(x, 0) for x in where.split(':'))
        at = f.record(slot) + off
        {1: f.o.w8, 2: f.o.w16, 4: f.o.w32}[size](at, int(v, 0))
    if a.special:
        f.load_specials(set(a.special.split(',')))
    what, args = a.action[0], a.action[1:]
    if a.view:
        f.call(0x49D09, **dict(zip(('eax', 'edx'), (int(v) for v in a.view.split(',')))))
    if not a.as_is:
        f.rebuild()
    if a.before:
        name, *numbers = a.before.split(',')
        getattr(f, name)(*(int(v) for v in numbers))
        f.rebuild()                               # as at the start of the next turn
    if what == 'move':
        f.legal_cells(int(args[0]))
    first = len(f.frames)
    sizes = {k: tactical_data.effect_picture(*v) for k, v in TC.EFFECTS.items()}
    state, _ = TC.state_text(f.o.read, sizes)
    case = f'{what} {" ".join(args)} tick={f.g16(SCREEN_TICK)} viewer={f.g16(VIEWER)} ' \
           f'pointer={f.g16(POINTER_X)},{f.g16(POINTER_Y)}'
    if what == 'call':
        regs = dict(p.split('=') for p in args[1:])
        f.call(int(args[0], 16), **{k: int(v, 0) for k, v in regs.items()})
    else:
        getattr(f, what)(*(int(v) for v in args))
    a.out.mkdir(parents=True, exist_ok=True)
    (a.out / 'state.txt').write_text(state)
    (a.out / 'frames.json').write_text(json.dumps({'first': first, 'frames': f.frames, 'loads': f.loads}, indent=0))
    pages = f.pages[first:]
    chosen = range(len(pages)) if a.png == 'all' else [int(v) for v in a.png.split(',') if v]
    for n in chosen:
        picture = a.out / f'{n:04d}.png'
        picture.write_bytes(png(*pages[n]))
        case += f' frame={n}:{picture.resolve().as_posix()}'
    print(f'anim {(a.out / "state.txt").resolve().as_posix()} {case} frames={len(pages)}')
    print(f'{len(f.frames)} frames ({first} before the action), random state {f.o.r32(RNG + DD):08x}')
    return 0


if __name__ == '__main__':
    sys.exit(main())
