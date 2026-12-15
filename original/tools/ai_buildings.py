r"""Model of the classic AI's colony building choice (#127): the weight of every building a colony could start and the
weighted draw that puts one of them (or housing / trade goods) at the head of the queue.

Inputs that are not in a save: the AI data pass fills two tables each turn, `AiData.colony` (7 bytes per colony, byte 1
= planet worth, 2 = flag, 3 and 4 = counts, 5 = priority) and `AiData.star_counts` (6 bytes per star and empire, the
first four are used here). The data pass itself is not ported yet (docs/re/ai-colonies.md section 6).
Checked against the routine oracle by `oracle/check_ai_buildings.py`.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
from economy import s16, s8, tdiv  # noqa: E402

P_GOVERNMENT = 0x89F
MAX_WEIGHT = 1000
HOUSING_OPTION, TRADE_OPTION = 0x31, 0x32      # indexes 49 / 50 of the weight table (queue items 0xFFFD / 0xFFFE)


class AiData:
    """The AI data pass tables (runtime only): `colony[c]` = 7 bytes, `star_counts[(star, player)]` = 6 bytes."""

    def __init__(self) -> None:
        self.colony: dict[int, bytes] = {}
        self.star_counts: dict[tuple[int, int], bytes] = {}

    def rec(self, c: int) -> bytes:
        return self.colony.get(c, bytes(7))

    def counts(self, star: int, player: int) -> bytes:
        return self.star_counts.get((star, player), bytes(6))


def isqrt(x: int) -> int:
    """The original's isqrt on an unsigned 32-bit value."""
    return E.int_sqrt(x & 0xFFFFFFFF)


def half_toward_zero(v: int) -> int:
    return tdiv(v, 2)


def building_score(g: "E.Game", ai: AiData, c: int, bid: int, can_conquered=lambda c: False) -> int:
    """Weight of building `bid` (1..47; anything else 0) for colony `c`; 0..1000. Mirrors the jump table (47 ids)."""
    col, pl = g.colonies, g.players
    p = col.i8(c, 0)
    kind = pl.u8(p, E.P_KIND)
    f5, f4, f1, f3 = (int(kind == 5), int(kind == 4), int(kind == 1), int(kind == 3))
    treasury = pl.u32(p, 0x32) - (1 << 32) if pl.u32(p, 0x32) & 0x80000000 else pl.u32(p, 0x32)
    if treasury < 0x5DC:
        n = 0
    else:
        n = isqrt(tdiv(pl.i16(p, 0xB2), 64))
    planet = col.i16(c, 2)
    pln, star = g.planets, g.planets.u8(col.i16(c, 2), 2)
    r = ai.rec(c)
    s = ai.counts(star, p)
    r34 = (r[3] + r[4]) & 0xFF
    pkind = pln.u8(planet, 8)
    flag_a = col.u8(c, 0x13D) == 0 and pl.u8(p, 0x12D) == 3 and pln.u8(planet, 10) < 3
    gov2 = tdiv(pl.i8(p, P_GOVERNMENT), 2)
    flag_b = False
    if 0 <= gov2 < 2:
        if (col.u8(c, 0x14C) == 0 and pl.u8(p, 0x17E) == 3) or (col.u8(c, 0x138) == 0 and pl.u8(p, 0x125) == 3):
            flag_b = True
    z = flag_a or flag_b
    n = min(n, 10)
    pop = col.u8(c, 0x0A)
    r1, r2, r5 = r[1], r[2], r[5]
    b0 = pl.i16(p, 0xB0)
    x = 0

    def tail_n(v: int) -> int:                       # + n, then the clamp
        return v + n

    def freight_tail(v: int) -> int:                 # ids 8 / 41 / 40 and the "f1 when non zero" rule
        return v + f1 if v != 0 else v

    if not 1 <= bid <= 47:
        return 0
    if bid in (1, 11, 14, 18):
        x = 0
    elif bid in (8, 41):
        if z and r5 == 0:
            return 0
        x = r5 * 10 + s[0] * 3 + s[1] * 6 + s[2] * 12 + s[3] * 3
        a, b = pl.i16(p, 0x3A), pl.i16(p, 0x3C)
        if a <= b:
            x += b + 1 - a
        x = freight_tail(x) + n
    elif bid == 40:
        if z and r5 == 0:
            return 0
        x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 16 + s[3] * 3
        a, b = pl.i16(p, 0x3A), pl.i16(p, 0x3C)
        if a <= b:
            x += b + 1 - a
        x = freight_tail(x) + n
    elif bid == 2:
        if not (pop < 3 and n == 0):
            x = 2 * r5 + s[0] + s[1] + s[2] * 3 + s[3]
            x = freight_tail(x)
        if col.u8(c, 0x14C) == 0 and 0 <= half_toward_zero(pl.i8(p, P_GOVERNMENT)) <= 1:
            x += 6
        if can_conquered(c):
            x += 1
        x += n // 2
    elif bid == 22:
        if not (pop < 2 and n == 0):
            x = r5 * 5 + s[0] + s[1] * 3 + s[2] * 6 + s[3] * 2
            x = freight_tail(x)
        if col.u8(c, 0x138) == 0 and 0 <= half_toward_zero(pl.i8(p, P_GOVERNMENT)) <= 1:
            x += 12
        if can_conquered(c):
            x += 3
        x += n
    elif bid == 28:
        if z and r5 == 0:
            return 0
        x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 12 + s[3] * 4
        x = freight_tail(x)
        if pkind == 1:
            x += 2 * f5
        x += n
    elif bid in (23, 24):
        if z and r5 == 0:
            return 0
        x = r5 * 10 + s[0] + s[1] * 4 + s[2] * 12 + s[3] * 2
        x = freight_tail(x)
        if pkind == 1:
            x += 2 * f5
        x += n
    elif bid in (26, 27, 42, 47):
        if z and r5 == 0:
            return 0
        x = r5 * 10 + s[0] * 4 + s[1] * 8 + s[2] * 16 + s[3] * 4
        x = freight_tail(x) + n
    elif bid in (3, 45):
        if z and r5 == 0:
            return 0
        owned = (g.stars.u8(star, 0x39) >> p) & 1
        if not owned:
            if bid == 3:
                x = r5 * 10 + s[0] + s[1] + s[2] * 3 + s[3]
            else:
                x = r5 * 5 + s[0] * 2 + s[1] * 3 + s[2] * 4 + s[3]
            x = freight_tail(x)
        x += n // 2
    elif bid in (20, 31):
        if half_toward_zero(pl.i8(p, P_GOVERNMENT)) == 3:
            return 0
        if pop < 3 and (n == 0 or pop < 2):
            return 0
        x = 10 if bid == 20 else 16
        return min(x, MAX_WEIGHT)
    elif bid == 4:
        x = 5
        return x
    elif bid == 6:
        if z or pl.u8(p, 0x59D) != 0:
            return 0
        x = f3 * 4 + 11
    elif bid == 7:
        x = pop + 13 + 2 * f4
    elif bid == 9:
        if half_toward_zero(pl.i8(p, P_GOVERNMENT)) == 3 or pl.i16(p, 0x29) != planet:
            return 0
        x = 100
    elif bid == 10:
        if z:
            return 0
        if pl.i8(p, 0x8A0) < 0:
            x += f5
        x += n // 2
    elif bid == 12:
        x = 4 * f4 + pop + 12
    elif bid in (5, 13, 32):
        if bid == 13 and z:
            return 0
        if r34 == 0 or col.i16(c, 8) <= 5:
            return 0
        x = f5
        if col.i16(c, 8) > 10:
            x = f5 + isqrt(col.i16(c, 8))
    elif bid == 15:
        if z:
            return 0
        x = f5 + 18
    elif bid == 16:
        if r2 == 0:
            return 0
        x = (8 if b0 < 0 else 4) + f5
    elif bid == 17:
        x = f5 + n
    elif bid == 19:
        if z or pl.u8(p, 0x59D) != 0:
            return 0
        x = 11
    elif bid in (21, 43):
        if bid == 43 and z:
            return 0
        if r2 == 0:
            return 0
        d = col.u8(c, 0xDD)
        if bid == 21:
            x = {0: 12, 1: 11, 2: 10}.get(d, 6)
            x -= b0 if b0 < 0 else 0
            x += 4 * f5
        else:
            x = {0: 13, 1: 12, 2: 10}.get(d, 7)
            x -= b0 if b0 < 0 else 0
            x += 3 * f5
    elif bid == 25:
        p6 = pln.u8(planet, 6)
        if pl.u8(p, 0x8AA) != 0:
            x = f5 + 3 if p6 == 0 else 0
        else:
            first = 1 if pl.u8(p, 0x8A9) != 0 else 0       # the planet value that gets the smaller bonus
            x = f5 + 3 if p6 == first else (f5 + 6 if p6 == 2 else 0)
    elif bid in (29, 39):
        if z:
            return 0
        if pop < (5 if bid == 29 else 3):
            return 0
        x = tdiv(r1 + pop + f4, 3)
    elif bid == 30:
        if z or pl.u8(p, 0x59D) != 0:
            return 0
        x = f3 * 3 + 8
    elif bid == 33:
        x = tdiv(r1 + 2 * pop, 3) + 2 * (r34 + f5 + f4)
    elif bid == 34:
        x = 2 * f4 + 12
    elif bid == 35:
        if z or pl.u8(p, 0x59D) != 0:
            return 0
        x = 2 * f3 + 5
    elif bid == 36:
        x = 2 * f4 + pop + 5
    elif bid in (37, 46):
        if z or r2 == 0 or col.u8(c, 0xDD) == 0:
            return 0
        if bid == 37:
            x = (5 if b0 < 0 else 3) + 2 * f5
        else:
            x = (10 if b0 < 0 else 5) + 2 * f5
    elif bid == 38:
        if z:
            return 0
        if col.i16(c, 0xE9) < 0x11 and pop < 5 and n == 0:
            return 0
        x = isqrt(col.i16(c, 0xE9) - 15)
    elif bid == 44:
        if z:
            return 0
        k = pkind - 2
        if 0 <= k <= 5:
            tbl = pl.u8(p, 0x8AB) != 0
            x = (2, 1, 1 if tbl else 0, 0 if tbl else 4, 0 if tbl else 6, 1)[k] + 3 * f5
        x += n
    return min(x, MAX_WEIGHT) if x > 0 else 0


def choose_colony_building(g: "E.Game", ai: AiData, c: int, can_build, delete_prod, can_conquered=lambda c: False,
                           score=None) -> None:
    """The weights of every buildable building (ids 1..48 with `can_build(c, id)`), scaled by difficulty, plus the
    housing (index 49) and trade goods (index 50) options, one weighted draw; the choice goes to the queue head."""
    score = score or (lambda cc, b: building_score(g, ai, cc, b, can_conquered))
    w = [0] * 51
    for b in range(1, 49):
        if can_build(c, b):
            w[b] = 1
    best = 0
    for b in range(48, -1, -1):
        if w[b] > 0:
            w[b] = score(c, b)
            best = max(best, w[b])
    w[50] = 1
    best = max(best, 1)
    p = g.colonies.i8(c, 0)
    diff = 4 if g.players.u8(p, E.P_KIND) == 100 else g.difficulty
    for i in range(50, -1, -1):
        if (6 - diff) * w[i] < best:
            w[i] = 0
    pop, info1 = g.colonies.u8(c, 0x0A), ai.rec(c)[1]
    if pop * 3 <= info1:
        w[49] = isqrt((info1 - pop) * 3)
    pick = E.weighted_choice(g, w)
    if 0 <= pick < 0x31:
        delete_prod(c, pick)
        g.colonies.w16(c, 0x115, pick)
    elif pick == 0x31:
        g.colonies.w16(c, 0x115, 0xFFFD)
    elif pick == 0x32:
        g.colonies.w16(c, 0x115, 0xFFFE)
