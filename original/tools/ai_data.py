# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's per-turn data pass (#127): the tables the AI planners read before they decide anything.

Ported here: the ships en route (per star, empire and turn 0..9), the star range masks of every empire, the 7-byte AI
record per colony (dominant empire, pop limit, flags, pops with a marker bit, enemy ship arriving), the 6-byte counters
per star and empire (colonies in range, empires in range by treaty class, the arrival flag), the 0x3A-byte info per
empire (colony counts, contact counts and the contact flag matrix) and the clearing of the star arrival masks.

Not ported (they feed only the AI fleet and design routines, not the colony choices): ship strength tables, travel
turn tables, base planet worths and stage weight tables, the refit lists. The surrender step and the neighbourhood planet worth are ported
(`may_surrender_star`, `surrender_star`, `neighbourhood_planet_worth`; `compute` runs them when given `may_surrender`).
Checked against the routine oracle by `oracle/check_ai_data.py`; see docs/re/ai-colonies.md section 6.
"""
from __future__ import annotations

import math
import struct
import sys
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import economy as E  # noqa: E402
from economy import s8, s16  # noqa: E402

# player record offsets (own names)
P_ALIVE_FLAG = 0x24            # 0 = in the game
P_CONTACT = 0x584              # + empire: contact made
P_RANGE = 0x324                # s16 ship range level
P_TREATY = 0x627               # + empire: treaty class towards it (0 = none, 1..3 peace side, 4..6 war side)
P_NO_FOOD = 0x8B1
P_POLLUTION_PROOF = 0x8B6
INFO_STRIDE, STAR_INFO_STRIDE, REC_STRIDE = 0x3A, 0x31, 6
STAR_SLOTS, COLONY_SLOTS = 72, 250


def parsecs_xy(x1: int, y1: int, x2: int, y2: int) -> int:
    """Distance in parsecs between two points (rounded up)."""
    d2 = (x1 - x2) ** 2 + (y1 - y2) ** 2
    q = 0xFFFF if d2 // 900 >= 0xFFFE0001 else math.isqrt(d2 // 900)
    while q * q * 900 < d2:
        q += 1
    return q


class AiDataTables(B.AiData):
    """The tables of the data pass. `colony[c]` / `star_counts[(star, p)]` (inherited) are views of the byte tables."""

    def __init__(self) -> None:
        super().__init__()
        self.colony_info = bytearray(COLONY_SLOTS * 7)
        self.star_info = bytearray(STAR_SLOTS * STAR_INFO_STRIDE)
        self.player_info = bytearray(8 * INFO_STRIDE)
        self.enroute_ships = bytearray(STAR_SLOTS * 80)      # [star][empire][turn]
        self.enroute_human = bytearray(STAR_SLOTS * 10)      # [star][turn]
        self.star_range = bytearray(STAR_SLOTS)              # bit = empire
        self.star_range_ext = bytearray(STAR_SLOTS)

    def fill_views(self, num_colonies: int, num_stars: int, num_players: int) -> None:
        """Cuts the raw tables into the views the building choice reads."""
        self.colony = {c: bytes(self.colony_info[c * 7:c * 7 + 7]) for c in range(num_colonies)}
        self.star_counts = {(s, p): bytes(self.star_info[s * STAR_INFO_STRIDE + 1 + p * REC_STRIDE:
                                                        s * STAR_INFO_STRIDE + 1 + (p + 1) * REC_STRIDE])
                            for s in range(num_stars) for p in range(num_players)}


def xy_to_star(g: "E.Game", num_stars: int, x: int, y: int) -> int:
    """First star (0..num_stars, the table's extra entry included) at exactly these map coordinates, else -1."""
    for s in range(num_stars + 1):
        if g.stars.u16(s, 0xF) == (x & 0xFFFF) and g.stars.u16(s, 0x11) == (y & 0xFFFF):
            return s
    return -1


def dominant_race(g: "E.Game", c: int) -> int:
    """The empire (race) that holds the pops of the colony: the largest group, ties to the highest index; the owner
    keeps the colony unless another group is clearly larger."""
    col = g.colonies
    cnt = [0] * 8
    total = 0
    for i in range(col.u8(c, 0x0A)):
        r = col.u32(c, 0x0C + i * 4) & 0xF
        if r < 8:
            total += 1
            cnt[r] += 1
    best = g.num_players - 1
    k = best
    while k > 0:
        k -= 1
        if cnt[best] < cnt[k]:
            best = k
    owner = col.i8(c, 0)
    if total < cnt[best] * 2:
        return best
    if total < cnt[owner] * 3 or cnt[best] == 0 or cnt[best] == cnt[owner]:
        return owner
    return best


def star_in_range(g: "E.Game", a: int, b: int, rng: int) -> bool:
    """Star `b` can be reached from star `a` within `rng` parsecs, directly or through b's wormhole partner."""
    st = g.stars

    def d(i: int, j: int) -> int:
        """Parsecs between two stars."""
        return parsecs_xy(st.i16(i, 0xF), st.i16(i, 0x11), st.i16(j, 0xF), st.i16(j, 0x11))

    if rng < d(b, a):
        w = st.i8(b, 0x29)
        if w == -1 or rng < d(w, a):
            return False
    return True


# --- the surrender step (0xE4A09 / 0xE4AB3 and the range helpers 0xFF4E9 / 0xFF593 / 0xFF5F8 / 0xFF666) -------------------
S_BLOCKED, S_COLONIZED, S_PARTNER, S_VISITED, S_MARK = 0x1F, 0x38, 0x29, 0x33, 0x67   # star record offsets


def lane_blocked(g: "E.Game", frm: int, to: int) -> bool:
    """Bit `to` of the lane bit field at star `frm` +0x1F."""
    return bool(g.stars.u8(frm, S_BLOCKED + (to >> 3)) >> (to & 7) & 1)


def range_by_colonies(g: "E.Game", star: int, p: int, rng: int) -> bool:
    """A colonised star of empire p within `rng` x 30 map units of `star` whose lane to it is open."""
    st = g.stars
    for k in range(g.num_stars - 1, -1, -1):
        if not (st.u8(k, S_COLONIZED) >> p) & 1 or lane_blocked(g, k, star):
            continue
        dx, dy = st.i16(star, 0xF) - st.i16(k, 0xF), st.i16(star, 0x11) - st.i16(k, 0x11)
        if dx * dx + dy * dy <= s16(rng) * 900 * s16(rng):
            return True
    return False


def in_range_of_empire(g: "E.Game", star: int, p: int, rng: int) -> bool:
    """The star is a colonised star of the empire, or within its range, or its wormhole partner is (when visited)."""
    st = g.stars
    if (st.u8(star, S_COLONIZED) >> p) & 1 or range_by_colonies(g, star, p, rng):
        return True
    w = st.i8(star, S_PARTNER)
    return w != -1 and bool((st.u8(w, S_VISITED) >> p) & 1) and range_by_colonies(g, w, p, rng)


def in_range_of_player(g: "E.Game", star: int, p: int, rng: int) -> bool:
    """The above for the empire or for any empire it shares its range with (treaty class 2 towards it)."""
    if in_range_of_empire(g, star, p, rng):
        return True
    for e in range(g.num_players - 1, -1, -1):
        if e != p and g.players.u8(p, 0x627 + e) == 2 and in_range_of_empire(g, star, e, rng):
            return True
    return False


def may_surrender_star(g: "E.Game", s: int, p: int, other: int) -> bool:
    """Empire p may hand star s to `other`: not its capital star, no mark in the way, the star in other's normal range,
    and p keeps another colonised star."""
    pl, st = g.players, g.stars
    cap = pl.i16(p, 0x29)
    if cap != -1 and g.planets.u8(cap, 2) == s:
        return False
    if st.i8(s, S_MARK + other) == p or st.i8(s, S_MARK + p) != -1:
        return False
    if not in_range_of_player(g, s, other, pl.i16(other, P_RANGE)):
        return False
    return any(k != s and (st.u8(k, S_COLONIZED) >> p) & 1 for k in range(g.num_stars))


def surrender_star(g: "E.Game", s: int, p: int, other: int) -> None:
    """Record the hand-over in the star's mark bytes: p's mark and every mark that pointed at p now name `other`;
    marks naming `other` take over other's own mark."""
    st = g.stars
    n = g.num_players
    st.w8(s, S_MARK + p, other)
    for e in range(n - 1, -1, -1):
        if st.i8(s, S_MARK + e) == p:
            st.w8(s, S_MARK + e, other)
    if st.i8(s, S_MARK + other) != -1:
        for e in range(n - 1, -1, -1):
            d = st.i8(s, S_MARK + e)
            if d == other:
                st.w8(s, S_MARK + e, st.u8(s, S_MARK + d))


def neighbourhood_planet_worth(g: "E.Game", base: bytes, n_planets: int) -> bytearray:
    """0xD3125: the planet worth per empire (360 u16 each) corrected for the neighbourhood from the base worths: the
    other planets of the star add an eighth of their free worth (and own colonies a quarter of theirs) to a colonised
    planet; a free planet next to an own colony gets (size + 1) / 10 of its worth, one next to foreign colonies is
    divided by (their number + 2). Only planets with a base worth above 0 are valued."""
    out = bytearray(8 * 0x2D0)
    pln, col = g.planets, g.colonies

    def b16(e: int, i: int) -> int:
        """A word of an empire's row in a base table."""
        return struct.unpack_from("<H", base, e * 0x2D0 + 2 * i)[0]

    for e in range(g.num_players - 1, -1, -1):
        for i in range(n_planets - 1, -1, -1):
            if b16(e, i) == 0:
                continue
            free = own_sum = own_n = foreign = 0
            star = pln.u8(i, 2)
            val = b16(e, i)
            for k in range(4, -1, -1):
                o = g.stars.i16(star, 0x4A + 2 * k)
                if o == -1 or o == i:
                    continue
                c = pln.i16(o, 0)
                if c == -1:
                    free += b16(e, o)
                elif col.i8(c, 0) == e:
                    own_n += 1
                    own_sum += b16(e, o)
                else:
                    foreign += 1
            third = free >> 3
            if pln.i16(i, 0) == -1:
                val = (val + third) & 0xFFFF if own_n < 1 else ((pln.u8(i, 5) + 1) * val // 10) & 0xFFFF
                if foreign >= 1:
                    val = val // (foreign + 2)
            else:
                val = ((val + third) & 0xFFFF) + (own_sum >> 2) & 0xFFFF
            struct.pack_into("<H", out, e * 0x2D0 + 2 * i, val)
    return out


def find_players_in_range(g: "E.Game", star: int) -> tuple[list[int], list[int]]:
    """Empires with a colony within 30 x range parsecs-units (first list) or 45 x range (second) of the star."""
    st, pl, col = g.stars, g.players, g.colonies
    x0, y0 = st.i16(star, 0xF), st.i16(star, 0x11)
    near, ext = [0] * 8, [0] * 8
    for c in reversed(range(g.num_colonies)):
        o = col.i8(c, 0)
        if o == -1 or near[o]:
            continue
        r = pl.i16(o, P_RANGE)
        s = g.star_of(c)
        d2 = s16(st.i16(s, 0xF) - x0) ** 2 + s16(st.i16(s, 0x11) - y0) ** 2
        if d2 <= E.tdiv(r * r * 900 * 9, 4):
            ext[o] = 1
            if d2 <= r * r * 900:
                near[o] = 1
    return near, ext


def compute(g: "E.Game", num_stars: int | None = None,
            may_surrender: Callable[[int, int, int], bool] | None = None) -> AiDataTables:
    """Run the data pass on the model's tables (clears the star arrival masks and the surrender marks)."""
    num_stars = g.num_stars if num_stars is None else num_stars
    a = AiDataTables()
    pl, col, st, sh = g.players, g.colonies, g.stars, g.ships
    npl = g.num_players

    # ships en route: [star][empire][turns until arrival, 0..9] (turn slots then made cumulative)
    for i in reversed(range(g.num_ships)):
        mode = sh.i8(i, 0x64)
        if mode >= 3:
            continue
        owner = sh.i8(i, 0x63)
        if mode == 0:
            star, turns = sh.i16(i, 0x65), 0
        elif mode == 1:
            star, turns = sh.i16(i, 0x65) - 500, sh.u8(i, 0x6D)
        else:
            star, turns = xy_to_star(g, num_stars, sh.i16(i, 0x67), sh.i16(i, 0x69)), 0
        if star >= num_stars or star < 0:          # (a negative star would index before the table in the original)
            continue
        if owner < 8 and turns < 10 and pl.u8(owner, E.P_KIND) == 100:
            a.enroute_human[star * 10 + turns] = 1
        for other in reversed(range(npl)):
            if other == owner or pl.u8(other, P_ALIVE_FLAG) != 0:
                continue
            if owner < 8 and turns < 10:
                a.enroute_ships[star * 80 + owner * 10 + turns] = 1
    for s in range(num_stars):
        for t in range(9):
            for p in range(npl):
                if a.enroute_ships[s * 80 + p * 10 + t]:
                    a.enroute_ships[s * 80 + p * 10 + t + 1] = 1
            if a.enroute_human[s * 10 + t]:
                a.enroute_human[s * 10 + t + 1] = 1

    # star ranges of every empire (squared limits as in the original: 30 x level and 90 x level / 2 units)
    lim = [(pl.i16(p, P_RANGE) * 30) ** 2 for p in range(npl)]
    lim_ext = [E.tdiv(pl.i16(p, P_RANGE) * 90, 2) ** 2 for p in range(npl)]
    for c in reversed(range(g.num_colonies)):
        if g.planet_of(c) == -1:
            continue
        o = col.i8(c, 0)
        if o < 0:
            continue
        s0 = g.star_of(c)
        x0, y0 = st.i16(s0, 0xF), st.i16(s0, 0x11)
        for s in reversed(range(num_stars)):
            d2 = s16(x0 - st.i16(s, 0xF)) ** 2 + s16(y0 - st.i16(s, 0x11)) ** 2
            if d2 > lim_ext[o]:
                continue
            blocked = (st.u8(s0, 0x1F + (s >> 3)) >> (s & 7)) & 1
            if blocked:
                continue
            a.star_range_ext[s] |= 1 << (o & 0x1F)
            if d2 <= lim[o]:
                a.star_range[s] |= 1 << (o & 0x1F)

    # the 7-byte record of every colony
    for c in reversed(range(g.num_colonies)):
        o = col.i8(c, 0)
        if o == -1:
            continue
        r = bytearray(7)
        for i in range(col.u8(c, 0x0A)):
            if (col.u32(c, 0x0C + i * 4) >> 8) & 4:
                r[6] += 1
        dom = dominant_race(g, c) & 0xFF
        r[0] = dom
        r[1] = E.colony_race_max_pop(g, c, dom) & 0xFF
        if pl.u8(dom, P_NO_FOOD) == 0 or pl.u8(o, P_NO_FOOD) == 0:
            r[2] = 1
        if pl.u8(dom, P_POLLUTION_PROOF) == 0:
            r[4] = 1
        a.colony_info[c * 7:c * 7 + 7] = r
    for c in reversed(range(g.num_colonies)):
        o = col.i8(c, 0)
        if o == -1:
            continue
        s = g.star_of(c)
        for p in reversed(range(npl)):
            if p != o and a.enroute_ships[s * 80 + p * 10 + 9]:
                a.colony_info[c * 7 + 5] = 1
                break

    # per star: planet count, counters per empire (colonies in range, treaty classes), arrival flag
    ai_star = a.star_info
    for s in reversed(range(num_stars)):
        base = s * STAR_INFO_STRIDE
        for k in range(5):
            if st.i16(s, 0x4A + 2 * k) != -1:
                ai_star[base] = (ai_star[base] + 1) & 0xFF
        for p in reversed(range(npl)):
            if pl.u8(p, E.P_KIND) == 100 or pl.u8(p, P_ALIVE_FLAG) != 0:
                continue
            if not (a.star_range_ext[s] >> p) & 1:
                continue
            for other in reversed(range(npl)):
                if other != p and a.enroute_ships[s * 80 + other * 10 + 9]:
                    ai_star[base + 1 + p * REC_STRIDE + 5] = 1
                    break
    for s in reversed(range(num_stars)):
        base = s * STAR_INFO_STRIDE + 1
        for c in range(g.num_colonies - 1, -1, -1):
            o = col.i8(c, 0)
            if o == -1:
                continue
            if star_in_range(g, s, g.star_of(c), pl.i16(o, P_RANGE)):
                ai_star[base + o * REC_STRIDE + 4] = (ai_star[base + o * REC_STRIDE + 4] + 1) & 0xFF
        near, ext = find_players_in_range(g, s)
        for me in reversed(range(npl)):
            if not (st.u8(s, 0x38) >> me) & 1:
                continue
            for other in reversed(range(npl)):
                if other == me or pl.u8(other, P_ALIVE_FLAG) != 0:
                    continue
                rec = base + me * REC_STRIDE
                if not near[other]:
                    if ext[other]:
                        ai_star[rec + 3] = (ai_star[rec + 3] + 1) & 0xFF
                else:
                    t = pl.u8(me, P_TREATY + other)
                    if t == 0:
                        ai_star[rec + 1] = (ai_star[rec + 1] + 1) & 0xFF
                    elif t < 4:
                        ai_star[rec + 0] = (ai_star[rec + 0] + 1) & 0xFF
                    elif t < 7:
                        ai_star[rec + 2] = (ai_star[rec + 2] + 1) & 0xFF

    # per empire info
    inf = a.player_info

    def inc(off: int) -> None:
        """Raises a 16-bit counter of the info record."""
        v = (inf[off] | inf[off + 1] << 8) + 1
        inf[off], inf[off + 1] = v & 0xFF, (v >> 8) & 0xFF

    for me in reversed(range(npl)):
        for s in reversed(range(num_stars)):
            if (st.u8(s, 0x38) >> me) & 1:
                inc(me * INFO_STRIDE + 6)
                if (st.u8(s, 0x2A) >> me) & 1:
                    inc(me * INFO_STRIDE + 8)
        for other in reversed(range(npl)):
            if other == me:
                continue
            seen = False
            if pl.u8(me, P_CONTACT + other) == 0:
                mask = (1 << me) | (1 << other)
                for s in reversed(range(num_stars)):
                    if ai_star[s * STAR_INFO_STRIDE] != 0 and (a.star_range_ext[s] & mask) == mask:
                        seen = True
                        break
            else:
                seen = True
                inc(me * INFO_STRIDE + 10)
            if seen:
                inc(me * INFO_STRIDE + 0xC)
                inf[me * INFO_STRIDE + 0xE + other] = 1
    for c in reversed(range(g.num_colonies)):
        o = col.i8(c, 0)
        if o != -1:
            inc(o * INFO_STRIDE)
            if (st.u8(g.star_of(c), 0x2A) >> (o & 0x1F)) & 1:
                inc(o * INFO_STRIDE + 4)
    most = max((inf[p * INFO_STRIDE] | inf[p * INFO_STRIDE + 1] << 8) for p in range(npl)) if npl else 0
    for p in range(npl):
        have = inf[p * INFO_STRIDE] | inf[p * INFO_STRIDE + 1] << 8
        v = (most - have) & 0xFFFF
        inf[p * INFO_STRIDE + 2], inf[p * INFO_STRIDE + 3] = v & 0xFF, v >> 8

    # surrender marks (the original's step surrenders stars through `may_surrender`; here only the mark clearing)
    for p in reversed(range(npl)):
        for s in reversed(range(num_stars)):
            v = st.i8(s, 0x67 + p)
            if v > 7:
                st.w8(s, 0x67 + p, 0xFF)
                other = v - 8
                if (0 <= other < npl and pl.u8(p, P_ALIVE_FLAG) == 0 and pl.u8(other, P_ALIVE_FLAG) == 0 and may_surrender is not None
                        and may_surrender(s, p, other)):
                    surrender_star(g, s, p, other)
    for s in range(num_stars):
        st.w8(s, 0x34, 0)
    a.fill_views(g.num_colonies, num_stars, npl)
    return a
