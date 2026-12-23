# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's empire rating table (#147): the 21-byte record per empire that the data pass and the
research pass build (`compute_empire_ratings`, 0xDC47C) and the refit desirability of a ship (`refit_desirability`,
0xD33D1) that reads it.

Record per empire (own names; offsets in the record):
  +0 best shield level, +2 best armour level, +4 best computer level, +6 best fuel cell, +7 best planetary shield,
  +0xB best drive, +0xC strength class of the best beam-like weapon (research cost of its field / 100),
  +0xE the same for weapons 14..20, +0x10 / +0x11 ground troop rating (byte / word)   -- the empire's own values;
  +1, +3, +5, +8, +0xA, +0xD, +0xF, +0x13 counters of how far the other empires lead (built from the pairwise
  differences, three times as much for empires in contact, a random +-1 for equal levels),
  +0x14 one while the empire cannot reach a free planet.
The pass clears the whole table, fills the own values of every living empire, then adds the pairwise terms. The best free
planet search is a hook (`best_planet`). Checked by `oracle/check_ai_helpers.py` stages `techrec` and `refit`.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
import ground as G  # noqa: E402
from economy import s8, s16  # noqa: E402

REC = 0x15
P_TECH = 0x117
P_ALIVE, P_KIND, P_PERSONALITY, P_CONTACT = 0x24, 0x28, 0x27, 0x584
T_PLANETARY_SHIELDS = (0x198, 0x199, 0x19D)       # tech state offsets of the three planetary shield levels (best first)
T_COLONY_TECH = 0x1CF
WEAPON_LOW, WEAPON_MID, WEAPON_HIGH = 1, 14, 21    # weapon ids 1..13 and 14..20 feed record bytes +0xC and +0xE


def known(rec: bytes, tech: int) -> bool:
    """Whether the empire has researched the technology."""
    return rec[P_TECH + tech] == 3


def best_level(rec: bytes, techs: list, top: int) -> int:
    """Highest level k = top .. 1 whose technology is known, else 0."""
    for k in range(top, 0, -1):
        if known(rec, techs[k]):
            return k
    return 0


def weapon_class(rules, wid: int) -> int:
    """Research cost of the weapon's field divided by 100, as a byte."""
    f = rules.app_field[rules["design.weapon"][wid][0]]
    return (rules.field_cost[f] // 100) & 0xFF


def own_ratings(rules, ground_rules, players: bytes, p: int, difficulty: int, out: bytearray) -> None:
    """First part of the pass for living empire `p`: the empire's own values."""
    rec = players[p * E.PLAYER_SIZE:(p + 1) * E.PLAYER_SIZE]
    b = p * REC
    out[b] = best_level(rec, [r[0] for r in rules["design.shield"]], 5)
    out[b + 2] = best_level(rec, ground_rules.armour_tech, 6)
    out[b + 4] = best_level(rec, [r[0] for r in rules["design.computer"]], 5)
    out[b + 6] = best_level(rec, [r[0] for r in rules["design.fuel"]], 5)
    out[b + 7] = 3 if rec[T_PLANETARY_SHIELDS[0]] == 3 else 2 if rec[T_PLANETARY_SHIELDS[1]] == 3 else int(rec[T_PLANETARY_SHIELDS[2]] == 3)
    out[b + 0xB] = best_level(rec, [r[0] for r in rules["design.drive"]], 6)
    for wid in range(1, 14):
        if known(rec, rules["design.weapon"][wid][0]):
            out[b + 0xC] = max(out[b + 0xC], weapon_class(rules, wid))
    for wid in range(14, 21):
        if known(rec, rules["design.weapon"][wid][0]):
            out[b + 0xE] = max(out[b + 0xE], weapon_class(rules, wid))
    t = G.troop_block(ground_rules, players, p, 1)
    word = (s8(t[13]) + t[10] + t[8] + t[6] + t[0] + s8(t[11]) + t[3]) & 0xFFFF
    word = (word + t[14] // 2) & 0xFFFF
    word = (word + (t[1] >> 2)) & 0xFFFF
    struct.pack_into("<H", out, b + 0x11, word)
    out[b + 0x10] = ((s8(t[12]) + 1 + s8(t[4])) * 4 + s8(t[2])) & 0xFF


def compute_empire_ratings(rules, ground_rules, players: bytes, n_players: int, difficulty: int, rng,
                           best_planet: Callable[[int], int]) -> bytearray:
    """0xDC47C: the whole rating table (8 x 21 bytes)."""
    out = bytearray(8 * REC)
    ground_rules.level = difficulty
    alive = [players[p * E.PLAYER_SIZE + P_ALIVE] == 0 for p in range(n_players)]
    for p in range(n_players - 1, -1, -1):
        if alive[p]:
            own_ratings(rules, ground_rules, players, p, difficulty, out)
    for p in range(n_players - 1, -1, -1):
        if not alive[p]:
            continue
        rec = players[p * E.PLAYER_SIZE:(p + 1) * E.PLAYER_SIZE]
        b = p * REC
        for q in range(n_players - 1, -1, -1):
            if q != p and alive[q]:
                a = q * REC
                contact = rec[P_CONTACT + q] != 0
                mul = 3 if contact else 1
                diff = {k: out[a + k] - out[b + k] for k in (0, 2, 4, 7, 0xC, 0xE)}
                d_troop = out[a + 0x10] - out[b + 0x10]
                d_word = s16(struct.unpack_from("<H", out, a + 0x11)[0] - struct.unpack_from("<H", out, b + 0x11)[0])
                for k, dst in ((0, 1), (2, 3), (4, 5)):
                    d = s16(diff[k])
                    if d == 0:
                        out[b + dst] = (out[b + dst] + rng.rnd(2) - 1) & 0xFF
                    elif d > 0:
                        out[b + dst] = (out[b + dst] + d * mul) & 0xFF
                if s16(diff[7]) > 0 and contact:
                    out[b + 8] = (out[b + 8] + s16(diff[7])) & 0xFF
                for k, dst in ((0xC, 0xD), (0xE, 0xF)):
                    d = s16(diff[k])
                    if d == 0:
                        out[b + dst] = (out[b + dst] + rng.rnd(2) - 1) & 0xFF
                    elif d > 0:
                        out[b + dst] = (out[b + dst] + d * mul) & 0xFF
                if contact:
                    out[b + 0xA] = (out[b + 0xA] + 1) & 0xFF
                    gain = 1
                    if d_troop > 0 and d_word > 0:
                        gain = E.tdiv(d_troop * d_word, 20)      # 32-bit product, C division, kept as a word
                    elif d_troop > 0:
                        gain = d_troop >> 2
                    elif d_word > 0:
                        gain = d_word // 5
                    if s16(gain) == 0:
                        gain = 1
                    out[b + 0x13] = (out[b + 0x13] + gain) & 0xFF
            kind = rec[P_KIND]
            if kind in (1, 3):
                if kind == 1:
                    out[b + 1] = (out[b + 1] + 1) & 0xFF
                out[b + 5] = (out[b + 5] + 1) & 0xFF
            if rec[P_PERSONALITY] == 2:
                out[b + 1] = (out[b + 1] + 1) & 0xFF
                out[b + 5] = (out[b + 5] + 1) & 0xFF
        out[b + 0x14] = 0 if rec[T_COLONY_TECH] == 3 or s16(best_planet(p)) != -1 else 1
    return out


def refit_desirability(rules, ratings: bytes, players: bytes, ship: bytes) -> int:
    """0xD33D1: how much better the empire's technology is than the ship's design (a weighted sum of level gaps), 0 when the ship is
    the empire's current design of its hull class. `ship` is the 0x81-byte ship record."""
    owner = s8(ship[0x63])
    if s8(ship[0x5D]) != owner:
        return 0
    a = owner * REC
    d = 0
    if ship[0x12] < ratings[a]:
        d = (ratings[a] - ship[0x12]) * 10
    if ship[0x15] < ratings[a + 4]:
        d += (ratings[a + 4] - ship[0x15]) * 7
    if ship[0x16] < ratings[a + 2]:
        d += (ratings[a + 2] - ship[0x16]) * 5
    best_beam = best_other = 0
    for slot in range(7, -1, -1):
        wid = s16(struct.unpack_from("<h", ship, 0x1C + slot * 8)[0])
        if wid != 0:
            v = weapon_class(rules, wid)
            kind = rules["design.weapon"][wid][1]
            if kind == 0:
                best_beam = max(best_beam, v)
            elif kind < 3:
                best_other = max(best_other, v)
    if best_beam != 0 and best_beam < ratings[a + 0xC]:
        d += (ratings[a + 0xC] - best_beam) * 8
    if best_other != 0 and best_other < ratings[a + 0xE]:
        d += (ratings[a + 0xE] - best_other) * 6
    if d != 0 and ship[0x10] < 5:
        o = owner * E.PLAYER_SIZE + 0x326 + ship[0x10] * 99
        if bytes(ship[:99]) == bytes(players[o:o + 99]):
            d = 0
    return d
