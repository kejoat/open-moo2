# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Own model of the ground fights of Master of Orion II 1.31 (issue #105, docs/re/combat.md section 7c).

Ports the four routines that fight a boarding or an invasion: the troop-strength block of a player (0xec15c with the
three best-technology lookups 0xdc323, 0xdc416, 0xdc449), the set-up of one side (0xec3ce), one round (0xec4fe) and the
set-up of both sides (0xec767). A side is a 0x37-byte block that the model keeps byte for byte, so that the oracle
check (`oracle/check_ground.py`) compares every byte. All arithmetic follows the original's integer widths.

Side block (own field names, offsets are the original's):
  +0x00 u16 player            +0x02..0x0a  four u16 strengths per troop class (class 0..3; the fifth slot is the
  +0x0a..0x14 five u16 unit counts per class (class 0..4; slot 1 holds the fighting troops of a boarding)
  +0x12..0x16 u8 hit points per unit of class 0..3 (these bytes overlap the fifth count and the class byte)
  +0x16 u8 current class   +0x17 u8 hits taken by the front unit   +0x18 u8 class that was hit but survived (0xff = none)
  +0x19 u8 class of the unit killed this round (0xff = none)   +0x22 u16 the other player
  +0x24 .. 0x36: the 0x13-byte troop block of the player (below); its word at +0x10 is the side's own bonus (+0x34).
No game data here: the tables come in as numbers (`GroundRules`, read from the EXE by the oracle check or made up
by the tests).
"""
from __future__ import annotations

from dataclasses import dataclass, field

BLOCK = 0x37
TROOP = 0x13


def s8(v: int) -> int:
    """Signed views of 8 and 16 bit values."""
    v &= 0xFF
    return v - 256 if v >= 128 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 65536 if v >= 32768 else v


@dataclass
class GroundRules:
    """Numbers the ground routines read from the EXE's tables."""
    # armour k = 0..6: tech word (0xdc323 looks at k = 6 .. 1), the two stat bytes copied into the troop block
    armour_tech: list = field(default_factory=lambda: [0] * 7)
    armour_a: list = field(default_factory=lambda: [0] * 7)
    armour_b: list = field(default_factory=lambda: [0] * 7)
    # rifle k = 0..5 (0xdc416 looks at k = 5 .. 1), shield k = 0..1 (0xdc449 looks at k = 1)
    rifle_tech: list = field(default_factory=lambda: [0] * 6)
    rifle_a: list = field(default_factory=lambda: [0] * 6)
    rifle_b: list = field(default_factory=lambda: [0] * 6)
    shield_tech: list = field(default_factory=lambda: [0] * 2)
    shield_a: list = field(default_factory=lambda: [0] * 2)
    shield_b: list = field(default_factory=lambda: [0] * 2)
    # the block of a side that is no player (player number 8 and above): six constant bytes
    other_armour_a: int = 0
    other_armour_b: int = 0
    other_rifle_a: int = 0
    other_rifle_b: int = 0
    other_shield_a: int = 0
    other_shield_b: int = 0
    level: int = 0          # byte global 0x191cb0 (game difficulty); read by the troop block


def _known(rec: bytes, tech: int) -> bool:
    """Whether the empire has researched the technology."""
    i = 0x117 + s16(tech)
    return 0 <= i < len(rec) and rec[i] == 3


def best_armour(rules: GroundRules, rec: bytes) -> int:
    """0xdc323: highest armour k = 6 .. 1 whose technology byte is 3 (known), else 0."""
    for k in range(6, 0, -1):
        if _known(rec, rules.armour_tech[k]):
            return k
    return 0


def best_rifle(rules: GroundRules, rec: bytes) -> int:
    """0xdc416: highest rifle k = 5 .. 1 whose technology byte is 3, else 0."""
    for k in range(5, 0, -1):
        if _known(rec, rules.rifle_tech[k]):
            return k
    return 0


def best_shield(rules: GroundRules, rec: bytes) -> int:
    """0xdc449: 1 when the one ground shield technology is known, else 0."""
    return 1 if _known(rec, rules.shield_tech[1]) else 0


def troop_block(rules: GroundRules, players: bytes, player: int, flag: int) -> bytearray:
    """0xec15c: the 0x13-byte troop block of player `player` (the number is a signed word; 8 and above is no player).
    `flag` is the byte argument that switches on bonus 0xe."""
    b = bytearray(TROOP)
    p = s16(player)
    if p >= 8:
        b[0], b[1], b[2], b[3], b[4] = 10, 10, 1, 10, 1
        b[5], b[6] = rules.other_armour_a, rules.other_armour_b
        b[9], b[0xA] = rules.other_rifle_a, rules.other_rifle_b
        b[7], b[8] = rules.other_shield_a, rules.other_shield_b
        b[0xF] = (rules.level * 2 - 4) & 0xFF
        return b
    rec = players[p * 0xEA9:(p + 1) * 0xEA9]
    if rec[0x120] == 3:
        b[0] = 10
    if rec[0x12F] == 3:
        b[1], b[2] = 10, 1
    if rec[0x1A7] == 3:
        b[3], b[4] = 10, 1
    a = best_armour(rules, rec)
    b[5], b[6] = rules.armour_a[a], rules.armour_b[a]
    r = best_rifle(rules, rec)
    b[9], b[0xA] = rules.rifle_a[r], rules.rifle_b[r]
    s = best_shield(rules, rec)
    b[7], b[8] = rules.shield_a[s], rules.shield_b[s]
    b[0xB] = rec[0x8A7]
    if rec[0x8AA] != 0:
        b[0xC] = 1
    elif rec[0x8A9] != 0:
        b[0xD] = 0xF6
    if rec[0x8AC] != 0 and flag != 0:
        b[0xE] = 10
    b[0xF] = 0 if rec[0x28] == 0x64 else (rules.level - 2) & 0xFF
    return b


def _w(buf: bytearray, off: int) -> int:
    return buf[off] | buf[off + 1] << 8


def _set_w(buf: bytearray, off: int, v: int) -> None:
    v &= 0xFFFF
    buf[off], buf[off + 1] = v & 0xFF, v >> 8


def settle_class(S: bytearray) -> None:
    """The class pointer moves up while its count is 0 (class 4 at most), then the hit counter resets
    (the tail of 0xec3ce)."""
    while _w(S, 0xA + 2 * S[0x16]) == 0 and S[0x16] < 4:
        S[0x16] = (S[0x16] + 1) & 0xFF
    S[0x17] = 0


def side_setup(S: bytearray, P: bytes | bytearray, Q: bytes | bytearray | None) -> None:
    """0xec3ce: fill the four class strengths (+2..+8) and hit points (+0x12..+0x15) of side block S from its own
    troop block P and the other side's troop block Q (None = no other block)."""
    base = (P[6] + P[0] + P[8] + P[0xA]) & 0xFFFF
    t = (s8(P[0xD]) + s8(P[0xB]) + P[0xE] + s8(P[0xF]) + _w(P, 0x10)) & 0xFFFF
    for i in (3, 2, 1, 0):
        if i == 3:
            if Q is not None:
                _set_w(S, 2 + 2 * i, Q[6] + Q[0] + Q[8] + Q[0xA])
            else:
                _set_w(S, 2 + 2 * i, 0)
        else:
            _set_w(S, 2 + 2 * i, base)
        _set_w(S, 2 + 2 * i, _w(S, 2 + 2 * i) + t)
        S[0x12 + i] = (P[0xC] + 1) & 0xFF
        if i == 0:
            _set_w(S, 2, _w(S, 2) + 10)
            S[0x12] = (S[0x12] + 1) & 0xFF
            _set_w(S, 2, _w(S, 2) + P[1])
            S[0x12] = (S[0x12] + P[2]) & 0xFF
        elif i == 1:
            _set_w(S, 4, _w(S, 4) + P[3])
            S[0x13] = (S[0x13] + P[4]) & 0xFF
        elif i == 2:
            _set_w(S, 6, _w(S, 6) - 0xA)
        else:
            _set_w(S, 8, _w(S, 8) - 0x14)
    S[0x16] = 0
    S[0x18] = 0xFF
    S[0x19] = 0xFF
    settle_class(S)


def board_setup(rules: GroundRules, players: bytes, a_player: int, a_count: int, a_bonus: int,
                b_player: int, b_count: int, b_bonus: int, flag: int = 0) -> tuple[bytearray, bytearray]:
    """0xec767: the two side blocks of a boarding: side A (player a_player, a_count fighters at class 1, bonus a_bonus)
    against side B."""
    A, B = bytearray(BLOCK), bytearray(BLOCK)
    for X, me, other, cnt in ((A, a_player, b_player, a_count), (B, b_player, a_player, b_count)):
        _set_w(X, 0x1A, 0xFFFF)
        _set_w(X, 0x20, 0)
        _set_w(X, 0, me)
        _set_w(X, 0xC, cnt)
        _set_w(X, 0x22, other)
    A[0x24:0x24 + TROOP] = troop_block(rules, players, _w(A, 0), flag)
    _set_w(A, 0x34, a_bonus)
    B[0x24:0x24 + TROOP] = troop_block(rules, players, _w(A, 0x22), flag)
    _set_w(B, 0x34, b_bonus)
    side_setup(A, A[0x24:0x24 + TROOP], B[0x24:0x24 + TROOP])
    side_setup(B, B[0x24:0x24 + TROOP], A[0x24:0x24 + TROOP])
    return A, B


def _hit(S: bytearray) -> None:
    """The losing side of a round takes one hit (0xec4fe)."""
    S[0x17] = (S[0x17] + 1) & 0xFF
    cls = S[0x16]
    if S[0x17] == S[0x12 + cls]:
        S[0x19] = cls
        _set_w(S, 0xA + 2 * cls, _w(S, 0xA + 2 * cls) - 1)
        S[0x17] = 0
        if _w(S, 0xA + 2 * S[0x16]) == 0:
            while _w(S, 0xA + 2 * S[0x16]) == 0 and S[0x16] < 4:
                S[0x16] = (S[0x16] + 1) & 0xFF
            S[0x17] = 0
    else:
        S[0x18] = cls


def round_(rnd, A: bytearray, B: bytearray) -> None:
    """0xec4fe: one round. Both sides roll 1..100 (A first) on top of the strength of their front class; the side with
    the lower total (both on a tie) takes one hit. The kill flag +0x19 of a side holds the class of the unit it lost."""
    sa = s16(_w(A, 2 + 2 * A[0x16]) + rnd(100))
    sb = s16(_w(B, 2 + 2 * B[0x16]) + rnd(100))
    A[0x18] = A[0x19] = 0xFF
    if sa <= sb:
        _hit(A)
    B[0x18] = B[0x19] = 0xFF
    if sa >= sb:
        _hit(B)
