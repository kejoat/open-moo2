# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Own model of the 1.31 colony and empire economy (issue #68): what the original computes for every colony and
player in its per-turn colony pass, with the original's integer arithmetic and rounding order.

    py -3 -I original/tools/economy.py SAVE.GAM [--colony N] [--json]   # recompute and compare with the save

The functions mirror the original's colony pass step by step (own names; docs/re/economy.md describes every formula
and its verification). All values are integers; `tdiv` is C division (truncates toward zero) as the original's
`idiv` / `cdq; sub; sar` sequences do. Fields are read from and written to the save's tables (bytearrays), so a
model run on a save can be compared byte for byte with the original run on the same save (oracle/check_economy.py).
Rule values below are numeric 1.31 rule values (docs/re/rule-tables.md); no game texts.
"""
from __future__ import annotations

import argparse
import json
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from moo2rng import Moo2Rng  # noqa: E402

# --- save layout (docs/re/formats/save.md; file offsets of a 1.31 save) ---------------------------------------------
SAVE_SIZE = 208_000
SETTINGS_OFF = 0x2E            # game settings block (0x229 bytes); the difficulty byte is its +0xD4
DIFFICULTY_OFF = SETTINGS_OFF + 0xD4
COLONY_OFF, COLONY_SIZE, COLONY_SLOTS = 0x25D, 0x169, 250
PLANET_OFF, PLANET_SIZE, PLANET_SLOTS = 0x162E9, 0x11, 360
STAR_OFF, STAR_SIZE, STAR_SLOTS = 0x17AD3, 0x71, 72
LEADER_OFF, LEADER_SIZE, LEADER_SLOTS = 0x19A9B, 0x3B, 67
PLAYER_OFF, PLAYER_SIZE, PLAYER_SLOTS = 0x1AA0E, 0xEA9, 8
SHIP_OFF, SHIP_SIZE, SHIP_SLOTS = 0x21F58, 0x81, 500
EVENT_OFF, EVENT_SIZE, EVENT_SLOTS = 0x31FDA, 9, 36   # event records (+1 state, +3 u16 target)
COUNT_COLONIES, COUNT_PLAYERS, COUNT_STARS, COUNT_SHIPS = 0x25B, 0x1AA0C, 0x17AD1, 0x21F56

# --- 1.31 rule values (numeric only) --------------------------------------------------------------------------------
MINERAL_INDUSTRY = (1, 2, 3, 5, 8)                    # industry per worker by mineral class
CLIMATE_FOOD = (0, 0, 0, 1, 1, 2, 2, 1, 2, 3)         # food per farmer by planet type
AI_PRODUCTION_BONUS = (-10, 0, 10, 20, 40)            # per AI pop, in 1/20 units, by difficulty
AI_TAX_BONUS = (0, 0, 1, 2, 3)                        # AI tax rate bonus by difficulty
DEEP_MINING_BONUS = (5, 8, 10, 15, 20)                # building 34: flat industry by mineral class
POLLUTION_TOLERANCE = (2, 4, 6, 8, 10)                # by planet size
GOVERNMENT_MORALE = (-4, -4, -4, 0, 0, 0, 0, 0)       # base morale (5 % steps) by government
NO_CAPITAL_MORALE = (-10, -7, -4, 4)                  # by government class (government // 2)
BUILDING_MORALE = (4, 4, 4, 4, 0, 0, 0, 0)            # buildings 2 / 22, by government
MAINTENANCE_PERCENT = (50, 25, 0, 25, 0, 0, 0, 0, 0, 0)  # building upkeep surcharge by (effective) planet type
BUILDING_UPKEEP = (0, 1, 2, 5, 4, 3, 3, 1, 3, 0, 2, 0, 3, 8, 2, 1, 10, 0, 3, 3, 1, 2, 1, 5, 3, 2, 2, 2, 1, 2, 2, 3,
                   1, 3, 3, 1, 2, 0, 2, 1, 2, 4, 6, 4, 0, 3, 3, 2, 0)  # BC per turn by building id 0..48

# player record offsets used here (own names; docs/re/economy.md)
P_TAX_PERCENT = 0x31
P_CAPITAL_PLANET = 0x29        # s16 planet id of the capital, -1 none
P_KIND = 0x28                  # 100 = human player, otherwise AI
P_GOVERNMENT = 0x89F
P_FOOD_PICK, P_INDUSTRY_PICK, P_RESEARCH_PICK, P_TAX_PICK = 0x8A1, 0x8A2, 0x8A3, 0x8A4
P_LOW_G, P_HIGH_G, P_WATER_DWELLER = 0x8A9, 0x8AA, 0x8AB
P_HALF_UPKEEP, P_NO_FOOD = 0x8B0, 0x8B1   # pops eat half food + half industry / no food
P_POLLUTION_PROOF = 0x8B6                        # pops ignore pollution, counted as pollution_proof
P_TRADE_PICK = 0x8B7                      # trade goods 1:1 instead of 2:1
P_FAMOUS = 0x8BD                          # leaders reach level 5 at 1000 experience

# technology ids the colony pass tests: player byte +0x117 + id == 3 means the empire knows it
P_TECH = 0x117
P_FIELDS = 0xC3                # u8 per research field id: 3 = researched (counted into +0x5E8)
TECH_FOOD_ON_BARREN, TECH_RESEARCH_PLUS1, TECH_INDUSTRY_PLUS1 = 0x1D, 0x54, 0x6C
TECH_POLLUTION_X2, TECH_TAX_HALF = 0x71, 0x4B
TECH_MORALE_LOW_GOV, TECH_MORALE_PLUS4 = 0x93, 0xC3
TECH_COMMAND_3, TECH_COMMAND_2, TECH_COMMAND_1 = 0x5B, 0xB0, 0xB4

JOB_FOOD, JOB_INDUSTRY, JOB_RESEARCH = 0, 1, 2
EVENT_BLACKOUT = 25            # event record whose active target star produces nothing


def tdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def s8(v: int) -> int:
    """Signed views of the original's 8 and 16 bit values."""
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


class Table:
    """Fixed-size records in a bytearray with typed accessors."""

    def __init__(self, data: bytearray, size: int, count: int):
        """Records of one size in a byte buffer, read and written by record and offset."""
        self.data, self.size, self.count = data, size, count

    def off(self, i: int, o: int) -> int:
        return i * self.size + o

    def u8(self, i, o):
        return self.data[self.off(i, o)]

    def i8(self, i, o):
        return s8(self.data[self.off(i, o)])

    def u16(self, i, o):
        return struct.unpack_from("<H", self.data, self.off(i, o))[0]

    def i16(self, i, o):
        return struct.unpack_from("<h", self.data, self.off(i, o))[0]

    def u32(self, i, o):
        return struct.unpack_from("<I", self.data, self.off(i, o))[0]

    def w8(self, i, o, v):
        self.data[self.off(i, o)] = v & 0xFF

    def w16(self, i, o, v):
        struct.pack_into("<H", self.data, self.off(i, o), v & 0xFFFF)

    def record(self, i) -> bytes:
        return bytes(self.data[i * self.size:(i + 1) * self.size])


@dataclass
class Game:
    """The tables the economy reads and writes, as found in a 1.31 save (after the original's load fix-ups)."""
    colonies: Table
    planets: Table
    stars: Table
    leaders: Table
    players: Table
    events: Table
    ships: Table
    num_colonies: int
    num_players: int
    num_ships: int
    difficulty: int
    # optional overrides of the officer upkeep: (player, leader id) -> BC, or player -> total (a save's own +0xC2);
    # by default the leader rules below (officer_upkeep) are used
    officer_upkeep: dict = field(default_factory=dict)
    officer_total: dict = field(default_factory=dict)
    notes: list = field(default_factory=list)
    rng: Moo2Rng = field(default_factory=Moo2Rng)       # the game's random generator (turn application, section 4)
    effects: list = field(default_factory=list)         # side effects of the turn step outside the tables (messages,
                                                        # buildings added or removed, ships, destroyed colonies)
    num_stars: int = 0                                  # star count of the save (AI data pass)

    @classmethod
    def from_save(cls, data: bytes) -> "Game":
        """The tables of a 1.31 save as a game object."""
        if len(data) != SAVE_SIZE:
            raise ValueError(f"save has {len(data)} bytes, a 1.31 save has {SAVE_SIZE}")

        def tab(off, size, count):
            return Table(bytearray(data[off:off + size * count]), size, count)

        def u16(off):
            return struct.unpack_from("<H", data, off)[0]

        g = cls(tab(COLONY_OFF, COLONY_SIZE, COLONY_SLOTS), tab(PLANET_OFF, PLANET_SIZE, PLANET_SLOTS),
                tab(STAR_OFF, STAR_SIZE, STAR_SLOTS), tab(LEADER_OFF, LEADER_SIZE, LEADER_SLOTS),
                tab(PLAYER_OFF, PLAYER_SIZE, PLAYER_SLOTS), tab(EVENT_OFF, EVENT_SIZE, EVENT_SLOTS),
                tab(SHIP_OFF, SHIP_SIZE, SHIP_SLOTS), u16(COUNT_COLONIES), u16(COUNT_PLAYERS), u16(COUNT_SHIPS),
                data[DIFFICULTY_OFF])
        g.num_stars = u16(COUNT_STARS)
        g.apply_load_fixups()
        return g

    def apply_load_fixups(self) -> None:
        """What the original's load routine changes after reading the tables (economy-relevant part)."""
        p = self.players
        for i in range(PLAYER_SLOTS):
            # a u16 at +0x2E (old research field) moves into the u32 research_accumulated at +0x1EB
            old = p.u16(i, 0x2E)
            if old:
                p.w16(i, 0x2E, 0)
                struct.pack_into("<I", p.data, p.off(i, 0x1EB), old)
        for i in range(self.num_players):
            for k in range(self.num_players):
                p.w8(i, 0x897 + k, 0xFF)

    # --- small lookups ---
    def planet_of(self, c: int) -> int:
        return self.colonies.i16(c, 2)

    def star_of(self, c: int) -> int:
        return self.planets.u8(self.planet_of(c), 2)

    def owner(self, c: int) -> int:
        """Empire that owns the colony."""
        return self.colonies.i8(c, 0)

    def has_building(self, c: int, bid: int) -> bool:
        return self.colonies.u8(c, 0x136 + bid) != 0

    def knows(self, player: int, tech: int) -> bool:
        """Whether the empire has researched the technology."""
        return self.players.u8(player, P_TECH + tech) == 3

    def is_ai(self, player: int) -> bool:
        return self.players.u8(player, P_KIND) != 100

    def pops(self, c: int) -> list[int]:
        """The colonists of a colony as record words."""
        return [struct.unpack_from("<I", self.colonies.data, self.colonies.off(c, 0x0C + 4 * k))[0]
                for k in range(self.colonies.u8(c, 0x0A))]

    def event_active(self, rec: int, states=(2, 4, 6)) -> bool:
        """Whether the event record is in one of the running states."""
        return self.events.u8(rec, 1) in states

    def event_target(self, rec: int) -> int:
        return self.events.u16(rec, 3)


# --- helpers of the colony pass ------------------------------------------------------------------------------------
def production_blackout(g: Game, c: int) -> bool:
    """Event 25 active at the colony's star: the colony produces nothing (food, industry, research, BC)."""
    return g.event_active(EVENT_BLACKOUT) and g.star_of(c) == g.event_target(EVENT_BLACKOUT)


def colony_officer(g: Game, c: int) -> int:
    """Leader id governing the colony's star for its owner (-1 none); a leader with +0x37 set does not count."""
    lid = g.stars.i8(g.star_of(c), 0x42 + g.owner(c))
    if lid != -1 and g.leaders.u8(lid, 0x37) != 0:
        lid = -1
    return lid


def leader_level(experience: int, famous: bool) -> int:
    """Level of a leader from experience."""
    e = s16(experience)
    if e < 60:
        return 0
    if e < 150:
        return 1
    if e < 300:
        return 2
    if e < 500:
        return 3
    return 5 if e >= 1000 and famous else 4


def officer_level(g: Game, lid: int) -> int:
    """Level of an officer of a game."""
    famous = False
    if lid != 66:
        famous = g.players.u8(g.leaders.i8(lid, 0x3A), P_FAMOUS) != 0
    return min(leader_level(g.leaders.u16(lid, 0x24), famous), 5)


# leader skill masks (u32 at leader +0x26) the hire cost reads: two famous-hero skills (cost bonus per level), the
# "free officer" skills (hire cost doubles for the first, upkeep is 0 for both)
SKILL_FAMOUS_A, SKILL_FAMOUS_B = 0x40, 0x80
FAMOUS_BONUS = {SKILL_FAMOUS_A: 600, SKILL_FAMOUS_B: 900}   # per (level + 1), in tenths of a BC (value / 10)
SKILL_COST_DOUBLE, SKILL_NO_UPKEEP = 0x100, 0x200
LEADER_FREE = 0x41             # leader id that never costs upkeep


def famous_bonus(g: Game, player: int) -> int:
    """Hire cost reduction from the player's best famous-hero leader (employed, state 0 or 1): the larger of
    (level + 1) x 60 / x 90 over such leaders (level = officer level 0..5)."""
    ld, best = g.leaders, 0
    for lid in range(LEADER_SLOTS):
        if ld.i8(lid, 0x3A) != player or ld.u8(lid, 0x39) > 1:
            continue
        skills = ld.u32(lid, 0x26)
        for mask, value in FAMOUS_BONUS.items():
            if skills & mask:
                best = max(best, s16(tdiv((officer_level(g, lid) + 1) * value, 10)))
                break
    return best


def officer_cost(g: Game, player: int, lid: int) -> int:
    """Hire cost of a leader for a player: stored hire value (+0x32) x (level + 1) x 10 (level from experience, at
    most 5, famous option off), doubled with the cost-double or no-upkeep skill, minus the famous-hero bonus, >= 0."""
    ld = g.leaders
    level = min(leader_level(ld.u16(lid, 0x24), False), 5)
    cost = s16(ld.i16(lid, 0x32) * ((level + 1) * 10))
    bonus = famous_bonus(g, player)
    skills = ld.u32(lid, 0x26)
    if skills & SKILL_COST_DOUBLE or skills & SKILL_NO_UPKEEP:
        cost = s16(cost * 2)
    return max(cost - bonus, 0)


def officer_upkeep(g: Game, player: int, lid: int) -> int:
    """BC per turn an employed leader costs the empire: tdiv(cost + 99, 100), at least 1; none for the free leader
    and for leaders with the cost-double or no-upkeep skill."""
    skills = g.leaders.u32(lid, 0x26)
    if lid == LEADER_FREE or skills & SKILL_COST_DOUBLE or skills & SKILL_NO_UPKEEP:
        return 0
    return max(tdiv(officer_cost(g, player, lid) + 99, 100), 1)


def gravity_factor(g: Game, c: int, race: int, default: int) -> int:
    """Production factor in quarters (4 = no penalty) for a pop of `race` on the colony's planet."""
    if g.has_building(c, 25) or race >= 8:
        return 4
    grav = g.planets.u8(g.planet_of(c), 6)
    if grav == 0:
        return 3 if g.players.u8(race, P_LOW_G) == 0 else 4
    if grav == 1:
        return 3 if g.players.u8(race, P_LOW_G) != 0 else 4
    if grav == 2:
        return 2 if g.players.u8(race, P_HIGH_G) == 0 else 4
    return default


def food_per_farmer_x2(g: Game, c: int, player: int) -> int:
    """Food per farmer in half units, from the planet."""
    v = g.planets.u8(g.planet_of(c), 0x0B) * 2
    if v == 0 and g.knows(player, TECH_FOOD_ON_BARREN):
        v = 2
    if v != 0:
        if g.has_building(c, 46):
            v += 4
        if g.has_building(c, 4):
            v += 2
    return s16(v)


def industry_per_worker(g: Game, c: int, player: int) -> int:
    """Industry per worker: minerals plus buildings and technology."""
    v = MINERAL_INDUSTRY[g.planets.u8(g.planet_of(c), 0x0A)]
    v += g.has_building(c, 4) + g.has_building(c, 7) + 2 * g.has_building(c, 36) + 3 * g.has_building(c, 12)
    if g.knows(player, TECH_INDUSTRY_PLUS1):
        v += 1
    return v


def research_per_scientist(g: Game, c: int) -> int:
    """Research per scientist: buildings and the planet's special."""
    v = 4 if g.has_building(c, 4) else 3
    v += 2 * g.has_building(c, 30) + 3 * g.has_building(c, 19) + g.has_building(c, 35)
    special = g.planets.u8(g.planet_of(c), 0x0F)
    if special == 10:
        v += 2
    elif special == 11:
        v += 5
    return v


def race_food_x2(g: Game, c: int, race: int) -> int:
    """Food of one farmer of a race at a colony, doubled."""
    base = g.colonies.u8(c, 0xDD)
    if base < 1:
        return base
    bonus = water_dweller = 0
    if race == 8:
        bonus = 6
    elif race == 9:
        bonus = 4
    elif race < 8:
        bonus = g.players.i8(race, P_FOOD_PICK)
        if g.players.u8(race, P_WATER_DWELLER):
            t = g.colonies.u8(c, 0xE2)
            if t in (4, 6):
                water_dweller = (CLIMATE_FOOD[8] - CLIMATE_FOOD[t]) * 2
            elif t in (5, 8):
                water_dweller = (CLIMATE_FOOD[9] - CLIMATE_FOOD[t]) * 2
    return base + bonus + water_dweller


def race_industry(g: Game, c: int, race: int) -> int:
    """Production of one worker of a race."""
    base = g.colonies.u8(c, 0xDE)
    if race < 8:
        return base + g.players.i8(race, P_INDUSTRY_PICK)
    return base + (3 if race == 8 else 0)


def race_research(g: Game, c: int, race: int) -> int:
    """Research of one scientist of a race."""
    base = g.colonies.u8(c, 0xDF)
    if race < 8:
        extra = 1 if race == g.owner(c) and g.knows(race, TECH_RESEARCH_PLUS1) else 0
        return base + g.players.i8(race, P_RESEARCH_PICK) + extra
    return base + (3 if race == 8 else 0)


RACE_BASE = (race_food_x2, race_industry, race_research)


def pop_base(g: Game, c: int, job: int, race: int) -> int:
    """Output of one colonist of a race on a job, with the floor of one."""
    v = s16(RACE_BASE[job](g, c, race))
    floor = 1 if (job != JOB_FOOD or g.colonies.u8(c, 0xDD) != 0) else 0
    return max(v, floor)


def job_output(g: Game, c: int, job: int) -> int:
    """Output of all pops working `job` (food in whole food, from half units; industry; research)."""
    owner = g.owner(c)
    blockaded = (g.stars.u8(g.star_of(c), 0x2A) >> owner) & 1
    gov = g.players.i8(owner, P_GOVERNMENT)
    morale_applies = tdiv(gov, 2) != 3
    officer = 0
    lid = colony_officer(g, c)
    if lid != -1:
        skills_a, skills_b = g.leaders.u8(lid, 0x2A), g.leaders.u8(lid, 0x2B)
        strong, weak = {JOB_FOOD: (skills_a & 8, skills_a & 4), JOB_INDUSTRY: (skills_b & 2, skills_b & 1),
                        JOB_RESEARCH: (skills_b & 0x20, skills_b & 0x10)}[job]
        if strong:
            officer = (officer_level(g, lid) + 1) * 3
        elif weak:
            officer = (officer_level(g, lid) + 1) * 2
    morale = g.colonies.i8(c, 7)
    total = 0
    for p in reversed(g.pops(c)):
        if not (p >> 8) & 2 or (p >> 7) & 3 != job:
            continue
        race = p & 0xF
        grav_pen = 4 - gravity_factor(g, c, race, 0x256)
        base = s16(pop_base(g, c, job, race))
        s = base * 20 - grav_pen * base * 5 + base * officer
        if (p >> 8) & 4:
            s -= base * 5
        if morale_applies and not (job != JOB_INDUSTRY and race == 8):
            s += base * morale
        if job <= JOB_INDUSTRY:
            s += {6: 10, 7: 20}.get(gov, 0) * base
            if blockaded:
                s -= base * 10
        else:
            s += {0: -10, 1: -5, 4: 10, 5: 15}.get(gov, 0) * base
        if g.is_ai(owner):
            s += AI_PRODUCTION_BONUS[g.difficulty]
        if s > 0:
            total += s
    return tdiv(total + 20, 40) if job == JOB_FOOD else tdiv(total + 10, 20)


# --- the per-colony steps, in the original's order ------------------------------------------------------------------
def environment(g: Game, c: int) -> None:
    t = g.planets.u8(g.planet_of(c), 8)
    if t == 1 and (g.has_building(c, 23) or g.has_building(c, 24) or g.has_building(c, 28)):
        t = 2
    g.colonies.w8(c, 0xE2, t)
    g.colonies.w8(c, 0xE0, 0xFF if food_per_farmer_x2(g, c, g.owner(c)) != 0 else 0)


def mixed_race_penalty(g: Game, c: int) -> int:
    """-4 when the colony mixes races without the building that prevents the penalty."""
    if g.colonies.u8(c, 0x0A) < 2 or g.has_building(c, 1):
        return 0
    first = -1
    for p in reversed(g.pops(c)):
        r = p & 0xF
        if r >= 8:
            continue
        if first == -1:
            first = r
        elif r != first:
            return -4
    return 0


def morale(g: Game, c: int) -> None:
    """Sets the colony's morale from government, buildings and leaders."""
    owner = g.owner(c)
    gov = g.players.i8(owner, P_GOVERNMENT)
    cls_ = tdiv(gov, 2)
    mixed = mixed_race_penalty(g, c)
    m = GOVERNMENT_MORALE[gov]
    if cls_ != 3:
        leader = 0
        lid = colony_officer(g, c)
        if lid != -1:
            sk = g.leaders.u8(lid, 0x2B)
            if sk & 0x80:
                leader = tdiv(officer_level(g, lid) * 3 + 4, 2)
            elif sk & 0x40:
                leader = officer_level(g, lid) + 1
        m += 4 * g.has_building(c, 20) + (4 if g.knows(owner, TECH_MORALE_PLUS4) else 0)
        m += 6 * g.has_building(c, 31) + leader + mixed
        if cls_ <= 1 and g.knows(owner, TECH_MORALE_LOW_GOV):
            m += 2
        if g.has_building(c, 22) or g.has_building(c, 2):
            m += BUILDING_MORALE[gov]
        cap = g.players.i16(owner, P_CAPITAL_PLANET)
        if cap == -1 or not g.colonies.u8(g.planets.i16(cap, 0), 0x136 + 9):
            m += NO_CAPITAL_MORALE[cls_]
    g.colonies.w8(c, 7, m)


def upkeep_groups(g: Game, c: int, kind: str) -> None:
    """Pop upkeep in half units: food (+0xEF, groups +0xFC..+0xFF, per race +0x104) or industry (+0xF0, groups
    +0x100..+0x103, per race +0x10C). Group order: owner race, others, others flagged (byte 1 bit 2), special race."""
    col = g.colonies
    food = kind == "food"
    # group bytes: (owner race, other races, other races flagged, special race), per-race bytes, result byte
    own, other, flagged_grp, special = (0xFC, 0xFD, 0xFE, 0xFF) if food else (0x100, 0x102, 0x103, 0x101)
    rbase, out, special_race = (0x104, 0xEF, 9) if food else (0x10C, 0xF0, 8)
    if production_blackout(g, c):
        col.w8(c, out, 0)
        return
    for k in range(8):
        col.w8(c, rbase + k, 0)
    for o in (own, other, flagged_grp, special):
        col.w8(c, o, 0)
    owner = g.owner(c)

    def add(o, v):
        col.w8(c, o, col.u8(c, o) + v)

    for p in g.pops(c):
        race, flagged = p & 0xF, (p >> 10) & 1
        if race < 8:
            if food:
                v = 1 if g.players.u8(race, P_HALF_UPKEEP) else (0 if g.players.u8(race, P_NO_FOOD) else 2)
            else:
                v = 1 if g.players.u8(race, P_HALF_UPKEEP) else 0
            add(own if race == owner else (flagged_grp if flagged else other), v)
            add(rbase + race, v)
        elif race == special_race:
            add(special, 2)
    total = sum(col.u8(c, o) for o in (own, other, flagged_grp, special))
    col.w8(c, out, tdiv(total + 1, 2))


def industry_production(g: Game, c: int) -> None:
    """Sets the colony's industry output."""
    col = g.colonies
    col.w8(c, 0xFB, 0)
    pop = col.u8(c, 0x0A)
    if pop == 0 or production_blackout(g, c):
        col.w16(c, 0xE9, 0)
        return
    jobs = s16(job_output(g, c, JOB_INDUSTRY))
    flat = 5 * g.has_building(c, 7) + 10 * g.has_building(c, 36) + 15 * g.has_building(c, 12)
    deep = DEEP_MINING_BONUS[g.planets.u8(g.planet_of(c), 0x0A)] if g.has_building(c, 34) else 0
    extra = 0
    if g.has_building(c, 33):
        extra = pop
        col.w8(c, 0xFB, pop)
    owner = g.owner(c)
    if g.is_ai(owner):
        col.w8(c, 0xFB, col.u8(c, 0xFB) + tdiv(g.difficulty * pop + 4, 8))
    total = jobs + flat + deep + extra
    if g.has_building(c, 13):
        col.w16(c, 0x08, 0)
    else:
        lid = colony_officer(g, c)
        tol = POLLUTION_TOLERANCE[g.planets.u8(g.planet_of(c), 5)]
        if g.knows(owner, TECH_POLLUTION_X2):
            tol *= 2
        p = jobs + deep
        if g.has_building(c, 32):
            p = tdiv(p + 1, 2)
        if g.has_building(c, 5):
            p = tdiv(p + 3, 4)
        if lid != -1:
            sk = g.leaders.u8(lid, 0x2A)
            pct = 0
            if sk & 2:
                pct = (officer_level(g, lid) + 1) * 15
            elif sk & 1:
                pct = (officer_level(g, lid) + 1) * 10
            p -= tdiv(pct * p, 100)
        p = tdiv(p - tol + 1, 2)
        if p > 0:
            pollution_proof = sum(1 for q in g.pops(c) if ((q & 0xF) < 8 and g.players.u8(q & 0xF, P_POLLUTION_PROOF))
                           or (q & 0xF) == 8)
            if pollution_proof:
                p = tdiv(tdiv(pop, 2) + p * (pop - pollution_proof), pop)
        if p > 0:
            total -= p
        else:
            p = 0
        col.w16(c, 0x08, p)
    col.w16(c, 0xE9, total)


def food_production(g: Game, c: int) -> None:
    """Sets the colony's food output."""
    col = g.colonies
    if col.u8(c, 0x0A) == 0 or production_blackout(g, c):
        col.w16(c, 0xE7, 0)
        return
    v = s16(job_output(g, c, JOB_FOOD)) if col.u8(c, 0xDD) else 0
    v += 2 * g.has_building(c, 21) + 4 * g.has_building(c, 43)
    col.w16(c, 0xE7, v)


def replicators(g: Game, c: int) -> None:
    """Building 16: surplus industry feeds food-short pop groups, 2 industry per food (16-bit arithmetic)."""
    col = g.colonies
    col.w8(c, 0x114, 0)
    if not g.has_building(c, 16):
        return
    def u(*offs):
        return sum(col.u8(c, o) for o in offs)

    ind2 = s16(col.u16(c, 0xE9) * 2)     # industry doubled
    food2 = s16(col.u16(c, 0xE7) * 2)    # food in half units
    moved = 0
    # four steps feed the groups in order: owner race, + other races, + flagged, + special race; each step may
    # only use industry above the industry upkeep of the groups fed so far (ind2 shrinks by t / 2 per step, which
    # is the original's own bookkeeping: the final industry loss is the full `moved`)
    steps = (((0x100,), (0xFC,)), ((0x100, 0x101, 0x102), (0xFC, 0xFD)),
             ((0x100, 0x101, 0x102, 0x103), (0xFC, 0xFD, 0xFE)),
             ((0x100, 0x101, 0x102, 0x103), (0xFC, 0xFD, 0xFE, 0xFF)))
    for last, (ind_groups, food_groups) in enumerate(steps, start=-3):
        avail = tdiv(s16(ind2 - u(*ind_groups)), 2)
        if avail <= 0:
            break
        need = tdiv(s16(u(*food_groups) - food2) + 1, 2)
        if need > 0:
            t = tdiv(min(2 * need, avail), 2) * 2
            moved += t
            if last:
                food2 = s16(food2 + t)
                ind2 = s16(ind2 - tdiv(t, 2))
    moved = s16(moved)
    col.w8(c, 0x114, tdiv(moved, 2))
    col.w16(c, 0xE9, col.u16(c, 0xE9) - moved)
    col.w16(c, 0xE7, col.i16(c, 0xE7) + tdiv(moved, 2))


def research_production(g: Game, c: int) -> None:
    """Sets the colony's research output."""
    col = g.colonies
    if col.u8(c, 0x0A) == 0 or production_blackout(g, c):
        col.w16(c, 0xEB, 0)
        return
    v = s16(job_output(g, c, JOB_RESEARCH))
    v += 5 * g.has_building(c, 35) + 10 * g.has_building(c, 30) + 15 * g.has_building(c, 19) + 30 * g.has_building(c, 6)
    col.w16(c, 0xEB, v)


def industry_to_tax(g: Game, c: int) -> None:
    """Takes the tax share of the colony's spare industry as money."""
    col = g.colonies
    x = col.i16(c, 0xE9) - col.u8(c, 0xF0)
    if x <= 0:
        col.w16(c, 0x127, 0)
        return
    tax = tdiv(g.players.u8(g.owner(c), P_TAX_PERCENT) * x, 100)
    col.w16(c, 0x127, tax)
    col.w16(c, 0xE9, col.u16(c, 0xE9) - tax)


def bc_production(g: Game, c: int) -> None:
    """Sets the colony's money output."""
    col = g.colonies
    if col.u8(c, 0x0A) == 0 or production_blackout(g, c):
        col.w16(c, 0xED, 0)
        return
    owner = g.owner(c)
    lid = colony_officer(g, c)
    rate = g.players.i8(owner, P_TAX_PICK) * 2 + 4
    taxpayers = sum(1 for p in g.pops(c) if (p & 0xF) < 8)
    if g.is_ai(owner):
        rate += AI_TAX_BONUS[g.difficulty]
    tax = tdiv(taxpayers * rate + 2, 4)
    mor = 0
    if taxpayers > 0 and tdiv(g.players.i8(owner, P_GOVERNMENT), 2) != 3:
        m = col.i8(c, 7) * tax
        mor = tdiv(m + 10, 20) if m >= 0 else -tdiv(10 - m, 20)
    special = {4: 5, 5: 10}.get(g.planets.u8(g.planet_of(c), 0x0F), 0)
    trade = 0
    if col.u16(c, 0x115) in (0xFFDB, 0xFFFE, 0xFFFF):
        surplus = col.i16(c, 0xE9) - col.u8(c, 0xF0)
        if surplus > 0:
            trade = surplus if g.players.u8(owner, P_TRADE_PICK) else tdiv(surplus + 1, 2)
    b = tax + special
    tech = tdiv(b, 2) if g.knows(owner, TECH_TAX_HALF) else 0
    b29 = b if g.has_building(c, 29) else 0
    b39 = tdiv(b, 2) if g.has_building(c, 39) else 0
    gov = g.players.u8(owner, P_GOVERNMENT)
    govb = tdiv(b, 2) if gov == 4 else (tdiv(b * 3, 4) if gov == 5 else 0)
    off = 0
    if lid != -1:
        sk = g.leaders.u8(lid, 0x2A)
        if sk & 0x20:
            off = tdiv(b * (officer_level(g, lid) + 1) * 3 + 10, 20)
        elif sk & 0x10:
            off = tdiv((officer_level(g, lid) + 1) * b + 5, 10)
    total = tax + mor + special + trade + tech + b29 + b39 + govb + off + col.u16(c, 0x127)
    col.w16(c, 0xED, total)


def bc_upkeep(g: Game, c: int) -> None:
    """Sets the colony's upkeep."""
    col = g.colonies
    if col.u8(c, 0x0A) == 0 or production_blackout(g, c):
        col.w8(c, 0xF2, 0)
    else:
        s = sum(BUILDING_UPKEEP[b] for b in range(49) if g.has_building(c, b))
        v = (s * 100 + col.u8(c, 0x114) * 100) * (100 + MAINTENANCE_PERCENT[col.u8(c, 0xE2)])
        col.w8(c, 0xF2, tdiv(v + 5000, 10000))
    col.w16(c, 0xF9, col.u8(c, 0xF2) - col.u16(c, 0xED))


def colony_pass(g: Game, c: int) -> None:
    """The original's per-colony step before imports (food, industry, research, BC and upkeep fields)."""
    col = g.colonies
    for o in range(0xEF, 0xF3):
        col.w8(c, o, 0)
    col.w8(c, 0xDD, food_per_farmer_x2(g, c, g.owner(c)))
    environment(g, c)
    col.w8(c, 0xDE, industry_per_worker(g, c, g.owner(c)))
    col.w8(c, 0xDF, research_per_scientist(g, c))
    morale(g, c)
    upkeep_groups(g, c, "industry")
    industry_production(g, c)
    food_production(g, c)
    upkeep_groups(g, c, "food")
    replicators(g, c)
    f0, e9 = col.u8(c, 0xF0), col.i16(c, 0xE9)
    col.w16(c, 0xF5, f0 if f0 < e9 else e9)
    research_production(g, c)
    industry_to_tax(g, c)
    bc_production(g, c)
    bc_upkeep(g, c)


def live_colonies(g: Game):
    """Colony indices the original's pass visits (highest first): owner set and +6 clear."""
    for c in range(g.num_colonies - 1, -1, -1):
        if g.colonies.u8(c, 0) != 0xFF and g.colonies.u8(c, 6) == 0:
            yield c


# --- empire step: food shipping between colonies --------------------------------------------------------------------
def blockaded(g: Game, c: int) -> bool:
    return bool((g.stars.u8(g.star_of(c), 0x2A) >> g.owner(c)) & 1)


def food_shipping(g: Game, player: int) -> None:
    """Surplus food of unblockaded colonies goes to unblockaded colonies short of food, one unit per freighter
    capacity point, in four rounds (owner race first, then other races, flagged pops, whole upkeep). Writes colony
    +0xF3 (food received; minus the surplus for exporters) and player +0xB0 food_net, +0x3E shipped, +0x38 capacity
    left (or the shortfall)."""
    col, pl = g.colonies, g.players
    cap = s16(pl.u16(player, 0x36) - pl.i16(player, 0x40) * 5)
    needy: list[int] = []
    need = surplus = 0
    for c in range(g.num_colonies):
        if col.i8(c, 0) != player or col.u8(c, 6) != 0 or production_blackout(g, c):
            continue
        d = col.u16(c, 0xE7) - col.u8(c, 0xEF)
        if s16(d) < 0:
            col.w16(c, 0xF3, 0)
            if not blockaded(g, c):
                needy.append(c)
                need -= d
        else:
            col.w16(c, 0xF3, -d)
            if not blockaded(g, c):
                surplus += d
    pl.w16(player, 0xB0, surplus - need)
    if s16(surplus) >= s16(need) and cap >= s16(need):
        for c in needy:
            col.w16(c, 0xF3, col.u8(c, 0xEF) - col.u16(c, 0xE7))
        pl.w16(player, 0x3E, need)
        pl.w16(player, 0x38, cap - need)
        return
    cap0, surplus0 = cap, surplus
    tests = (lambda c, f: 2 * f < col.u8(c, 0xFC),
             lambda c, f: 2 * f < col.u8(c, 0xFC) + col.u8(c, 0xFD),
             lambda c, f: 2 * f < col.u8(c, 0xFC) + col.u8(c, 0xFD) + col.u8(c, 0xFE),
             lambda c, f: f < col.u8(c, 0xEF))
    n = len(needy)
    for short_of in tests:
        i = misses = 0
        while s16(cap) > 0 and misses < n:
            c = needy[i]
            if s16(surplus) > 0 and short_of(c, col.i16(c, 0xF3) + col.i16(c, 0xE7)):
                misses = 0
                surplus -= 1
                cap -= 1
                col.w16(c, 0xF3, col.i16(c, 0xF3) + 1)
            else:
                misses += 1
            i = (i + 1) % n
    shipped = s16(surplus0 - surplus)
    pl.w16(player, 0x3E, shipped)
    if s16(cap) == 0:
        pl.w16(player, 0x38, -(min(s16(need), s16(surplus0)) - shipped))
    else:
        pl.w16(player, 0x38, cap0 - shipped)


# --- per colony after shipping: population growth (thousands per turn) and specialty ------------------------------
SIZE_POP_BASE = (5, 10, 15, 20, 25)                    # max population base by planet size
CLIMATE_POP_PERCENT = (25, 25, 25, 25, 25, 25, 40, 60, 80, 100)
EVENT_PLAGUE, EVENT_BOOM = 16, 17                      # event records whose target is a colony index
TECH_POP_PLUS5, TECH_GROWTH_50, TECH_GROWTH_25 = 0x03, 0xC1, 0x6B
P_GROWTH_PICK, P_UNDERGROUND = 0x8A0, 0x8AC


def int_sqrt(x: int) -> int:
    """The original's integer square root (binary search; unsigned input, result capped at 0xFFFF)."""
    x &= 0xFFFFFFFF
    if x >= 0xFFFE0001:
        return 0xFFFF
    lo, hi = (0, 0x100) if x <= 0xFFFF else (0x100, 0xFFFF)
    while lo + 1 < hi:
        mid = (lo + hi) // 2
        if mid * mid <= x:
            lo = mid
        else:
            hi = mid
    return lo


def race_max_pop(g: Game, size: int, ptype: int, race: int) -> int:
    """Max population of `race` by planet size and type (pollution_proof races +25 % climate, water_dweller races see tundra and
    swamp as terran, ocean and terran as gaia, underground races + (size + 1) x 2)."""
    pollution_proof = (race < 8 and g.players.u8(race, P_POLLUTION_PROOF) != 0) or race == 8
    if race < 8 and g.players.u8(race, P_WATER_DWELLER):
        ptype = {4: 8, 6: 8, 5: 9, 8: 9}.get(ptype, ptype)
    pct = min(CLIMATE_POP_PERCENT[ptype] + 25 * pollution_proof, 100)
    v = tdiv(pct * SIZE_POP_BASE[size] + 50, 100)
    if race < 8 and g.players.u8(race, P_UNDERGROUND):
        v += s16((size + 1) * 2)
    return v


def colony_race_max_pop(g: Game, c: int, race: int) -> int:
    """Largest number of this race on the colony, with the owner's technology."""
    v = race_max_pop(g, g.planets.u8(g.planet_of(c), 5), g.colonies.u8(c, 0xE2), race)
    if g.knows(g.owner(c), TECH_POP_PLUS5):
        v += 5
    if g.has_building(c, 15):
        v += 2
    return s16(v)


def colony_event(g: Game, rec: int, c: int) -> bool:
    """Whether the running event "rec" hits this colony."""
    return g.event_active(rec) and g.event_target(rec) == c


def population_growth(g: Game, c: int) -> None:
    """Growth per race in thousands (+0xC8 + 2 x race; race 8 at +0xD8, race 9 at +0xDA): starvation losses of
    pops that got no food or industry, then logistic growth sqrt(2000 x room x pops / max) x percent / 100."""
    col = g.colonies
    pop = col.u8(c, 0x0A)
    if pop == 0:
        for o in range(0xC8, 0xDC):
            col.w8(c, o, 0)
        for o in range(0xB4, 0xC8):
            col.w8(c, o, 0)
        return
    if production_blackout(g, c):
        for o in range(0xC8, 0xDC):
            col.w8(c, o, 0)
        return
    boom, plague = colony_event(g, EVENT_BOOM, c), colony_event(g, EVENT_PLAGUE, c)
    food2 = (col.i16(c, 0xE7) + col.i16(c, 0xF3)) * 2
    ind2 = col.i16(c, 0xE9) * 2
    f_own, f_other, f_flag, f_special = (col.u8(c, o) for o in (0xFC, 0xFD, 0xFE, 0xFF))
    i_own, i_special, i_other, i_flag = (col.u8(c, o) for o in (0x100, 0x101, 0x102, 0x103))
    # feed the groups in order; what is left over is unfed
    left = [f_own, f_other, f_flag, f_special]
    for k in range(4):
        take = min(max(food2, 0), left[k])
        left[k] -= take
        food2 -= take
    f_own, f_other, f_flag, f_special = left
    take = min(max(ind2, 0), i_own)
    i_own -= take
    ind2 -= take
    while ind2 > 1 and i_special > 1:
        ind2 -= 2
        i_special -= 2
    take = min(max(ind2, 0), i_other)
    i_other -= take
    ind2 -= take
    take = min(max(ind2, 0), i_flag)
    i_flag -= take
    for o in range(0xC8, 0xDC):
        col.w8(c, o, 0)
    owner = g.owner(c)
    unfed_own = i_own + f_own
    col.w16(c, 0xC8 + 2 * owner, -25 * unfed_own if unfed_own > 0 else 0)
    col.w16(c, 0xD8, -500 * i_special if i_special > 0 else 0)
    unfed_other = f_flag + f_other + i_flag + i_other
    if unfed_other > 0:
        div = col.u8(c, 0xFE) + col.u8(c, 0xFD) + col.u8(c, 0x103) + col.u8(c, 0x102)
        for r in range(g.num_players):
            if r != owner:
                share = tdiv((col.u8(c, 0x104 + r) + col.u8(c, 0x10C + r)) * -25 * unfed_other, div)
                col.w16(c, 0xC8 + 2 * r, col.i16(c, 0xC8 + 2 * r) + share)
    col.w16(c, 0xDA, -25 * f_special if f_special > 0 else 0)
    count = [0] * 16
    flagged = [0] * 16
    for p in g.pops(c):
        count[p & 0xF] += 1
        if (p >> 8) & 4:
            flagged[p & 0xF] += 1
    for r in range(g.num_players - 1, -1, -1):
        if count[r] == 0:
            continue
        limit = colony_race_max_pop(g, c, r)
        grow = 0
        if limit > pop:
            pct = g.players.i8(r, P_GROWTH_PICK) + 100
            if g.knows(owner, TECH_GROWTH_50):
                pct += 50
            elif g.knows(owner, TECH_GROWTH_25):
                pct += 25
            lid = colony_officer(g, c)
            if lid != -1:
                sk = g.leaders.u8(lid, 0x2B)
                if sk & 8:
                    pct += (officer_level(g, lid) + 1) * 15
                elif sk & 4:
                    pct += (officer_level(g, lid) + 1) * 10
            extra = tdiv(count[r] * 100, pop) if g.has_building(c, 10) else 0
            if boom:
                pct += 100
            if plague:
                pct -= 200
            if col.i16(c, 0x115) == -3:            # housing in the first queue slot
                pct += tdiv((col.i16(c, 0xE9) - col.u8(c, 0xF0)) * 40, pop)
            if r != owner and flagged[r] > 0:
                if pct > 0 and col.u8(c, 0x12F) == 0:
                    pct = tdiv((count[r] - flagged[r]) * pct, count[r])
            elif g.is_ai(owner):
                pct += g.difficulty
            root = int_sqrt(tdiv((limit - pop) * count[r] * 2000, limit))
            grow = extra + tdiv(root * pct, 100)
        col.w16(c, 0xC8 + 2 * r, col.i16(c, 0xC8 + 2 * r) + grow)


def leader_at_blackout(g: Game, lid: int) -> bool:
    """A leader on a mission (+0x39 == 1, +0x37 == 0, +0x23 == 1) at the star of the active event 25."""
    ld = g.leaders
    return (ld.u8(lid, 0x39) == 1 and ld.u8(lid, 0x37) == 0 and ld.u8(lid, 0x23) == 1
            and g.event_active(EVENT_BLACKOUT) and ld.i16(lid, 0x35) == g.event_target(EVENT_BLACKOUT))


def tribute(g: Game, to: int, frm: int) -> int:
    """BC that player `frm` pays to player `to`: (frm's gross BC - its own tribute income) x setting / 20, >= 0."""
    pl = g.players
    v = tdiv((pl.i16(frm, 0xAE) - pl.u32(frm, 0xE78)) * pl.i16(frm, 0x63F + 2 * to), 20)
    return max(v, 0)


def research_stopped(g: Game, c: int) -> bool:
    """Colony research does not count: event 16 (state 2 or 6) at the colony or event 24 (2 or 6) at its star."""
    if g.events.u8(EVENT_PLAGUE, 1) in (2, 6) and g.event_target(EVENT_PLAGUE) == c:
        return True
    return g.events.u8(24, 1) in (2, 6) and g.event_target(24) == g.star_of(c)


def player_upkeep(g: Game, player: int) -> None:
    """BC upkeep of an empire: +0xB8 buildings, +0xBA freighters, +0xBC ships over the command points, +0xBE
    spies, +0xC0 tribute paid, +0xC2 officers; +0xB4 (u32) the sum; +0x3A command points, +0x3C used."""
    pl, col, ld = g.players, g.colonies, g.leaders
    pl.w16(player, 0x3A, 0)
    pl.w16(player, 0x3C, 0)
    for o in range(0xB8, 0xC4):
        pl.w8(player, o, 0)
    best = 0
    for lid in range(LEADER_SLOTS - 1, -1, -1):
        if ld.i8(lid, 0x3A) != player or ld.u8(lid, 0x39) >= 3 or leader_at_blackout(g, lid):
            continue
        if player not in g.officer_total:
            cost = g.officer_upkeep.get((player, lid))
            pl.w16(player, 0xC2, pl.u16(player, 0xC2) + (officer_upkeep(g, player, lid) if cost is None else cost))
        sk = ld.u8(lid, 0x27)
        v = 0
        if sk & 8:
            v = (officer_level(g, lid) + 1) * 3
        elif sk & 4:
            v = officer_level(g, lid) * 2 + 2
        best = max(best, v)
    if player in g.officer_total:
        pl.w16(player, 0xC2, g.officer_total[player])
    n40 = n8 = n41 = per_colony = 0
    for c in range(g.num_colonies - 1, -1, -1):
        if col.i8(c, 0) != player or col.u8(c, 6) != 0:
            continue
        pl.w16(player, 0xB8, pl.u16(player, 0xB8) + col.u8(c, 0xF2))
        if pl.u8(player, P_FAMOUS):
            per_colony += 2
        if g.has_building(c, 40):
            n40 += 1
        elif g.has_building(c, 8):
            n8 += 1
        elif g.has_building(c, 41):
            n41 += 1
    tech = (3 if g.knows(player, TECH_COMMAND_3) else 2 if g.knows(player, TECH_COMMAND_2)
            else 1 if g.knows(player, TECH_COMMAND_1) else 0)
    cp = s16(per_colony + n41 * 3 + n40 + 5 + n8 * 2 + tech * (n8 + n40 + n41) + best)
    if pl.u8(player, P_GOVERNMENT) == 3:
        cp = s16(cp + tdiv(cp, 2))
    pl.w16(player, 0x3A, cp)
    left = pl.i16(player, 0x38)
    pl.w16(player, 0xBA, tdiv(pl.i16(player, 0x36) - (left if left > 0 else 0), 2))
    sh = g.ships
    for s in range(g.num_ships):
        if sh.i8(s, 0x63) == player and sh.i8(s, 0x64) <= 2 and sh.u8(s, 0x80) == 0:
            pl.w16(player, 0x3C, pl.u16(player, 0x3C) + sh.u8(s, 0x10) + 1)
    used = pl.i16(player, 0x3C)
    if used == 0 or used <= cp:
        pl.w16(player, 0xBC, 0)
    else:
        rate = 10 if pl.u8(player, P_KIND) == 100 else 12 - g.difficulty
        pl.w16(player, 0xBC, rate * (used - cp))
    for r in range(g.num_players):
        pl.w16(player, 0xBE, pl.u16(player, 0xBE) + (pl.u8(player, 0xE57 + r) & 0x3F))
    pl.w16(player, 0xC0, 0)
    for r in range(g.num_players - 1, -1, -1):
        if pl.i16(player, 0x63F + 2 * r) != 0:
            pl.w16(player, 0xC0, pl.u16(player, 0xC0) + tribute(g, r, player))
    total = sum(pl.i16(player, 0xB8 + 2 * k) for k in range(6))
    struct.pack_into("<I", pl.data, pl.off(player, 0xB4), total & 0xFFFFFFFF)


def player_stats(g: Game, player: int) -> None:
    """Empire sums: +0xA6 population, +0xA8 food, +0xAA industry, +0xAC research (max 0x7FFF), +0xAE gross BC,
    +0xB0 food balance of unblockaded colonies, +0xE78 tribute received, +0xB2 net BC after player_upkeep."""
    pl, col, ld, sh = g.players, g.colonies, g.leaders, g.ships
    pop = food = food_free = upkeep_free = industry = research = bc = 0
    for c in range(g.num_colonies - 1, -1, -1):
        if col.i8(c, 0) != player or col.u8(c, 6) != 0:
            continue
        pop += col.u8(c, 0x0A)
        food += col.i16(c, 0xE7)
        if not blockaded(g, c):
            food_free += col.i16(c, 0xE7)
            upkeep_free += col.u8(c, 0xEF)
        industry += col.i16(c, 0xE9)
        if not research_stopped(g, c):
            research += col.i16(c, 0xEB)
        bc += col.i16(c, 0xED)
    for s in range(g.num_ships - 1, -1, -1):
        if sh.i8(s, 0x63) == player and (sh.u8(s, 0x17 + 3) >> 4) & 1 and sh.i8(s, 0x64) < 4:
            research += 1 << (sh.u8(s, 0x10) & 0x1F)
    for lid in range(LEADER_SLOTS - 1, -1, -1):
        if ld.i8(lid, 0x3A) != player or ld.u8(lid, 0x39) not in (0, 1) or leader_at_blackout(g, lid):
            continue
        sk = ld.u8(lid, 0x27)
        if sk & 2:
            bc += 15
        elif sk & 1:
            bc += 10
        if sk & 0x20:
            research += tdiv((officer_level(g, lid) + 1) * 75, 10)
        elif sk & 0x10:
            research += (officer_level(g, lid) + 1) * 5
    received = 0
    struct.pack_into("<I", pl.data, pl.off(player, 0xE78), 0)
    for r in range(g.num_players - 1, -1, -1):
        if pl.u8(player, 0x62F + r):
            bc += pl.i16(player, 0x5A4 + 2 * r)
        if pl.u8(player, 0x637 + r):
            v = pl.i16(player, 0x5C6 + 2 * r)
            if v >= 0:
                research += v
            else:
                bc += v
        if pl.i16(r, 0x63F + 2 * player) != 0:
            received += tribute(g, player, r)
            struct.pack_into("<I", pl.data, pl.off(player, 0xE78), received & 0xFFFFFFFF)
    pl.w16(player, 0xA6, pop)
    pl.w16(player, 0xA8, food)
    bc += received
    pl.w16(player, 0xAA, industry)
    pl.w16(player, 0xAC, min(research, 0x7FFF))
    net = s16(food_free - upkeep_free)
    pl.w16(player, 0xB0, net)
    if net > 0:
        bc += net if pl.u8(player, P_TRADE_PICK) else tdiv(net, 2)
    bc = min(bc, 0x7FFF)
    pl.w16(player, 0xAE, bc)
    player_upkeep(g, player)
    pl.w16(player, 0xB2, bc - pl.u16(player, 0xB4))


def all_colony_calculations(g: Game) -> None:
    """The original's whole colony pass (run at every turn end, after loading and after changes on the screens)."""
    for c in live_colonies(g):
        colony_pass(g, c)
    for p in range(g.num_players):
        food_shipping(g, p)
    for c in live_colonies(g):
        population_growth(g, c)
        specialty(g, c)
    for p in range(g.num_players):
        player_stats(g, p)
    pl, col, sh = g.players, g.colonies, g.ships
    for p in range(g.num_players):
        pl.w16(p, 0x5E8, sum(1 for i in range(1, 0x54) if pl.u8(p, P_FIELDS + i) == 3))
        pl.w16(p, 0x5EA, 0)
        pl.w16(p, 0x60C, 0)
    for c in range(g.num_colonies - 1, -1, -1):
        if col.i8(c, 0) >= 0 and col.u8(c, 0x0A) > 4:
            o = col.i8(c, 0)
            pl.w16(o, 0x60C, pl.u16(o, 0x60C) + 1)
    for s in range(g.num_ships - 1, -1, -1):
        o = sh.i8(s, 0x63)
        if o < 8 and sh.i8(s, 0x64) < 5 and sh.u8(s, 0x11) == 0:
            if o < 0:   # the original would write before the player table; never seen
                g.notes.append(f"ship {s}: owner {o} counted for a player before the table")
                continue
            pl.w16(o, 0x5EA, pl.u16(o, 0x5EA) + (1 << (sh.u8(s, 0x10) & 0x1F)))


def specialty(g: Game, c: int) -> None:
    """+0x0B: index of the largest of food, industry, research if it is more than half of their sum, else 0xFF."""
    col = g.colonies
    best_i, best, total = 0, 0, 0
    for i in range(3):
        v = col.i16(c, 0xE7 + 2 * i)
        total += v
        if s16(best) < v:
            best_i, best = i, v
    col.w8(c, 0x0B, best_i if tdiv(s16(total), 2) < s16(best) else 0xFF)


# --- turn application (docs/re/economy.md section "Applying the turn"): uses the game's random generator ------------
ASSIMILATION_RATE = (30, 60, 30, 60, 60, 120, 12, 16)   # progress per turn (of 240) by government
PLANET_MAX_POP_TABLE = (5, 10, 15, 20, 25, 10, 20, 30)  # by planet size; limits of ground forces
POP_RACE, POP_ORIGIN_MASK, POP_WORKING, POP_FLAGGED = 0xF, 0x70, 0x200, 0x400
O_ASSIMILATION = 0x12F         # colony byte: 0 = check, 3 = integrating foreign pops, 4 = done
O_ASSIMILATION_PROGRESS = 0x12E
O_GROWTH, O_GROWTH_ACC = 0xC8, 0xB4   # s16 per race 0..9: thousands of a pop per turn / accumulated


def pop_word(g: Game, c: int, k: int) -> int:
    """The packed record of colonist k (race, job, state)."""
    return g.colonies.u32(c, 0x0C + 4 * k)


def set_pop_word(g: Game, c: int, k: int, v: int) -> None:
    struct.pack_into("<I", g.colonies.data, g.colonies.off(c, 0x0C + 4 * k), v & 0xFFFFFFFF)


def remove_pop(g: Game, c: int, k: int) -> None:
    """Remove pop k: the count shrinks and the last pop moves into its slot (the freed slot is left as it was)."""
    col = g.colonies
    n = col.u8(c, 0x0A) - 1
    col.w8(c, 0x0A, n)
    set_pop_word(g, c, k, pop_word(g, c, n))


def shuffle(g: Game, values: list, n: int) -> None:
    """The original's shuffle of the first n values: for i < n swap values[i] with values[i + rnd(n - i) - 1]."""
    for i in range(n):
        j = g.rng.rnd(n - i) + i - 1
        values[i], values[j] = values[j], values[i]


def weighted_choice(g: Game, weights: list[int]) -> int:
    """Index chosen with probability proportional to the weights (one rnd(total) draw); -1 when all are 0."""
    total = sum(weights)
    if total == 0:
        return -1
    r, i = g.rng.rnd(total), 0
    while weights[i] < r:
        r -= weights[i]
        i += 1
    return i


def starving_pop(g: Game, c: int, race: int) -> int:
    """Pop of `race` that dies of starvation: random among its non-farmers if it has any, else among its farmers
    (reservoir picks over the pops in order, rnd(k) == 1 keeps the k-th)."""
    farm = job = 0
    pick_farm = pick_job = -1
    for k in range(g.colonies.u8(c, 0x0A)):
        w = pop_word(g, c, k)
        if w & POP_RACE != race:
            continue
        if w & 0x180 == 0:
            farm += 1
            if g.rng.rnd(farm) == 1:
                pick_farm = k
        else:
            job += 1
            if g.rng.rnd(job) == 1:
                pick_job = k
    return pick_farm if job < 1 else pick_job


def new_pop_job(g: Game, c: int, race: int) -> int:
    """Job of a newborn pop (0 farmer, 1 worker, 2 scientist): food first, then industry, then research, else a
    weighted choice among the existing workers and scientists."""
    col, pl = g.colonies, g.players
    owner = g.owner(c)
    if col.u8(c, 0xDD) != 0:
        gap = col.u8(c, 0xFE) + col.u8(c, 0xFF) + col.u8(c, 0xFC) + col.u8(c, 0xFD) - 2 * col.i16(c, 0xE7)
        short = not (gap < 1 and (gap != 0 or pl.u8(race, P_NO_FOOD)) and
                     (gap != -1 or pl.u8(race, P_NO_FOOD) or pl.u8(race, P_HALF_UPKEEP)))
        if short:
            return 0
        food_net = pl.i16(owner, 0xB0)
        if food_net < 0:
            return 0
        if food_net == 0 and pl.u8(owner, P_NO_FOOD) == 0:
            if any(col.i8(o, 0) == owner and col.u8(o, 6) == 0 for o in range(c + 1, g.num_colonies)):
                return 0
    ind, upkeep = col.i16(c, 0xE9), col.u8(c, 0xF0)
    groups = col.u8(c, 0x102) + col.u8(c, 0x100) + col.u8(c, 0x101) + col.u8(c, 0x103)
    if ind < upkeep or (ind == upkeep and pl.u8(race, P_HALF_UPKEEP) and groups % 2 == 0):
        return 1
    if research_stopped(g, c):
        return 2
    jobs = [0, 0, 0, 0]
    for k in range(col.u8(c, 0x0A)):
        jobs[(pop_word(g, c, k) & 0x1FF) >> 7] += 1
    if jobs[1] + jobs[2] == 0:
        return 1
    return weighted_choice(g, [0, jobs[1], jobs[2]])


def apply_pop_growth(g: Game, c: int) -> None:
    """Turn step 1: removal of one unintegrated pop, starvation deaths, then growth: each race adds its growth
    (thousands of a pop) to its accumulator and a new pop appears at 1000 while the colony has room."""
    col, pl = g.colonies, g.players
    if production_blackout(g, c) or col.u8(c, 0x0A) == 0:
        return
    owner = g.owner(c)
    if col.u8(c, O_ASSIMILATION) == 0:
        count, pick = 0, -1
        for k in range(col.u8(c, 0x0A) - 1, -1, -1):
            w = pop_word(g, c, k)
            race = w & POP_RACE
            if race == 9 or (race < 8 and race != owner and w & POP_FLAGGED):
                count += 1
                if g.rng.rnd(count) == 1:
                    pick = k
        if count == 0:
            col.w8(c, O_ASSIMILATION, 4)
        else:
            if count == 1:
                col.w8(c, O_ASSIMILATION, 4)
                g.effects.append(("message", c, "pop removed"))
            remove_pop(g, c, pick)
    if col.u8(c, 0x0A) == 0:
        return
    npl = g.num_players
    count = [0] * 16
    for k in range(col.u8(c, 0x0A)):
        count[pop_word(g, c, k) & POP_RACE] += 1
    keep = [0] * 10
    if count[owner] < 1:
        best, sel = 0, -1
        for r in range(npl - 1, -1, -1):
            if best < count[r]:
                best, sel = count[r], r
        if sel != -1:
            keep[sel] = 1
        elif count[8] < 1:
            keep[9] = 1
        else:
            keep[8] = 1
    else:
        keep[owner] = 1
    starved = False
    for r in range(10):
        if not (r < npl or r >= 8) or col.i16(c, O_GROWTH + 2 * r) >= 0:
            continue
        starved = True
        acc = s16(col.i16(c, O_GROWTH_ACC + 2 * r) + col.i16(c, O_GROWTH + 2 * r))
        while acc < 0:
            if keep[r] < count[r]:
                remove_pop(g, c, starving_pop(g, c, r))
                count[r] -= 1
                acc = s16(acc + 1000)
            else:
                acc = 0
        col.w16(c, O_GROWTH_ACC + 2 * r, acc)
    if starved:
        g.effects.append(("message", c, "starvation"))
    order = list(range(npl))
    order[0], order[owner] = order[owner], order[0]
    tail = order[1:]
    shuffle(g, tail, npl - 1)
    order[1:] = tail
    for r in order:
        grow = col.i16(c, O_GROWTH + 2 * r)
        if grow <= 0:
            continue
        acc = s16(col.i16(c, O_GROWTH_ACC + 2 * r) + grow)
        while acc >= 1000:
            n = col.u8(c, 0x0A)
            if n < colony_race_max_pop(g, c, r):
                job = new_pop_job(g, c, r)
                word = r | (owner & 7) << 4 | (job & 3) << 7 | POP_WORKING
                set_pop_word(g, c, n, word)
                col.w8(c, 0x0A, n + 1)
                acc = s16(acc - 1000)
            else:
                acc = 999
        col.w16(c, O_GROWTH_ACC + 2 * r, acc)


def apply_assimilation(g: Game, c: int) -> None:
    """Turn step 2: while the colony integrates foreign pops (+0x12F == 3) its progress grows by a rate of the
    government (120 with building 1, doubled / halved by two race picks); every 240 one flagged pop is integrated."""
    col, pl = g.colonies, g.players
    if production_blackout(g, c) or col.u8(c, O_ASSIMILATION) != 3:
        return
    owner = g.owner(c)
    n = col.u8(c, 0x0A)
    rate = ASSIMILATION_RATE[s8(pl.u8(owner, P_GOVERNMENT)) & 7]
    for k in range(n - 1, -1, -1):
        w = pop_word(g, c, k)
        if pl.u8((w & 0x7F) >> 4, P_GOVERNMENT) == 0:
            set_pop_word(g, c, k, w & ~POP_ORIGIN_MASK | (owner & 7) << 4)
    if g.has_building(c, 1):
        rate = 120
    if pl.u8(owner, 0x8B3):
        rate *= 2
    elif pl.u8(owner, 0x8B2):
        rate //= 2
    progress = col.u8(c, O_ASSIMILATION_PROGRESS) + rate
    while progress > 0xEF:
        count, pick = 0, -1
        for k in range(n):
            w = pop_word(g, c, k)
            if w & POP_FLAGGED and w & POP_RACE < 8:
                count += 1
                if g.rng.rnd(count) == 1:
                    pick = k
        if count:
            if count == 1:
                col.w8(c, O_ASSIMILATION, 4)
                g.effects.append(("message", c, "integrated"))
            w = pop_word(g, c, pick)
            set_pop_word(g, c, pick, w & ~POP_FLAGGED & ~POP_ORIGIN_MASK | (owner & 7) << 4)
        progress -= 0xF0
    col.w8(c, O_ASSIMILATION_PROGRESS, progress)


def produce_ground_military(g: Game, c: int) -> None:
    """Turn step 3: barracks (building 22 infantry, building 2 tanks) train one unit per 5 turns up to a limit by
    population, and units above the planet's limit disband one per turn."""
    col = g.colonies
    famous = g.players.u8(g.owner(c), P_FAMOUS) != 0
    n = col.u8(c, 0x0A)
    base = PLANET_MAX_POP_TABLE[g.planets.u8(g.planet_of(c), 5)]
    if g.has_building(c, 22):
        limit = max(n if famous else n // 2, 1)
        if col.i16(c, 0x130) < limit:
            col.w8(c, 0x135, col.u8(c, 0x135) + 1)
            if col.u8(c, 0x135) == 5:
                col.w8(c, 0x135, 0)
                col.w16(c, 0x130, col.i16(c, 0x130) + 1)
        elif max(base if famous else base // 2, 1) < col.i16(c, 0x130):
            col.w16(c, 0x130, col.i16(c, 0x130) - 1)
    if g.has_building(c, 2):
        limit = max(n // 2 if famous else n >> 2, 1)
        if col.i16(c, 0x132) < limit:
            col.w8(c, 0x134, col.u8(c, 0x134) + 1)
            if col.u8(c, 0x134) == 5:
                col.w8(c, 0x134, 0)
                col.w16(c, 0x132, col.i16(c, 0x132) + 1)
        elif max(base // 2 if famous else base >> 2, 1) < col.i16(c, 0x132):
            col.w16(c, 0x132, col.i16(c, 0x132) - 1)


def ghost_colony(g: Game, c: int) -> None:
    """A colony without pops: every building has a 1 in 10 chance per turn to disappear; with no building left (and
    no empire ordering a settler to this planet) the colony is destroyed (effects only)."""
    left = 0
    for bid in range(0x30, -1, -1):
        if g.has_building(c, bid):
            if g.rng.rnd(10) == 1:
                g.effects.append(("remove_building", c, bid))     # the building routine's own changes are not modelled
            else:
                left += 1
    if left == 0:
        planet = g.planet_of(c)
        for p in range(g.num_players - 1, -1, -1):
            for n in range(g.players.i16(p, 0x40), 0, -1):     # u32 list at +0x42, byte 1 = target planet
                if (g.players.u32(p, 0x3E + 4 * n) & 0xFFFF) >> 8 == planet:
                    return
        g.effects.append(("destroy_colony", c))


def apply_colony_changes(g: Game, c: int, production: bool = True, spy_added: bool = False) -> None:
    """One colony's turn application, in the original's order (pop growth, integration, ground forces, production)."""
    col = g.colonies
    if production_blackout(g, c):
        return
    if col.u8(c, O_ASSIMILATION) == 4:
        col.w8(c, O_ASSIMILATION, 3)
    if col.u8(c, 0xDC) != 0xFF:
        col.w8(c, 0xDC, col.u8(c, 0xDC) + 1)
    if col.u8(c, 0x0A) != 0:
        apply_pop_growth(g, c)
        apply_assimilation(g, c)
        produce_ground_military(g, c)
        if production:
            apply_production(g, c, spy_added)
    else:
        ghost_colony(g, c)


# --- production (completion of the first queue item) ---------------------------------------------------------------
BUILDING_COST = (0, 60, 150, 1000, 200, 150, 200, 60, 1000, 200, 100, 200, 250, 200, 500, 60, 200, 500, 250, 250,
                 120, 60, 60, 500, 200, 120, 120, 200, 80, 150, 150, 250, 80, 200, 200, 60, 150, 120, 100, 80, 400,
                 2500, 1000, 150, 250, 300, 200, 150, 800)           # BC by building id 0..48
Q_NONE, Q_HOUSING = 0xFFFF, 0xFFFD                  # queue codes: empty, housing project (the others: see docs)
O_PROGRESS, O_CARRY, O_BUILT = 0x125, 0x12C, 0x123  # s16: stored progress, carry, last completed item
O_QUEUE0, O_QUEUE1 = 0x115, 0x117
P_TREASURY = 0x32              # s32 BC in the bank


def govt_cost_reduction(g: Game, player: int, cost: int) -> int:
    """Governments 0 and 1 pay two thirds / one third (rounded up) of the base cost of some products."""
    gov = g.players.u8(player, P_GOVERNMENT)
    if gov == 0:
        return tdiv(cost * 2 + 2, 3)
    if gov == 1:
        return tdiv(cost + 2, 3)
    return cost


def product_cost(g: Game, c: int, q: int) -> int:
    """BC a queue item costs the colony (q = the s16 queue code): buildings with their discounts, ship and design
    costs from their records, the fixed costs of the special items."""
    col, pl = g.colonies, g.players
    owner = g.owner(c)
    if 1 <= q <= 0x30:
        cost = BUILDING_COST[q]
        if q == 8:
            return cost - 400 if g.has_building(c, 40) else cost
        if q == 0x17:
            if g.has_building(c, 24):
                return cost - 200
        elif q != 0x18:
            if q == 0x29:
                if g.has_building(c, 8):
                    return cost - 1000
                return cost - 400 if g.has_building(c, 40) else cost
            return cost + g.planets.u8(g.planet_of(c), 0x0C) * 250 if q == 0x2C else cost
        return cost - 80 if g.has_building(c, 28) else cost
    if q < -99:
        return g.ships.i16(-(q + 100), 0x5E)
    if -100 < q < -0x31:
        return pl.i16(owner, (q + 0x32) * -99 + 900)
    u = q & 0xFFFF
    if u < 0xFFF4:
        if u < 0xFFEF:
            return 0
        if u < 0xFFF0:
            return govt_cost_reduction(g, owner, 100)
        return 0x32 if u == 0xFFF1 else 0
    if u < 0xFFF5:
        return govt_cost_reduction(g, owner, 500)
    if u < 0xFFF9:
        return govt_cost_reduction(g, owner, 100) if u == 0xFFF5 else 0
    if u < 0xFFFA:
        return 100
    return 0x32 if u <= 0xFFFC else 0


def max_pop_for_player(g: Game, planet: int, player: int) -> int:
    """Largest population a planet can hold for a player: the racial limit of an empty or uncolonised planet, else
    the largest limit of the races living there."""
    idx = g.planets.i16(planet, 0)
    if idx == -1 or g.colonies.u8(idx, 6) != 0:
        v = s16(race_max_pop(g, g.planets.u8(planet, 5), g.planets.u8(planet, 8), player))
        return v + 5 if g.knows(player, TECH_POP_PLUS5) else v
    if g.colonies.u8(idx, 0x0A) == 0:
        return colony_race_max_pop(g, idx, player)
    present = [False] * 16
    for k in range(g.colonies.u8(idx, 0x0A)):
        present[pop_word(g, idx, k) & POP_RACE] = True
    best = 0
    for r in range(10):
        if present[r]:
            best = max(best, colony_race_max_pop(g, idx, r))
    return best


def room_for_another(g: Game, c: int, race: int) -> bool:
    """Whether one more pop of `race` fits: for every population level from the race's limit up, the pops whose
    race limit is at or below that level must stay below the level."""
    limit = {race: colony_race_max_pop(g, c, race)}
    present = [False] * 0x2A
    if 0 <= limit[race] < 0x2A:
        present[limit[race]] = True
    count = [0] * 16
    for k in range(g.colonies.u8(c, 0x0A) - 1, -1, -1):
        r = pop_word(g, c, k) & POP_RACE
        count[r] += 1
        if r not in limit:
            limit[r] = colony_race_max_pop(g, c, r)
            if 0 <= limit[r] < 0x2A:
                present[limit[r]] = True
    full = False
    for level in range(limit[race], 0x2A):
        if present[level]:
            below = sum(count[r] for r in range(10) if count[r] > 0 and limit.get(r, -1) <= level)
            if level <= below:
                full = True
    return not full


def complete_troop(g: Game, c: int, q: int) -> tuple[bool, bool]:
    """Queue items 0xFFFA..0xFFFC create a special pop of race 8 (job scientist / worker / farmer). Without room it
    replaces another pop (kind 9 first, then a flagged pop, a foreign pop, an own pop); when that cannot be done the
    item is refunded. Returns (refund, replaced): the item was not built; the no-room branch was taken."""
    col = g.colonies
    owner = g.owner(c)
    ok, replaced = True, False
    if colony_race_max_pop(g, c, 8) > sum(1 for k in range(col.u8(c, 0x0A)) if pop_word(g, c, k) & POP_RACE == 8):
        if not room_for_another(g, c, 8):
            replaced = True
            cat9 = flagged = foreign = own = None
            for k in range(col.u8(c, 0x0A) - 1, -1, -1):      # the lowest index of each kind wins
                w = pop_word(g, c, k)
                race = w & POP_RACE
                if race == 9:
                    cat9 = k
                elif race == 8:
                    continue
                elif w & POP_FLAGGED:
                    flagged = k
                elif race == owner:
                    own = k
                else:
                    foreign = k
            pick = next((x for x in (cat9, flagged, foreign, own) if x is not None), None)
            if pick is None:
                ok = False
            else:
                g.effects.append(("message", c, "pop replaced"))
                remove_pop(g, c, pick)
    else:
        ok = False
    if not ok:
        g.effects.append(("message", c, "no room"))
        return True, replaced
    job = {0xFFFA: 2, 0xFFFB: 1, 0xFFFC: 0}[q]
    n = col.u8(c, 0x0A)
    set_pop_word(g, c, n, 8 | POP_WORKING | (owner & 7) << 4 | job << 7)
    col.w8(c, 0x0A, n + 1)
    return False, replaced


def apply_production(g: Game, c: int, spy_added: bool = False) -> None:
    """Turn step 4: the colony adds its production surplus to the stored progress of the first queue item; when the
    cost is reached the item is completed (buildings, freighters, spies, special pops; ships are not modelled) and
    the cost taken off. Queue editing, building effects and messages are listed in g.effects only."""
    col, pl = g.colonies, g.players
    if production_blackout(g, c):
        return
    owner = g.owner(c)
    q = col.u16(c, O_QUEUE0)
    if col.u8(c, 0x129) and q >= 0xFFFD:
        g.effects.append(("autobuild", c))
    cost = s16(product_cost(g, c, col.i16(c, O_QUEUE0)))
    col.w16(c, O_BUILT, 0xFFFF)
    if q >= 0xFFFD:
        if q > 0xFFFD:
            return
        if col.u8(c, 0x0A) != s16(max_pop_for_player(g, g.planet_of(c), owner)) & 0xFFFF:
            return
        col.w16(c, O_BUILT, 0xFFFD)
        col.w16(c, O_QUEUE0, Q_NONE)
        g.effects.append(("fix_queue", c))
        return
    progress = col.i16(c, O_PROGRESS) + col.i16(c, O_CARRY)
    col.w16(c, O_CARRY, 0)
    if col.u8(c, 0xF0) < col.i16(c, 0xE9):
        progress += col.i16(c, 0xE9) - col.u8(c, 0xF0)
    if cost <= progress:
        qs = col.i16(c, O_QUEUE0)
        if col.i16(c, O_QUEUE1) == -1:
            col.w16(c, O_BUILT, q)
        refund_cost = False
        if 0 < qs < 0x31:
            g.effects.append(("add_building", c, qs))
            treasury_add(g, owner, s16(BUILDING_UPKEEP[qs]))
            if col.i16(c, O_QUEUE1) == -10:
                g.notes.append("completion of a repeated building is not modelled")
            else:
                col.w16(c, O_QUEUE0, Q_NONE)
            if qs == 0x2C:
                g.effects.append(("check_can_build", c, 0x2C))
            elif qs == 0x30:
                g.effects.append(("delete_obsolete_planets", c))
        elif qs < -99:
            g.notes.append("completion of a ship is not modelled")
            g.effects.append(("ship_completion", c))
        else:
            replaced = False
            if q == 0xFFF1:
                pl.w16(owner, 0x36, pl.u16(owner, 0x36) + 5)
                treasury_add(g, owner, 5)
            elif q == 0xFFF9:
                if not spy_added:
                    treasury_add(g, owner, 100)
                    g.effects.append(("delete_from_queue", c, -7))
                treasury_add(g, owner, 1)
            elif 0xFFFA <= q <= 0xFFFC:
                refund_cost, replaced = complete_troop(g, c, q)
            if refund_cost:
                progress += cost
            if col.i16(c, O_QUEUE1) != -10:
                col.w16(c, O_QUEUE0, Q_NONE)
            elif replaced:
                col.w16(c, O_QUEUE0, Q_NONE)
                col.w16(c, O_QUEUE1, Q_NONE)
        progress -= cost
        g.effects.append(("fix_queue", c))
        if col.i16(c, O_QUEUE0) == -1 and col.u8(c, 0x129):
            g.effects.append(("autobuild", c))
    if progress < 0x7FFF:
        col.w16(c, O_PROGRESS, progress)
    else:
        col.w16(c, O_PROGRESS, 0x7FFF)


def treasury_add(g: Game, player: int, amount: int) -> None:
    """Adds money to a player's treasury."""
    pl = g.players
    struct.pack_into("<I", pl.data, pl.off(player, P_TREASURY), (pl.u32(player, P_TREASURY) + amount) & 0xFFFFFFFF)


# --- command line ---------------------------------------------------------------------------------------------------
COLONY_FIELDS = {"food": (0xE7, "i16"), "industry": (0xE9, "i16"), "research": (0xEB, "i16"),
                 "bc": (0xED, "i16"), "pollution": (0x08, "i16"), "morale": (0x07, "i8"),
                 "food_upkeep": (0xEF, "u8"), "industry_upkeep": (0xF0, "u8"), "bc_upkeep": (0xF2, "u8"),
                 "industry_used": (0xF5, "i16"), "bc_net_negated": (0xF9, "i16"), "tax_bc": (0x127, "u16"),
                 "replicated": (0x114, "u8"), "ai_bonus": (0xFB, "u8")}


def colony_values(g: Game, c: int) -> dict:
    """The compared fields of a colony by name."""
    t = g.colonies
    return {k: getattr(t, kind)(c, o) for k, (o, kind) in COLONY_FIELDS.items()}


PLAYER_FIELDS = {"population": (0xA6, "u16"), "food": (0xA8, "i16"), "industry": (0xAA, "i16"),
                 "research": (0xAC, "i16"), "bc_gross": (0xAE, "i16"), "food_net": (0xB0, "i16"),
                 "bc_net": (0xB2, "i16"), "bc_upkeep": (0xB4, "u32"), "command_points": (0x3A, "i16"),
                 "command_used": (0x3C, "i16")}


def player_values(g: Game, p: int) -> dict:
    """The compared fields of a player by name."""
    t = g.players
    return {k: getattr(t, kind)(p, o) for k, (o, kind) in PLAYER_FIELDS.items()}


def compare(saved: Game, g: Game) -> list[str]:
    """Every byte of the colony and player tables that the model computes differently from the save."""
    out = []
    for name, a, b in (("colony", saved.colonies, g.colonies), ("player", saved.players, g.players)):
        for i in range(a.count):
            ra, rb = a.record(i), b.record(i)
            if ra != rb:
                offs = [o for o in range(a.size) if ra[o] != rb[o]]
                out.append(f"{name} {i}: " + ", ".join(f"+{o:#x} save {ra[o]} model {rb[o]}" for o in offs[:10]))
    return out


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Recompute the colony pass of a 1.31 save and compare it byte for byte "
                                             "with the save's colony and player tables.")
    ap.add_argument("save", type=Path, nargs="+")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("-q", "--quiet", action="store_true", help="one summary line per save")
    ap.add_argument("--officers-from-save", action="store_true",
                    help="take each empire's officer upkeep (+0xC2, not modelled) from the save")
    a = ap.parse_args(argv)
    bad_saves = 0
    report = []
    for path in a.save:
        data = path.read_bytes()
        saved, g = Game.from_save(data), Game.from_save(data)
        leaders = [lid for lid in range(LEADER_SLOTS) if 0 <= g.leaders.i8(lid, 0x3A) < g.num_players]
        if a.officers_from_save:
            g.officer_total = {p: saved.players.u16(p, 0xC2) for p in range(g.num_players)}
        all_colony_calculations(g)
        diffs = compare(saved, g)
        bad_saves += bool(diffs)
        colonies = {c: colony_values(g, c) for c in live_colonies(g)}
        players = {p: player_values(g, p) for p in range(g.num_players)}
        report.append({"save": str(path), "diffs": diffs, "colonies": colonies, "players": players,
                       "employed_leaders": leaders, "notes": g.notes})
        if a.json:
            continue
        if not a.quiet:
            for c, v in colonies.items():
                print(f"colony {c:3d}: " + " ".join(f"{k}={x}" for k, x in v.items()))
            for p_, v in players.items():
                print(f"player {p_}: " + " ".join(f"{k}={x}" for k, x in v.items()))
            for line in diffs:
                print("DIFF", line)
        print(f"{path.name}: {len(colonies)} colonies, {g.num_players} players, "
              f"{'EQUAL to the save' if not diffs else f'{len(diffs)} records differ'}"
              + (f" ({len(leaders)} employed leaders: officer upkeep "
                 f"{'from the save' if a.officers_from_save else 'taken as 0'})" if leaders else ""))
    if a.json:
        print(json.dumps(report, indent=1))
    return 1 if bad_saves else 0


if __name__ == "__main__":
    sys.exit(main())
