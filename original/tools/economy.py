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
P_TECH_APP = 0xC3              # u8 per tech application id: 3 = known
P_GOVERNMENT = 0x89F
P_FOOD_PICK, P_INDUSTRY_PICK, P_RESEARCH_PICK, P_TAX_PICK = 0x8A1, 0x8A2, 0x8A3, 0x8A4
P_LOW_G, P_HIGH_G, P_AQUATIC = 0x8A9, 0x8AA, 0x8AB
P_HALF_UPKEEP, P_NO_FOOD = 0x8B0, 0x8B1   # pops eat half food + half industry / no food
P_TOLERANT = 0x8B6                        # pops ignore pollution, counted as tolerant
P_TRADE_PICK = 0x8B7                      # trade goods 1:1 instead of 2:1
P_FAMOUS = 0x8BD                          # leaders reach level 5 at 1000 experience

# tech application ids that the colony pass tests (player +0xC3 + id == 3)
APP_FOOD_ON_BARREN, APP_RESEARCH_PLUS1, APP_INDUSTRY_PLUS1 = 0x71, 0xA8, 0xC0
APP_POLLUTION_X2, APP_TAX_HALF = 0xC5, 0x9F
APP_MORALE_LOW_GOV, APP_MORALE_PLUS4 = 0xE7, 0x117

JOB_FOOD, JOB_INDUSTRY, JOB_RESEARCH = 0, 1, 2
EVENT_BLACKOUT = 25            # event record whose active target star produces nothing


def tdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b > 0) else -q


def s8(v: int) -> int:
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


class Table:
    """Fixed-size records in a bytearray with typed accessors."""

    def __init__(self, data: bytearray, size: int, count: int):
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
    num_colonies: int
    num_players: int
    difficulty: int
    notes: list = field(default_factory=list)

    @classmethod
    def from_save(cls, data: bytes) -> "Game":
        if len(data) != SAVE_SIZE:
            raise ValueError(f"save has {len(data)} bytes, a 1.31 save has {SAVE_SIZE}")

        def tab(off, size, count):
            return Table(bytearray(data[off:off + size * count]), size, count)

        g = cls(tab(COLONY_OFF, COLONY_SIZE, COLONY_SLOTS), tab(PLANET_OFF, PLANET_SIZE, PLANET_SLOTS),
                tab(STAR_OFF, STAR_SIZE, STAR_SLOTS), tab(LEADER_OFF, LEADER_SIZE, LEADER_SLOTS),
                tab(PLAYER_OFF, PLAYER_SIZE, PLAYER_SLOTS), tab(EVENT_OFF, EVENT_SIZE, EVENT_SLOTS),
                struct.unpack_from("<H", data, COUNT_COLONIES)[0], struct.unpack_from("<H", data, COUNT_PLAYERS)[0],
                data[DIFFICULTY_OFF])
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
        return self.colonies.i8(c, 0)

    def has_building(self, c: int, bid: int) -> bool:
        return self.colonies.u8(c, 0x136 + bid) != 0

    def app_known(self, player: int, app: int) -> bool:
        return self.players.u8(player, P_TECH_APP + app) == 3

    def is_ai(self, player: int) -> bool:
        return self.players.u8(player, P_KIND) != 100

    def pops(self, c: int) -> list[int]:
        return [struct.unpack_from("<I", self.colonies.data, self.colonies.off(c, 0x0C + 4 * k))[0]
                for k in range(self.colonies.u8(c, 0x0A))]

    def event_active(self, rec: int, states=(2, 4, 6)) -> bool:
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
    famous = False
    if lid != 66:
        famous = g.players.u8(g.leaders.i8(lid, 0x3A), P_FAMOUS) != 0
    return min(leader_level(g.leaders.u16(lid, 0x24), famous), 5)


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
    v = g.planets.u8(g.planet_of(c), 0x0B) * 2
    if v == 0 and g.app_known(player, APP_FOOD_ON_BARREN):
        v = 2
    if v != 0:
        if g.has_building(c, 46):
            v += 4
        if g.has_building(c, 4):
            v += 2
    return s16(v)


def industry_per_worker(g: Game, c: int, player: int) -> int:
    v = MINERAL_INDUSTRY[g.planets.u8(g.planet_of(c), 0x0A)]
    v += g.has_building(c, 4) + g.has_building(c, 7) + 2 * g.has_building(c, 36) + 3 * g.has_building(c, 12)
    if g.app_known(player, APP_INDUSTRY_PLUS1):
        v += 1
    return v


def research_per_scientist(g: Game, c: int) -> int:
    v = 4 if g.has_building(c, 4) else 3
    v += 2 * g.has_building(c, 30) + 3 * g.has_building(c, 19) + g.has_building(c, 35)
    special = g.planets.u8(g.planet_of(c), 0x0F)
    if special == 10:
        v += 2
    elif special == 11:
        v += 5
    return v


def race_food_x2(g: Game, c: int, race: int) -> int:
    base = g.colonies.u8(c, 0xDD)
    if base < 1:
        return base
    bonus = aquatic = 0
    if race == 8:
        bonus = 6
    elif race == 9:
        bonus = 4
    elif race < 8:
        bonus = g.players.i8(race, P_FOOD_PICK)
        if g.players.u8(race, P_AQUATIC):
            t = g.colonies.u8(c, 0xE2)
            if t in (4, 6):
                aquatic = (CLIMATE_FOOD[8] - CLIMATE_FOOD[t]) * 2
            elif t in (5, 8):
                aquatic = (CLIMATE_FOOD[9] - CLIMATE_FOOD[t]) * 2
    return base + bonus + aquatic


def race_industry(g: Game, c: int, race: int) -> int:
    base = g.colonies.u8(c, 0xDE)
    if race < 8:
        return base + g.players.i8(race, P_INDUSTRY_PICK)
    return base + (3 if race == 8 else 0)


def race_research(g: Game, c: int, race: int) -> int:
    base = g.colonies.u8(c, 0xDF)
    if race < 8:
        extra = 1 if race == g.owner(c) and g.app_known(race, APP_RESEARCH_PLUS1) else 0
        return base + g.players.i8(race, P_RESEARCH_PICK) + extra
    return base + (3 if race == 8 else 0)


RACE_BASE = (race_food_x2, race_industry, race_research)


def pop_base(g: Game, c: int, job: int, race: int) -> int:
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
        m += 4 * g.has_building(c, 20) + (4 if g.app_known(owner, APP_MORALE_PLUS4) else 0)
        m += 6 * g.has_building(c, 31) + leader + mixed
        if cls_ <= 1 and g.app_known(owner, APP_MORALE_LOW_GOV):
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
        if g.app_known(owner, APP_POLLUTION_X2):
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
            tolerant = sum(1 for q in g.pops(c) if ((q & 0xF) < 8 and g.players.u8(q & 0xF, P_TOLERANT))
                           or (q & 0xF) == 8)
            if tolerant:
                p = tdiv(tdiv(pop, 2) + p * (pop - tolerant), pop)
        if p > 0:
            total -= p
        else:
            p = 0
        col.w16(c, 0x08, p)
    col.w16(c, 0xE9, total)


def food_production(g: Game, c: int) -> None:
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
    col = g.colonies
    if col.u8(c, 0x0A) == 0 or production_blackout(g, c):
        col.w16(c, 0xEB, 0)
        return
    v = s16(job_output(g, c, JOB_RESEARCH))
    v += 5 * g.has_building(c, 35) + 10 * g.has_building(c, 30) + 15 * g.has_building(c, 19) + 30 * g.has_building(c, 6)
    col.w16(c, 0xEB, v)


def industry_to_tax(g: Game, c: int) -> None:
    col = g.colonies
    x = col.i16(c, 0xE9) - col.u8(c, 0xF0)
    if x <= 0:
        col.w16(c, 0x127, 0)
        return
    tax = tdiv(g.players.u8(g.owner(c), P_TAX_PERCENT) * x, 100)
    col.w16(c, 0x127, tax)
    col.w16(c, 0xE9, col.u16(c, 0xE9) - tax)


def bc_production(g: Game, c: int) -> None:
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
    tech = tdiv(b, 2) if g.app_known(owner, APP_TAX_HALF) else 0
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


# --- command line ---------------------------------------------------------------------------------------------------
COLONY_FIELDS = {"food": (0xE7, "i16"), "industry": (0xE9, "i16"), "research": (0xEB, "i16"),
                 "bc": (0xED, "i16"), "pollution": (0x08, "i16"), "morale": (0x07, "i8"),
                 "food_upkeep": (0xEF, "u8"), "industry_upkeep": (0xF0, "u8"), "bc_upkeep": (0xF2, "u8"),
                 "industry_used": (0xF5, "i16"), "bc_net_negated": (0xF9, "i16"), "tax_bc": (0x127, "u16"),
                 "replicated": (0x114, "u8"), "ai_bonus": (0xFB, "u8")}


def colony_values(g: Game, c: int) -> dict:
    t = g.colonies
    return {k: getattr(t, kind)(c, o) for k, (o, kind) in COLONY_FIELDS.items()}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description="Recompute the colony economy of a 1.31 save and compare with it.")
    ap.add_argument("save", type=Path)
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args(argv)
    data = a.save.read_bytes()
    saved = Game.from_save(data)
    g = Game.from_save(data)
    out, bad = [], 0
    for c in live_colonies(g):
        colony_pass(g, c)
        mine, theirs = colony_values(g, c), colony_values(saved, c)
        diff = {k: (theirs[k], mine[k]) for k in mine if mine[k] != theirs[k]}
        bad += bool(diff)
        out.append({"colony": c, "owner": g.owner(c), "fields": mine, "diff": diff})
    if a.json:
        print(json.dumps({"colonies": out, "mismatches": bad}, indent=1))
    else:
        for r in out:
            print(f"colony {r['colony']:3d} owner {r['owner']}: " +
                  (" ".join(f"{k}={v}" for k, v in r["fields"].items() if k in ("food", "industry", "research", "bc"))) +
                  (f"  DIFF {r['diff']}" if r["diff"] else ""))
        print(f"{len(out)} colonies, {bad} differ from the save")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
