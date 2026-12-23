# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's empire needs (#127): from the ships of every empire and the data pass tables the AI
works out how many warships, transports, spies, colony ships and freight groups it wants.

Inputs not in a save: `ai.player_info` (the data pass, `ai_data.py`) and `strengths` (u16 per ship and empire, 16 bytes
per ship; the original computes them with the ship design routines, which are not ported yet: tracked in #131).
The result is one small table (0x19F234..0x19F4B4 of the running game) kept here as `NeedsMem`.
Checked against the routine oracle by `oracle/check_ai_needs.py`; see docs/re/ai-colonies.md section 6.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
from economy import s16, tdiv  # noqa: E402

BASE = 0x19F234
A_COLONY_SHIPS, A_WANTED_FREIGHT, A_VS_COLONIES = 0x19F234, 0x19F24C, 0x19F254
A_TRANSPORTS, A_SPIES, A_SHIP, A_STRENGTH = 0x19F274, 0x19F284, 0x19F294, 0x19F454
END = 0x19F4B4
HULL_WEIGHT = (1, 2, 3, 5, 8, 13, 0, 0, 0)             # by hull class, summed into the empire's fleet weight
STRENGTH_BIAS = (1, 1, 2, 3, 4)                         # by difficulty: weight of the smallest human-facing strength


class NeedsMem:
    """The needs table: per empire a colony ship record (3 bytes), freight groups wanted (1), strength sums towards
    colonies (u32), transports / need (2), spies / need (2), 0x38-byte fleet record, 12-byte strength record."""

    def __init__(self) -> None:
        """A window of the data segment, addressed with the original's addresses."""
        self.m = bytearray(END - BASE)

    def u8(self, a: int) -> int:
        return self.m[a - BASE]

    def w8(self, a: int, v: int) -> None:
        self.m[a - BASE] = v & 0xFF

    def i32(self, a: int) -> int:
        return struct.unpack_from("<i", self.m, a - BASE)[0]

    def w32(self, a: int, v: int) -> None:
        struct.pack_into("<I", self.m, a - BASE, v & 0xFFFFFFFF)

    def add32(self, a: int, v: int) -> None:
        self.w32(a, self.i32(a) + v)


class AiInfo:
    """Accessors for the 0x3A-byte empire info of the data pass."""

    def __init__(self, data: bytes | bytearray) -> None:
        """Signed word and byte of the per-empire info records."""
        self.d = data

    def s16(self, p: int, off: int) -> int:
        return struct.unpack_from("<h", self.d, p * 0x3A + off)[0]

    def u8(self, p: int, off: int) -> int:
        return self.d[p * 0x3A + off]


def war_level(g: "E.Game", p: int) -> int:
    """Worst treaty class towards a contacted empire: 4 -> 1, 5 -> 2, 6 -> 3."""
    lvl = 0
    for k in range(g.num_players - 1, -1, -1):
        if k != p and g.players.u8(p, 0x584 + k):
            t = g.players.u8(p, 0x627 + k)
            if t == 4 and lvl == 0:
                lvl = 1
            elif t == 5 and lvl < 2:
                lvl = 2
            elif t == 6 and lvl < 3:
                lvl = 3
    return lvl


def mean_ship_strength(g: "E.Game", info: AiInfo, strengths: bytes, ship: int) -> int:
    """Typical strength of the ship against the empires that matter to its owner (u32; the caller keeps 16 bits)."""
    pl = g.players
    owner = g.ships.i8(ship, 0x63)

    def st(k: int) -> int:
        return struct.unpack_from("<H", strengths, ship * 16 + k * 2)[0]

    if info.s16(owner, 0xC) == 0:
        n = tot = 0
        for k in range(g.num_players - 1, -1, -1):
            if k != owner and pl.u8(k, 0x24) == 0 and pl.u8(k, E.P_KIND) == 100:
                n += 1
                tot += st(k)
        return tot // n if n else 0
    n_h = n_a = 0
    sum_h = sum_a = 0
    min_h = min_a = 0xFFFFFFFF
    for k in range(g.num_players - 1, -1, -1):
        if k != owner and pl.u8(k, 0x24) == 0 and info.u8(owner, 0xE + k):
            s = st(k)
            if pl.u8(k, E.P_KIND) == 100:
                sum_h += s
                min_h = min(min_h, s)
                n_h += 1
            else:
                sum_a += s
                min_a = min(min_a, s)
                n_a += 1
    if n_h == 0:
        return sum_a // n_a if n_a else 0
    if n_a == 0:
        return sum_h // n_h
    if min_h <= min_a:
        w = STRENGTH_BIAS[g.difficulty]
        return (min_h * w + min_a) // (w + 1)
    return min_a


def compute_needs(g: "E.Game", info: AiInfo, nm: NeedsMem, p: int) -> None:
    """The needs of one empire from the fleet sums of all empires (one pass, uses the generator)."""
    pl, n = g.players, g.num_players
    b16 = int(pl.u8(p, E.P_KIND) == 1)
    count = sum_tr = max_tr = sum_str = max_str = max_vs = max_sp = max_c8 = max_size = 0
    for k in range(n - 1, -1, -1):
        if k == p:
            continue
        if not ((info.s16(p, 0xC) == 0 and pl.u8(k, E.P_KIND) == 100) or info.u8(p, 0xE + k)):
            continue
        tr = nm.u8(A_TRANSPORTS + 2 * k)
        sum_tr += tr
        count += 1
        max_tr = max(max_tr, tr)
        st = nm.i32(A_STRENGTH + 12 * k)
        sum_str += st
        max_str = max(max_str, st)
        max_vs = max(max_vs, nm.i32(A_VS_COLONIES + 4 * k))
        max_sp = max(max_sp, nm.u8(A_SPIES + 2 * k))
        max_c8 = max(max_c8, nm.i32(A_SHIP + 0x38 * k + 0x34))
        for j in range(8, -1, -1):
            if nm.i32(A_SHIP + 0x38 * k + 4 * j) != 0 and max_size < j:
                max_size = j
    rec = A_SHIP + 0x38 * p
    own = A_STRENGTH + 12 * p
    nm.w32(rec + 0x24, max_size + 1)
    if max_str < nm.i32(own) or info.s16(p, 0xC) == 0:
        nm.add32(rec + 0x24, b16 + g.rng.rnd(2) - 1)
    if count == 0:
        count = 1
    tneed = A_TRANSPORTS + 2 * p + 1
    nm.w8(tneed, 0)
    if pl.u8(p, 0x1D4) == 3 and nm.i32(rec + 0x34) > 1:
        q = tdiv(info.s16(p, 0) + 2, 3)
        want = tdiv(tdiv(sum_tr, count) + max_tr + 1, 2)
        mine = nm.u8(A_TRANSPORTS + 2 * p)
        if mine < want:
            nm.w8(tneed, want - mine)
        if info.s16(p, 0xC) > 0:
            t = info.s16(p, 0xC) + b16 + E.int_sqrt(info.s16(p, 0))
            if mine < t and nm.u8(tneed) < t - mine:
                nm.w8(tneed, t - mine)
        if mine >= 0x14:
            nm.w8(tneed, 0)
        elif nm.u8(tneed) > q:
            nm.w8(tneed, q)
            if info.s16(p, 0xC) == 0:
                nm.w8(tneed, nm.u8(tneed) >> 2)
        if nm.u8(tneed) > 1 and pl.i16(p, 0x3A) < pl.i16(p, 0x3C):
            nm.w8(tneed, 1)
    if b16:
        goal = max_str
    else:
        goal = tdiv(tdiv(sum_str, count) + max_str + 1, 2)
    need = own + 8
    nm.w32(need, 0)
    if goal > nm.i32(own):
        nm.w32(need, goal - nm.i32(own))
        if info.s16(p, 0xC) == 0:
            nm.w32(need, tdiv(nm.i32(need), 2))
    bc_net, treasury = pl.i16(p, 0xB2), s32(pl.u32(p, 0x32))
    if nm.i32(need) == 0 or pl.i16(p, 0x3A) > pl.i16(p, 0x3C):
        if info.s16(p, 0xC) > 0 and g.rng.rnd(10 - b16) == 1:
            nm.add32(need, b16 * 4 + 1)
    else:
        if treasury < 0x32 or bc_net < 0x32:
            nm.w32(need, 0)
        elif bc_net < 0x400:
            nm.w32(need, tdiv(E.int_sqrt(bc_net) * nm.i32(need), 32))
            if war_level(g, p) == 0:
                nm.w32(need, tdiv(E.int_sqrt(nm.i32(need)), 16))
    if bc_net >= 0x400:
        if nm.i32(need) < 10 and nm.i32(rec + 0x30) != 0:
            x = tdiv(nm.i32(own + 4), nm.i32(rec + 0x30))
            ds, m = pl.i16(p, 0x3A), nm.i32(rec + 0x2C)
            x = x * (ds - m) if m < ds else tdiv(x * bc_net, 15)
            nm.w32(need, x)
    elif max_c8 < nm.i32(rec + 0x34):
        nm.w32(need, tdiv(nm.i32(need) * max_c8, nm.i32(rec + 0x34)))
    sneed = A_SPIES + 2 * p + 1
    nm.w8(sneed, 0)
    if nm.i32(own) > 0:
        room = 0x3F - s16(pl.u8(p, 0xE57 + p) & 0x3F)
        if info.s16(p, 0xA) > 0 and room > 0:
            mine = nm.u8(A_SPIES + 2 * p)
            if mine < max_sp:
                nm.w8(sneed, max_sp - mine)
            if mine < max_sp + 2:
                if g.rng.rnd(100) <= pl.i8(p, 0x8A8):
                    nm.w8(sneed, nm.u8(sneed) + 1)
            if pl.u8(p, E.P_KIND) == 0 and g.rng.rnd(2) == 1:
                nm.w8(sneed, nm.u8(sneed) + 1)
            if nm.u8(sneed) != 0:
                spy_bonus = int(pl.i8(p, 0x8A8) > 0)
                if (spy_bonus * 2 + 2) * info.s16(p, 0xA) < mine:
                    if nm.u8(sneed) > 1:
                        nm.w8(sneed, E.int_sqrt(nm.u8(sneed)))
                    else:
                        nm.w8(sneed, 1 if pl.i8(p, 0x8A8) > 0 or g.rng.rnd(4) == 1 else 0)
            if room < nm.u8(sneed):
                nm.w8(sneed, room)
    if nm.u8(A_COLONY_SHIPS + 3 * p) == 0:
        nm.w8(A_COLONY_SHIPS + 3 * p + 1, 1)
    v = pl.i16(p, 0x38) - nm.u8(A_COLONY_SHIPS + 3 * p + 2)
    nm.w8(A_WANTED_FREIGHT + p, 0)
    if s16(v) < 0:
        nm.w8(A_WANTED_FREIGHT + p, tdiv(4 - s16(v), 5))


def s32(v: int) -> int:
    return v - (1 << 32) if v & 0x80000000 else v


def compute_empire_needs(g: "E.Game", info: AiInfo, strengths: bytes) -> NeedsMem:
    """The whole needs pass: fleet sums per empire from the ships, spy counts, then every empire's needs (last
    empire first)."""
    nm = NeedsMem()
    sh, pl = g.ships, g.players
    for i in range(g.num_ships - 1, -1, -1):
        mode, owner = sh.i8(i, 0x64), sh.i8(i, 0x63)
        if not (mode < 5 or mode == 6) or owner >= 8:
            continue
        kind, hull = sh.u8(i, 0x11), sh.u8(i, 0x10)
        if kind == 0:
            s = s16(mean_ship_strength(g, info, strengths, i) & 0xFFFF)
            nm.add32(A_STRENGTH + 12 * owner, s)
            if mode != 6:
                nm.add32(A_STRENGTH + 12 * owner + 4, s)
            nm.add32(A_SHIP + 0x38 * owner + 4 * hull, 1)
            nm.add32(A_SHIP + 0x38 * owner + 0x34, HULL_WEIGHT[hull])
            nm.add32(A_SHIP + 0x38 * owner + 0x2C, hull + 1)
            nm.add32(A_SHIP + 0x38 * owner + 0x28, 1)
            if mode != 6:
                nm.add32(A_SHIP + 0x38 * owner + 0x30, hull + 1)
        elif kind < 2:
            nm.w8(A_COLONY_SHIPS + 3 * owner, nm.u8(A_COLONY_SHIPS + 3 * owner) + 1)
            if mode in (1, 2):
                nm.w8(A_COLONY_SHIPS + 3 * owner + 2, nm.u8(A_COLONY_SHIPS + 3 * owner + 2) + 1)
        elif kind < 3:
            nm.w8(A_TRANSPORTS + 2 * owner, nm.u8(A_TRANSPORTS + 2 * owner) + 1)
    for p in range(g.num_players - 1, -1, -1):
        for k in range(g.num_players - 1, -1, -1):
            nm.w8(A_SPIES + 2 * p, nm.u8(A_SPIES + 2 * p) + (pl.u8(p, 0xE57 + k) & 0x3F))
    for p in range(g.num_players - 1, -1, -1):
        compute_needs(g, info, nm, p)
    return nm
