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
    """Signed views of 16 and 32 bit values."""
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
        """A memory image with an optional second block for addresses above it."""
        self.b = bytearray(image)
        self.hi_base, self.hi = hi_base, bytearray(hi)

    def _buf(self, a: int) -> tuple[bytearray, int]:
        """The buffer that holds an address, with the offset in it."""
        if a >= len(self.b) and self.hi_base <= a < self.hi_base + len(self.hi):
            return self.hi, a - self.hi_base
        return self.b, a

    # linear access
    def u8(self, a: int) -> int:
        b, o = self._buf(a)
        return b[o]

    def u16(self, a: int) -> int:
        """Reads and writes of the original's memory image."""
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
        """Signed word of the original's data segment."""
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
        """Address of the stack record k."""
        return self.g32(G_STACKS) + s16(k) * STACK

    def grid(self, x: int, y: int) -> int:
        """Ship number on the map cell (x, y)."""
        return self.i16(G_GRID + DATA_DELTA + (x * GRID_H + y) * 2)

    def set_grid(self, x: int, y: int, v: int) -> None:
        self.w16(G_GRID + DATA_DELTA + (x * GRID_H + y) * 2, v)

    def count(self) -> int:
        return self.g16(G_COUNT)


class Tactical:
    """The tactical routines on a memory image."""

    def __init__(self, m: Mem) -> None:
        """The routines of the tactical battle on one memory image."""
        self.m = m
        self._cb = None
        self.orig_calls: dict[int, int] = {}     # routines run as original code (checks only), by address

    @property
    def cb(self):
        """The combat model bound to this image (tactical_play.MemBattle): shots, damage, turn start, point defence."""
        if self._cb is None:
            import tactical_play
            self._cb = tactical_play.MemBattle(self)
        return self._cb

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

    def range_to_xy(self, i: int, px: int, py: int) -> int:
        """0x286e8: range band from ship i (its nearest cell) to the cell of pixel position (px, py)."""
        m, r = self.m, self.m.rec(i)
        ox = tdiv(s16(self.center_offsets(i)[0]), 20)
        oy = ox
        sx, sy = m.u8(r + 0x21), m.u8(r + 0x22)
        tx, ty = tdiv(s16(px), 20), tdiv(s16(py), 20)
        x1 = max(sx - ox, tx) if sx > tx else min(sx + ox, tx)
        y1 = max(sy - oy, ty) if sy > ty else min(sy + oy, ty)
        return tdiv(s16(self.grid_distance(x1, y1, tx, ty)) + 2, 3)

    def range_to_stack(self, i: int, k: int) -> int:
        """0x28836: range band from ship i to stack k."""
        s = self.m.stack(k)
        return self.range_to_xy(i, self.m.i16(s + 9), self.m.i16(s + 0xB))

    def move_cost(self, i: int, x: int, y: int) -> int:
        """0x3f95f: move points of a move to cell (x, y): the rounded-up straight distance plus the turn into the move
        direction (2 points per facing step, 1 with special 18, 0 with special 17)."""
        m, r = self.m, self.m.rec(i)
        f, sx, sy = m.u8(r + 0x23), m.u8(r + 0x21), m.u8(r + 0x22)
        x, y = s16(x), s16(y)
        if x == sx and y == sy:
            return 0
        d2 = s16((x - sx) * (x - sx) + (y - sy) * (y - sy))
        k = d2
        if d2 != 0:
            k = 1
            while k < 81 and not d2 < k * k + 1:
                k += 1
        diff = abs(self.facing16(sx, sy, x, y) - f)
        if diff > 8:
            diff = abs(diff - 16)
        per = 1 if self.has_special(i, 18) else 0 if self.has_special(i, 17) else 2
        return s32(k + per * diff)

    # --- weapons ------------------------------------------------------------------------------------------------
    W_BASE = 0x177803           # weapon table: 0x1c bytes per weapon; +12 kind, +13 reload, +18 flags, +20 / +22 damage

    def w_kind(self, w: int) -> int:
        """Fields of the weapon table in the original's memory."""
        return self.m.g8(self.W_BASE + 12 + s16(w) * 0x1C)

    def w_flags(self, w: int) -> int:
        return self.m.u16(self.W_BASE + 18 + s16(w) * 0x1C + DATA_DELTA)

    def w_dmin(self, w: int) -> int:
        return self.m.g16(self.W_BASE + 20 + s16(w) * 0x1C)

    def w_dmax(self, w: int) -> int:
        return self.m.g16(self.W_BASE + 22 + s16(w) * 0x1C)

    def slot(self, i: int, k: int) -> int:
        """Address of weapon slot k of ship i."""
        return self.m.rec(i) + 0x52 + s16(k) * 0xB

    def weapon_is_on(self, i: int, k: int) -> int:
        """0x4584c: the slot's state byte is 1."""
        return 1 if self.m.u8(self.slot(i, k) + 8) == 1 else 0

    def can_fire_at_stacks(self, weapon: int, mods: int) -> int:
        """0x3a7aa (combat.md 7)."""
        w = s16(weapon)
        if w == 0:
            return 0
        kind = self.w_kind(w)
        if kind == 0:
            return 0 if mods & 2 else 1
        if kind < 4 or kind > 5:
            return 0
        if kind == 4:
            return 1 if w == 0x1F else 0
        return 1 if w in (0x24, 0xD, 0x21) else 0

    def weapon_in_range(self, k: int, i: int, t: int, flag: int, rng: int = 0) -> int:
        """0x39f1d (combat.md 7b)."""
        m, sl = self.m, self.slot(i, k)
        mods, w = m.u16(sl + 4), m.i16(sl)
        r = s16(rng)
        if r == 0:
            r = self.range_to_stack(i, t) if s16(flag) == 1 else self.range_to_ship(i, t)
        if mods & 4:
            r = r * 2
        if mods & 2:
            r = tdiv(s16(r), 2)
        r = s16(r)
        kind = self.w_kind(w)
        if kind == 0:
            return 0 if r > 8 else 1
        if kind in (1, 2, 4):
            if w == 0x13 and r > 8:
                return 0
            if w != 0x28:
                return 1
            return 0 if r > 5 else 1
        if kind == 3:
            ok = 0 if (r > 4 if self.has_special(i, 0x23) else r > 1) else 1
            return 0 if s16(t) != 0 else ok
        if kind == 5:
            reach = {0x27: 4, 0x20: 1, 0x21: 5, 0x22: 5, 0x23: 5, 0x24: 1, 0x25: 5, 0xD: 1, 0x2C: 1, 0x2D: 5}
            if w == 0x26:
                return 1
            return 1 if w in reach and r <= reach[w] else 0
        return 0

    def target_legal(self, weapon: int, mods: int, t: int, flag: int) -> int:
        """0x389e8 (combat.md 7b)."""
        m = self.m
        w = weapon & 0xFFFF
        if s16(flag) == 1:
            r = self.can_fire_at_stacks(w, mods)
            mw = m.i16(m.stack(t))
            if self.w_kind(mw) == 4 and w == 0x21:
                r = 0
            if self.w_kind(mw) == 2:
                return 0
            return r
        rt = m.rec(t)
        kind, flags = self.w_kind(s16(w)), self.w_flags(s16(w))
        orig_owner, owner = m.u8(rt + 0x138), m.u8(rt + 0x20)
        r = 1
        if (self.in_stasis(t) or (flags & 8 and orig_owner >= 8 and orig_owner != 9) or
                (kind == 3 and s16(t) != 0) or w == 0x21):
            r = 0
        elif s16(t) == 0:
            if w == 0x1C:
                r = 0
            if kind == 5 and (w == 0xD or w == 0x20 or 0x22 <= w <= 0x25 or w == 0x27 or w in (0x2C, 0x2D)):
                r = 0
        elif w == 0x1C and owner >= 9:
            r = 0
        if m.u8(rt + 0x136) != 0 and w == 0x25:
            return 0
        return r

    def range_to_hit(self, i: int, band: int) -> int:
        """0x39406: to-hit change of a range band (table 0x175855); special 25 divides the band by 3 first."""
        b = tdiv(s16(band), 3) if self.has_special(i, 25) == 1 else s16(band)
        return self.m.g16(0x175855 + 2 * b)

    def beam_modifiers(self, i: int, band: int, mods: int, weapon: int) -> tuple[int, int]:
        """0x39434: (to-hit change, damage percent) of a beam at a range band (combat.md 4)."""
        band = s16(band)
        if mods & 2:
            band = tdiv(band, 2)
        elif mods & 4:
            band = min(band * 2, 8)
        hit = s16(self.range_to_hit(i, band))
        wflags = self.w_flags(weapon)
        if wflags & 2:
            hit = s16(hit << 1)
        pct = 100
        if self.has_special(i, 15):
            pct += 50
        if not mods & 0x20 and not wflags & 4:
            pct += self.m.g16(0x175867 + 2 * band)
        if mods & 4:
            hit = s16(hit + 25)
            pct -= 50
        elif mods & 2:
            pct += 50
        return hit, s16(pct)

    @staticmethod
    def facing_shield(bearing: int) -> int:
        """0x39de0: shield facing hit for a relative bearing: 0 front, 3, 2 rear, 1."""
        b = s16(bearing)
        if b > 315 or b <= 45:
            return 0
        if b <= 135:
            return 3
        if b <= 225:
            return 2
        return 1

    # --- expected damage (the computer player's estimates) ------------------------------------------------------
    def bearing_xy(self, i: int, px: int, py: int) -> int:
        """0x329a4: bearing of pixel position (px, py) seen from ship i relative to its facing, 0..359."""
        m, r = self.m, self.m.rec(i)
        o = self.center_offsets(i)[0]
        sx, sy = o + m.u8(r + 0x21) * 20, o + m.u8(r + 0x22) * 20
        ang = self.angle(s16(px - sx), s16(sy - py))
        f = m.u8(r + 0x23)
        v = s16(ang - (f * 22 + f // 2))
        return v + 360 if v < 0 else v

    def shield_level(self, typ: int) -> int:
        """Shield level of a shield type."""
        return self.m.g16(0x1776C1 + s16(typ) * 0x3B)

    def best_ship_shield(self, owner: int) -> int:
        """0x5679e: best shield type a side knows (0..5); side 8: 7, side 9: 3, others 0."""
        m = self.m
        owner = s16(owner)
        if owner < 8:
            best = 0
            p = m.g32(0x18FF98) + owner * 0xEA9
            for k in range(1, 6):
                if m.u8(p + m.g16(0x1776A7 + k * 0x3B) + 0x117) == 3:
                    best = k
            return best
        return 7 if owner == 8 else 3 if owner == 9 else 0

    @staticmethod
    def actual_expected_damage(dmin: int, dmax: int, threshold: int, diff: int, shield: int) -> int:
        """0xec0de: damage summed over the 100 rolls of a beam shot (combat.md 4) minus the shield per hit."""
        total = 0
        if dmax <= shield:
            return 0
        span, den = dmax + 1 - dmin, 100 - threshold
        for roll in range(1, 101):
            v = 100 if roll >= 96 else min(roll + diff, 100)
            if v < threshold:
                continue
            if v == 100:
                d = dmax
            elif dmin < dmax:
                d = tdiv((v - threshold) * span, den) + dmin
            else:
                d = dmin
            d -= shield
            if d > 0:
                total += d
        return s32(total)

    def ordnance(self, owner: int) -> int:
        """The ordnance bonus of an owner."""
        return self.m.g16(0x191224 + 2 * (owner & 0xFF))

    def expected_beam_damage(self, a: int, k: int, t: int, units: int, rng: int, is_stack: int) -> int:
        """0x290da: expected damage of a beam or bomb slot (x units) at a ship, the planet slot or a stack."""
        m = self.m
        sl = self.slot(a, k)
        mods, w = m.u16(sl + 4), m.i16(sl)
        t, is_stack = s16(t), s16(is_stack)
        planet = 0
        if is_stack != 0:
            shield = 0
        elif not self.has_special(t, 13) and mods & 0x40:
            shield = 0
        else:
            cx = 0
            if t == 0:
                planet, cx = 1, m.u16(m.rec(0) + 0x27)
            else:
                if m.i16(m.rec(t) + 0x134) > 0:
                    cx = self.shield_level(m.u8(m.rec(t) + 0x26))
                if self.has_special(t, 13):
                    cx += 3
                if self.w_flags(w) & 0x100:
                    cx = 0
                elif mods & 0x40 and (is_stack == 1 or not self.has_special(t, 13)):
                    cx = 0
            shield = s16(cx)
        if self.w_kind(w) == 0:
            hit, pct = self.beam_modifiers(a, rng, mods, w)
            thr = min(40 - hit, 95)
            att = m.i16(m.rec(a) + 0x34)
            if is_stack:
                st = m.stack(t)
                diff = att - s16(self.missile_dcv(m.i16(st), m.u8(m.rec(m.i16(st + 4)) + 0x20)))
            else:
                diff = att - m.i16(m.rec(t) + 0x36)
        else:
            hit, diff, pct, thr = 0, 0, 100, 0
        owner = m.u8(m.rec(a) + 0x20)
        factor = self.ordnance(owner) - 100 + pct
        lo = max(tdiv(self.w_dmin(w) * factor + 50, 100), 1)
        hi = tdiv(self.w_dmax(w) * factor + 50, 100)
        hi = max(hi, lo)
        if planet and self.w_kind(w) == 0:
            lvl = self.best_ship_shield(m.g16(G_DEFENDER))
            lo, hi = tdiv(lo, 2), tdiv(hi, 2)
            if s16(lvl) == 7:
                lo, hi = tdiv(lo, 4), tdiv(hi, 4)
            else:
                lv = self.shield_level(lvl)
                lo, hi = lo - lv, hi - lv
            lo, hi = max(lo, 0), max(hi, 0)
        return s32(self.actual_expected_damage(lo, hi, thr, diff, shield) * s16(units))

    def missile_hits(self, weapon: int, owner: int, mods: int) -> int | None:
        """0x3e095 (combat.md 7)."""
        w = weapon & 0xFFFF
        if 0xE <= w <= 0x11:
            v = (w - 0xD) * 4
        elif 0x12 <= w <= 0x14 or w == 0x28:
            v = 5
        elif 0x1C <= w <= 0x1F:
            k = {0x1C: 6, 0x1D: 10, 0x1E: 8, 0x1F: 4}[w]
            v = tdiv((self.m.g16(0x177642 + self.best_armour(owner) * 0xF) + 100) * k, 200)
        else:
            return None
        if mods & 0x800:
            v *= 2
        return v

    def missile_dcv(self, weapon: int, owner: int) -> int:
        """0x3dfe0: defence of a missile or fighter stack against beams (combat.md 7, the combat model's rule)."""
        return self.cb.missile_dcv(s16(weapon), s16(owner))

    def stack_damage_value(self, w: int, owner: int) -> int:
        """The damage the computer player rates a stack of weapon w with (0x2aed2, 0x29f1b): the weapon's maximum; for
        fighters the maximum of the bomb weapon (28: 100; 29, 30: the bomb weapon of `owner`; 31: its fighter beam)."""
        w = s16(w)
        if self.w_kind(w) != 4:
            return self.w_dmax(w)
        if w == 0x1C:
            return 100
        if w in (0x1D, 0x1E):
            return self.w_dmax(self.m.g16(0x191242 + 2 * (owner & 0xFF)))
        if w == 0x1F:
            return self.w_dmax(self.m.g16(0x191254 + 2 * (owner & 0xFF)))
        return 0

    def will_damage(self, i: int, k: int) -> int:
        """0x2aed2: 1 when stack k can harm ship i: its rated damage (the bomb or beam weapon of the launcher's owner for
        fighters) is above the shield level of i's shield type (0 while i's shield system is down)."""
        m = self.m
        st = m.stack(k)
        d = s16(self.stack_damage_value(m.i16(st), m.u8(m.rec(m.i16(st + 4)) + 0x20)))
        r = m.rec(i)
        sh = s16(self.shield_level(m.u8(r + 0x26))) if m.i16(r + 0x134) > 0 else 0
        return 1 if d > sh else 0

    def stack_target_value(self, a: int, k: int, with_range: int) -> int:
        """0x29f1b: the computer player's value of stack k as a fire target for ship a: the units its slots would kill
        (expected damage at the stack / hit points of one unit, at most the stack's count; a quarter with special 7 on
        a) x the damage per unit above a's shield (fighters rated with the bomb or beam weapon of a's own side), halved
        for missiles; -10000 when not above 0 or when the stack cannot harm its target."""
        m = self.m
        a, k = s16(a), s16(k)
        st = m.stack(k)
        rng = 0
        if s16(with_range) > 0:
            rng = max(s16(self.range_to_xy(a, m.i16(st + 9), m.i16(st + 0xB))), 1)
        total = 0
        for j in range(8):
            total = s32(total + self.expected_slot_damage(a, j, k, 1, rng))
        hits = self.missile_hits(m.i16(st), m.u8(m.rec(m.i16(st + 4)) + 0x20), m.i16(st + 0x11))
        units = s16(tdiv(s16(total), s16(hits)))
        units = min(units, m.i16(st + 0xF))
        w = m.i16(st)
        d = self.stack_damage_value(w, m.u8(m.rec(a) + 0x20))
        if a == 0:
            d = s16(d - m.i16(m.rec(0) + 0x29))
        else:
            d = s16(d - self.shield_level(m.u8(m.rec(a) + 0x26)))
        if self.has_special(a, 7):
            units = tdiv(s16(units), 4)
        v = s16(units * d)
        if self.w_kind(w) != 4:
            v = tdiv(v, 2)
        v = s32(v)
        if v < 1:
            v = -10000
        if not self.will_damage(m.i16(st + 6), k):
            v = -10000
        return v

    def expected_stack_damage(self, t: int, w: int, units: int, mods: int, owner: int) -> int:
        """0x28eae: expected damage of missiles, torpedoes or fighters (x units) at a ship or the planet slot."""
        m = self.m
        t, w, owner = s16(t), s16(w), s16(owner)
        if t != 0:
            r = m.rec(t)
            s = self.shield_level(m.u8(r + 0x26)) if m.i16(r + 0x134) > 0 else 0
            if self.has_special(t, 13):
                s += 3
        else:
            s = m.i16(m.rec(0) + (0x29 if self.colony_defences() else 0x2B))
        s = s16(s)
        if self.w_kind(w) == 4:
            if w == 0x1C:
                d = 100
            elif w in (0x1D, 0x1E):
                d = self.w_dmax(m.g16(0x191242 + 2 * owner))
            elif w == 0x1F:
                d = self.w_dmax(m.g16(0x191254 + 2 * owner))
            else:
                raise NotImplementedError(f'fighter weapon {w} leaves a register undefined in the original')
            v = (tdiv(s16(d) * self.ordnance(owner), 100) - s) * s16(units)
            return s16(v + v) if s16(v + v) > 0 else 0
        d = self.w_dmax(w)
        if mods & 0x4000:
            d = tdiv(s16(d) * 3, 2)
        if mods & 0x200:
            d <<= 2
        d = tdiv(s16(d) * self.ordnance(owner), 100)
        md = m.i16(m.rec(t) + 0x38)
        if owner < 8:
            p = m.g32(0x18FF98) + owner * 0xEA9
            if m.u8(p + 0x1B7) == 3:
                md -= 70
            elif m.u8(p + 0x18B) == 3:
                md -= 40
            elif m.u8(p + 0x1CC) == 3:
                md -= 20
        else:
            md -= 40
        if w == 0x28:
            md = 0
        md = s16(md)
        if md < 0:
            md = 0
        elif mods & 0x400:
            md = tdiv(md, 2)
        if w == 0x14 or (w == 0x28 and not mods & 0x20):
            d = tdiv(s16(d), 2)
        d = s16((d - s) * s16(units))
        d = s16(tdiv((100 - md) * d, 100))
        if m.u8(m.rec(t) + 0x40) == 1:
            d = tdiv(d, 2)
        return d if d > 0 else 0

    def expected_slot_damage(self, a: int, k: int, t: int, is_stack: int, rng: int) -> int:
        """0x289c4: expected damage of slot k of ship a at a target (with rng > 0 only when it is armed, in its arc
        and in range, counting its shots left; rng 0 = all units at range 1)."""
        m = self.m
        a, k, t, is_stack = s16(a), s16(k), s16(t), s16(is_stack)
        sl = self.slot(a, k)
        w, mods, units = m.i16(sl), m.u16(sl + 4), m.u8(sl + 2)
        total = 0
        kind = self.w_kind(w) if w > 0 else 0
        if w > 0 and self.target_legal(w, mods, t, is_stack):
            if s16(rng) != 0:
                b = (self.bearing_xy(a, m.i16(m.stack(t) + 9), m.i16(m.stack(t) + 0xB)) if is_stack
                     else self.bearing(a, t))
                arc = self.arc_of_bearing(b)
                r = s16(rng)
                units = 0
                ammo = m.i16(sl + 6)
                if (self.weapon_is_on(a, k) and m.u8(sl + 3) & arc and
                        ((kind != 2 and ammo != 0) or (kind == 2 and ammo == 0)) and
                        self.weapon_in_range(k, a, t, is_stack, r)):
                    units = m.u8(sl + 9)
            else:
                r = 1
            if s16(units) > 0:
                if kind in (1, 4, 2):
                    total = s16(self.expected_stack_damage(t, w, units, mods, m.u8(m.rec(a) + 0x20)))
                elif kind in (0, 3):
                    total = self.expected_beam_damage(a, k, t, units, r, is_stack)
                elif kind == 5:
                    total = self._expected_special(a, t, w, units, r, is_stack)
        total &= 0xFFFFFFFF
        if self.has_special(t, 7):
            total >>= 2
        if kind in (0, 3):
            total = (total + 99) // 100 & 0xFFFFFFFF
        return s32(total)

    def _expected_special(self, a: int, t: int, w: int, units: int, r: int, is_stack: int) -> int:
        """Expected damage of a special weapon, for the AI's target choice."""
        m = self.m
        avg = tdiv(self.w_dmin(w) + self.w_dmax(w), 2)
        if w == 0x21:
            if not is_stack:
                return 0
            st = m.stack(t)
            pct = tdiv((70 - (r - 1) * 10) * units + 50, 100)
            hits = self.missile_hits(m.i16(st), m.u8(m.rec(m.i16(st + 4)) + 0x20), m.i16(st + 0x11))
            return s32(pct * s16(hits))
        if w in (0x20, 0x25):
            return 1000
        if w == 0x27:
            return 50 if m.i16(m.rec(t) + 0x3B) > 0 else 0
        rt = m.rec(t)
        hull1 = m.u8(rt + 0x25) + 1
        lvl = self.shield_level(m.u8(rt + 0x26))
        if w in (0xD, 0x22):
            return s32(units * avg * hull1)
        if w == 0x24:
            return s32(units * (avg - lvl) * hull1)
        if w == 0x2C:
            return s32(units * (avg - lvl) * hull1 * 4)
        if w in (0x23, 0x26, 0x2D):
            return s32((avg - lvl) * units * 4)
        return 0

    # --- the computer player's targets --------------------------------------------------------------------------
    def being_captured(self, i: int) -> int:
        """0x388ce: bit 4 of the flag bytes at +0x48."""
        return (self.m.u8(self.m.rec(i) + 0x48) >> 4) & 1

    def overkill(self, t: int) -> int:
        """0x293d8: 1 when the stacks flying at t would do more than its hit points (x1.5 for the planet slot)."""
        m = self.m
        t = s16(t)
        total = 0
        for k in range(300):
            st = m.stack(k)
            if m.i16(st + 6) == t and m.i16(st + 4) != t and m.i16(st) > 0:
                owner = m.u8(m.rec(m.i16(st + 4)) + 0x20)
                total += self.expected_stack_damage(t, m.i16(st), m.i16(st + 0xF), m.i16(st + 0x11), owner)
        total = s16(total)
        h = s16(self.total_hits(t))
        if t != 0:
            return 1 if total > h else 0
        return 1 if total > tdiv(h * 3, 2) else 0

    def target_value(self, a: int, t: int, with_range: int) -> int:
        """0x2a239: the computer player's value of ship t as a target for ship a (docs/re/tactical-ai.md 4)."""
        m = self.m
        a, t = s16(a), s16(t)
        h = self.total_hits(t)
        if self.in_stasis(t):
            return -20000
        rng = 0
        if s16(with_range) > 0:
            rng = max(s16(self.range_to_ship(a, t)), 1)
        s_sum = t_sum = 0
        for k in range(8):
            d = self.expected_slot_damage(a, k, t, 0, rng)
            if t != 0 and self.w_kind(m.i16(self.slot(a, k))) == 4:
                d *= 2
            s_sum += d
            if m.u8(m.rec(t) + 0xB0) == 0:
                t_sum += self.expected_slot_damage(t, k, a, 0, 0)
        S, T, H = s16(s_sum), s16(t_sum), s16(h)
        if S == 0:
            return -10000
        v = ((T * S * 3) & 0xFFFFFFFF) // (H & 0xFFFFFFFF)
        v = s32(v)
        if s16(with_range) != 0 and t != 0 and m.i16(m.rec(t) + 0x134) > 0:
            f = self.facing_shield(self.bearing(t, a))
            sh = m.i16(m.rec(t) + 0x29 + 2 * f)
            if S < tdiv(sh, 4):
                v = 1
            elif S < sh:
                v = tdiv(v, 2)
                if v < 2:
                    v = 2
        if t == 0:
            if S > H:
                v += T * 3
        elif S > tdiv(H, 3):
            v += T * 5
        if self.in_black_hole(t):
            v = tdiv(v, 2)
        if self.overkill(t) == 1:
            v -= 1000
        if T == 0:
            v -= 2000
        if self.being_captured(t):
            v -= 5000
        return s32(v)

    def pick_ship_target(self, a: int) -> int:
        """0x2a46a: the enemy ship with the highest target value (no range)."""
        m = self.m
        a = s16(a)
        best, best_v = -1, -5000
        own = m.u8(m.rec(a) + 0x20)
        for c in range(1, m.count()):
            r = m.rec(c)
            if m.u8(r + 0x24) or m.u8(r + 0x20) == own or m.u8(r + 0x40) == 4 or self.in_stasis(c):
                continue
            v = self.target_value(a, c, 0)
            if v > best_v:
                best, best_v = c, v
        return best

    def choose_target(self, a: int) -> int:
        """0x2a4e8: the ship's move target; the planet slot for an attacker without a ship target."""
        m = self.m
        m.w8(m.rec(a) + 0x3F, 0)
        t = self.pick_ship_target(a)
        if t == -1 and m.u8(m.rec(0) + 0x24) == 0 and m.u8(m.rec(a) + 0x20) == m.g16(G_ATTACKER) & 0xFFFF:
            t = 0
        return t

    # --- side modes and retreat ---------------------------------------------------------------------------------
    def dissipator_present(self, side: int) -> int:
        """0x42a61: a present ship of another side has special 37 (blocks retreat)."""
        m = self.m
        r = 0
        for j in range(m.count()):
            rj = m.rec(j)
            if (self.has_special(j, 37) and m.u8(rj + 0xB0) == 0 and m.u8(rj + 0x24) == 0 and
                    m.u8(rj + 0x20) != side & 0xFFFF):
                r = 1
        return r

    def _side_ships(self, side: int):
        """The ships of one side."""
        m = self.m
        for i in range(m.count()):
            r = m.rec(i)
            if m.u8(r + 0x24) == 0 and m.u8(r + 0xB0) == 0 and m.u8(r + 0x20) == side & 0xFFFF:
                yield i

    def beam_strength(self, side: int) -> int:
        """0x2ba5e: unit count of the side's beam slots (and weapon 19)."""
        m = self.m
        v = 0
        for i in self._side_ships(side):
            for k in range(8):
                sl = self.slot(i, k)
                w = m.i16(sl)
                if self.w_kind(w) == 0 or w == 0x13:
                    v += m.u8(sl + 2)
        return s32(v)

    def long_beam_strength(self, side: int) -> int:
        """0x2be25: unit count of the side's long-range beams (weapon flag 4, special 15 or mount 0x20 together with
        special 25), heavy mounts (2) and weapon 19."""
        m = self.m
        v = 0
        for i in self._side_ships(side):
            for k in range(8):
                sl = self.slot(i, k)
                w = m.i16(sl)
                if not (self.w_kind(w) == 0 or w == 0x13):
                    continue
                mods = m.u16(sl + 4)
                long = self.w_flags(w) & 4 or self.has_special(i, 15) or mods & 0x20
                if (long and self.has_special(i, 0x19)) or mods & 2 or w == 0x13:
                    v += m.u8(sl + 2)
        return s32(v)

    STACK_ORDER = (0xE, 0xF, 0x10, 0x11, 0x1D, 0x1E, 0x1F, 0x12, 0x14, 0x26)    # 0x2b191: ordinal -> weapon

    def stack_strength(self, side: int) -> tuple[int, int]:
        """0x2b1fd: (missile strength of a side, the enemy's beam strength left). The side's units by type: slots of
        missiles 14..17 and fighters 29..31 (x 4) with ammunition and of torpedoes 18 and 20, plus its fighter stacks
        29..31 under way. With missiles or fighters (torpedoes alone do not count) the enemy's beam slots that can fire
        at stacks shoot them down in type order (`avg_kills`, at range 2) and the second value sums the units left over
        x the beam's maximum damage, while units of types 0..6 remain; without them it is the enemy's beam strength.
        The strength is the sum over the types of the units left x (maximum damage - the shield level of the enemy's
        best shield; a quarter of the maximum against the best shield type 7)."""
        m = self.m
        side = s16(side)
        enemy = m.g16(G_DEFENDER) if side == m.g16(G_ATTACKER) else m.g16(G_ATTACKER)
        best = s16(self.best_ship_shield(enemy))
        shield = 100 if best == 7 else s16(self.shield_level(best))
        units = [0] * 11
        n = 0
        idx = {0xE: 0, 0xF: 1, 0x10: 2, 0x11: 3, 0x1D: 4, 0x1E: 5, 0x1F: 6}
        for i in range(m.count()):
            r = m.rec(i)
            if m.u8(r + 0x24) or m.u8(r + 0xB0) or m.u8(r + 0x20) != side & 0xFFFF:
                continue
            for k in range(8):
                sl = self.slot(i, k)
                w = m.i16(sl)
                kind = self.w_kind(w)
                c = m.u8(sl + 2)
                if w <= 0 or c == 0 or kind not in (1, 2, 4):
                    continue
                if not ((kind in (1, 4) and m.i16(sl + 6) > 0) or kind == 2):
                    continue
                if w in idx:
                    o = idx[w]
                    units[o] = s16(units[o] + (c * 4 if o >= 4 else c))
                    n = s16(n + c)
                elif w == 0x12:
                    units[7] = s16(units[7] + c)
                elif w == 0x14:
                    units[8] = s16(units[8] + c)
        for k in range(300):
            st = m.stack(k)
            w = m.i16(st)
            if w > 0 and self.w_kind(w) == 4 and m.u8(m.rec(m.i16(st + 4)) + 0x20) == side & 0xFFFF and \
                    w in (0x1D, 0x1E, 0x1F):
                o = idx[w]
                units[o] = s16(units[o] + m.i16(st + 0xF))
                n = s16(n + m.i16(st + 0xF))
        out = 0
        if n < 1:
            out = s16(self.beam_strength(enemy))
        else:
            o = 0
            while units[o] == 0 and o <= 6:
                o += 1
            typ = self.STACK_ORDER[o]
            e = 0
            while e < m.count() and o <= 6:
                r = m.rec(e)
                if not (m.u8(r + 0x24) or m.u8(r + 0xB0) or m.u8(r + 0x20) == side & 0xFFFF):
                    c = 0
                    while c < 8 and o <= 6:
                        sl = self.slot(e, c)
                        w = m.i16(sl)
                        left = [0]
                        if self.can_fire_at_stacks(w, m.i16(sl + 4)) and self.w_kind(w) == 0:
                            left[0] = m.u8(sl + 2)
                            while True:
                                kills = self.avg_kills(e, c, units[o], typ, left, -1)
                                units[o] = s16(units[o] - kills)
                                while units[o] == 0 and o <= 6:
                                    o += 1
                                typ = self.STACK_ORDER[o] if o <= 9 else 0
                                if not (units[o] != 0 and o <= 6 and s16(left[0]) > 0):
                                    break
                        if self.w_kind(w) == 0:
                            out = s16(out + s16(left[0]) * self.w_dmax(w))
                        c += 1
                e += 1
        v = 0
        for o in range(10):
            dmax = s16(self.w_dmax(self.STACK_ORDER[o]))
            if shield == 100:
                d = tdiv(dmax, 4)
            else:
                d = max(dmax - shield, 0)
            v = s32(s16(v) + d * units[o])
        return v, out

    def avg_kills(self, e: int, c: int, n: int, w: int, left: list[int], k: int) -> int:
        """0x2b7cc: how many of n units of stack type w slot c of ship e shoots down (at the range to stack k, or range 2
        for k = -1) with the shots left[0]: to-hit x = 40 - the range penalty + the stack's defence - e's beam attack
        (at most 95); damage per shot = (minimum + maximum) x 5, less the range damage penalty unless the slot is
        long-range; shots per kill = ceil(hits of a unit x 10 / (damage x (100 - x) / 100)), 1 when the damage is above
        it, 1000 for no damage. Kills = shots / shots per kill, at most n (the shots used are taken off left[0], else it
        becomes 0). Torpedoes (kind 2) are never shot down here (0)."""
        m = self.m
        e, c, n, w = s16(e), s16(c), s16(n), s16(w)
        sl = self.slot(e, c)
        sw, smods = m.i16(sl), m.u16(sl + 4)
        if k > -1:
            st = m.stack(k)
            rng = s16(self.range_to_xy(e, m.i16(st + 9), m.i16(st + 0xB)))
        else:
            rng = 2
        enemy = m.g16(G_DEFENDER) if m.u8(m.rec(e) + 0x20) == m.g16(G_ATTACKER) & 0xFFFF else m.g16(G_ATTACKER)
        u = s16(left[0])
        if self.w_kind(w) == 2:
            return 0
        pen = m.g16(0x175855 + 2 * rng)
        x = 40 - pen + s16(self.missile_dcv(w, enemy)) - m.i16(m.rec(e) + 0x34)
        if x >= 95:
            x = 95
        dmg = s16((self.w_dmin(sw) + self.w_dmax(sw)) * 5)
        if not smods & 0x20 and not self.w_flags(sw) & 4 and not self.has_special(e, 0xF):
            p = abs(m.g16(0x175867 + 2 * rng))
            dmg = s16(dmg - tdiv(p * dmg, 100))
        hits = s16(self.missile_hits(w, 0, 0) * 10)
        eff = s16(tdiv(dmg * (100 - s16(x)), 100))
        if eff > hits:
            per = 1
        elif eff == 0:
            per = 1000
        else:
            per = tdiv(hits + eff - 1, eff)
        kills = s16(tdiv(u, s16(per)))
        if kills > n:
            left[0] = s16(u - per * n)
            return n
        left[0] = 0
        return kills

    def retreat_check(self, side: int) -> int:
        """0x2bba1: 1 when an AI player side should retreat (docs/re/tactical-ai.md 6)."""
        m = self.m
        side = s16(side)
        if side >= 8 or m.u8(m.g32(0x18FF98) + side * 0xEA9 + 0x28) == 0x64 or m.g16(0x1918C8) != 1:
            return 0
        if self.dissipator_present(side):
            return 0
        n = m.count()
        h = [0] * n
        own = enemy = 0
        for i in range(n):
            if i == 0 and not self.colony_defences():
                continue
            r = m.rec(i)
            if m.u8(r + 0x24) or m.u8(r + 0xB0):
                continue
            h[i] = s16(self.total_hits(i))
            v = s16(h[i] * 3) if i == 0 else h[i]
            if m.u8(r + 0x20) == side & 0xFFFF:
                own += v
            else:
                enemy += v
        ours = theirs = 0
        for i in range(n):
            ri = m.rec(i)
            if m.u8(ri + 0x24) or m.u8(ri + 0xB0):
                continue
            best, bt = 0, -1
            for j in range(n):
                if j == 0 and not self.colony_defences():
                    continue
                rj = m.rec(j)
                if m.u8(rj + 0x24) or m.u8(rj + 0xB0) or m.u8(rj + 0x20) == m.u8(ri + 0x20):
                    continue
                d = sum(self.expected_slot_damage(i, k, j, 0, 0) for k in range(8))
                if s16(d) > h[j]:
                    d = h[j]
                if s16(d) > s16(best):
                    best, bt = d, j
            if s16(best) > 0:
                h[bt] = s16(h[bt] - s16(best))
                if m.u8(ri + 0x20) == side & 0xFFFF:
                    ours += s16(best)
                else:
                    theirs += s16(best)
        a = 3000000000 if enemy == 0 else tdiv(ours * 100, enemy)
        b = 3000000000 if own == 0 else tdiv(theirs * 100, own)
        return 1 if (b & 0xFFFFFFFF) > (a * 5 & 0xFFFFFFFF) else 0

    def side_mode(self, side: int) -> int:
        """0x2c43a: 0xff retreat; else 0..3 from both sides' missile, long-range beam and beam strength and the mode the
        side had before (bytes at 0x191b4b)."""
        m = self.m
        side = s16(side)
        enemy = m.g16(G_DEFENDER) if side == m.g16(G_ATTACKER) else m.g16(G_ATTACKER)
        if self.retreat_check(side):
            return 0xFF
        ms_own, _ = self.stack_strength(side)
        lr_own = self.long_beam_strength(side)
        ms_enemy, other = self.stack_strength(enemy)
        beam_own = self.beam_strength(side)
        beam_enemy = self.beam_strength(enemy)
        lr_enemy = self.long_beam_strength(enemy)
        prev = m.g8(0x191B4B + side)
        if s16(lr_enemy) + s16(ms_enemy) < s16(ms_own) + s16(lr_own) and prev not in (0, 1):
            if s16(other) <= tdiv(s16(beam_enemy) * 3, 4):
                return 3
            if side == m.g16(G_ATTACKER) and s16(other) > 50:
                return 0
            return 2
        return 1 if s16(beam_own) <= tdiv(s16(beam_enemy) * 3, 2) else 0

    # --- role and fire target -----------------------------------------------------------------------------------
    def role(self, a: int, t: int) -> int:
        """0x2a545: 0 close (wanted range 3), 1 middle (15), 2 far (50) from the expected damage of the slots."""
        m = self.m
        a, t = s16(a), s16(t)
        close = mid = far = 0
        esd = lambda k, r: self.expected_slot_damage(a, k, t, 0, r)   # noqa: E731
        for k in range(8):
            w = m.i16(self.slot(a, k))
            if w == 0:
                continue
            kind = self.w_kind(w)
            if kind == 0:
                r1, r5, r12 = s16(esd(k, 1)), s16(esd(k, 5)), s16(esd(k, 12))
                if r12 > tdiv(r5, 2):
                    far += r12
                elif tdiv(r1, 2) < r5:
                    mid += r5
                else:
                    close += r1
            elif kind == 1:
                if m.g16(G_ROUND) == 1:
                    mid += esd(k, 5)
                else:
                    far += esd(k, 12)
            elif kind == 2:
                if w in (0x14, 0x28):
                    close += esd(k, 1)
                elif w == 0x13:
                    mid += esd(k, 5)
                else:
                    far += esd(k, 12)
            elif kind == 3:
                if t == 0:
                    close += esd(k, 0)
            elif kind == 4:
                close += esd(k, 1)
            elif kind == 5:
                if w in (0x24, 0x2C, 0x20, 0xD, 0x27):
                    close += esd(k, 1)
                elif w in (0x22, 0x2D, 0x25, 0x23):
                    mid += esd(k, 1)
                elif w == 0x26:
                    far += esd(k, 12)
        cur_owner = m.u8(m.rec(m.g16(G_CUR)) + 0x20)
        if m.g8(0x191B4B + cur_owner) in (0, 1):
            close = close << 1
        x = tdiv(s16(close) * 3, 2)
        if s16(far) < x:
            return 1 if s16(mid) >= x else 0
        return 2 if s16(far) >= tdiv(s16(mid) * 3, 2) else 1

    def ship_fire_target(self, a: int, prev: int) -> tuple[int, int]:
        """0x2acf9: (best enemy ship a working, loaded slot can reach, its value with range)."""
        m = self.m
        a, prev = s16(a), s16(prev)
        best, best_v = -1, -5000
        own = m.u8(m.rec(a) + 0x20)
        start = 1 if self.colony_defences() == 0 else 0
        for c in range(start, m.count()):
            rc = m.rec(c)
            if m.u8(rc + 0x24) or m.u8(rc + 0x20) == own or m.u8(rc + 0x40) == 4 or self.in_stasis(c):
                continue
            found = False
            for k in range(8):
                sl = self.slot(a, k)
                w = m.i16(sl)
                if w == 0:
                    continue
                arc = self.arc_of_bearing(self.bearing(a, c))
                kind = self.w_kind(w)
                ammo = m.i16(sl + 6)
                if (self.weapon_is_on(a, k) and m.u8(sl + 9) > 0 and m.u8(sl + 3) & arc and
                        ((kind != 2 and ammo != 0) or (kind == 2 and ammo == 0)) and
                        self.weapon_in_range(k, a, c, 0, 0)):
                    found = True
                    break
            if not found:
                continue
            v = self.target_value(a, c, 1)
            if c == prev and v > 0:
                v = 60000 if v > 6000 else v * 10
            if c == m.g16(0x193540) and v > 0:
                v = 60000 if v > 12000 else v * 5
            if v > best_v:
                best, best_v = c, v
        return best, (-20000 if best == -1 else best_v)

    def stack_fire_target(self, a: int) -> tuple[int, int]:
        """0x2afa9: (best enemy missile or fighter stack, its value: -20000 without one); clears the stack flag +0x3f.
        Only stacks with units, of another side, that can harm ship a and are missiles (kind 1) or fighters (kind 4)."""
        m = self.m
        a = s16(a)
        m.w8(m.rec(a) + 0x3F, 0)
        best, best_v = -1, -5000
        own = m.u8(m.rec(a) + 0x20)
        for k in range(300):
            st = m.stack(k)
            if m.i16(st) > 0 and m.i16(st + 0xF) > 0 and m.u8(m.rec(m.i16(st + 4)) + 0x20) != own and \
                    self.will_damage(a, k) and self.w_kind(m.i16(st)) in (1, 4):
                v = self.stack_target_value(a, k, 1)
                if v > best_v:
                    best, best_v = k, v
        return best, (-20000 if best == -1 else best_v)

    def fire_target(self, a: int, prev: int) -> int:
        """0x2b09e: the fire target of the current slot: a ship or a stack (stack flag +0x3f) by the side mode."""
        m = self.m
        r = m.rec(a)
        mode = m.g8(0x191B4B + m.u8(r + 0x20))
        if mode in (1, 3):
            st, vs = self.ship_fire_target(a, prev)
            mt, vm = self.stack_fire_target(a)
            if tdiv(vm, 2) > vs:
                m.w8(r + 0x3F, 1)
                return mt
            m.w8(r + 0x3F, 0)
            return st
        mt, vm = self.stack_fire_target(a)
        st, vs = self.ship_fire_target(a, -1)
        if tdiv(vs, 2) > vm:
            m.w8(r + 0x3F, 0)
            return st
        m.w8(r + 0x3F, 1)
        return mt

    # --- the grid and legal moves -------------------------------------------------------------------------------
    def flag48(self, i: int, bit: int) -> int:
        """Bits of the flag bytes at +0x48: 0 teleporter used, 1 (0x388a2), 2 (0x3883a), 4 being captured."""
        return (self.m.u8(self.m.rec(i) + 0x48 + (bit >> 3)) >> (bit & 7)) & 1

    def fill_grid(self, ship: int) -> None:
        """0x46cc8: clears the grid and writes the slot numbers of the ships (the moving ship only at its corner cell
        unless scanning or boarding), then the legal moves of the current ship."""
        m = self.m
        ship = s16(ship)
        for x in range(GRID_W):
            for y in range(GRID_H):
                m.set_grid(x, y, EMPTY)
        if m.g16(0x191876) == 1:
            for b in range(m.count()):
                r = m.rec(b)
                if m.u8(r + 0x24):
                    continue
                x, y = m.u8(r + 0x21), m.u8(r + 0x22)
                m.set_grid(x, y, b)
                if b == ship and m.g16(0x1918D4) != 1 and m.g16(0x1918E8) != 1:
                    continue
                if b == 0:
                    n = 6
                    col = m.g16(G_COLONY)
                    if col != -1:
                        planet = m.i16(m.g32(G_COLONIES) + col * 0x169 + 2)
                        size = m.u8(m.g32(G_PLANETS) + planet * 0x11 + 5)
                        n = {0: 3, 1: 4, 2: 6, 3: 7, 4: 8}.get(size, 6)
                    cells = range(n)
                else:
                    h2 = (m.u8(r + 0x25) + 1) // 2
                    cells = range(2) if h2 == 1 else range(3) if 2 <= h2 <= 3 else range(0)
                for dx in cells:
                    for dy in cells:
                        m.set_grid(x + dx, y + dy, b)
        if ship == m.g16(G_CUR):
            self.legal_moves(ship, m.i16(m.rec(ship) + 0x3D), 1)

    def legal_moves(self, ship: int, points: int, flag: int) -> None:
        """0x4752f: marks with 2000 the free cells within `points` in x and y where the ship fits and (flag 1) whose
        move cost it can pay; the teleporter specials allow far cells (range 20) once."""
        m = self.m
        ship, points = s16(ship), s16(points)
        r = m.rec(ship)
        if (self.has_special(ship, 0x21) or self.has_special(ship, 0x16)) and not self.flag48(ship, 0) and points < 20:
            points = 20
        h2 = min((m.u8(r + 0x25) + 1) // 2, 2)
        sx, sy = m.u8(r + 0x21), m.u8(r + 0x22)
        for x in range(GRID_W):
            for y in range(GRID_H):
                if m.grid(x, y) != EMPTY or abs(sx - x) > points or abs(sy - y) > points:
                    continue
                m.set_grid(x, y, LEGAL)
                if h2:
                    n = 2 if h2 == 1 else 3
                    for dx in range(n):
                        for dy in range(n):
                            if x + dx >= GRID_W or y + dy >= GRID_H:
                                m.set_grid(x, y, EMPTY)
                                continue
                            c = m.grid(x + dx, y + dy)
                            if c not in (EMPTY, LEGAL, ship):
                                m.set_grid(x, y, EMPTY)
                if GRID_W - h2 < x or GRID_H - h2 < y:
                    m.set_grid(x, y, EMPTY)
                if m.grid(x, y) == LEGAL and s16(flag) == 1:
                    if s16(self.move_cost(ship, x, y)) > m.i16(r + 0x3D):
                        m.set_grid(x, y, EMPTY)
                    if self.has_special(ship, 0x21) and m.grid(x, y) == EMPTY and not self.flag48(ship, 0):
                        raise NotImplementedError('teleporter cells (0x3b004) are not in the model yet')

    # --- the computer player's move -----------------------------------------------------------------------------
    WANT = {0: 3, 1: 15, 2: 50}

    def move_candidates(self, ship: int, tx: int, ty: int, best: int) -> tuple[list[tuple[int, int]], int]:
        """0x2a77d over the grid: the legal cells whose range to (tx, ty) minus the wanted range of the ship's role is
        the smallest non-negative value (at most 20 ties, starting from `best`)."""
        m = self.m
        want = self.WANT.get(m.u8(m.rec(ship) + 0xB1))
        cells: list[tuple[int, int]] = []
        for x in range(GRID_W):
            for y in range(GRID_H):
                if m.grid(x, y) != LEGAL:
                    continue
                d = s16(self.grid_distance(x, y, tx, ty) - want)
                if d < 0:
                    continue
                if d < best:
                    cells, best = [(x, y)], d
                elif d == best and len(cells) < 20:
                    cells.append((x, y))
        return cells, best

    def ai_move(self, ship: int, target: int) -> int:
        """0x2a9a5: the computer player's move toward its target (docs/re/tactical-ai.md 4); 1 when it moved."""
        m = self.m
        ship, target = s16(ship), s16(target)
        cur = m.g16(G_CUR)
        rc = m.rec(cur)
        moved = 0
        mode = m.g8(0x191B4B + m.u8(rc + 0x20))
        if mode == 0xFF:
            m.w8(rc + 0xB1, 2)
        skip = 0
        if m.u8(rc + 0x3F) == 0 and mode in (2, 3):
            skip = 0 if (m.g16(G_ROUND) == 1 and self.w_kind(m.i16(rc + 0x52)) == 1) else 1
        m.p16(0x1918C2, 0)
        if m.u8(rc + 0x3F) == 1:
            st = m.stack(target)
            tx, ty = tdiv(m.i16(st + 9), 20), tdiv(m.i16(st + 0xB), 20)
        else:
            rt = m.rec(target)
            tx, ty = m.u8(rt + 0x21), m.u8(rt + 0x22)
        if not skip:
            d = self.grid_distance(m.u8(rc + 0x21), m.u8(rc + 0x22), tx, ty)
            want = self.WANT.get(m.u8(rc + 0xB1))
            if want is None:
                raise NotImplementedError('a role byte outside 0..2 leaves a register undefined in the original')
            best = s16(d - want)
            if best > 0:
                cells, best = self.move_candidates(ship, tx, ty, best)
                if cells:
                    k = self.rnd(len(cells)) - 1
                    x, y = cells[k]
                    cost = self.move_cost(cur, x, y)
                    used = s16(self.move_ship(cur, x, y, s16(cost)))
                    if used > 0:
                        moved = 1
                        m.w16(rc + 0x3D, m.i16(rc + 0x3D) - used)
        self.turn_to_face(cur, tx, ty)
        m.p16(0x1918C2, 0)
        return moved

    # --- random numbers and routines that are not in the model yet ----------------------------------------------
    def rnd(self, n: int) -> int:
        """0x1247a0 on the state at 0x1b1e34 (docs/re/rng.md)."""
        n &= 0xFFFFFFFF
        q = 0xFFFFFFFF // n
        limit = q * n
        s = self.m.g32(G_RNG)
        while True:
            s = (s * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
            if s < limit:
                break
        self.m.w32(G_RNG + DATA_DELTA, s)
        return s // q + 1

    orig = None        # callable(va, eax, edx, ebx, ecx, stack) -> eax: the original routine on this memory (checks)

    def _orig(self, va: int, *regs: int, stack: tuple[int, ...] = ()) -> int:
        """Runs a routine that is not modelled as original code, when an emulator is attached."""
        if self.orig is None:
            raise NotImplementedError(f'routine {va:#x} is not in the model yet')
        self.orig_calls[va] = self.orig_calls.get(va, 0) + 1
        r = list(regs) + [0] * (4 - len(regs))
        return self.orig(va, r[0] & 0xFFFFFFFF, r[1] & 0xFFFFFFFF, r[2] & 0xFFFFFFFF, r[3] & 0xFFFFFFFF, stack)

    def move_ship(self, ship: int, x: int, y: int, cost: int) -> int:
        """0x3ee0f (tactical_play.MemBattle.move_ship)."""
        return self.cb.move_ship(ship, x, y)

    def turn_to_face(self, ship: int, x: int, y: int) -> None:
        """0x3fa61 (tactical_play.MemBattle.turn_to_face)."""
        self.cb.turn_to_face(ship, x, y)

    # --- the computer player's ship turn ------------------------------------------------------------------------
    def ai_ship_turn(self) -> None:
        """0x29837: the computer player's turn of the current ship (docs/re/tactical-ai.md 4)."""
        m = self.m
        cur = m.g16(G_CUR)
        if self.in_stasis(cur):
            return
        rc = m.rec(cur)
        if not self.cb.completely_on_screen(cur):      # the view is centred on a ship not fully on screen
            self.cb.snap_view(m.u8(rc + 0x21), m.u8(rc + 0x22))
        owner = m.u8(rc + 0x20)
        if (self.out_of_ammo(cur) or m.g8(0x191B4B + owner) == 0xFF) and m.u8(rc + 0x31) != 0 and \
                not self.dissipator_present(owner) and owner < 8 and m.g16(0x1918C8) == 1:
            m.w8(rc + 0x4B, 1)
            m.w8(rc + 0x47, 0xFF)
        self.stasis_count(owner)
        self.fill_grid(cur)
        toggle = 0
        while True:
            acted = 0
            t = self.choose_target(cur)
            if t == -1:
                toggle = 0
            else:
                m.w8(rc + 0xB1, self.role(cur, t))
                acted = self.ai_move(cur, t)
                if acted:
                    toggle = 0
                else:
                    toggle = 1 - toggle
                    m.p16(0x1918DA, 2)
            if m.u8(rc + 0x24) == 0 and m.u8(rc + 0xB0) == 0:
                for k in range(8):
                    m.w8(self.slot(cur, k) + 8, 0xFF)
                prev = -1
                k = 0
                passes = 0
                while True:
                    passes += 1
                    if passes > 10000:     # the original never leaves the loop (a target that is dead but not removed)
                        raise NotImplementedError('an endless fire loop of a ship turn')
                    sl = self.slot(cur, k)
                    w = m.i16(sl)
                    if (w == 0xD and self.stacks_incoming(cur)) or \
                            (w in (0x24, 0xD) and not self.sphere_safe(cur, k)) or \
                            (w == 0x20 and s16(self.stasis_count(owner)) < 2):
                        tgt = -1
                    else:
                        m.w8(sl + 8, 1)
                        tgt = self.fire_target(cur, prev)
                        if m.u8(rc + 0x3F) == 0:
                            if tgt != -1:
                                prev = tgt
                            bk = s16(self.board_kind(cur, tgt))
                            if bk:
                                self.ai_board(cur, tgt, bk)
                                tgt = self.fire_target(cur, tgt)
                        # (the original computes the beam modifiers of the slot here; the result is not used)
                    if tgt == -1:
                        m.w8(sl + 8, 0xFF)
                        k += 1
                    elif m.u8(rc + 0x3F) == 1:
                        st = m.stack(tgt)
                        acted = self.fire_ship(cur, m.u8(rc + 0x21) * 20, m.u8(rc + 0x22) * 20, tgt,
                                               m.i16(st + 9), m.i16(st + 0xB), 1)
                    else:
                        rt = m.rec(tgt)
                        acted = self.fire_ship(cur, m.u8(rc + 0x21) * 20, m.u8(rc + 0x22) * 20, tgt,
                                               m.u8(rt + 0x21) * 20, m.u8(rt + 0x22) * 20, 0)
                        if owner == 0xB:
                            self._orig(0x29790, tgt)
                    self.stasis_count(owner)
                    if k >= 8 or self.ship_dead(cur):
                        break
                for k in range(8):
                    m.w8(self.slot(cur, k) + 8, 1)
            if not (m.i16(rc + 0x3D) > 0 and (s16(acted) != 0 or toggle != 0)):
                break
        if self.functional(cur):
            for c in range(m.count()):
                bk = s16(self.board_kind(cur, c))
                if bk:
                    self.ai_board(cur, c, bk)
        if self.self_destruct(cur) & 0xFF:
            drive = m.u8(rc + 0x31)
            m.w16(rc + 0x100, 0)
            m.w8(rc + 0x31, 1)
            how = s16(self.ship_dead(cur))
            self.destroy_ship(cur, m.u8(rc + 0x21) * 20, m.u8(rc + 0x22) * 20, how)
            m.w8(rc + 0x31, drive)
            m.w16(0x18A96C + DATA_DELTA + 2 * m.g16(0x1918D8), 0xFFFF)

    # routines of the ship turn that still run as original code in the checks
    def out_of_ammo(self, i: int) -> int:
        return self.cb.out_of_ammo(i)

    def stasis_count(self, side: int) -> int:
        return self.cb.stasis_count(side)

    def stacks_incoming(self, i: int) -> int:
        return self._orig(0x27F26, i) & 0xFF

    def sphere_safe(self, i: int, k: int) -> int:
        return self._orig(0x27F9F, i, k) & 0xFF

    def board_kind(self, a: int, t: int) -> int:
        return self.cb.board_kind(a, t)

    def ai_board(self, a: int, t: int, kind: int) -> None:
        self.cb.ai_board(a, t, kind)

    def fire_ship(self, i: int, x: int, y: int, t: int, tx: int, ty: int, flag: int) -> int:
        return s16(self.cb.fire_ship(i, x, y, t, tx, ty, flag))

    def ship_dead(self, i: int) -> int:
        return self.cb.is_dead(s16(i))

    def self_destruct(self, i: int) -> int:
        return self.cb.self_destruct(i)

    def destroy_ship(self, i: int, x: int, y: int, how: int) -> None:
        self.cb.destroy_ship(s16(i), s16(x), s16(y), s16(how))

    def retarget_missiles_at(self, i: int) -> None:
        self.cb.retarget_missiles_at(i)

    # screen-only routines: run as original code in the checks (they write the click fields and the cloak picture state),
    # nothing in the rules reads what they write
    def screen_fields(self) -> None:
        if self.orig is not None:
            self._orig(0x465D0)

    def cloak_effect(self, i: int, kind: int) -> None:
        """The cloak's sparkle; only the draws matter."""
        if self.orig is not None:
            self._orig(0xACB4A, i, kind)

    # --- a side's turn and the turn order -----------------------------------------------------------------------
    def next_ship(self) -> int:
        """0x455a4: moves the turn order pointer to the next ship that may act; 1 when none is left (or the battle is
        over), 0 after selecting it (current ship, grid, the AUTO flag of its side)."""
        m = self.m
        G_PTR, LIST = 0x1918D8, 0x18A96C + DATA_DELTA
        old_ptr, old_cur = m.g16(G_PTR), m.g16(G_CUR)
        if self.winner() != 0:
            return 1
        planet_ok = 0
        while True:
            ptr = m.g16(G_PTR) + 1
            m.p16(G_PTR, ptr)
            if m.i16(LIST + 2 * ptr) == -10:
                ptr = old_ptr if ptr in (0, 1) else 0
                m.p16(G_PTR, ptr)
            entry = m.i16(LIST + 2 * ptr)
            if entry == 0 and self.colony_defences():
                planet_ok = 1
            if old_ptr == ptr:
                break
            if entry == 0 and not planet_ok:
                continue
            if entry == -1:
                continue
            if m.i16(0x191206 + DATA_DELTA + 2 * m.u8(m.rec(entry) + 0x20)) != 0:
                continue
            if self.functional(entry):
                break
        ptr = m.g16(G_PTR)
        cur = -1 if ptr < 0 else m.i16(LIST + 2 * ptr)
        m.p16(G_CUR, cur)
        if cur < 0:
            res = 1
            m.p16(G_PTR, old_ptr)
            m.p16(G_CUR, old_cur)
        else:
            if m.g16(0x175853) != 0 or (not self.cb.completely_on_screen(cur) and m.g16(0x193578) != 0):
                rc = m.rec(cur)
                self.cb.snap_view(m.u8(rc + 0x21), m.u8(rc + 0x22))
            self.screen_fields()
            self.fill_grid(cur)
            owner = m.u8(m.rec(cur) + 0x20)
            m.p16(0x191900, m.g16(0x18AB10 if owner == m.g16(G_ATTACKER) & 0xFFFF else 0x18AB12))
            if m.g16(0x1918CE) != 0:
                raise NotImplementedError('network battles are not in the model')
            res = 0
        m.p16(0x1918DA, 0)
        return res

    def side_turn(self, side: int, phase: int) -> None:
        """0x42f7f: a side's turn (docs/re/tactical-ai.md 3); only computer-played ships are in the model."""
        m = self.m
        side, phase = s16(side), s16(phase)
        opt = m.g16(0x175853)
        att, dfd = m.g16(G_ATTACKER), m.g16(G_DEFENDER)
        m.p8(0x191B4B + att, self.side_mode(att))
        m.p8(0x191B4B + dfd, self.side_mode(dfd))
        for k in range(15):
            m.p16(0x191206 + 2 * k, 0)

        def takes_part(i: int) -> bool:
            return (phase == 0 or bool(self.has_special(i, 0x22))) and (opt != 0 or m.u8(m.rec(i) + 0x20) == side & 0xFFFF)
        for i in range(m.count()):
            r = m.rec(i)
            if m.u8(r + 0x24) == 0 and m.u8(r + 0xB0) == 0 and not self.in_stasis(i) and takes_part(i):
                self.cb.turn_start(i)                   # turn start (combat.md 6)
        LIST = 0x18A96C + DATA_DELTA
        n = dep = 0
        for i in range(m.count()):
            r = m.rec(i)
            if m.u8(r + 0x24) == 0 and not self.in_stasis(i) and takes_part(i):
                if m.u8(r + 0xB0) == 0:
                    m.w16(LIST + 2 * n, i)
                else:
                    dep += 1
                    m.w16(LIST + 2 * n, -1)
                n += 1
        if n == dep:
            return
        if opt != 0:
            raise NotImplementedError('the ship initiative option sorts the list (not in the model)')
        m.w16(LIST + 2 * n, -10)
        for j in range(n + 1, 0xD2):
            m.w16(LIST + 2 * j, -1)
        m.p16(0x1918D8, -1)
        m.p16(0x193578, 1)
        res = self.next_ship()
        if res != 1:
            m.p16(0x1918D4, 0)
            m.p16(0x1918E8, 0)
            for i in range(1, m.count()):
                r = m.rec(i)
                if m.u8(r + 0x31) == 0 and m.u8(r + 0x24) == 0 and not self.in_stasis(i):
                    self.cb.rotate(i, (m.u8(r + 0x23) + 2) % 16, (m.u8(r + 0x21) - m.g16(0x1918F0)) * 20,
                                   (m.u8(r + 0x22) - m.g16(0x1918F2)) * 20)
            m.p16(0x193578, 0)
            while m.i16(LIST + 2 * m.g16(0x1918D8)) >= 0 and res == 0:
                cur = m.g16(G_CUR)
                rc = m.rec(cur)
                m.p16(0x19194C, 0)
                owner = m.u8(rc + 0x20)
                human = owner < 8 and m.u8(m.g32(0x18FF98) + owner * 0xEA9 + 0x28) == 0x64
                computer = (not human or m.g16(0x191900) == 1) and m.g16(0x1918C6) == 0
                if not computer:
                    raise NotImplementedError('a human ship without AUTO waits for orders (#184)')
                if m.g16(0x1918CE) != 0:
                    raise NotImplementedError('network battles are not in the model')
                self.ai_ship_turn()
                if m.g16(0x19194C) != 0:
                    self.screen_fields()
                    self.fill_grid(m.g16(G_CUR))
                m.w16(LIST + 2 * m.g16(0x1918D8), 0xFFFF)
                res = self.next_ship()
            for i in range(m.count()):
                r = m.rec(i)
                if m.u8(r + 0x24) == 0 and m.u8(r + 0xB0) == 0 and not self.in_stasis(i) and \
                        (opt != 0 or m.u8(r + 0x20) == side & 0xFFFF):
                    m.w16(r + 0x45, 0)
            if phase == 0:
                self.cb.move_stacks(side)               # the side's stacks fly
            for i in range(m.count()):
                r = m.rec(i)
                if m.u8(r + 0x24) or m.u8(r + 0xB0) or self.in_stasis(i) or m.u8(r + 0x20) != side & 0xFFFF:
                    continue
                for k in range(8):
                    if m.u8(self.slot(i, k) + 0xA) == 2:
                        m.w8(self.slot(i, k) + 0xA, 1)
                if m.u8(r + 0x40) == 3:
                    self.cloak_effect(i, 1)
                    m.w8(r + 0x40, 1)
                if m.u8(r + 0x40) == 4:
                    m.w8(r + 0x41, m.u8(r + 0x41) - 1)
                    if m.u8(r + 0x41) == 0:
                        self.cloak_effect(i, 5)
                        self.cloak_effect(i, 1)
                        m.w8(r + 0x40, 1)
                if m.u8(r + 0x40) == 7:
                    self.cloak_effect(i, 4)
                    m.w8(r + 0x40, 4)
                    for k in range(300):
                        st = m.stack(k)
                        if m.i16(st) > 0 and m.i16(st + 6) == i and m.i16(st + 4) != i:
                            self.cb.retarget_real(k)
                m.w8(r + 0xB1, self.cb.max_defence_range(i))

    def end_of_round(self) -> None:
        """0x4a575: shields recharge (0x4a790), repairs (0x4cfe7), and every 10th round the
        planet slot's fighter slots (weapon kind 4) get ammunition 1 while the slot is present."""
        m = self.m
        self.cb.recharge_shields()
        self.cb.repair_all()
        r0 = m.rec(0)
        if m.u8(r0 + 0x24) == 0 and m.g16(G_ROUND) % 10 == 0:
            for k in range(8):
                if self.w_kind(m.i16(self.slot(0, k))) == 4:
                    m.w16(self.slot(0, k) + 6, 1)

    # --- the round loop -----------------------------------------------------------------------------------------
    def play(self, max_rounds: int = 100) -> tuple[int, int]:
        """The round loop of the combat routine 0x47939 (0x48afe..0x48d1d, default branch) with AUTO for both sides
        (docs/re/tactical-ai.md 2). Returns (result, rounds)."""
        m = self.m
        if m.g16(0x175853) != 0:
            raise NotImplementedError('the ship initiative option is not in the model')
        m.p16(0x18AB10, 1)
        m.p16(0x18AB12, 1)
        att, dfd = m.g16(G_ATTACKER), m.g16(G_DEFENDER)
        first, second = (dfd, att) if dfd == 8 else (att, dfd)
        result = rounds = 0
        while result == 0 and rounds < max_rounds:
            for i in range(m.count()):
                if i == 0 and m.g16(G_COLONY) == -1:
                    continue
                r = m.rec(i)
                m.w16(r + 0x3B, self.cb.current_speed(i))        # speed (combat.md 6)
                m.w16(r + 0x34, self.cb.attack_bonus(i))         # beam attack (combat.md 3)
                m.w16(r + 0x36, self.cb.defence_bonus(i, 0))     # beam defence
                m.w16(r + 0x38, self.cb.defence_bonus(i, 1))     # missile defence
            for k in range(300):
                st = m.stack(k)
                if m.i16(st) > 0:
                    if m.u16(st + 0x13) == 0:
                        m.w16(st + 0x13, m.u8(st + 0x16) * 20)
                    m.w8(st + 0x19, 1)
            m.p16(0x193540, -1)
            self.side_turn(first, 0)
            self.winner()
            self.cb.web_turn(second)                              # lasting damage
            if self.winner() == 0:
                m.p16(0x193540, -1)
                self.side_turn(second, 0)
            self.cb.web_turn(first)
            if self.winner() == 0:
                m.p16(0x193540, -1)
                self.side_turn(first, 1)
                self.cb.vortex_turn(first)                        # vortex step
            if self.winner() == 0:
                m.p16(0x193540, -1)
                self.side_turn(second, 1)
                self.cb.vortex_turn(second)
            result = self.winner()
            m.p16(G_ROUND, m.g16(G_ROUND) + 1)
            self.end_of_round()
            rounds += 1
        return result, rounds
