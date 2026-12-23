# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Ship design rules of Master of Orion II 1.31 as a Python model (issue #131): the arithmetic of a design (cost and
space of every component, miniaturization by researched successor techs, weapon modifiers and arcs, hull space, the
government discount, combat speed) and the choices the original makes (best component of a player, automatic
refresh of the six design slots, the AI's own design routine).

Own names throughout. A design is a 99-byte record (docs/re/formats/save.md part 2: hull +0x10, drive +0x13, shield
+0x14, computer +0x15, armour +0x16, special bits +0x17..+0x1B, 8 weapon slots of 8 bytes from +0x1C, picture +0x5C,
cost +0x5E, combat speed +0x60, stardate +0x61). The working copy the design screen and the cost routine use is the
**template**, a 0x125-byte block (layout in `T_*` below, docs/re/ship-design.md). Every function mirrors one routine of
the original and is checked against it with the routine oracle (original/tools/oracle/check_ship_design.py: whole
template / design / player blocks, globals and random state compared, plus a negative control).

The numeric rule values come from `data/rules/classic-1.31/design.rules` (written by ship_design_gen.py) and the
research tables of `research.rules` (the chain of successor techs that gives the miniaturization level).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path

from combat_callees import TechLookups, TechTables
from combat_rules import parse_tables
from diplomacy import cdiv, s16, s32, s8

RULES_DIR = Path(__file__).resolve().parents[2] / "data" / "rules" / "classic-1.31"

PLAYER_REC = 0xEA9
P_FIELD_STATE = 0xC4        # u8[83]: 3 = the research field is done
P_TECH_STATE = 0x117        # u8[212]: 3 = the technology is known
P_REPEAT = 0x21C            # u8[8]: completions of the repeatable fields 0x4B..0x52
P_HULL_SPACE_TECH = 0x170   # tech state byte (tech #89): with 3 the hull space is 125 percent
P_GOVERNMENT = 0x89F
P_CONTROL = 0x28            # control byte: 100 = human
P_EMPIRE_FLAG = 0x24        # 0 = an ordinary empire (the ship refresh skips the others)
P_OFFICER_FTL = 0x8BC       # non-zero: the player's drives are 2 parsecs per turn faster
P_DESIGNS = 0x326           # 6 design slots of 99 bytes
DESIGN_REC = 99

# --- design record ----------------------------------------------------------------------------------------------------
D_HULL, D_RANGE, D_DRIVE, D_SHIELD, D_COMPUTER, D_ARMOUR, D_SPECIALS = 0x10, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17
D_WEAPONS = 0x1C            # 8 slots x 8 bytes: id s16, count u8, count2 u8, arc u8, mods u16, ammo u8
D_PICTURE, D_COST, D_SPEED, D_STARDATE = 0x5C, 0x5E, 0x60, 0x61
N_SLOTS, N_SPECIALS = 8, 8

# --- template block (0x125 bytes) -------------------------------------------------------------------------------------
TEMPLATE = 0x125
T_SHIELD, T_SHIELD_COST, T_SHIELD_SPACE = 0x11, 0x13, 0x15        # s16
T_DRIVE, T_PARSECS, T_DRIVE_COST, T_DRIVE_SPACE = 0x1B, 0x1D, 0x1F, 0x21
T_SPEED, T_ARMOUR_SPACE = 0x25, 0x29
T_COMPUTER, T_COMPUTER_COST, T_FUEL, T_ARMOUR, T_ARMOUR_COST = 0x2B, 0x2D, 0x2F, 0x31, 0x33
T_W_ID, T_W_COUNT, T_W_ARC, T_W_MODS = 0x35, 0x45, 0x55, 0x5D     # s16[8], s16[8], u8[8], s16[8]
T_W_COST, T_W_SPACE, T_W_AMMO = 0x6D, 0x8D, 0xAD                  # s32[8], s32[8], u8[8]
T_S_ID, T_S_COST, T_S_SPACE = 0xB5, 0xC5, 0xD5                    # s16[8] each
T_HULL, T_PICTURE, T_HULL_SPACE, T_SPACE_USED, T_COST = 0xE5, 0xE7, 0xE9, 0xED, 0xF1
T_FLAG, T_N_WEAPONS, T_N_SPECIALS = 0xF5, 0xF6, 0xF8

M16, M32 = 0xFFFF, 0xFFFFFFFF

# --- technology ranks of the fixed lists ----------------------------------------------------------------------------
NO_MINI_WEAPONS = (28, 29, 30, 31)          # weapon ids whose technology is never miniaturized
NO_MINI_SPECIALS = (2, 11, 14, 27, 36)      # special bits whose technology is never miniaturized
SPECIAL_DAMPER = 7                          # a design with this special loses its shield
SPECIAL_FIXED = 4                           # this special's cost / space are not miniaturized
SPECIAL_SPEED = 2                           # this special adds 5 to the combat speed (with the global flag)
SPECIAL_STRUCT3 = 14                        # this special triples the structure


@dataclass
class Rules:
    """Rule tables (lists of rows) of design.rules plus the research chain of research.rules."""
    t: dict = field(default_factory=dict)
    field_next: list = field(default_factory=list)      # research.field column 1
    app_field: list = field(default_factory=list)       # research.app column 0
    app_kind: list = field(default_factory=list)        # research.app column 2
    field_tier: list = field(default_factory=list)      # research.field column 2
    field_cost: list = field(default_factory=list)      # research.field column 0 (research cost in RP)

    def __getitem__(self, name: str) -> list:
        return self.t[name]


def read_rules(design: Path | None = None, research: Path | None = None) -> Rules:
    """Reads the design and research rule files."""
    r = Rules()
    r.t = parse_tables(design or RULES_DIR / "design.rules")
    rs = parse_tables(research or RULES_DIR / "research.rules")
    r.field_next = [row[1] for row in rs["research.field"]]
    r.app_field = [row[0] for row in rs["research.app"]]
    r.app_kind = [row[2] for row in rs["research.app"]]
    r.field_tier = [row[2] for row in rs["research.field"]]
    r.field_cost = [row[0] for row in rs["research.field"]]
    return r


class World:
    """State the design routines read: the player table, the current player (the original's global used by the cost
    routines), the speed-bonus global, the stardate."""

    def __init__(self, rules: Rules, players: bytearray, current: int = 0, n_players: int = 8, speed_flag: int = 0,
                 stardate: int = 35000) -> None:
        """The design arithmetic of one game: rules, player records and settings."""
        self.r = rules
        self.p = players
        self.cur = current
        self.n = n_players
        self.speed_flag = speed_flag
        self.stardate = stardate
        self.globals: dict = {}

    def state(self, p: int, tech: int) -> int:
        """The empire's state of a technology."""
        return self.p[p * PLAYER_REC + P_TECH_STATE + tech]

    def lookups(self) -> TechLookups:
        """The technology lookups of this world."""
        r = self.r
        tt = TechTables(
            weapon_tech=[w[0] for w in r["design.weapon"]], weapon_kind=[w[1] for w in r["design.weapon"]],
            weapon_max=[w[5] for w in r["design.weapon"]], weapon_rank=[w[4] for w in r["design.weapon"]],
            shield_tech=[s[0] for s in r["design.shield"]], drive_tech=[d[0] for d in r["design.drive"]],
            computer_tech=[c[0] for c in r["design.computer"]], computer_attack=[c[7] for c in r["design.computer"]],
            armour_tech=[a[0] for a in r["design.armour"]])
        return TechLookups(tt, self.p)


# --- miniaturization -----------------------------------------------------------------------------------------------------
def mini_level(w: World, p: int, tech: int) -> int:
    """Number of successor research fields of the technology's field that the player has finished (0x6d048); a
    repeatable successor adds its completion count and ends the chain."""
    x = s16(w.r.app_field[tech])
    n = 0
    base = p * PLAYER_REC
    while True:
        # a technology no research gives has field -1: the original reads the bytes before the field table
        nxt = s16(w.r["design.unmapped_next"][0][0]) if x < 0 else s16(w.r.field_next[x])
        if nxt == 0:
            return n
        if nxt < 0x4B:
            if w.p[base + P_FIELD_STATE + nxt] != 3:
                return n
            n += 1
            x = nxt
        else:
            i = base + P_REPEAT + nxt - 0x4B
            return n + (w.p[i] if 0 <= i < len(w.p) else 0)


def tech_level(w: World, p: int, tech: int) -> int:
    """Miniaturization level used for the cost / space of a component of technology `tech` (0x6e70a); 0 for no
    technology, for a technology the player may only select (state 1), and for a bad player number."""
    if not (-1 < p < w.n):
        return 0
    if not (0 <= tech <= 0xD3):
        raise ValueError(f"bad required tech {tech} in tech_level")
    if tech == 0 or w.state(p, tech) == 1:
        return 0
    return mini_level(w, p, tech)


TECH_TYPE_ORDER = (("design.special", 1, 40, 9), ("design.armour", 1, 7, 7), ("design.shield", 1, 6, 2),
                   ("design.weapon", 1, 46, 3), ("design.computer", 1, 6, 8), ("design.drive", 1, 7, 5),
                   ("design.fuel", 1, 6, 4))     # (table, first row, end row, type code): later tables overwrite earlier ones


def tech_types(r: Rules) -> list:
    """The type byte the original assigns to every technology when a game starts (routine 0x5e1e3, byte +12 of the technology
    record, zero in the program file): which kind of component it gives. 9 special system, 7 armour, 2 shield, 3 weapon,
    8 computer, 5 drive, 4 fuel cell (1 = building, not needed here). The tables are written in this order, so a technology
    that appears in several keeps the last code."""
    t = [0] * 212
    for name, lo, hi, code in TECH_TYPE_ORDER:
        for row in r[name][lo:hi]:
            t[row[0]] = code
    return t


def mini_category(w: World, tech: int) -> int:
    """0x6f11c: 0 = beams, missiles and bombs (strongest space saving), 1 = everything else, 2 = never miniaturized
    (special weapons 28..31 and five special systems). Decided by the technology's type byte (see `tech_types`), which the
    program sets at game start; the routine oracle must therefore poke the types (check_ship_design.py does)."""
    r = w.r
    if not hasattr(r, "_types"):
        r._types = tech_types(r)
    typ = r._types[tech]
    if typ == 3:
        if tech in [r["design.weapon"][i][0] for i in NO_MINI_WEAPONS]:
            return 2
        # first weapon whose technology matches (0x78d3e searches 40 records, answers 0 when none)
        idx = 0
        for i in range(40):
            if r["design.weapon"][i][0] == tech:
                idx = i
                break
        return 0 if r["design.weapon"][idx][1] in (0, 1, 3) else 1
    if typ == 9:
        if tech in [r["design.special"][i][0] for i in NO_MINI_SPECIALS]:
            return 2
    return 1


def cost_given_m(v: int, level: int) -> int:
    """0x6b519: percent of the cost by level 0..5+ (100, 75, 55, 40, 30, 25), at least 1 for a positive cost."""
    pct = (100, 75, 55, 40, 30)[level] if 0 <= level < 5 else 25
    q = cdiv(pct * s16(v), 100)
    if s16(q) == 0 and 0 < s16(v):
        q = 1
    return q


SPACE_PCT = ((1000, 800, 650, 500, 350, 250), (1000, 800, 700, 600, 500, 400))


def space_given_m(v: int, level: int, cat: int) -> int:
    """0x6e60e: space by level and category (category 0: 100 80 65 50 35 25 percent, 1: 100 80 70 60 50 40, 2: 100)."""
    lv = level & M16
    if cat == 0 or cat == 1:
        pct = SPACE_PCT[cat][lv] if lv <= 4 else SPACE_PCT[cat][5]
    else:
        pct = 1000
    q = cdiv(pct * s16(v) + 500, 1000)
    if q == 0 and s16(v) > 0:
        q = 1
    return q


# --- weapons ------------------------------------------------------------------------------------------------------------
def ammo_add(ammo: int) -> int:
    """Missile ammunition: extra base cost / space for 2, 5, 10, 15, 20 shots (10, 20, 30, 35, 40)."""
    return {2: 10, 5: 20, 10: 30, 15: 35, 20: 40}.get(ammo & M16, 0)


def lowest_bit(mask: int, limit: int = 15) -> int:
    """0x8e94d: index of the lowest set bit below `limit` (0 when none)."""
    for i in range(limit):
        if (mask >> i) & 1:
            return i
    return 0


def special_mods(w: World, mods: int) -> tuple[int, int]:
    """0x6a636: (cost percent, space percent) of the heavy-mount / point-defence modifier bits 1 and 2 (exclusive)."""
    a = b = 100
    wm = w.r["design.weapon_mod"]
    for m in (2, 4):
        if mods & m:
            i = lowest_bit(m)
            a += wm[i][1]
            b += wm[i][2]
            break
    return s16(a), s16(b)


REGULAR_MODS = (0x4000, 8, 0x10, 0x20, 0x40, 0x80, 0x100, 0x200, 0x400, 0x800, 0x1000, 0x2000)


def regular_mods(w: World, mods: int) -> tuple[int, int]:
    """0x6a406: (cost, space) percent added by the ordinary modifier bits."""
    a = b = 0
    wm = w.r["design.weapon_mod"]
    for m in REGULAR_MODS:
        if mods & m:
            i = lowest_bit(m)
            a += wm[i][1]
            b += wm[i][2]
    return s16(a), s16(b)


def arc_bonus(kind: int, arc: int) -> int:
    """Beam weapons only: 25 percent for the extended arcs (bits 2, 4), 50 percent for 360 degrees (bit 0x10)."""
    if kind != 0:
        return 0
    if arc & 6:
        return 25
    return 50 if arc & 0x10 else 0


def weapon_cost(w: World, wid: int, count: int, arc: int, ammo: int, mods: int, p: int | None = None) -> int:
    """0x6ec74: cost of one weapon slot (count weapons of id `wid`), miniaturized by the current player's level."""
    p = w.cur if p is None else p
    wt = w.r["design.weapon"][wid]
    base = wt[3] + (ammo_add(ammo) if wt[1] == 1 else 0)
    a_sp, _ = special_mods(w, mods)
    v = cdiv(a_sp * base, 100)
    a_reg, _ = regular_mods(w, mods)
    v = cdiv((arc_bonus(wt[1], arc) + 100 + a_reg) * v, 100)
    v = v * s16(count)
    return s16(cost_given_m(s16(v), tech_level(w, w.cur, wt[0])))


def weapon_space(w: World, p: int, wid: int, count: int, arc: int, ammo: int, mods: int) -> int:
    """0x6ee8e: space of one weapon slot, at least 1."""
    wt = w.r["design.weapon"][wid]
    base = wt[2] + (ammo_add(ammo) if wt[1] == 1 else 0)
    _, b_sp = special_mods(w, mods)
    v = cdiv(b_sp * base, 100)
    _, b_reg = regular_mods(w, mods)
    v = cdiv((arc_bonus(wt[1], arc) + 100 + b_reg) * v, 100)
    sp = s16(space_given_m(s16(v), tech_level(w, p, wt[0]), mini_category(w, wt[0])))
    n = sp * s16(count)
    return n if n > 1 else 1


# --- the template -----------------------------------------------------------------------------------------------------
def g16(t: bytearray, off: int) -> int:
    return s16(t[off] | t[off + 1] << 8)


def p16(t: bytearray, off: int, v: int) -> None:
    v &= M16
    t[off], t[off + 1] = v & 0xFF, v >> 8


def g32(t: bytearray, off: int) -> int:
    return s32(int.from_bytes(t[off:off + 4], "little"))


def p32(t: bytearray, off: int, v: int) -> None:
    t[off:off + 4] = (v & M32).to_bytes(4, "little")


def best_fuel(w: World, p: int) -> int:
    """0x5709f: the known fuel cell with the largest range (index); 5 for sides that are no player."""
    if p >= 8:
        return 5
    fuel = w.r["design.fuel"]
    best, top = 0, fuel[0][1]
    for k in range(6):
        if w.state(p, fuel[k][0]) == 3 and top < fuel[k][1]:
            best, top = k, fuel[k][1]
    return best


def hull_space(w: World, hull: int) -> int:
    """0x6e81f: hull space, 125 percent when the current player knows tech #89."""
    sp = s16(w.r["design.hull"][hull][1])
    if w.p[w.cur * PLAYER_REC + P_HULL_SPACE_TECH] == 3:
        return cdiv(sp * 125, 100)
    return sp


def govt_discount(w: World, p: int, v: int) -> int:
    """0x6e1a0: government 0 pays two thirds, government 1 one third (both rounded up by 2/3)."""
    g = w.p[p * PLAYER_REC + P_GOVERNMENT]
    if g == 0:
        return cdiv(2 * v + 2, 3)
    if g == 1:
        return cdiv(v + 2, 3)
    return v


def template_costs(w: World, p: int, t: bytearray) -> None:
    """0x6c087: cost of the shield, drive, armour, every weapon slot and every special system."""
    r = w.r
    hull = g16(t, T_HULL)
    sh = g16(t, T_SHIELD)
    c = s16(r["design.shield"][sh][7 + hull])
    if sh > 0 and c == 0:
        c = 1
    p16(t, T_SHIELD_COST, cost_given_m(c, tech_level(w, p, r["design.shield"][sh][0])))
    dr = g16(t, T_DRIVE)
    p16(t, T_DRIVE_COST, cost_given_m(r["design.drive"][dr][7 + hull], tech_level(w, p, r["design.drive"][dr][0])))
    ar = g16(t, T_ARMOUR)
    p16(t, T_ARMOUR_COST, cdiv(r["design.armour"][ar][2] * s16(r["design.hull"][hull][0]), 100))
    for j in range(N_SLOTS):
        wid = g16(t, T_W_ID + 2 * j)
        if wid > 0:
            p32(t, T_W_COST + 4 * j, weapon_cost(w, wid, g16(t, T_W_COUNT + 2 * j), t[T_W_ARC + j], t[T_W_AMMO + j],
                                                  g16(t, T_W_MODS + 2 * j)))
    for k in range(N_SPECIALS):
        sid = g16(t, T_S_ID + 2 * k)
        c = s16(r["design.special"][sid][7 + hull])
        if sid > 0:
            if sid == SPECIAL_FIXED:
                p16(t, T_S_COST + 2 * k, c)
            else:
                p16(t, T_S_COST + 2 * k, cost_given_m(c, tech_level(w, p, r["design.special"][sid][0])))
    co = g16(t, T_COMPUTER)
    c = s16(r["design.computer"][co][1 + hull])
    if c == 0 and co > 0:
        c = 1
    p16(t, T_COMPUTER_COST, cost_given_m(c, tech_level(w, p, r["design.computer"][co][0])))


def template_space(w: World, p: int, t: bytearray) -> None:
    """0x6c287: space of the drive, every weapon slot, the shield and every special system."""
    r = w.r
    hull = g16(t, T_HULL)
    dr = g16(t, T_DRIVE)
    dt = r["design.drive"][dr][0]
    p16(t, T_DRIVE_SPACE, space_given_m(r["design.drive"][dr][1 + hull], tech_level(w, p, dt), mini_category(w, dt)))
    p16(t, T_ARMOUR_SPACE, 0)
    for j in range(N_SLOTS):
        wid = g16(t, T_W_ID + 2 * j)
        if wid > 0:
            p32(t, T_W_SPACE + 4 * j, weapon_space(w, w.cur, wid, g16(t, T_W_COUNT + 2 * j), t[T_W_ARC + j],
                                                    t[T_W_AMMO + j], g16(t, T_W_MODS + 2 * j)))
    sh = g16(t, T_SHIELD)
    sp = s16(r["design.shield"][sh][1 + hull])
    if sh > 0 and sp == 0:
        sp = 1
    p16(t, T_SHIELD_SPACE, space_given_m(sp, tech_level(w, w.cur, r["design.shield"][sh][0]), 0))
    for k in range(N_SPECIALS):
        sid = g16(t, T_S_ID + 2 * k)
        if sid > 0:
            sp = s16(r["design.special"][sid][1 + hull])
            if sid == SPECIAL_FIXED:
                p16(t, T_S_SPACE + 2 * k, sp)
            else:
                st = r["design.special"][sid][0]
                p16(t, T_S_SPACE + 2 * k, space_given_m(sp, tech_level(w, p, st), mini_category(w, st)))


def total_cost(w: World, t: bytearray) -> int:
    """0x6e777: hull + shield + drive + armour + computer + weapons + specials, then the government discount."""
    hull = g16(t, T_HULL)
    v = s16(w.r["design.hull"][hull][0]) + g16(t, T_SHIELD_COST) + g16(t, T_DRIVE_COST) + g16(t, T_ARMOUR_COST) \
        + g16(t, T_COMPUTER_COST)
    v += sum(g32(t, T_W_COST + 4 * j) for j in range(N_SLOTS) if g16(t, T_W_ID + 2 * j) > 0)
    v += sum(g16(t, T_S_COST + 2 * k) for k in range(N_SPECIALS) if g16(t, T_S_ID + 2 * k) > 0)
    return s32(govt_discount(w, w.cur, s32(v)))


def total_space_used(t: bytearray) -> int:
    """0x6e862: shield + drive + weapons + specials (computers and armour take no room)."""
    v = g16(t, T_SHIELD_SPACE) + g16(t, T_DRIVE_SPACE)
    v += sum(g32(t, T_W_SPACE + 4 * j) for j in range(N_SLOTS) if g16(t, T_W_ID + 2 * j) > 0)
    v += sum(g16(t, T_S_SPACE + 2 * k) for k in range(N_SPECIALS) if g16(t, T_S_ID + 2 * k) > 0)
    return s32(v)


def base_speed(w: World, t: bytearray) -> int:
    """0x6b86a: combat speed of the drive: the empty-hull value falls with the used share of the space, not below the
    full-hull value."""
    d = w.r["design.drive"][g16(t, T_DRIVE)]
    hull = g16(t, T_HULL)
    full, empty = d[13 + hull], d[19 + hull]
    q = cdiv(g32(t, T_SPACE_USED) * 100, g32(t, T_HULL_SPACE))
    v = empty - cdiv(q * s16(empty - full), 100)
    return v if full < s16(v) else full


def has_special(t: bytearray, sid: int) -> bool:
    """0x6b7ff: the template carries special `sid`."""
    return any(g16(t, T_S_ID + 2 * k) == sid for k in range(N_SPECIALS))


def update_calculated(w: World, p: int, t: bytearray) -> None:
    """0x6e8da: recompute costs, spaces and totals of the template; sets the design screen globals."""
    if has_special(t, SPECIAL_DAMPER):
        p16(t, T_SHIELD, 0)
    template_costs(w, p, t)
    template_space(w, p, t)
    p32(t, T_COST, total_cost(w, t))
    p32(t, T_SPACE_USED, total_space_used(t))
    p32(t, T_HULL_SPACE, hull_space(w, g16(t, T_HULL)))
    n_w = sum(1 for j in range(N_SLOTS) if g16(t, T_W_ID + 2 * j) > 0)
    n_s = sum(1 for k in range(N_SPECIALS) if g16(t, T_S_ID + 2 * k) > 0)
    w.globals.update(weapons_flag=n_w & 0xFF, specials_flag=n_s & 0xFF,
                     space_left=s32(g32(t, T_HULL_SPACE) - g32(t, T_SPACE_USED)) & M32, cost_shown=g32(t, T_COST) & M32)
    p16(t, T_N_SPECIALS, n_s if n_s < 8 else 8)
    p16(t, T_N_WEAPONS, n_w)


def design_template(w: World, p: int, design: bytes | bytearray) -> bytearray:
    """0x6b577 up to its return: the template of a design record for player `p`."""
    r = w.r
    t = bytearray(TEMPLATE)
    i = 0
    while True:                                   # the name is copied up to its NUL, unbounded like the original
        t[i] = design[i]
        i += 1
        if design[i - 1] == 0:
            break
    t[T_DRIVE:T_DRIVE + 2] = bytes((design[D_DRIVE], 0))
    p16(t, T_PARSECS, r["design.drive"][design[D_DRIVE]][25])
    p16(t, T_HULL, design[D_HULL])
    p32(t, T_HULL_SPACE, hull_space(w, design[D_HULL]))
    p16(t, T_COMPUTER, design[D_COMPUTER])
    p16(t, T_PICTURE, s8(design[D_PICTURE]))
    p16(t, T_ARMOUR, design[D_ARMOUR])
    p16(t, T_FUEL, best_fuel(w, p))
    for j in range(N_SLOTS):
        b = D_WEAPONS + 8 * j
        p16(t, T_W_ID + 2 * j, design[b] | design[b + 1] << 8)
        p16(t, T_W_COUNT + 2 * j, design[b + 2])
        p16(t, T_W_MODS + 2 * j, design[b + 5] | design[b + 6] << 8)
        t[T_W_ARC + j] = design[b + 4]
        t[T_W_AMMO + j] = design[b + 7]
    n = 0
    for sid in range(0x27):
        if n >= N_SPECIALS:
            break
        if (design[D_SPECIALS + (sid >> 3)] >> (sid & 7)) & 1:
            p16(t, T_S_ID + 2 * n, sid)
            n += 1
    sp = base_speed(w, t) & 0xFF
    if has_special(t, SPECIAL_SPEED) and w.speed_flag:
        sp += 5
    p16(t, T_SPEED, sp & 0xFF)
    update_calculated(w, p, t)
    return t


def cost_of_design(w: World, p: int, design: bytes | bytearray) -> tuple[int, bytearray]:
    """0x6b577: the cost of a design record (and its template)."""
    t = design_template(w, p, design)
    return g32(t, T_COST), t


# --- design slots of a player -----------------------------------------------------------------------------------------
def slot_off(p: int, slot: int) -> int:
    return p * PLAYER_REC + P_DESIGNS + DESIGN_REC * slot


def ftl_speed(w: World, p: int, drive: int) -> int:
    """0x575d6: parsecs per turn of a drive; a player with the faster-drive flag gets 2 more."""
    if p < 8:
        v = w.r["design.drive"][drive][25]
        return v + 2 if w.p[p * PLAYER_REC + P_OFFICER_FTL] else v
    return 1 if drive > 0 else 0


def design_speed(w: World, t: bytearray) -> int:
    """0x6b7cf: combat speed shown (and stored) for a template: the base speed, +5 with special 2 and the global flag."""
    sp = base_speed(w, t) & 0xFF
    if has_special(t, SPECIAL_SPEED) and w.speed_flag:
        sp += 5
    return sp & 0xFF


def initial_template(w: World, p: int, slot: int) -> bytearray:
    """0x6a7c8: the template the design screen opens for design slot `slot`: the slot's hull, weapons and specials with the
    best known drive, computer, armour, fuel cell (player) and shield (current player)."""
    r = w.r
    lk = w.lookups()
    t = bytearray(TEMPLATE)
    d = bytes(w.p[slot_off(p, slot):slot_off(p, slot) + DESIGN_REC])
    i = 0
    while True:
        t[i] = d[i]
        i += 1
        if d[i - 1] == 0:
            break
    drive = lk.drive(p)
    p16(t, T_DRIVE, drive)
    p16(t, T_PARSECS, r["design.drive"][drive][25])
    hull = d[D_HULL]
    p16(t, T_HULL, hull)
    p32(t, T_HULL_SPACE, hull_space(w, hull))
    p16(t, T_COMPUTER, lk.computer(p))
    p16(t, T_PICTURE, d[D_PICTURE])
    p16(t, T_ARMOUR, lk.armour(p))
    p16(t, T_FUEL, best_fuel(w, p))
    p16(t, T_SHIELD, lk.shield(w.cur))
    n = 0
    for j in range(N_SLOTS):
        b = D_WEAPONS + 8 * j
        wid = s16(d[b] | d[b + 1] << 8)
        p16(t, T_W_ID + 2 * j, wid)
        p16(t, T_W_COUNT + 2 * j, d[b + 2])
        p16(t, T_W_MODS + 2 * j, d[b + 5] | d[b + 6] << 8)
        t[T_W_ARC + j] = d[b + 4]
        t[T_W_AMMO + j] = d[b + 7]
        kind = r["design.weapon"][wid][1]
        if kind == 2 or (kind == 1 and not (d[b + 4] & 0xF)):
            t[T_W_ARC + j] = 0x10
        if wid > 0:
            n += 1
    p16(t, T_N_WEAPONS, n)
    k = 0
    for sid in range(0x27):
        if k >= N_SPECIALS:
            break
        if (d[D_SPECIALS + (sid >> 3)] >> (sid & 7)) & 1:
            p16(t, T_S_ID + 2 * k, sid)
            k += 1
    p16(t, T_N_SPECIALS, k)
    p16(t, T_SPEED, design_speed(w, t))
    p16(t, 0x123, 0x8C)
    update_calculated(w, p, t)
    return t


def update_player_design(w: World, p: int, slot: int, t: bytearray) -> None:
    """0x6ea48: store a template into design slot `slot` of player `p` (name trimmed; an empty name is replaced by the
    slot's old name; range byte +0x12 gets the shield, +0x14 the parsecs per turn)."""
    # trim: leading and trailing blanks of the name
    nm = bytes(t[:t.index(0)]).strip(b" ")
    t[:len(nm) + 1] = nm + b"\0"
    if t[0] == 0:
        o = slot_off(w.cur, slot)
        old = bytes(w.p[o:o + 16])
        old = old[:old.index(0)] if 0 in old else old
        t[:len(old) + 1] = old + b"\0"
    o = slot_off(p, slot)
    d = w.p
    nm = bytes(t[:t.index(0)])
    d[o:o + len(nm) + 1] = nm + b"\0"
    d[o + D_HULL] = t[T_HULL]
    d[o + 0x12] = t[T_SHIELD]
    d[o + D_DRIVE] = t[T_DRIVE]
    d[o + D_COMPUTER] = t[T_COMPUTER]
    d[o + D_ARMOUR] = t[T_ARMOUR]
    for k in range(5):
        d[o + D_SPECIALS + k] = 0
    for k in range(N_SPECIALS):
        sid = g16(t, T_S_ID + 2 * k)
        if sid > 0:
            d[o + D_SPECIALS + (sid >> 3)] |= 1 << (sid & 7)
    for j in range(N_SLOTS):
        b = o + D_WEAPONS + 8 * j
        d[b:b + 2] = t[T_W_ID + 2 * j:T_W_ID + 2 * j + 2]
        d[b + 2] = t[T_W_COUNT + 2 * j]
        d[b + 3] = t[T_W_COUNT + 2 * j]
        d[b + 4] = t[T_W_ARC + j]
        d[b + 5:b + 7] = t[T_W_MODS + 2 * j:T_W_MODS + 2 * j + 2]
        d[b + 7] = t[T_W_AMMO + j]
    d[o + D_PICTURE] = t[T_PICTURE]
    d[o + D_COST:o + D_COST + 2] = t[T_COST:T_COST + 2]
    d[o + D_STARDATE:o + D_STARDATE + 2] = (w.stardate & M16).to_bytes(2, "little")
    w.speed_flag = 0
    d[o + D_SPEED] = design_speed(w, t)
    d[o + 0x14] = ftl_speed(w, p, g16(t, T_DRIVE)) & 0xFF


# --- strategic designs (the default game: Tactical Combat off) ----------------------------------------------------------
SHIP_REC = 0x81
S_OWNER = 0x63
SPECIAL_BEST_KINDS = {"hit": (1,), "damage": (2, 7), "beam_def": (3, 6), "missile_def": (4, 6), "missile_dmg": (5, 7)}
P_SHIELD_SPECIAL_TECH = 0x168       # tech #81: with 3 the strategic designs carry special bit 13
SHIELD_SPECIAL_BIT = 13


def best_special(w: World, p: int, kinds: tuple, skip22: bool = False) -> int:
    """0x56e04 / 0x56e72 / 0x56ef0 / 0x56f6e / 0x56fec: the known special system (bit number) of the given effect kinds
    with the largest effect value (first of equal ones stays), 0 when none; `skip22` is the missile-damage quirk that
    maps bit 34 to none."""
    best, top = 0, 0
    if p < 8:
        for k in range(0x27):
            row = w.r["design.special"][k]
            if w.state(p, row[0]) == 3 and row[19] in kinds and top < row[20]:
                best, top = k, row[20]
    if skip22 and best == 0x22:
        best = 0
    return best


def best_shield_special(w: World, p: int) -> int:
    """The strategic design's special bit 13: only for players that know tech #81."""
    return SHIELD_SPECIAL_BIT if p < 8 and w.p[p * PLAYER_REC + P_SHIELD_SPECIAL_TECH] == 3 else 0


def strat_count(w: World, p: int, hull: int, col: int) -> int:
    """0x57617 (beams, x 3/2 with tech #89 for players) / 0x57651 / 0x5765d / 0x57669: weapons of a hull class in a
    strategic design."""
    n = s16(w.r["design.hull"][hull][col])
    if col == 4 and p < 8 and w.p[p * PLAYER_REC + P_HULL_SPACE_TECH] == 3:
        n = cdiv(n * 3, 2)
    return n


def strategic_weapons(w: World, d: bytearray, p: int, hull: int) -> None:
    """0x57675: fills the weapon slots of a strategic design with the best beam, missile, special weapon and bomb
    (counts from the hull table) and sets the best special system bits."""
    lk = w.lookups()
    n = 0
    for wid, count, ammo in ((lk.beam(p), strat_count(w, p, hull, 4), 5), (lk.missile(p), strat_count(w, p, hull, 5), 5),
                             (lk.hull_special(p, hull), strat_count(w, p, hull, 6), 5),
                             (lk.bomb(p), strat_count(w, p, hull, 7), 10)):
        if wid > 0 and count > 0:
            b = D_WEAPONS + 8 * n
            d[b + 4] = 0x10
            d[b + 7] = ammo
            d[b + 5:b + 7] = b"\0\0"
            d[b:b + 2] = (wid & M16).to_bytes(2, "little")
            d[b + 2] = d[b + 3] = count & 0xFF
            n += 1
    for bit in (best_special(w, p, SPECIAL_BEST_KINDS["hit"]), best_special(w, p, SPECIAL_BEST_KINDS["damage"]),
                best_special(w, p, SPECIAL_BEST_KINDS["missile_dmg"], True), best_shield_special(w, p),
                best_special(w, p, SPECIAL_BEST_KINDS["beam_def"]), best_special(w, p, SPECIAL_BEST_KINDS["missile_def"])):
        if bit > 0:
            d[D_SPECIALS + (bit >> 3)] |= 1 << (bit & 7)


def strategic_design_cost(w: World, p: int, hull: int) -> int:
    """0x57566: one and a half hull costs after the government discount."""
    v = cdiv(s16(w.r["design.hull"][hull][0]) * 3, 2)
    return govt_discount(w, p, v)


def auto_strategic_design(w: World, p: int, slot: int, hull_names: list) -> None:
    """0x57871: builds strategic design slot `slot` of player `p` (hull class = slot): hull name, best drive, shield,
    computer, armour, weapons from the hull table, cost, picture and stardate."""
    lk = w.lookups()
    o = slot_off(p, slot)
    d = bytearray(w.p[o:o + DESIGN_REC])        # the caller clears the slot (0x574a1), this routine does not
    nm = hull_names[slot]
    d[:len(nm) + 1] = nm + b"\0"
    d[D_HULL] = slot
    d[D_DRIVE] = lk.drive(p) & 0xFF
    d[0x12] = lk.shield(p) & 0xFF
    d[D_COMPUTER] = lk.computer(p) & 0xFF
    d[D_ARMOUR] = lk.armour(p) & 0xFF
    d[D_COST:D_COST + 2] = (strategic_design_cost(w, p, slot) & M16).to_bytes(2, "little")
    strategic_weapons(w, d, p, slot)
    d[D_PICTURE] = 0x2B if slot == 5 else (slot << 3) & 0xFF
    d[0x5D] = p
    d[0x14] = ftl_speed(w, p, d[D_DRIVE]) & 0xFF
    d[D_STARDATE:D_STARDATE + 2] = (w.stardate & M16).to_bytes(2, "little")
    w.p[o:o + DESIGN_REC] = d


def update_strategic_designs(w: World, p: int, hull_names: list) -> None:
    """0x574a1: rebuilds the six strategic designs; the picture of each design advances inside its hull class."""
    for slot in range(6):
        old = s8(w.p[slot_off(p, slot) + D_PICTURE])
        w.p[slot_off(p, slot):slot_off(p, slot) + DESIGN_REC] = bytes(DESIGN_REC)
        auto_strategic_design(w, p, slot, hull_names)
        if slot == 5:
            pic = 0x2B
        else:
            pic = s16(old + 1)
            if pic == slot * 8 + 8:
                pic = slot << 3
        w.p[slot_off(p, slot) + D_PICTURE] = pic & 0xFF


def update_strategic_ship(w: World, ships: bytearray, ship: int) -> None:
    """0x5794b: a ship of a player is brought up to the best drive, shield, computer, armour and strategic weapons
    (strategic mode only)."""
    o = ship * SHIP_REC
    p = s8(ships[o + S_OWNER])
    if p >= 8 or not w.globals.get("tactical_off", 1):
        return
    lk = w.lookups()
    ships[o + D_DRIVE] = lk.drive(p) & 0xFF
    ships[o + 0x14] = ftl_speed(w, p, ships[o + D_DRIVE]) & 0xFF
    ships[o + 0x12] = lk.shield(p) & 0xFF
    ships[o + D_COMPUTER] = lk.computer(p) & 0xFF
    ships[o + D_ARMOUR] = lk.armour(p) & 0xFF
    d = bytearray(ships[o:o + DESIGN_REC])
    strategic_weapons(w, d, p, ships[o + D_HULL])
    ships[o:o + DESIGN_REC] = d


# --- structure points ----------------------------------------------------------------------------------------------------
STRUCT_DESIGN_TRIPLE_BIT = 27       # a design with this special bit has three times the structure (0x582bf)
STRUCT_SHIP_TRIPLE_BIT = 14         # ... and a ship record the same with bit 14 (0x58425)


def _hp(w: World, hull: int, armour: int) -> int:
    """Structure points of a hull with an armour."""
    hp = s16(w.r["design.hull"][hull][2])
    return cdiv(s16(w.r["design.armour"][armour][1]) * hp, 100) + hp


def design_structure(w: World, design: bytes | bytearray, tactical_off: int) -> int:
    """0x582bf: structure points of a design: hull hit points raised by the design's armour
    percent (three times with special bit 27); with Tactical Combat off the hull's flat auto-resolve value."""
    hull = design[D_HULL]
    if tactical_off:
        return w.r["design.hull"][hull][8] & M16
    v = _hp(w, hull, design[D_ARMOUR])
    if (design[D_SPECIALS + (STRUCT_DESIGN_TRIPLE_BIT >> 3)] >> (STRUCT_DESIGN_TRIPLE_BIT & 7)) & 1:
        v *= 3
    return v


def hull_structure(w: World, hull: int, flag: int, p: int) -> int:
    """0x58330: structure of a hull with the best armour the player knows (three times with `flag`)."""
    v = _hp(w, hull, w.lookups().armour(p))
    return v * 3 if flag & 0xFF else v


def ship_armour_hits(w: World, ships: bytes | bytearray, ship: int) -> int:
    """0x58425: structure of a ship record by its own armour and hull (three times with special bit 14)."""
    o = ship * SHIP_REC
    v = _hp(w, ships[o + D_HULL], ships[o + D_ARMOUR])
    if (ships[o + D_SPECIALS + (STRUCT_SHIP_TRIPLE_BIT >> 3)] >> (STRUCT_SHIP_TRIPLE_BIT & 7)) & 1:
        v *= 3
    return v


# --- automatic equipment of designs and ships ------------------------------------------------------------------------
def _new_drive(w: World, p: int, rec: bytearray, o: int, spd_off: int, drive: int) -> None:
    """Changes the drive of a record at offset `o` (design slot or ship): ftl speed and combat speed follow."""
    full = w.r["design.drive"]
    old_full = full[rec[o + D_DRIVE]][13 + rec[o + D_HULL]]
    spd = (rec[o + spd_off] - s8(old_full)) & M16
    rec[o + D_DRIVE] = drive & 0xFF
    rec[o + 0x14] = ftl_speed(w, p, drive) & 0xFF
    rec[o + spd_off] = (spd + full[rec[o + D_DRIVE]][13 + rec[o + D_HULL]]) & 0xFF


def refresh_player_designs(w: World, p: int) -> None:
    """0x572ab: a human player's six designs follow the best armour and drive; the cost is recomputed."""
    lk = w.lookups()
    armour, drive = lk.armour(p), lk.drive(p)
    for j in range(6):
        o = slot_off(p, j)
        w.p[o + D_ARMOUR] = armour & 0xFF
        if w.p[o + D_DRIVE] != drive & 0xFFFF:
            _new_drive(w, p, w.p, o, D_SPEED, drive)
        cost, _ = cost_of_design(w, p, w.p[o:o + DESIGN_REC])
        w.p[o + D_COST:o + D_COST + 2] = (cost & M16).to_bytes(2, "little")


def refresh_ships_in_production(w: World, ships: bytearray, n_ships: int, p: int) -> None:
    """0x57197: ships of player `p` that are being built (mode 4 or 6) get the best drive and armour; the combat speed
    keeps the difference to the old drive's full-hull value."""
    if w.p[p * PLAYER_REC + P_EMPIRE_FLAG] != 0:
        return
    lk = w.lookups()
    armour, drive = lk.armour(p), lk.drive(p)
    for i in range(n_ships):
        o = i * SHIP_REC
        if s8(ships[o + S_OWNER]) == p and ships[o + 0x64] in (4, 6):
            if ships[o + D_DRIVE] != drive & 0xFFFF:
                _new_drive(w, p, ships, o, D_SPEED, drive)
            ships[o + D_ARMOUR] = armour & 0xFF


def update_player_ship_designs(w: World, p: int, ships: bytearray, n_ships: int, hull_names: list, ai_design=None) -> None:
    """0x57112: the per-turn design refresh of one player. Tactical Combat off (the default): the strategic designs; on:
    human players follow the best equipment, AI players also run their design routine for the five warship classes
    (`ai_design(w, p, slot)`, the routine of the next section)."""
    if w.globals.get("tactical_off", 1) == 1:
        update_strategic_designs(w, p, hull_names)
    elif w.p[p * PLAYER_REC + P_CONTROL] == 100:
        refresh_player_designs(w, p)
        refresh_ships_in_production(w, ships, n_ships, p)
    else:
        refresh_ships_in_production(w, ships, n_ships, p)
        if ai_design is not None:
            for slot in range(5):
                ai_design(w, p, slot)


# --- the AI's design routine: class choice ---------------------------------------------------------------------------
P_THEME = 0x205             # u8 design theme of the empire (0..3 or 100)
P_TECH_100 = 0x17B          # tech #100: its state 3 pushes the choice to the default classes
AI_CLASS_NONE = 7           # returned when the "no design" global is -1000


def ai_fighters_available(w: World, p: int) -> bool:
    """0x5f968: a fighter technology (tech #66, #31 or #83) is known."""
    return any(w.state(p, t) == 3 for t in (66, 31, 83))


def ai_special_weapons_available(w: World, p: int) -> bool:
    """0x5f9a0: a special weapon technology (tech #80, #60, #30, #174 or #140) is known."""
    return any(w.state(p, t) == 3 for t in (80, 60, 30, 174, 140))


def ai_devices_available(w: World, p: int) -> bool:
    """0x5f9ea: one of the 12 entries of the AI's device list (special bit or weapon) has its technology known."""
    for ident, kind in w.r["design.ai_devices"]:
        tech = w.r["design.special"][ident][0] if kind == 0 else w.r["design.weapon"][ident][0]
        if w.state(p, tech) == 3:
            return True
    return False


def ai_design_class(w: World, rng, p: int, no_design_global: int) -> int:
    """0x5fa87: the kind of ship the AI designs next (0..6, 7 = none), chosen by rnd(20) rolls that depend on the empire's
    theme byte and on the fighter, special weapon and device technologies. 0 = the default class, 1 and 4 need fighters,
    5 the devices, 6 special weapons, 2 and 3 are the plain classes."""
    fighters = ai_fighters_available(w, p)
    specials = ai_special_weapons_available(w, p)
    devices = ai_devices_available(w, p)
    if s16(no_design_global) == -1000:
        return AI_CLASS_NONE
    a = w.state(p, 100) == 3                         # tech #100 known
    theme = w.p[p * PLAYER_REC + P_THEME]

    def fallback_a():                                # 0x5fb78: 0 when tech #100 is known, else 3
        return 0 if a else 3

    def one_or_two():                                # 0x5fc66
        """1 with fighters, else 2; no draw."""
        return 1 if fighters else 2

    def roll_theme0() -> int:                        # themes 0 and 100
        """Draws the weapon theme for themes 0 and 100."""
        r = rng.rnd(20)
        if r < 0x10:
            if r < 1:
                return 0
            if r < 0xE:
                return 0 if a else 3
            if r == 0xE:
                return 3
            return 4 if fighters else fallback_a()   # 15
        if r == 0x10:
            return 1 if fighters else fallback_a()
        if r < 0x12:
            return 2
        if r <= 0x13:
            return 6 if specials else fallback_a()
        if r == 0x14:
            return 5 if devices else fallback_a()
        return 0

    def roll_theme1() -> int:
        """Draws the weapon theme for theme 1."""
        r = rng.rnd(20)
        if r < 3:
            if r < 1:
                return 0
            if r > 1:
                return 3
            return 0 if a else 3
        if r <= 0xF:
            if fighters:
                return 4
            return 0 if a else 3
        if r < 0x13:
            return one_or_two()
        if r == 0x13:
            return 6 if specials else one_or_two()
        if r == 0x14:
            return 5 if devices else one_or_two()
        return 0

    def second_roll(res: int) -> int:                # 0x5fcf7, themes 2 and 3
        """The second draw of themes 2 and 3."""
        r = rng.rnd(20)
        if r < 6:
            if r < 2:
                return (0 if a else 3) if r == 1 else res
            if r == 2:
                return 3
            if r == 3:
                return 4 if fighters else fallback_a()
            return one_or_two()
        if r <= 7:
            return 2
        if r < 0xC:
            return 6 if specials else one_or_two()
        if r <= 0xF:
            return 6 if specials else 2
        if r <= 0x11:
            return 5 if devices else one_or_two()
        if r <= 0x14:
            return 5 if devices else 2
        return res

    if theme == 0 or theme == 100:
        return roll_theme0()
    if theme == 1:
        return roll_theme1()
    if theme == 2:
        r = rng.rnd(20)
        res = 0
        if r < 0xF:
            if r < 1:
                pass
            elif r > 1:
                res = 3
            else:
                res = 0 if a else 3
        elif r == 0xF:
            res = 4 if fighters else 3
        elif r < 0x13:
            res = 2
        elif r == 0x13:
            res = 6 if specials else 2
        elif r == 0x14:
            res = 5 if devices else 2
        return second_roll(res)
    if theme == 3:
        return second_roll(0)
    return 0


SHIELD_ONLY_SPECIALS = (13, 20, 30)     # special bits that need a shield on the design (0x5fd8c)


def special_legal(w: World, design: bytes | bytearray, sid: int) -> bool:
    """0x5fd8c: a special system may be added to a design when none of the design's special bits excludes it (the
    exclusion list of each bit, 6 words) and, for bits 13, 20 and 30, when the design has a shield."""
    for bit in range(0x27):
        if (design[D_SPECIALS + (bit >> 3)] >> (bit & 7)) & 1:
            if sid in w.r["design.special"][bit][13:19]:
                return False
    if design[0x12] == 0 and sid in SHIELD_ONLY_SPECIALS:
        return False
    return True
