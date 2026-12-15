# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's defensive stage points (#147): which stars an AI empire picks as its staging posts.

`defensive_stage_points` (0xDBE84) runs per living empire after the data pass has filled the two stage weight tables
(`star_weights`: u32 per star and empire, `base_weights`: the same before the rivals' strength is taken into account). It
clears the empire's mark in every star (+0x41), then picks stars by descending weight (ties: the highest star number); every
pick marks its star and zeroes the weights of the stars within one turn of it (empire turn table, stars not yet
marked). The first pick is the empire's main staging star (player +0x59E). Without any pick (all weights 0) the empire
takes the best base weight among its own stars that a rival's ship range reaches (range grows from the empire's speed
in steps of 3 up to 49), else among its own stars within its ship range of a rival's colonised star, else among its own
stars at all (ties: the lowest star number). Checked by `oracle/check_ai_helpers.py` stage `stage`.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_data as D  # noqa: E402
import economy as E  # noqa: E402
import movement as M  # noqa: E402

P_ALIVE, P_SPEED, P_RANGE, P_MAIN_STAGE = 0x24, 0x5A0, 0x324, 0x59E
S_COLONIZED, S_STAGE_MARK = 0x38, 0x41
STAGE_STRIDE = 0x20                 # per star: u32 per empire


def w32(table: bytearray, star: int, p: int) -> int:
    return struct.unpack_from("<I", table, star * STAGE_STRIDE + p * 4)[0]


def defensive_stage_points(g: "E.Game", p: int, star_weights: bytearray, base_weights: bytes, turns: bytes,
                           in_range: bytes, stats: dict | None = None) -> None:
    """0xDBE84 for empire `p`. `turns` is the empire turn table (bytes `[a][b][p]`), `in_range` the per-star mask of the
    empires whose normal range covers the star."""
    st, pl = g.stars, g.players
    n = g.num_stars
    if pl.u8(p, P_ALIVE) != 0:
        return
    bit = 1 << p
    pl.w8(p, P_MAIN_STAGE, 0xFF)
    for s in range(n - 1, -1, -1):
        st.w8(s, S_STAGE_MARK, st.u8(s, S_STAGE_MARK) & ~bit)
    done = [False] * 72
    picks = 0
    while True:
        best, bs = 0, -1
        for s in range(n - 1, -1, -1):
            if not done[s] and best < w32(star_weights, s, p):
                best, bs = w32(star_weights, s, p), s
        if bs == -1:
            break
        st.w8(bs, S_STAGE_MARK, st.u8(bs, S_STAGE_MARK) | bit)
        if picks == 0:
            pl.w8(p, P_MAIN_STAGE, bs)
        picks += 1
        done[bs] = True
        for s in range(n - 1, -1, -1):
            if s != bs and w32(star_weights, s, p) != 0 and not (st.u8(s, S_STAGE_MARK) >> p) & 1 \
                    and turns[bs * 0x240 + s * 8 + p] < 2:
                struct.pack_into("<I", star_weights, s * STAGE_STRIDE + p * 4, 0)
                done[s] = True
    stats = {} if stats is None else stats
    stats["picks" if picks else "fallback"] = stats.get("picks" if picks else "fallback", 0) + 1
    if picks != 0:
        return
    chosen, best = -1, 0
    reach = pl.u8(p, P_SPEED)
    while True:
        for s in range(n - 1, -1, -1):
            if not (st.u8(s, S_COLONIZED) >> p) & 1 or in_range[s] & ~bit & 0xFF == 0:
                continue
            for q in range(g.num_players - 1, -1, -1):
                if q == p or not (in_range[s] >> q) & 1:
                    continue
                if D.in_range_of_player(g, s, q, M.s16(reach)) and best < w32(bytearray(base_weights), s, p):
                    best, chosen = w32(bytearray(base_weights), s, p), s
        if chosen != -1:
            break
        reach += 3
        if reach > 0x31:
            break
    if chosen != -1:
        stats["fallback rival range"] = stats.get("fallback rival range", 0) + 1
    if chosen == -1:
        rng = M.s16(pl.i16(p, P_RANGE))
        for s in range(n - 1, -1, -1):
            if (st.u8(s, S_COLONIZED) >> p) & 1:
                for t in range(n - 1, -1, -1):
                    if st.u8(t, S_COLONIZED) & ~bit & 0xFF != 0:
                        d = D.parsecs_xy(st.i16(s, 0xF), st.i16(s, 0x11), st.i16(t, 0xF), st.i16(t, 0x11))
                        if d <= rng and best < w32(bytearray(base_weights), s, p):
                            best, chosen = w32(bytearray(base_weights), s, p), s
        if chosen != -1:
            stats["fallback own range"] = stats.get("fallback own range", 0) + 1
        if chosen == -1:
            stats["fallback any star"] = stats.get("fallback any star", 0) + 1
            for s in range(n - 1, -1, -1):
                if (st.u8(s, S_COLONIZED) >> p) & 1 and best <= w32(bytearray(base_weights), s, p):
                    best, chosen = w32(bytearray(base_weights), s, p), s
    pl.w8(p, P_MAIN_STAGE, chosen & 0xFF)
    st.w8(chosen, S_STAGE_MARK, st.u8(chosen, S_STAGE_MARK) | bit)
