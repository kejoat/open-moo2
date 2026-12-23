# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's travel turn tables (#147): how many turns an empire's ships need between two stars.

Ported (own names, addresses in docs/re/labels.csv):
- `star_to_star_turns` (0xFFBD6): turns for empire `p` from star `a` to star `b`: 0 at the same star, 1 over a wormhole or
  between two stars with the lane technology of the empire, -1 over a blocked lane or without speed, else the turns of
  the movement model's one-turn step (speed + 3 with the advanced lane technology at both ends) counted until the star is
  reached (nebula pictures slow the step like in a real trip);
- `fill_turn_table` (the data pass loop): the table of bytes `[a][b][p]` (stride 0x240 / 8 / 1) for the stars inside the
  extended range of the empire;
- `turns_with_stop` (0xD3576): best turns when the trip may pass one intermediate star: a cache of four bytes per (a, b, p)
  (best total and its first hop for stars inside the normal range, best total and first hop for any star), 0x48 = none.
The ship based table (a trip plan per ship and star) is the movement model's `plan_trip` (see `fleet-movement.md`), the
data pass only stores its turn count; it is not repeated here.
Checked against the routine oracle by `oracle/check_ai_helpers.py` stages `turns` and `stopturns`.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import movement as M  # noqa: E402

NO_STOP = 0x48                 # "no intermediate star": the star numbers are below 0x48
STAR_SLOTS = 72
TABLE_SIZE = STAR_SLOTS * 0x240            # [a][b][p] bytes, stride 0x240 / 8 / 1
CACHE_SIZE = STAR_SLOTS * 0x900            # [a][b][p] x 4 bytes, stride 0x900 / 0x20 / 4


def lane_blocked(w: "M.World", a: int, b: int) -> bool:
    """Whether the lane between two stars is blocked (bit set of star b in star a)."""
    return bool(w.t8(a, M.T_LANE + (b >> 3)) >> (b & 7) & 1)


def star_to_star_turns(w: "M.World", p: int, a: int, b: int) -> int:
    """0xFFBD6; the result -1 is returned as -1 (the data pass stores its low byte)."""
    if a == b:
        return 0
    gate_a, gate_b = w.t8(a, M.T_GATE_A), w.t8(a, M.T_GATE_B)
    if (gate_a >> p) & 1 and (w.t8(b, M.T_GATE_A) >> p) & 1:
        return 1
    if M.s8(w.t8(a, M.T_WORMHOLE)) == b:
        return 1
    speed = w.p8(p, M.P_SPEED)
    both = (gate_b >> p) & 1 and (w.t8(b, M.T_GATE_B) >> p) & 1
    if both:
        speed += 3
    if (not both and lane_blocked(w, a, b)) or (speed & 0xFFFF) == 0:
        return -1
    x, y = M.s16(w.tx(a)), M.s16(w.ty(a))
    bx, by = M.s16(w.tx(b)), M.s16(w.ty(b))
    turns = 0
    while (x & 0xFFFF, y & 0xFFFF) != (bx & 0xFFFF, by & 0xFFFF):
        turns += 1
        x, y, _, _ = M.step_position(w, p, x, y, b, speed, True)
        x, y = M.s16(x), M.s16(y)
        if turns > 5000:                                  # the original would loop forever; keep the model finite
            raise RuntimeError(f"trip of empire {p} from star {a} to {b} does not end")
    return turns


def fill_turn_table(w: "M.World", extended_range: bytes, n_stars: int, n_players: int) -> bytearray:
    """The data pass loop: stars a descending, empires descending, stars b descending, both in the extended range."""
    table = bytearray([0xFF]) * TABLE_SIZE
    for a in range(n_stars - 1, -1, -1):
        for p in range(n_players - 1, -1, -1):
            if not (extended_range[a] >> p) & 1:
                continue
            for b in range(n_stars - 1, -1, -1):
                if (extended_range[b] >> p) & 1:
                    table[a * 0x240 + b * 8 + p] = star_to_star_turns(w, p, a, b) & 0xFF
    return table


def turns_with_stop(w: "M.World", table: bytes, cache: bytearray, extended_range: bytes, normal_range: bytes,
                    n_stars: int, p: int, a: int, b: int, want_stop: bool, any_star: bool) -> tuple[int, int]:
    """0xD3576: returns (turns, first hop star or 0xFFFF). `want_stop` = the caller passes the output word; `any_star`
    selects the any-star answer (stack flag) instead of the in-range one."""
    c = a * 0x900 + b * 0x20 + p * 4
    if cache[c + 1] == 0xFF:
        speed = w.p8(p, M.P_SPEED)
        if speed != 0 and w.p8(p, 0x17A) != 3 and w.p8(p, 0x1C1) != 3:
            if M.s8(w.t8(a, M.T_WORMHOLE)) == -1 and M.s8(w.t8(b, M.T_WORMHOLE)) == -1:
                direct = table[a * 0x240 + b * 8 + p]
                if direct != 0xFF:
                    pc = M.parsecs_between(w.tx(a), w.ty(a), w.tx(b), w.ty(b))
                    t = (speed + pc - 1) // speed
                    if direct <= t:
                        if (normal_range[b] >> p) & 1:
                            cache[c], cache[c + 1] = t & 0xFF, b & 0xFF
                        else:
                            cache[c + 1] = NO_STOP
                        cache[c + 2], cache[c + 3] = t & 0xFF, b & 0xFF
        if cache[c + 1] == 0xFF:
            k = n_stars - 1
            while cache[c] > 1 and k >= 0:
                if (extended_range[k] >> p) & 1 and (k == b or (
                        w.t8(k, M.T_COLOR) != 6 and w.t8(k, M.T_SPECIAL) != 9
                        and ((w.t8(k, M.T_COLONIZED) >> p) & 1 or w.t8(k, M.T_COLONIZED) == 0))):
                    u = table[a * 0x240 + k * 8 + p] + table[k * 0x240 + b * 8 + p]
                    if (normal_range[k] >> p) & 1 and u < cache[c]:
                        cache[c] = u & 0xFF
                        cache[c + 1] = (b if k == a else k) & 0xFF
                    if u < cache[c + 2]:
                        cache[c + 2] = u & 0xFF
                        cache[c + 3] = (b if k == a else k) & 0xFF
                k -= 1
        if cache[c + 1] == 0xFF:
            cache[c + 1] = NO_STOP
            if cache[c + 3] == 0xFF:
                cache[c + 3] = NO_STOP
    hop = 0xFFFF
    if want_stop:
        if any_star and cache[c + 3] < NO_STOP:
            hop = cache[c + 3]
        elif not any_star and cache[c + 1] < NO_STOP:
            hop = cache[c + 1]
    return (cache[c + 2] if any_star else cache[c]), hop
