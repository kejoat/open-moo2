#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Model of the tactical battle with AUTO (issue #187, docs/re/tactical-ai.md): the original's routines written in own
words on a flat memory image (the original's record layouts and global addresses, Ghidra numbering), so every routine
can be compared byte for byte with the original by `oracle/tactical_check.py`.

The memory is a 16 MB image of the emulated machine (`tactical_capture.py`); data addresses are Ghidra VAs and are
moved by DATA_DELTA, pointers stored in memory are linear. Only own names; no game data is stored here.
"""
from __future__ import annotations

import math
import struct

DATA_DELTA = 0x21E000
REC = 0x139                           # combat ship record
STACK = 0x1A                          # missile / fighter stack record
GRID_W, GRID_H = 81, 68               # tactical grid, word array (x * 68 + y)
EMPTY, LEGAL = -1, 2000

# globals (Ghidra VA)
G_COMBAT = 0x18A864                   # pointer to the combat records
G_STACKS = 0x18AB14                   # pointer to the 300 stack records
G_COLONIES = 0x18AB18
G_PLANETS = 0x18B0D4
G_GRID = 0x1849A8
G_COUNT = 0x1918C0                    # s16 number of combat records
G_COLONY = 0x191878                   # s16 colony in the battle (-1 none)
G_ATTACKER = 0x1918AC
G_DEFENDER = 0x19188E
G_ROUND = 0x191890
G_CUR = 0x1918F8                      # current ship
G_RNG = 0x1B1E34

# the atan table of the angle routine: atan(i / 128) in degrees for i = 0..127, with the original's rounding (it scales
# radians by 57 instead of 57.2958; checked against all 128 entries of the original's table)
ATAN_DEG = [int(math.atan(i / 128) * 57 + 0.5) for i in range(128)]


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def tdiv(a: int, b: int) -> int:
    """C division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


class Mem:
    """The memory image. `lin` = linear address; `va` = Ghidra data address (moved by DATA_DELTA). An optional second
    block (`hi_base`, `hi`) holds memory above the image, e.g. the stack of a checked call (out-parameters)."""

    def __init__(self, image: bytes | bytearray, hi_base: int = 0, hi: bytes | bytearray = b'') -> None:
        self.b = bytearray(image)
        self.hi_base, self.hi = hi_base, bytearray(hi)

    def _buf(self, a: int) -> tuple[bytearray, int]:
        if a >= len(self.b) and self.hi_base <= a < self.hi_base + len(self.hi):
            return self.hi, a - self.hi_base
        return self.b, a

    # linear access
    def u8(self, a: int) -> int:
        b, o = self._buf(a)
        return b[o]

    def u16(self, a: int) -> int:
        b, o = self._buf(a)
        return b[o] | b[o + 1] << 8

    def i16(self, a: int) -> int:
        return s16(self.u16(a))

    def u32(self, a: int) -> int:
        b, o = self._buf(a)
        return struct.unpack_from('<I', b, o)[0]

    def w8(self, a: int, v: int) -> None:
        b, o = self._buf(a)
        b[o] = v & 0xFF

    def w16(self, a: int, v: int) -> None:
        b, o = self._buf(a)
        struct.pack_into('<H', b, o, v & 0xFFFF)

    def w32(self, a: int, v: int) -> None:
        b, o = self._buf(a)
        struct.pack_into('<I', b, o, v & 0xFFFFFFFF)

    # globals by Ghidra VA
    def g8(self, va: int) -> int:
        return self.b[va + DATA_DELTA]

    def g16(self, va: int) -> int:
        return self.i16(va + DATA_DELTA)

    def g32(self, va: int) -> int:
        return self.u32(va + DATA_DELTA)

    def p8(self, va: int, v: int) -> None:
        self.w8(va + DATA_DELTA, v)

    def p16(self, va: int, v: int) -> None:
        self.w16(va + DATA_DELTA, v)

    # records
    def rec(self, i: int) -> int:
        return self.g32(G_COMBAT) + s16(i) * REC

    def stack(self, k: int) -> int:
        return self.g32(G_STACKS) + s16(k) * STACK

    def grid(self, x: int, y: int) -> int:
        return self.i16(G_GRID + DATA_DELTA + (x * GRID_H + y) * 2)

    def set_grid(self, x: int, y: int, v: int) -> None:
        self.w16(G_GRID + DATA_DELTA + (x * GRID_H + y) * 2, v)

    def count(self) -> int:
        return self.g16(G_COUNT)


class Tactical:
    """The tactical routines on a memory image."""

    def __init__(self, m: Mem) -> None:
        self.m = m

    # --- geometry ---------------------------------------------------------------------------------------------
    @staticmethod
    def angle(dx: int, dy: int) -> int:
        """0x1384b9: angle of the vector (dx, dy) in degrees 0..359, 0 = +x, 90 = +y, from an atan table of 129 steps."""
        dx, dy = s32(dx), s32(dy)
        if dx == 0:
            return 270 if dy < 0 else (90 if dy > 0 else 0)
        if dy == 0:
            return 180 if dx < 0 else 0
        if dx < 0:
            if dy < 0:
                dx, dy, base = -dx, -dy, 180
            else:
                dx, dy, base = dy, dx, 90
                dy = -dy
        elif dy < 0:
            dx, dy, base = -dy, dx, 270
        else:
            base = 0
        if dx == dy:
            a = 45
        elif dx < dy:
            a = 90 - ATAN_DEG[((dx << 7) & 0xFFFFFFFF) // dy]
        else:
            a = ATAN_DEG[((dy << 7) & 0xFFFFFFFF) // dx]
        a = s16(a + base)
        return 0 if a == 360 else a

    def center_offsets(self, i: int) -> tuple[int, int]:
        """0x49ed1: pixel offset of a ship's centre from its cell corner by hull class (10, 20, 30); the planet slot by
        planet size (30, 40, 60, 70, 80; 60 without a colony)."""
        m = self.m
        i = s16(i)
        if i != 0:
            h = m.u8(m.rec(i) + 0x25)
            v = 10 if h == 0 else 20 if h <= 2 else 30 if h <= 5 else 0
            return v, v
        col = m.g16(G_COLONY)
        if col == -1:
            return 60, 60
        planet = m.i16(m.g32(G_COLONIES) + col * 0x169 + 2)
        size = m.u8(m.g32(G_PLANETS) + planet * 0x11 + 5)
        v = {0: 30, 1: 40, 2: 60, 3: 70, 4: 80}.get(size, 0)
        return v, v

    # --- ship state helpers -------------------------------------------------------------------------------------
    def has_special(self, i: int, sp: int) -> int:
        """0x4b0d3: special bit `sp` installed (+0x4c) and not damaged (+0xb2)."""
        r = self.m.rec(i)
        sp = s16(sp)
        bit = lambda base: (self.m.u8(r + base + (sp >> 3)) >> (sp & 7)) & 1   # noqa: E731
        return 1 if bit(0x4C) == 1 and bit(0xB2) == 0 else 0

    def in_stasis(self, i: int) -> int:
        """0x3e563."""
        return 1 if self.m.u8(self.m.rec(i) + 0x4A) != 0xFF else 0

    def in_black_hole(self, i: int) -> int:
        """0x3e57c."""
        return 1 if self.m.u8(self.m.rec(i) + 0x137) != 0xFF else 0

    def functional(self, i: int) -> int:
        """0x42a27: present, not departed, not in stasis."""
        r = self.m.rec(i)
        return 1 if self.m.u8(r + 0x24) == 0 and self.m.u8(r + 0xB0) == 0 and not self.in_stasis(i) else 0

    def internal_space(self, i: int) -> int:
        """0x36b64: half the drive points + computer + weapon + special + shield system points (16 bits)."""
        m, r = self.m, self.m.rec(i)
        v = tdiv(m.i16(r + 0x100), 2) + m.u16(r + 0x102)
        v += sum(m.u16(r + 0x104 + 2 * k) for k in range(8)) + sum(m.u16(r + 0x124 + 2 * k) for k in range(8))
        return s16(v + m.u16(r + 0x134))

    def shield_strength(self, i: int) -> int:
        """0x494a8: shield points per facing (combat.md 6)."""
        m, r = self.m, self.m.rec(i)
        typ, hull = m.u8(r + 0x26), m.u8(r + 0x25)
        if typ == 0:
            return 0
        k = hull + (1 if hull < 5 else 2)
        level = s16(m.i16(0x1776C1 + DATA_DELTA + typ * 0x3B) * 5)
        v = s32(k * level)
        if m.g16(0x1918CA) != 0 and not self.has_special(i, 13):
            v = 0
        if self.has_special(i, 20):
            v = tdiv(s16(v) * 3, 2)
        return v

    def colony_defences(self) -> int:
        """0x3a142: bits 1, 2, 4, 8 = the colony's four defence bytes (+0x150, +0x151, +0x160, +0x165)."""
        m = self.m
        col = m.g16(G_COLONY)
        if col == -1:
            return 0
        c = m.g32(G_COLONIES) + col * 0x169
        return m.u8(c + 0x150) | m.u8(c + 0x151) << 1 | m.u8(c + 0x160) << 2 | m.u8(c + 0x165) << 3

    def best_armour(self, owner: int) -> int:
        """0x5685f: best armour level a side knows (1..6); side 8..9: 6, 10..14: 0, others 1."""
        m = self.m
        owner = s16(owner)
        if owner < 8:
            best = 1
            p = m.g32(0x18FF98) + owner * 0xEA9
            for k in range(2, 7):
                tech = m.i16(0x17763E + DATA_DELTA + k * 0xF)
                if m.u8(p + tech + 0x117) == 3:
                    best = k
            return best
        return 6 if owner <= 9 else 0 if owner <= 14 else 1

    def total_hits(self, i: int) -> int:
        """0x2bb06: hit points of a record (docs/re/tactical-ai.md 4)."""
        m = self.m
        if s16(i) != 0:
            r = m.rec(i)
            v = s16(self.internal_space(i) + m.u16(r + 0xC2) + m.u16(r + 0xAA) - m.u16(r + 0xC0))
            return s32(v + self.shield_strength(i))
        armour = self.best_armour(m.u8(m.rec(0) + 0x20))
        each = tdiv((m.i16(0x177642 + DATA_DELTA + armour * 0xF) + 100) * 100, 100)
        mask = self.colony_defences()
        return sum(each for k in range(4) if mask & (1 << k))

    def winner(self) -> int:
        """0x4545b: 0 go on, 1 the attacker won, -1 the defender won, 666 nobody left; ends after round 50."""
        m = self.m
        att, dfd = 0, 0
        if m.u8(m.rec(0) + 0x24) != 5 and self.colony_defences():
            dfd = 1
        for i in range(1, m.count()):
            r = m.rec(i)
            if m.u8(r + 0x24) == 5 or m.u8(r + 0xB0):
                continue
            if m.u8(r + 0x20) == m.g16(G_ATTACKER) & 0xFFFF:
                att += 1
            else:
                dfd += 1
        res = 0
        if m.g16(G_ROUND) > 50:
            res = -1 if dfd > 0 else 666
        if att <= 0:
            res = -1 if dfd > 0 else 666
        elif dfd <= 0:
            res = 1
        return res

    # --- bearings and ranges ------------------------------------------------------------------------------------
    def bearing(self, a: int, t: int) -> int:
        """0x32a20: bearing of ship t seen from ship a relative to a's facing, 0..359 (screen y down)."""
        m = self.m
        ra, rt = m.rec(a), m.rec(t)
        oa, ot = self.center_offsets(a)[0], self.center_offsets(t)[0]
        ax, ay = oa + m.u8(ra + 0x21) * 20, oa + m.u8(ra + 0x22) * 20
        tx, ty = ot + m.u8(rt + 0x21) * 20, ot + m.u8(rt + 0x22) * 20
        ang = self.angle(s16(tx - ax), s16(ay - ty))
        f = m.u8(ra + 0x23)
        v = s16(ang - (f * 22 + f // 2))
        return v + 360 if v < 0 else v

    @staticmethod
    def arc_of_bearing(b: int) -> int:
        """0x32ad1: weapon arc bits a bearing lies in (1 front, 2 front wide, 4 back wide, 8 back)."""
        b = s16(b)
        v = 1 if (b <= 60 or b >= 300) else 0
        if b <= 120 or b >= 240:
            v += 2
        if 60 <= b <= 300:
            v += 4
        if 120 <= b <= 240:
            v += 8
        return v

    def facing16(self, x1: int, y1: int, x2: int, y2: int) -> int:
        """0x3f5f1: facing step 0..15 of the direction from cell (x1, y1) to (x2, y2)."""
        a = -self.angle(s16(x2 - x1), s16(y2 - y1))
        if s16(a) < 0:
            a += 360
        t = s16(a << 2) + 45
        q = s16(tdiv(t, 90))
        return q - 16 * tdiv(q, 16) if True else 0

    @staticmethod
    def grid_distance(x1: int, y1: int, x2: int, y2: int) -> int:
        """0x134637: larger axis difference + half the smaller."""
        dx, dy = abs(s16(x2 - x1)), abs(s16(y2 - y1))
        return dx + tdiv(dy, 2) if dx > dy else dy + tdiv(dx, 2)

    def _near(self, i: int) -> tuple[int, int, int, int]:
        """(x, y, low, high): the cell a range is measured from and how far the ship's cells reach below / above it."""
        m, r = self.m, self.m.rec(i)
        off = self.center_offsets(i)[0]
        x, y = m.u8(r + 0x21), m.u8(r + 0x22)
        low = 1 if off > 20 else 0
        high = 1 if off > 10 else 0
        if off > 20:
            x, y = x + 1, y + 1
        return x, y, low, high

    def range_to_ship(self, a: int, t: int) -> int:
        """0x2885a: range band between the nearest cells of two ships."""
        ax, ay, alow, ahigh = self._near(a)
        tx, ty, tlow, thigh = self._near(t)
        x1 = max(ax - alow, tx) if ax > tx else min(ax + ahigh, tx)
        y1 = max(ay - alow, ty) if ay > ty else min(ay + ahigh, ty)
        x2 = max(tx - tlow, x1) if tx > x1 else min(tx + thigh, x1)
        y2 = max(ty - tlow, y1) if ty > y1 else min(ty + thigh, y1)
        return tdiv(s16(self.grid_distance(x1, y1, x2, y2)) + 2, 3)
