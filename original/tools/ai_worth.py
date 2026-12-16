# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Model of the classic AI's planet worth routines (#147): the value of a planet or colony to an empire, the base table
the data pass fills for every empire and planet, and the helpers it needs.

Ported (own names, routine addresses in docs/re/labels.csv):
- `uncolonized_worth` (0xD27A7): worth of a free planet to an empire (population, minerals, food, specials, climate and
  gravity factors, race trait);
- `colony_worth` (0xD2CAE): worth of a colony to an empire (production of the colony's dominant race and of the empire,
  population room, climate and gravity factors, government, specials; adds an eighth of the proximity worth from
  difficulty 2 on);
- `proximity_worth` (0xD2AEA): worth from the neighbourhood (stars of the colony's owner within ship range);
- `base_planet_values` (0xD302E): the table of every empire's worth of every planet inside its extended range.

The base table is `bytes(8 * 0x2D0)`: per empire 360 u16 worths. Checked against the routine oracle by
`oracle/check_ai_helpers.py` (stages `uncolonized`, `colony`, `proximity`, `base`). The production caches of the
original's per-race base routines are not modelled (a cache hit repeats the value of the first call for the same
colony and empire; the oracle clears them before each call).
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_data as D  # noqa: E402
import economy as E  # noqa: E402
from economy import s8, s16, tdiv  # noqa: E402

PLANET_SLOTS = 360
# player record offsets (own names)
P_TECH_POP5, P_TECH_FOOD, P_TECH_GRAV, P_TECH_RESEARCH = 0x11A, 0x134, 0x19A, 0x16B
P_ABOVE_WORKERS = 0x8A0                    # racial trait byte: -50 / 0 / +50 / +100 percent style factor of the worth tables
P_LOW_G, P_HIGH_G, P_WATER_DWELLER_FLAG, P_UNDERGROUND = 0x8A9, 0x8AA, 0x8AB, 0x8AC
P_FOOD_PICK, P_INDUSTRY_PICK, P_RESEARCH_PICK = 0x8A1, 0x8A2, 0x8A3
P_NO_FOOD, P_POOR_FOOD = 0x8B1, 0x8B0
P_NO_PROXIMITY_TECH = 0x11C
MINERALS_PER_MINE = E.MINERAL_INDUSTRY
CLIMATE_MAINT = (50, 25, 0, 25, 0, 0, 0, 0, 0, 0)       # same table as economy.MAINTENANCE_PERCENT


# a quirk of the original the model keeps (the oracle check turns it off to show it would notice)
QUIRKS = {"flags_of_dominant_race": True}


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def _clamp(v: int) -> int:
    """`0xFFFE < v` (signed) gives 0xFFFF; a negative value passes through."""
    return 0xFFFF if v > 0xFFFE else v


def uncolonized_worth(g: "E.Game", planet: int, player: int) -> int:
    """0xD27A7: worth of a free planet to `player` (low 16 bits of the result are stored by the callers; the value can
    be negative)."""
    pl, pp = g.planets, g.players
    if pl.u8(planet, 4) != 3:
        return 0
    size = pl.u8(planet, 5)
    bonus5 = 5 if pp.u8(player, P_TECH_POP5) == 3 else 0
    maxpop = s16(E.max_pop_for_player(g, planet, player))
    sub = (size + 1) * 2 if pp.u8(player, P_UNDERGROUND) else 0
    pops = s16(sub + bonus5 + maxpop)
    ptype = pl.u8(planet, 8)
    climate_hi = ptype in (5, 6)
    food = pl.u8(planet, 0xB)
    grav_tech = pp.u8(player, P_TECH_GRAV) == 3
    if food == 0 and pp.u8(player, P_TECH_FOOD) == 3:
        food = 1
    trait = pp.u8(player, P_ABOVE_WORKERS)
    mpm = MINERALS_PER_MINE[pl.u8(planet, 0xA)]
    third = s16(tdiv((mpm + 1) * pops, 3))
    w = 0
    if trait == 0:
        w = mpm * 0x4B + third * 2
    elif trait == 0x32:
        w = mpm * 0x46 + third * 3
    elif trait == 100:
        w = mpm * 0x41 + (third << 2)
    elif trait == 0xCE:
        w = mpm * 0x50 + third
    if pp.u8(player, P_NO_FOOD) == 0:
        w += food * (0x4B if pp.u8(player, P_POOR_FOOD) else 0x96)
    special = pl.u8(planet, 0xF)
    w += {4: 0x500, 5: 0xA00, 10: 0x280, 11: 0x640}.get(special, 0)
    w = tdiv(s32((mpm + 7) * w * pops), 10)
    if not climate_hi or pp.u8(player, P_WATER_DWELLER_FLAG) == 0:
        w = tdiv((100 - (CLIMATE_MAINT[ptype] >> 2)) * w, 100)
        if climate_hi:
            w = tdiv(w * 3, 4)
    grav = pl.u8(planet, 6)
    mult = div = None
    if grav == 0:
        if pp.u8(player, P_LOW_G) == 0:
            mult, div = int(grav_tech) + 0x12, 0x14
    elif grav < 2:
        if pp.u8(player, P_LOW_G) != 0:
            mult, div = int(grav_tech) + 0x12, 0x14
    elif grav == 2 and pp.u8(player, P_HIGH_G) == 0:
        mult, div = int(grav_tech) + 4, 6
    if mult is not None:
        w = tdiv(mult * w, div)
    return _clamp(tdiv(w, 64))


def proximity_worth(g: "E.Game", ai: B.AiData, c: int, player: int, difficulty: int) -> int:
    """0xD2AEA: worth of the neighbourhood of colony `c` to `player`: for the owner the stars (not class 6) in ship range
    count 80 (only the owner there) or 120 divided by the star's counter, for another empire 100 divided by the counter
    of every star in range that the empire has a colony at, plus 400 divided by the smallest counter."""
    if difficulty == 0:
        return 0
    owner = g.colonies.i8(c, 0)
    if g.players.u8(owner, P_NO_PROXIMITY_TECH) == 3:
        return 0
    rng = g.players.i16(owner, 0x324)
    star1 = g.planets.u8(g.planet_of(c), 2)
    st = g.stars
    total = 0
    if owner == player:
        for k in range(g.num_stars - 1, -1, -1):
            if st.u8(k, 0x16) == 6:
                continue
            if D.star_in_range(g, k, star1, rng):
                alone = (st.u8(k, 0x38) & ~(1 << (owner & 31)) & 0xFFFFFFFF) == 0
                cnt = ai.counts(k, owner)[4]
                total = (total & 0xFFFF) + (0x50 if alone else 0x78) // cnt
    else:
        smallest = 10000
        for k in range(g.num_stars - 1, -1, -1):
            if D.star_in_range(g, k, star1, rng) and (st.u8(k, 0x38) >> (player & 31)) & 1:
                cnt = ai.counts(k, owner)[4]
                total = (total & 0xFFFF) + 100 // cnt
                smallest = min(smallest, cnt)
        if s16(total) != 0:
            total = (total & 0xFFFF) + 400 // smallest
    return total & 0xFFFFFFFF


def _race_base(g: "E.Game", c: int, player: int, race: int) -> tuple[int, int, int]:
    """Food (half units), industry and research base of one pop race at colony `c` as the empire `player` sees the colony
    (0xDE0C6 / 0xDED47 / 0xDFE77 with the breakdown pointer 0)."""
    col, pp = g.colonies, g.players
    own = col.i8(c, 0) == player
    food_base = col.u8(c, 0xDD) if own else E.food_per_farmer_x2(g, c, player)
    food = s16(food_base)
    if food >= 1:
        bonus = aqua = 0
        if race < 8:
            bonus = pp.i8(race, P_FOOD_PICK)
            if pp.u8(race, P_WATER_DWELLER_FLAG):
                t = col.u8(c, 0xE2)
                if t in (4, 6):
                    aqua = (E.CLIMATE_FOOD[8] - E.CLIMATE_FOOD[t]) * 2
                elif t in (5, 8):
                    aqua = (E.CLIMATE_FOOD[9] - E.CLIMATE_FOOD[t]) * 2
        elif race == 8:
            bonus = 6
        elif race == 9:
            bonus = 4
        food = s16(food_base + bonus + aqua)
    ind_base = col.u8(c, 0xDE) if own else E.industry_per_worker(g, c, player)
    ind = s16(ind_base + (pp.i8(race, P_INDUSTRY_PICK) if race < 8 else 3 if race == 8 else 0))
    res_base = col.u8(c, 0xDF) if own else E.research_per_scientist(g, c)
    extra = 0
    if race < 8:
        res_pick = pp.i8(race, P_RESEARCH_PICK)
        if race == col.i8(c, 0) and pp.u8(race, P_TECH_RESEARCH) == 3:
            extra = 1
    else:
        res_pick = 3 if race == 8 else 0
    res = s16(res_base + res_pick + extra)
    return food, ind, res


def colony_worth(g: "E.Game", ai: B.AiData, c: int, player: int, difficulty: int) -> int:
    """0xD2CAE: worth of colony `c` to `player`. The no-food / poor-food / water_dweller / gravity flags are read from the player
    record of the colony's dominant race (AI colony record byte 0), the trait byte and the gravity technology from `player`."""
    col, pp, pl = g.colonies, g.players, g.planets
    planet = g.planet_of(c)
    race = ai.rec(c)[0]
    fl = race if QUIRKS["flags_of_dominant_race"] else player
    room = tdiv(s16(E.max_pop_for_player(g, planet, race)) + s16(E.max_pop_for_player(g, planet, player)) + 1, 2)
    ptype = pl.u8(planet, 8)
    climate_hi = ptype in (5, 6)
    if col.u8(c, 6) != 0:
        return proximity_worth(g, ai, c, player, difficulty) & 0xFFFFFFFF
    food, ind, res = _race_base(g, c, player, race)
    half_food = tdiv(food, 2)
    total = ind + res
    if pp.u8(fl, P_NO_FOOD) == 0:
        total = total * 3 + half_food * 6 if pp.u8(fl, P_POOR_FOOD) == 0 else (res + half_food + ind) * 4
    else:
        total = total * 6
    trait = pp.u8(player, P_ABOVE_WORKERS)
    pops = col.u8(c, 0x0A)
    f = {0: (0x5A, 10), 0x32: (0x55, 0xF), 100: (0x50, 0x14), 0xCE: (0x5F, 5)}.get(trait)
    base = s32(pops * f[0] + room * f[1]) if f else 0   # the original reads a stale stack word for other traits
    w = tdiv(s32((room + 100 - pops) * total * base), 100)
    if not climate_hi or pp.u8(fl, P_WATER_DWELLER_FLAG) == 0:
        w = tdiv((100 - (CLIMATE_MAINT[ptype] >> 2)) * w, 100)
        if climate_hi:
            w = tdiv(w * 3, 4)
    own = col.i8(c, 0) == player
    if not own or col.u8(c, 0x14F) == 0:
        grav_tech = pp.u8(player, P_TECH_GRAV) == 3
        grav = pl.u8(planet, 6)
        if grav == 0:
            if pp.u8(fl, P_LOW_G) == 0:
                w = tdiv((int(grav_tech) + 0xC) * w, 16)
        elif grav < 2:
            if pp.u8(fl, P_LOW_G) != 0:
                w = tdiv((int(grav_tech) + 0xC) * w, 16)
        elif grav == 2 and pp.u8(fl, P_HIGH_G) == 0:
            w = tdiv((int(grav_tech) + 6) * w, 12)
    if col.u8(c, 0x13F) != 0:
        gov = tdiv(pp.i8(col.i8(c, 0), 0x89F), 2)
        if gov == 0:
            w = tdiv(w * 3, 2)
        elif gov == 1:
            w = tdiv(w << 2, 3)
        elif gov == 2:
            w = tdiv(w * 6, 5)
    special = pl.u8(planet, 0xF)
    if special == 4:
        w += 1000
    elif special == 5:
        w += 2000
    v = tdiv(s32(w), 64)
    if difficulty > 1:
        prox = proximity_worth(g, ai, c, player, difficulty) & 0xFFFF
        v = s32(v + (prox >> 3))
        if v < prox:
            v = prox
    return _clamp(v)


def base_planet_values(g: "E.Game", ai: B.AiData, extended_range: bytes, difficulty: int, n_planets: int) -> bytearray:
    """0xD302E: for every empire and every planet at a star in the empire's extended range the worth of the planet to
    the empire (free planet or colony), stored as u16 per planet (table of 0x2D0 bytes per empire)."""
    out = bytearray(8 * 0x2D0)
    for p in range(g.num_players - 1, -1, -1):
        for k in range(n_planets - 1, -1, -1):
            star = g.planets.u8(k, 2)
            if not (extended_range[star] >> (p & 31)) & 1:
                continue
            idx = g.planets.i16(k, 0)
            v = uncolonized_worth(g, k, p) if idx == -1 else colony_worth(g, ai, idx, p, difficulty)
            struct.pack_into("<H", out, p * 0x2D0 + k * 2, v & 0xFFFF)
    return out
