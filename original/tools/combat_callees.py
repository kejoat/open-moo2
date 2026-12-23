# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Ported small routines that the auto-resolve combat calls outside its rounds (issue #119, docs/re/combat.md 7g).

Pure functions on byte buffers, checked against the original code in the routine oracle (`oracle/check_callees.py`):
the tech lookups ("best known component of a player"), the monster branch of the ship structure helper, the Antaran
fleet counters, the officer pool / removal / ship removal routines and the net presence test. Table addresses are
the original's linear addresses; the tables themselves are read from the player's own EXE at run time of the check, never
stored here.
"""
from __future__ import annotations

from dataclasses import dataclass, field

PLAYER_REC = 0xEA9
LEADER_REC = 0x3B
SHIP_REC = 0x81
STAR_REC = 0x71
TECH_KNOWN = 0x117                      # player record: one byte per tech, 3 = known
COMPUTER_BONUS = 0x8A6                  # player record: signed attack bonus of the race
N_WEAPONS = 40


def s16(v: int) -> int:
    """Signed views of 16 and 8 bit values."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s8(v: int) -> int:
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


@dataclass
class TechTables:
    """The columns of the EXE's component tables that the lookups read (read once by `read`)."""
    weapon_tech: list = field(default_factory=list)       # 0x17780d + 28 k, word: tech needed
    weapon_kind: list = field(default_factory=list)       # 0x17780f + 28 k, byte: 0 beam, 1/2 missile, 3 bomb, 4/5 special
    weapon_max: list = field(default_factory=list)        # 0x177819 + 28 k, word: top damage (ranks beams, missiles, bombs)
    weapon_rank: list = field(default_factory=list)       # 0x17781c + 28 k, byte: rank of specials
    shield_tech: list = field(default_factory=list)       # 0x1776a7 + 59 k (k 1..5)
    drive_tech: list = field(default_factory=list)        # 0x177e76 + 46 k (k 1..6)
    computer_tech: list = field(default_factory=list)     # 0x177df2 + 22 k (k 1..5)
    computer_attack: list = field(default_factory=list)   # 0x177e00 + 22 k (k 0..5)
    armour_tech: list = field(default_factory=list)       # 0x17763e + 15 k (k 2..6)

    @classmethod
    def read(cls, r16, r8) -> "TechTables":
        """Reads the weapon and equipment tables from the EXE's memory."""
        t = cls()
        t.weapon_tech = [s16(r16(0x17780D + 28 * k)) for k in range(N_WEAPONS)]
        t.weapon_kind = [r8(0x17780F + 28 * k) for k in range(N_WEAPONS)]
        t.weapon_max = [s16(r16(0x177819 + 28 * k)) for k in range(N_WEAPONS)]
        t.weapon_rank = [r8(0x17781C + 28 * k) for k in range(N_WEAPONS)]
        t.shield_tech = [s16(r16(0x1776A7 + 59 * k)) for k in range(6)]
        t.drive_tech = [s16(r16(0x177E76 + 46 * k)) for k in range(7)]
        t.computer_tech = [s16(r16(0x177DF2 + 22 * k)) for k in range(6)]
        t.computer_attack = [s16(r16(0x177E00 + 22 * k)) for k in range(6)]
        t.armour_tech = [s16(r16(0x17763E + 15 * k)) for k in range(7)]
        return t


class TechLookups:
    """0x56b26 missile, 0x568eb beam, 0x56ca2 bomb, 0x5679e shield, 0x56726 drive, 0x5680d computer, 0x5685f armour,
    0x5eb39 computer attack, 0x56d3a special weapon of a hull class. Sides below 8 are players (techs of the player
    record); 8 and above are monsters with fixed answers (side 8 is the extra opponent)."""

    def __init__(self, tables: TechTables, players: bytearray) -> None:
        self.t, self.players = tables, players

    def known(self, p: int, tech: int) -> bool:
        """Whether the empire has researched the technology."""
        return self.players[p * PLAYER_REC + TECH_KNOWN + tech] == 3

    def _best_weapon(self, p: int, kinds: tuple, default: int) -> int:
        """The strongest known weapon of the given kinds, else the default."""
        best, top = default, 0
        for k in range(N_WEAPONS):
            if self.known(p, self.t.weapon_tech[k]) and self.t.weapon_kind[k] in kinds and top < self.t.weapon_max[k]:
                best, top = k, self.t.weapon_max[k]
        return best

    def missile(self, p: int) -> int:
        """Missile an empire or monster fights with."""
        if p < 8:
            return self._best_weapon(p, (1, 2), 14)
        return {8: 0x11, 10: 0x11, 11: 0x11, 13: 0x11, 14: 0x11, 9: 0x14, 12: 0x28}.get(p, 14)

    def beam(self, p: int) -> int:
        """Beam weapon an empire or monster fights with."""
        if p < 8:
            return self._best_weapon(p, (0,), 3)
        return {8: 0xB, 9: 4, 10: 1, 13: 1, 11: 0x2A, 12: 9, 14: 0x2B}.get(p, 3)

    def bomb(self, p: int) -> int:
        """Bomb an empire or monster fights with."""
        return self._best_weapon(p, (3,), 0x15) if p < 8 else 0x18

    def shield(self, p: int) -> int:
        """Best known shield."""
        if p < 8:
            best = 0
            for k in range(1, 6):
                if self.known(p, self.t.shield_tech[k]):
                    best = k
            return best
        return {8: 7, 9: 3}.get(p, 0)

    def drive(self, p: int) -> int:
        """Best known drive."""
        if p < 8:
            best = 0
            for k in range(1, 7):
                if self.known(p, self.t.drive_tech[k]):
                    best = k
            return best
        return {8: 6, 12: 6, 13: 6, 9: 4, 11: 4, 10: 2, 14: 2}.get(p, 0)

    def computer(self, p: int) -> int:
        """Best known computer."""
        if p < 8:
            best = 0
            for k in range(1, 6):
                if self.known(p, self.t.computer_tech[k]):
                    best = k
            return best
        return 5

    def armour(self, p: int) -> int:
        """Best known armour."""
        if p < 8:
            best = 1
            for k in range(2, 7):
                if self.known(p, self.t.armour_tech[k]):
                    best = k
            return best
        if p < 10:
            return 6
        return 0 if p < 15 else 1

    def attack(self, p: int) -> int:
        """Beam attack bonus: computer plus the empire's own bonus."""
        v = self.t.computer_attack[self.computer(p)]
        if p < 8:
            v += s8(self.players[p * PLAYER_REC + COMPUTER_BONUS])
        return s16(v)

    def hull_special(self, p: int, hull: int) -> int:
        """Built-in special weapon of a hull size (fixed for monsters)."""
        if p >= 8:
            return {8: 0x25, 10: 0x2D, 13: 0x2C}.get(p, 0)
        best, rank = 0, 0
        for k in range(N_WEAPONS):
            if (k == 0x25 and hull <= 3) or (k == 0x26 and hull <= 4):
                continue
            if self.known(p, self.t.weapon_tech[k]) and self.t.weapon_kind[k] in (4, 5) and rank < self.t.weapon_rank[k]:
                best, rank = k, self.t.weapon_rank[k]
        return best


def monster_structure(owner: int, flag: int) -> int | None:
    """0x58387, the branch for sides 10..14 (monsters): structure points by owner and the ship's byte +0x13. Owners
    below 10 use the design helper; anything above 14 returns the caller's ECX (None here)."""
    table = {10: (400, 750), 11: (500, 2500), 12: (500, 2500), 13: (300, 1000), 14: (500, 1500)}
    if owner not in table:
        return None
    return table[owner][1 if flag != 0 else 0]


def net_present(star_rec: bytes | bytearray, player: int) -> int:
    """0x79cf9: bit `player` of the star record's byte +0x3f."""
    return (star_rec[0x3F] >> (player & 0x1F)) & 1


class AntaranCounters:
    """0x646f9 and 0x6474b: three 16-bit counters per hull class (arrays at 0x19117a, 0x19118c, 0x19119e)."""

    def __init__(self, a=None, b=None, c=None) -> None:
        self.a, self.b, self.c = a or [0] * 9, b or [0] * 9, c or [0] * 9

    def defence_lost(self, h: int) -> None:
        """Takes one defence of hull h out of the three counters."""
        self.a[h] = max(s16(self.a[h] - 1), 0)
        if self.b[h] > 0:
            self.b[h] = max(s16(self.b[h] - 1), 0)
            self.a[h] = s16(self.a[h] + 1)

    def offence_lost(self, h: int) -> None:
        """Takes one offence of hull h out of the counters."""
        self.b[h] = max(s16(self.b[h] - 1), 0)
        self.c[h] = max(s16(self.c[h] - 1), 0)


def officer_return_to_pool(leaders: bytearray, ships: bytearray, stars: bytearray, i: int, colony_update=None) -> None:
    """0x944a3: the leader goes back to the hire pool: detaches from its ship (when that ship still names it) or
    clears the colony governor slot of its star; state byte +0x39 = 0, level +0x37 = 0, place +0x35 = -1; a governor
    makes the colony update run (callback, 0x...e2d72 with the slot byte +0x3a)."""
    L = i * LEADER_REC
    place = s16(leaders[L + 0x35] | leaders[L + 0x36] << 8)
    if place != -1 and leaders[L + 0x39] != 5:
        kind = leaders[L + 0x23]
        if kind == 0:
            R = place * SHIP_REC
            if (ships[R + 0x74] | ships[R + 0x75] << 8) == i & 0xFFFF:
                ships[R + 0x74] = ships[R + 0x75] = 0xFF
        elif kind == 1:
            stars[place * STAR_REC + s8(leaders[L + 0x3A]) + 0x42] = 0xFF
    leaders[L + 0x39] = 0
    leaders[L + 0x37] = 0
    leaders[L + 0x35] = leaders[L + 0x36] = 0xFF
    if leaders[L + 0x23] == 1 and colony_update:
        colony_update(s8(leaders[L + 0x3A]))


def officer_remove(leaders: bytearray, ships: bytearray, stars: bytearray, i: int, colony_update=None) -> None:
    """0x941c6: the leader leaves the game: like the pool routine but state +0x39 = 0xfe, a governor slot is only
    cleared when the slot byte is 0..7 and a ship officer always clears the ship's leader word."""
    L = i * LEADER_REC
    place = s16(leaders[L + 0x35] | leaders[L + 0x36] << 8)
    if place > -1:
        if leaders[L + 0x23] == 1:
            slot = s8(leaders[L + 0x3A])
            if -1 < slot < 8:
                stars[place * STAR_REC + slot + 0x42] = 0xFF
        else:
            R = place * SHIP_REC
            ships[R + 0x74] = ships[R + 0x75] = 0xFF
    leaders[L + 0x39] = 0xFE
    leaders[L + 0x37] = 0
    leaders[L + 0x35] = leaders[L + 0x36] = 0xFF
    if leaders[L + 0x23] == 1 and colony_update:
        colony_update(s8(leaders[L + 0x3A]))


def remove_campaign_ship(leaders: bytearray, ships: bytearray, stars: bytearray, ship: int, colony_update=None) -> None:
    """0xa163a: removes a campaign ship: the first ship officer (kind 0, place = this ship, level above 0) goes back to the
    pool; then the ship's location word becomes 0xffff and its mode byte 5."""
    for i in range(0x43):
        L = i * LEADER_REC
        if leaders[L + 0x23] == 0 and (leaders[L + 0x35] | leaders[L + 0x36] << 8) == ship & 0xFFFF \
                and s8(leaders[L + 0x37]) > 0:
            officer_return_to_pool(leaders, ships, stars, i, colony_update)
            break
    R = ship * SHIP_REC
    ships[R + 0x65] = ships[R + 0x66] = 0xFF
    ships[R + 0x64] = 5
