# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's ship strength rating (#147): how strong a ship is against a foe, the rating the AI's needs
pass (`ai_needs.py`) and fleet planners read from the strength tables of the data pass.

Ported (own names; routine addresses in docs/re/labels.csv):
- `strength_vs_shield` (0x5EF4B): the sum over the eight weapon slots of count x damage after the foe's shield, scaled
  by the ship's computer attack and the foe's defence (beams), by the weapon kind (missiles of one launcher, torpedoes,
  bombs) and the weapon modifiers (`modified_weapon_strength`, 0x5EE27); then by the shield gap and, with Tactical
  Combat on, by the ship's current structure (`strength_hits_modifier`, 0x5EED4);
- `strength_vs_ships` (0x5EF17) with the best shield of the foe (0x5F871), `strength_in_nebula` (0x5EF09, shield 0);
- `strength_vs_planetary_shield` (0x5F379): four values, one per planetary shield level;
- helpers: `base_defence` (0x5EAE9), `attack_bonus` (the weapons term of 0x54E5B), `max_hits` (0x5F2F6),
  `current_hits` (0x5F2C3), `best_point_defence_weapon` (0x5699C).
Rule values: `ai.rules` tables `ai.drive_defence` and `ai.planet_shield_threshold` (documented in ai-colonies.md), the
rest are the design / combat tables (weapons, modifiers, shields, computers, armour, hulls, crew). The tactical flag
`tactical_off` is the original's global 0x191CB4 (1 = Tactical Combat off: the ship is first brought up to the
empire's best equipment by the strategic update).
Checked by `oracle/check_ai_helpers.py` stages `strength` and `bombstrength`.
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import combat_callees as CC  # noqa: E402
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
from economy import s8, s16, tdiv  # noqa: E402

SHIP = 0x81
DRIVE_DEFENCE = (0, 6, 8, 10, 12, 14, 16)                 # defence term per drive type (x 5 in `base_defence`)
PLANET_SHIELD_THRESHOLD = (2, 7, 12, 22)                  # damage a planetary shield of level 0..3 takes off a shot
MAX_STRENGTH = 64000
MOD_BITS = (1, 2, 5, 7, 8, 9, 10, 11, 12, 13, 14)         # weapon modifier bits that change a weapon's strength
W_SPECIALS = 0x17
OFFSET_STRUCT_DAMAGE, OFFSET_ARMOUR_DAMAGE = 0x7D, 0x7B


def u32(v: int) -> int:
    return v & 0xFFFFFFFF


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


@dataclass
class PowerWorld:
    """What the strength routines read: the tables of the game, the rules and the global flag."""
    g: "E.Game"
    rules: object                       # ship_design.Rules
    crew: list                          # combat.crew rows
    tactical_off: int = 0
    drive_defence: tuple = DRIVE_DEFENCE
    world: object = field(default=None)

    def __post_init__(self) -> None:
        self.world = S.World(self.rules, self.g.players.data, 0, self.g.num_players)
        self.world.globals["tactical_off"] = self.tactical_off

    @property
    def lk(self):
        """The design lookups of the strength calculation."""
        return self.world.lookups()

    def player(self, p: int, off: int) -> int:
        return self.g.players.u8(p, off)


def best_point_defence_weapon(pw: PowerWorld, p: int) -> int:
    """0x5699C: the known beam weapon (id 0..39) with the point defence flag and the largest damage (first on ties),
    3 when none (4 for sides that are no player)."""
    if p >= 8:
        return 4
    wd = pw.rules["design.weapon"]
    flags = pw.rules["design.weapon_flags"]
    best, top = 3, 0
    for k in range(40):
        if pw.lk.known(p, wd[k][0]) and flags[k][2] & 4 and wd[k][1] == 0 and top < s16(wd[k][5]):
            best, top = k, s16(wd[k][5])
    return best


def modified_weapon_strength(pw: PowerWorld, strength: int, mods: int) -> int:
    """0x5EE27: strength x (100 + the percent of every set modifier bit) / 100, at most 64000."""
    mod = pw.rules["design.weapon_mod"]
    total = 100
    for bit in MOD_BITS:
        if (mods >> bit) & 1:
            total = (total + mod[bit][1]) & 0xFFFF
    v = u32(tdiv(s16(total) * (strength & 0xFFFF), 100))
    return min(v, MAX_STRENGTH) if v <= 0xFFFFFFFF else MAX_STRENGTH


def strength_hits_modifier(hits: int) -> int:
    """0x5EED4: the percent of the strength a ship with `hits` points left keeps: below 100 the shortfall counts a tenth,
    above 100 a quarter."""
    h = s16(hits)
    if h <= 100:
        return tdiv(100 - h, 10) + h
    return tdiv(h - 100, 4) + 100


def base_defence(pw: PowerWorld, foe: int) -> int:
    """0x5EAE9: defence value of a foe: 5 x the drive's defence term, plus the empire's own bonus and 20 for the
    fast-ships pick (players only)."""
    v = s8(pw.drive_defence[pw.lk.drive(foe)] & 0xFF) * 5
    if foe < 8:
        v += s8(pw.player(foe, 0x8A5))
        if pw.player(foe, 0x8BC):
            v += 0x14
    return v


def attack_bonus(pw: PowerWorld, i: int) -> int:
    """The attack value the strength routine uses (the weapons output of 0x54E5B with Tactical Combat on, else the owner's
    best computer plus the empire bonus after the strategic update)."""
    ships = pw.g.ships
    owner = ships.i8(i, 0x63)
    if pw.tactical_off:
        v = pw.rules["design.computer"][pw.lk.computer(owner)][7]
        if owner < 8:
            v += s8(pw.player(owner, 0x8A6))
        S.update_strategic_ship(pw.world, ships.data, i)
        return s16(v)
    comp = pw.rules["design.computer"][ships.u8(i, 0x15)][7]
    if (ships.u8(i, W_SPECIALS) >> 5) & 1:
        comp += 0x32
    v = s16(comp)
    officer = ships.i16(i, 0x74)
    if officer >= 0:
        v += weaponry_bonus(pw, officer)
    level = ships.u8(i, 0x71)
    v = s16(v + pw.crew[level][1])
    if owner < 8:
        v = s16(v + s8(pw.player(owner, 0x8A6)))
    return v


def weaponry_bonus(pw: PowerWorld, lid: int) -> int:
    """0x367AE: (level + 1) x 5 with the weapons skill, (level + 1) x 15 / 2 with the improved one."""
    ld = pw.g.leaders
    bits = ld.u8(lid, 0x2B)
    level = E.officer_level(pw.g, lid)
    if bits & 0x40:
        return s16((level + 1) * 5)
    if bits & 0x80:
        return s16(tdiv((level + 1) * 15, 2))
    return 0


def max_hits(pw: PowerWorld, i: int) -> int:
    """0x5F2F6 (low 16 bits are used by the callers)."""
    ships = pw.g.ships
    owner = ships.i8(i, 0x63)
    if pw.tactical_off:
        hull = ships.u8(i, 0x10)
        auto = s16(pw.rules["design.hull"][hull][8])
        best = pw.lk.armour(owner)
        if best > 0:
            return tdiv(s16(pw.rules["design.armour"][best][1]) * auto, 100) + auto
        return auto
    if owner < 10:
        base = S.design_structure(pw.world, bytes(ships.data[i * SHIP:i * SHIP + 99]), 0)
    else:
        table = {10: (400, 750), 11: (500, 2500), 12: (500, 2500), 13: (300, 1000), 14: (500, 1500)}
        base = table[owner][1 if ships.u8(i, 0x13) else 0] if owner in table else 0
    return u32(base + S.ship_armour_hits(pw.world, ships.data, i))


def current_hits(pw: PowerWorld, i: int) -> int:
    """0x5F2C3: maximum minus the structure damage (and, with Tactical Combat on, the armour damage), 16 bits."""
    ships = pw.g.ships
    v = s16(max_hits(pw, i)) - ships.u16(i, OFFSET_STRUCT_DAMAGE)
    if not pw.tactical_off:
        v -= ships.u16(i, OFFSET_ARMOUR_DAMAGE)
    return s16(v)


def shield_value_of(pw: PowerWorld, foe: int) -> int:
    """0x5F871: shield strength of the best shield the foe knows (side 8: 6, side 9: 8, 10..14: 0)."""
    if foe < 8:
        return s16(pw.rules["design.shield"][pw.lk.shield(foe)][13])
    return {8: 6, 9: 8}.get(foe, 0)


def strength_vs_shield(pw: PowerWorld, i: int, foe: int, shield: int) -> int:
    """0x5EF4B for ship `i`, the foe empire `foe` and the foe's shield value (32-bit result, at most 64000)."""
    ships = pw.g.ships
    rec = ships.data
    base = i * SHIP
    owner = ships.i8(i, 0x63)
    attack = attack_bonus(pw, i)
    dcv = base_defence(pw, foe)
    wd = pw.rules["design.weapon"]
    total = 0
    for j in range(8):
        o = base + 0x1C + 8 * j
        wid = s16(struct.unpack_from("<h", rec, o)[0])
        if wid <= 0:
            continue
        cnt = rec[o + 3]
        mods = struct.unpack_from("<H", rec, o + 5)[0]
        if (mods & 0x40) == 0 and wid != 0x22 and wid != 0x0D:
            ecx = cnt
            if wid == 0x1F:
                wid, ecx = best_point_defence_weapon(pw, owner), cnt * 3
            elif wid in (0x1E, 0x1D):
                wid, ecx = pw.lk.bomb(owner), cnt * 3
            elif wid == 0x1C:
                wid, ecx = 0x1B, cnt * 3
            elif wid == 0x24:
                ecx = cnt * 3
            dmg = s16(wd[wid][5])
            if mods & 2:
                dmg = s16(tdiv(dmg * 50 + 50, 100) + dmg)
            elif mods & 4:
                dmg = s16(tdiv(dmg * 50 + 50, 100))
            val = max(0, dmg - s16(shield))
            ecx = s32(s16(ecx) * val)
        else:
            dmg, ecx = s16(wd[wid][5]), s32(cnt * s16(wd[wid][5]))
        if u32(ecx) != 0 and wd[wid][1] <= 5:
            third = u32(ecx * 3) >> 2
            kind = wd[wid][1]
            if kind == 0:
                att = attack + 0x32 - dcv
                if mods != 0:
                    att += 25
                att = s16(att)
                att = 10 if att < 10 else 100 if att > 100 else att
                ecx = u32(att * s32(ecx)) // 100
            elif kind == 1:
                if rec[o + 7] == 2:
                    ecx = third
            elif kind == 2:
                ecx = third
            elif kind == 3:
                ecx = 0
        total += modified_weapon_strength(pw, ecx & 0xFFFF, mods)
    gap = s16(pw.lk.shield(owner) - ships.u8(i, 0x12))
    factor = 100 if gap >= 0 else 100 - abs(gap) * 10
    factor = 10 if s16(factor) <= 10 else s16(factor)
    total = u32(factor * total) // 100
    if pw.tactical_off:
        return min(total, MAX_STRENGTH)
    hits = s16(s16(max_hits(pw, i)) - ships.u16(i, OFFSET_STRUCT_DAMAGE) - ships.u16(i, OFFSET_ARMOUR_DAMAGE))
    scaled = u32(s32(s16(strength_hits_modifier(hits)) * total)) // 100
    return min(max(int(total > 0), scaled), MAX_STRENGTH)


def strength_vs_ships(pw: PowerWorld, i: int, foe: int) -> int:
    """0x5EF17."""
    return strength_vs_shield(pw, i, foe, shield_value_of(pw, foe))


def strength_in_nebula(pw: PowerWorld, i: int, foe: int) -> int:
    """0x5EF09: the same without a shield (a nebula strips shields)."""
    return strength_vs_shield(pw, i, foe, 0)


def strength_vs_planetary_shield(pw: PowerWorld, i: int) -> list:
    """0x5F379: four u16 values, the bomb strength against a planetary shield of level 0..3."""
    ships = pw.g.ships
    wd = pw.rules["design.weapon"]
    acc = [0, 0, 0, 0]
    if pw.tactical_off == 1:
        acc[0] = u32(ships.u8(i, 0x10) * ships.u8(i, 0x10) * 10)
        for k in range(1, 4):
            acc[k] = (acc[0] + k - 1) // k
    else:
        for j in range(8):
            o = i * SHIP + 0x1C + 8 * j
            wid = s16(struct.unpack_from("<h", ships.data, o)[0])
            if wid > 0:
                dmg = s16(wd[wid][5])
                dmg = tdiv(dmg, 2) if wd[wid][1] in (0, 2) else dmg
                for k in range(4):
                    v = s32((dmg - PLANET_SHIELD_THRESHOLD[k]) * ships.data[o + 3])
                    acc[k] = u32(acc[k] + (v if v > 0 else 0))
    out = []
    for k in range(4):
        v = u32(s32(acc[k] * s16(current_hits(pw, i)))) // (s16(max_hits(pw, i)) & 0xFFFFFFFF)
        out.append(MAX_STRENGTH if v > MAX_STRENGTH else v)
    return out
