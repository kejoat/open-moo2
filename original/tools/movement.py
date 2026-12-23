# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Fleet movement of Master of Orion II 1.31 as a Python model (issue #132): the per-turn movement pass, the position
of a ship after one turn of a trip, the arrival, the trip planner (arrival time "eta", speed, supply range, flags), the
move order and the recomputation of the arrival times of other empires' ships, and the per-turn speed and range
values of an empire.

Own names throughout. State: the ship table (0x81 bytes per ship: owner +0x63, mode +0x64, `star_or_trip` +0x65,
x +0x67, y +0x69, `trip_flag` +0x6B, `trip_speed` +0x6C, `trip_left` +0x6D, officer +0x74, `ai_task` +0x7F), the star
table (0x71 bytes per star: x +0xF, y +0x11), the player records (0xEA9 bytes), the colony and planet tables, the
leader table and the nebula pictures. Every function mirrors one routine of the original and is checked against it
with the routine oracle (original/tools/oracle/check_movement.py: whole ship / star / player tables and the random
state compared, plus a negative control). Rules: docs/re/fleet-movement.md.

The black hole path test of a trip that starts between stars (`path_near_black_hole`) uses the segment-versus-circle
test of the galaxy generator (galaxygen.lane_near). Not modelled (stand-ins in the oracle, hooks here): the first-visit effect of the special star (`effects` entry `special_star`), the fleet list
refresh after a colony-ship move (`effects` entry `ship_refresh`) and the ship icon update.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

from moo2rng import Moo2Rng

import leaders as L
from galaxygen import lane_near

REC_SHIP = 0x81
REC_STAR = 0x71
REC_PLAYER = 0xEA9
REC_COLONY = 0x169
REC_PLANET = 0x11
REC_LEADER = 0x3B

# ship record
S_KIND, S_SPECIALS, S_OWNER = 0x11, 0x17, 0x63
S_MODE, S_TRIP, S_X, S_Y = 0x64, 0x65, 0x67, 0x69
S_IGNORE_NEBULA, S_SPEED, S_LEFT, S_OFFICER, S_AI_TASK = 0x6B, 0x6C, 0x6D, 0x74, 0x7F
S_BUILT = 0x61
# star record
T_X, T_Y, T_SPECIAL = 0xF, 0x11, 0x28
T_LANE = 0x1F           # 9 bytes: bit n = the lane to star n passes a black hole
T_WORMHOLE, T_VISITED, T_ARRIVED, T_GUARD, T_HOLD = 0x29, 0x33, 0x34, 0x35, 0x36
T_COLONIZED, T_ZONE_MASK, T_GATE_B, T_GATE_A, T_JUMP_MASK = 0x38, 0x39, 0x3E, 0x3D, 0x40
T_FLAG66 = 0x66
T_COLOR = 0x16
# player record
P_CONTROL, P_RANGE, P_BEST_DRIVE, P_SPEED, P_TECH = 0x28, 0x324, 0x59F, 0x5A0, 0x117
P_TREATY, P_FAST_SHIPS, P_FAMOUS = 0x627, 0x8BC, 0x8BD
# leader record
LD_EXP, LD_SPECIAL, LD_TIMER, LD_EMPLOYER = 0x24, 0x2A, 0x37, 0x3A
LD_KIND, LD_LOC, LD_STATE = 0x23, 0x35, 0x39    # kind 0 = on a ship (LD_LOC = ship), 1 = at a star (LD_LOC = star, slot = LD_EMPLOYER)
S_LEADER_SLOT = 0x42                              # star record: 8 leader numbers (0xFF = free), indexed by the leader's slot
S_RETREAT_REASON_NONE, S_RETREAT_REASON_REFUSED, S_RETREAT_REASON_LOST = 0xFF, 1, 2
MODE_RETREAT, MODE_FREE = 9, 5

# rule values (1.31): parsecs per turn of drive 0..6, supply range of fuel cell 1..5, drive and fuel cell tech numbers
DRIVE_PARSECS = (0, 2, 3, 4, 5, 6, 7)
DRIVE_TECH = (0, 120, 72, 96, 11, 88, 95)
FUEL_TECH = (0, 167, 51, 98, 194, 184)
FUEL_RANGE = (0, 4, 6, 9, 12, 255)
FAST_SHIPS_BONUS = 2
ZONE_RADIUS_SQ = 0x1FA5          # 8101: squares of distances below which a rival's flagged star slows a ship
NEBULA_CELL = 3
NEBULA_SOLID = 5                 # a picture cell above this value is part of the nebula
UNITS_PER_PARSEC = 30
TRIP_LOOP_LIMIT = 100000         # more steps of a trip loop count as endless (the original would hang)
STAR_COUNT_LIMIT = 72            # star numbers below this are stars; a move order is 1000 + star, a trip 500 + star

# trip structure (14 bytes) offsets
TR_BLOCKED, TR_NO_DRIVE, TR_ETA, TR_OK, TR_OUT_OF_RANGE, TR_NAV, TR_SPEED = 0, 2, 4, 5, 6, 7, 8
TR_RANGE_GAP, TR_WORMHOLE, TR_LANE_B, TR_GATE, TR_REFUSED = 9, 0xA, 0xB, 0xC, 0xD


def s8(v: int) -> int:
    """Signed views of the original's 8, 16 and 32 bit values."""
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def cdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


def isqrt32(v: int) -> int:
    """0x134c92: the floor of the square root (a binary search); the largest value it returns is 0xFFFF."""
    v &= 0xFFFFFFFF
    return math.isqrt(v) if v < 0xFFFE0001 else 0xFFFF


def bit_test(b: bytes | bytearray, base: int, n: int) -> int:
    """0x1276f0: bit n of the bit field at `base`."""
    return (b[base + (n >> 3)] >> (n & 7)) & 1


@dataclass
class Nebula:
    """One nebula of the map with its picture size."""
    x: int
    y: int
    w: int          # picture width / height in cells (one cell = 3 units)
    h: int
    cells: bytes    # w * h picture values; > 5 = nebula


@dataclass
class World:
    """The tables of a game that movement works on, as the save stores them."""
    players: bytearray
    ships: bytearray
    stars: bytearray
    leaders: bytearray
    colonies: bytearray
    planets: bytearray
    n_ships: int
    n_stars: int
    n_players: int
    n_colonies: int
    nebulae: list = field(default_factory=list)
    game_mode: int = 0                      # byte 0x191F3A (2 and 3 clear the "arrived" marks of the stars each pass)
    restrict_mode: int = 0                  # byte 0x192BF6 (2, 4, 6: moves to a star need the fast-ships trait)
    moved: bytearray = field(default_factory=lambda: bytearray(8))   # 0x1A3124: empire has a ship that arrived
    effects: list = field(default_factory=list)
    rng: Moo2Rng = field(default_factory=Moo2Rng)     # the game's random state (routines that draw take it from here)

    # accessors
    def sb(self, i: int, off: int) -> int:
        return s8(self.ships[i * REC_SHIP + off])

    def lb(self, i: int, off: int) -> int:
        return self.ships[i * REC_SHIP + off]

    def l16(self, i: int, off: int) -> int:
        """Read and write 16 bit fields of the ship, star and player records."""
        r = i * REC_SHIP + off
        return self.ships[r] | self.ships[r + 1] << 8

    def set8(self, i: int, off: int, v: int) -> None:
        self.ships[i * REC_SHIP + off] = v & 0xFF

    def set16(self, i: int, off: int, v: int) -> None:
        r = i * REC_SHIP + off
        self.ships[r] = v & 0xFF
        self.ships[r + 1] = (v >> 8) & 0xFF

    def t8(self, i: int, off: int) -> int:
        """Byte of a star record."""
        return self.stars[i * REC_STAR + off]

    def tx(self, i: int) -> int:
        r = i * REC_STAR + T_X
        return self.stars[r] | self.stars[r + 1] << 8

    def ty(self, i: int) -> int:
        r = i * REC_STAR + T_Y
        return self.stars[r] | self.stars[r + 1] << 8

    def p8(self, p: int, off: int) -> int:
        """Byte of a player record."""
        return self.players[p * REC_PLAYER + off]

    def p16(self, p: int, off: int) -> int:
        r = p * REC_PLAYER + off
        return self.players[r] | self.players[r + 1] << 8


# --- the step of one turn ----------------------------------------------------------------------------------------------
def in_nebula(w: World, x: int, y: int) -> bool:
    """0x eba3a / 0xeb9c8: the point lies on a solid cell of any nebula picture (cells of 3 units, the offsets are
    divided with truncation toward zero, so a point up to 2 units before the picture counts as its first cell)."""
    for neb in w.nebulae:
        cx = cdiv(s16(x) - s16(neb.x), NEBULA_CELL)
        if cx < 0:
            continue
        cy = cdiv(s16(y) - s16(neb.y), NEBULA_CELL)
        if cy < 0:
            continue
        if cx < neb.w and cy < neb.h and neb.cells[neb.w * cy + cx] > NEBULA_SOLID:
            return True
    return False


def in_zone(w: World, owner: int, x: int, y: int, star: int) -> bool:
    """0xebac3: a star that has a colony with the flagged building of another empire slows ships that come within
    about 90 units of it (squared distance below 8101)."""
    mask = w.t8(star, T_ZONE_MASK)
    if mask & ~(1 << (owner & 31)) & 0xFF == 0:
        return False
    dx = s16(x) - s16(w.tx(star))
    dy = s16(y) - s16(w.ty(star))
    return dx * dx + dy * dy < ZONE_RADIUS_SQ


def step_position(w: World, owner: int, x: int, y: int, dest: int, steps: int, check_nebula: bool):
    """0xebb0c: the position after one turn of a trip towards star `dest`: up to `steps` parsecs (30 units each)
    along the straight line, every point rounded away from the start (ceiling); the trip stops at the first point
    inside a nebula picture (when `check_nebula`) or inside the zone of a rival's flagged star, and ends at the star
    when it is within reach. Returns (x, y, hit_nebula, in_zone)."""
    x0, y0 = s16(x), s16(y)
    dxs, dys = s16(w.tx(dest)), s16(w.ty(dest))
    dx, dy = dxs - x0, dys - y0
    d2 = s32(dx * dx + dy * dy)
    dist = isqrt32(d2)
    steps16 = s16(steps)
    lim = steps16 if steps16 & 0xFFFF != 0 else 1
    i = 1
    hit = zone = arrived = False
    nx, ny = x & 0xFFFF, y & 0xFFFF
    while True:
        if check_nebula and hit:
            break
        if zone or arrived or s16(i) > lim:
            break
        if s32(900 * i * i) >= d2:
            nx, ny = dxs & 0xFFFF, dys & 0xFFFF
            arrived = True
        else:
            if dx < 0:
                nx = (x0 - (i * 30 * -dx + dist - 1) // dist) & 0xFFFF
            else:
                nx = (x0 + (i * 30 * dx + dist - 1) // dist) & 0xFFFF
            if dy < 0:
                ny = (y0 - (-dy * (i * 30) + dist - 1) // dist) & 0xFFFF
            else:
                ny = (y0 + (i * 30 * dy + dist - 1) // dist) & 0xFFFF
        if check_nebula and in_nebula(w, nx, ny):
            hit = True
        elif in_zone(w, owner, nx, ny, dest):
            zone = True
        i += 1
    return nx, ny, hit, zone


# --- arrival and the movement pass -------------------------------------------------------------------------------------
def arrive(w: World, ship: int, dest: int) -> None:
    """0xffdda: a ship reaches star `dest`: in orbit, at the star's position, marks of the star (hold mark cleared,
    guard bit of a kind 1 / 4 ship, visited and arrived bits), the empire's "moved" flag."""
    w.set8(ship, S_MODE, 0)
    w.set16(ship, S_TRIP, dest)
    w.set16(ship, S_X, w.tx(dest))
    w.set16(ship, S_Y, w.ty(dest))
    w.set8(ship, S_AI_TASK, 0)
    t = s16(w.l16(ship, S_TRIP)) * REC_STAR
    w.stars[t + T_HOLD] = 0
    owner = w.sb(ship, S_OWNER)
    if owner < 8:
        if w.stars[dest * REC_STAR + T_SPECIAL] == 11 and w.stars[dest * REC_STAR + T_VISITED] == 0:
            w.effects.append(("special_star", owner))
        if w.lb(ship, S_KIND) in (1, 4):
            w.stars[s16(w.l16(ship, S_TRIP)) * REC_STAR + T_GUARD] &= ~(1 << (owner & 7)) & 0xFF
        sidx = s16(w.l16(ship, S_TRIP)) * REC_STAR
        if (w.stars[sidx + T_VISITED] >> (owner & 31)) & 1 == 0:
            w.stars[sidx + T_VISITED] |= (1 << (owner & 7)) & 0xFF
            w.stars[sidx + T_ARRIVED] |= (1 << (owner & 7)) & 0xFF
    elif owner == 13:
        w.set16(ship, S_BUILT, 0)
    if owner < 8:
        w.moved[owner] = 1
        if w.p8(owner, P_CONTROL) == 0x64:
            w.stars[dest * REC_STAR + T_FLAG66] = 0


def movement_pass(w: World) -> None:
    """0xffeea: every ship with a move order (mode 2) or in transit (mode 1) takes one turn of its trip; other ships
    lose their AI task. Ends with the ship icon update (not modelled)."""
    if 2 <= w.game_mode <= 3:
        for s in range(w.n_stars):
            w.stars[s * REC_STAR + T_ARRIVED] = 0
    for i in range(w.n_ships):
        if w.lb(i, S_MODE) not in (1, 2):
            w.set8(i, S_AI_TASK, 0)
            continue
        if s16(w.l16(i, S_TRIP)) >= 1000:
            w.set16(i, S_TRIP, w.l16(i, S_TRIP) - 500)
        dest = s16(w.l16(i, S_TRIP)) - 500
        dx, dy = w.tx(dest), w.ty(dest)
        if w.lb(i, S_SPEED) == 0xFF:
            w.set16(i, S_X, dx)
            w.set16(i, S_Y, dy)
        else:
            nx, ny, _hit, _zone = step_position(w, w.sb(i, S_OWNER), w.l16(i, S_X), w.l16(i, S_Y), dest,
                                                w.lb(i, S_SPEED), w.lb(i, S_IGNORE_NEBULA) == 0)
            w.set16(i, S_X, nx)
            w.set16(i, S_Y, ny)
        w.set8(i, S_LEFT, w.lb(i, S_LEFT) - 1)
        if w.l16(i, S_X) == dx and w.l16(i, S_Y) == dy:
            arrive(w, i, dest)
        else:
            w.set8(i, S_MODE, 1)


# --- supply range -------------------------------------------------------------------------------------------------------
def parsecs_between(x1: int, y1: int, x2: int, y2: int) -> int:
    """0xebe79: the smallest q with 900 q^2 >= squared distance (distance in parsecs rounded up)."""
    d2 = ((s16(x1) - s16(x2)) ** 2 + (s16(y1) - s16(y2)) ** 2) & 0xFFFFFFFF
    q = isqrt32(d2 // 900)
    while (q * q * 900) & 0xFFFFFFFF < d2:
        q += 1
    return q


def ship_range(w: World, ship: int) -> int:
    """0xff496: supply range of a ship in parsecs: the empire's range (x 1.5 with special bit 11 of the design),
    255 for monsters (owner 8 and above)."""
    owner = w.sb(ship, S_OWNER)
    if owner >= 8:
        return 0xFF
    r = s16(w.p16(owner, P_RANGE))
    if bit_test(w.ships, ship * REC_SHIP + S_SPECIALS, 11):
        r = cdiv(r * 3 + 1, 2)
    return r


def near_supply(w: World, star: int, player: int, rng: int) -> bool:
    """0xff4e9: an own colony star lies within `rng` parsecs of the star and the lane between them is not blocked."""
    limit = s32(s16(rng) * 900 * s16(rng))
    for s in range(w.n_stars - 1, -1, -1):
        if (w.t8(s, T_COLONIZED) >> (player & 31)) & 1 == 0:
            continue
        if bit_test(w.stars, s * REC_STAR + T_LANE, star):
            continue
        dx = s16(w.tx(star)) - s16(w.tx(s))
        dy = s16(w.ty(star)) - s16(w.ty(s))
        if s32(dx * dx + dy * dy) <= limit:
            return True
    return False


def star_supplied(w: World, star: int, player: int, rng: int) -> bool:
    """0xff593: the star is the empire's own colony star, in range of one, or the far end of its wormhole (when the
    empire has been there) is in range of one."""
    if (w.t8(star, T_COLONIZED) >> (player & 31)) & 1:
        return True
    if near_supply(w, star, player, rng):
        return True
    partner = s8(w.t8(star, T_WORMHOLE))
    if partner == -1:
        return False
    if (w.t8(partner, T_VISITED) >> (player & 31)) & 1 == 0:
        return False
    return near_supply(w, partner, player, rng)


def range_ok(w: World, star: int, player: int, rng: int) -> bool:
    """0xff5f8: the star is within the supply of the empire or of one of its allies (treaty state 2)."""
    if star_supplied(w, star, player, rng):
        return True
    j = w.n_players
    while j > 0:
        j -= 1
        if j == player:
            continue
        if w.p8(player, P_TREATY + j) != 2:
            continue
        if star_supplied(w, star, j, rng):
            return True
    return False


BLACK_HOLE_CLASS = 6
BLACK_HOLE_RADIUS = 45


def path_near_black_hole(w: World, x0: int, y0: int, x1: int, y1: int) -> bool:
    """The straight path (x0, y0) -> (x1, y1) passes within 45 units of a black hole (colour class 6). Start equal to
    end is never blocked. The original walks the list from the last hole to the first; the result is the same."""
    if x0 == x1 and y0 == y1:
        return False
    for s in range(w.n_stars - 1, -1, -1):
        if w.t8(s, T_COLOR) == BLACK_HOLE_CLASS and lane_near(w.tx(s), w.ty(s), BLACK_HOLE_RADIUS, s16(x0), s16(y0),
                                                              s16(x1), s16(y1)):
            return True
    return False


def nearest_colony_star(w: World, player: int, dest: int) -> int:
    """0xe6bcd: the star of the empire's colonies nearest to `dest` (not `dest`, not behind a blocked lane); the colony
    table is read from the last to the first and only a strictly smaller distance replaces the pick. -1 = none."""
    best_d, best = 0xFFFFFFFF, 0xFFFF
    for c in range(w.n_colonies - 1, -1, -1):
        r = c * REC_COLONY
        if s8(w.colonies[r]) != s16(player):
            continue
        planet = s16(w.colonies[r + 2] | w.colonies[r + 3] << 8)
        star = w.planets[planet * REC_PLANET + 2]
        if star == dest or star == best:
            continue
        if bit_test(w.stars, dest * REC_STAR + T_LANE, star):
            continue
        dx, dy = w.tx(star) - w.tx(dest), w.ty(star) - w.ty(dest)
        d2 = (s16(dy) * s16(dy) + s16(dx) * s16(dx)) & 0xFFFFFFFF
        if d2 < best_d:
            best_d, best = d2, star
    return s16(best)


# --- leaders, speed and range of an empire --------------------------------------------------------------------------------
def officer_level(w: World, lid: int) -> int:
    """0x94951: level 0..5 of a leader (the famous flag is the employer's pick, none for leader 66)."""
    famous = False
    if lid != 66:
        e = s8(w.leaders[lid * REC_LEADER + LD_EMPLOYER])
        famous = w.p8(e & 0xFF, P_FAMOUS) != 0
    exp = w.leaders[lid * REC_LEADER + LD_EXP] | w.leaders[lid * REC_LEADER + LD_EXP + 1] << 8
    return min(L.level_of_exp(exp, famous), 5)


def known(w: World, p: int, tech: int) -> bool:
    """Whether the empire has researched the technology."""
    return w.players[p * REC_PLAYER + P_TECH + tech] == 3


def best_drive(w: World, p: int) -> int:
    """The best drive the empire knows."""
    best = 0
    for k in range(1, 7):
        if known(w, p, DRIVE_TECH[k]):
            best = k
    return best


def update_range(w: World, p: int) -> None:
    """0x10034d: supply range = the best known fuel cell (0 none)."""
    r = 0
    for k in range(5, 0, -1):
        if known(w, p, FUEL_TECH[k]):
            r = FUEL_RANGE[k]
            break
    w.players[p * REC_PLAYER + P_RANGE:p * REC_PLAYER + P_RANGE + 2] = r.to_bytes(2, "little")


def empire_speed(w: World, p: int) -> int:
    """0x57597: parsecs per turn of the empire's best drive (+2 with the fast-ships trait), 1 for monsters."""
    if p >= 8:
        return 1
    v = DRIVE_PARSECS[best_drive(w, p)]
    if w.p8(p, P_FAST_SHIPS) != 0:
        v += FAST_SHIPS_BONUS
    return v


def update_empires(w: World) -> None:
    """0x10038c: for every empire from the last to the first: supply range, best drive and parsecs per turn."""
    for p in range(w.n_players - 1, -1, -1):
        update_range(w, p)
        w.players[p * REC_PLAYER + P_BEST_DRIVE] = best_drive(w, p)
        w.players[p * REC_PLAYER + P_SPEED] = empire_speed(w, p) & 0xFF


# --- the trip planner and the move order -------------------------------------------------------------------------------
def star_at(w: World, x: int, y: int) -> int:
    """0x7a3e3: first star record (the extra record at index `n_stars` included) at the position; -1 none."""
    for i in range(w.n_stars + 1):
        if w.tx(i) == x & 0xFFFF and w.ty(i) == y & 0xFFFF:
            return i
    return -1


def officer_bonus(w: World, ship: int) -> int:
    """The navigation bonus of the ship's officer (0 without): level / 3 + 1 with one skill bit, level / 4 + 1 with the
    other (only for an officer who has arrived: timer 0)."""
    lid = s16(w.l16(ship, S_OFFICER))
    if lid == -1:
        return 0
    r = lid * REC_LEADER
    if w.leaders[r + LD_TIMER] != 0:
        return 0
    sk = w.leaders[r + LD_SPECIAL + 1]
    lv = officer_level(w, lid)
    if sk & 2:
        return s16(cdiv(lv, 3) + 1)
    if sk & 1:
        return s16((lv + (3 if lv < 0 else 0)) >> 2) + 1
    return 0


def plan_trip(w: World, ships: list, dest: int) -> bytearray:
    """0xff799: the planner for a group of ships (indices, without the end mark) and a destination star (the extra
    record `n_stars` is a free point on the map). Returns the 14-byte trip structure:
    +0 `blocked` (a lane or the straight path passes a black hole), +2 `no_drive`, +4 `eta` in turns (0xFF = none),
    +5 `ok`, +6 `out_of_range`, +7 `ignore_nebula` (an officer's bonus), +8 `speed` in parsecs per turn (0xFF = at
    once), +9 `range_gap` (parsecs from the nearest own colony star), +0xA `wormhole`, +0xB `lane_b` (+3 parsecs),
    +0xC `gate` (instant), +0xD `refused`."""
    tr = bytearray(14)
    first = ships[0]
    owner = w.sb(first, S_OWNER)
    speed0 = w.p8(owner, P_SPEED) if owner < 8 else 1
    if dest != w.n_stars and owner < 8 and w.p8(owner, P_FAST_SHIPS) == 0 and w.restrict_mode in (2, 4, 6):
        tr[TR_REFUSED] = 1
        return tr
    nav = 0
    min_range = 30000
    x0 = y0 = 0
    seen = False
    for sh in ships:
        rng = ship_range(w, sh)
        nav = max(nav, officer_bonus(w, sh))
        if not seen:
            x0, y0 = s16(w.l16(sh, S_X)), s16(w.l16(sh, S_Y))
            seen = True
        if s16(rng) < min_range:
            min_range = s16(rng)
    src = star_at(w, x0, y0)
    if dest == w.n_stars and src != -1 and (w.t8(src, T_JUMP_MASK) >> (owner & 31)) & 1:
        tr[TR_ETA] = 1
        tr[TR_SPEED] = 0xFF
        tr[TR_OK] = 1
        return tr
    if owner < 8 and not range_ok(w, dest, owner, min_range):
        near = nearest_colony_star(w, owner, dest)
        if near != -1:
            tr[TR_RANGE_GAP] = parsecs_between(w.tx(near), w.ty(near), w.tx(dest), w.ty(dest)) & 0xFF
        tr[TR_OUT_OF_RANGE] = 1
    if owner < 8:
        if src < 0:
            if path_near_black_hole(w, x0, y0, w.tx(dest), w.ty(dest)):
                tr[TR_BLOCKED] = 1
        else:
            if s8(w.t8(src, T_WORMHOLE)) == dest:
                tr[TR_WORMHOLE] = 1
            if (w.t8(src, T_GATE_A) >> (owner & 31)) & 1 and (w.t8(dest, T_GATE_A) >> (owner & 31)) & 1:
                tr[TR_GATE] = 1
            if (w.t8(src, T_GATE_B) >> (owner & 31)) & 1 and (w.t8(dest, T_GATE_B) >> (owner & 31)) & 1:
                tr[TR_LANE_B] = 1
            if (bit_test(w.stars, src * REC_STAR + T_LANE, dest) and nav == 0 and not tr[TR_WORMHOLE]
                    and not tr[TR_GATE] and not tr[TR_LANE_B]):
                tr[TR_BLOCKED] = 1
    steps = -1
    if tr[TR_GATE] or tr[TR_WORMHOLE]:
        tr[TR_ETA] = 0 if dest == src else 1
    elif speed0 > 0:
        steps = speed0 + nav
        if tr[TR_LANE_B]:
            steps += 3
        px, py, count = x0, y0, 0
        while px != s16(w.tx(dest)) or py != s16(w.ty(dest)):
            nx, ny, _h, _z = step_position(w, owner, px, py, dest, steps, nav == 0)
            px, py = s16(nx), s16(ny)
            count += 1
            if count > TRIP_LOOP_LIMIT:
                raise RuntimeError("the trip loop of the planner does not end")
        tr[TR_ETA] = count & 0xFF
    else:
        tr[TR_NO_DRIVE] = 1
    tr[TR_NAV] = 1 if nav > 0 else 0
    fail = False
    if ((tr[TR_BLOCKED] and not tr[TR_LANE_B] and not tr[TR_GATE] and nav <= 0) or tr[TR_OUT_OF_RANGE]
            or (speed0 == 0 and (s16(w.tx(dest)) != x0 or s16(w.ty(dest)) != y0))):
        fail = True
    if fail:
        tr[TR_ETA] = 0xFF
        tr[TR_OK] = 0
        return tr
    tr[TR_OK] = 1
    tr[TR_SPEED] = 0xFF if (tr[TR_GATE] or tr[TR_WORMHOLE]) else steps & 0xFF
    return tr


def set_destination(w: World, ships: list, dest: int, tr: bytes) -> None:
    """0xffd08: give the ships the destination of a planned trip: eta, officer flag and speed from the trip structure,
    mode 0 (no trip) / 1 (already on the way: 500 + star) / 2 (move ordered: 1000 + star)."""
    if tr[TR_ETA] == 0:
        mode = 0
    elif s16(w.l16(ships[0], S_TRIP)) < STAR_COUNT_LIMIT or s16(w.l16(ships[0], S_TRIP)) > 999:
        mode, dest = 2, (dest + 1000) & 0xFFFF
    else:
        mode, dest = 1, (dest + 500) & 0xFFFF
    refresh = False
    for sh in ships:
        if not refresh and w.lb(sh, S_KIND) in (1, 4):
            refresh = True
        w.set16(sh, S_TRIP, dest)
        w.set8(sh, S_LEFT, tr[TR_ETA])
        w.set8(sh, S_IGNORE_NEBULA, tr[TR_NAV])
        w.set8(sh, S_SPEED, tr[TR_SPEED])
        w.set8(sh, S_MODE, mode)
    if refresh:
        w.effects.append(("ship_refresh",))


def recompute_etas(w: World, skip_owner: int) -> None:
    """0x10041c: the arrival time of every ship of another empire that is on its way (mode 1 or 2): the turns its trip
    takes from the present position with its own speed."""
    for i in range(w.n_ships - 1, -1, -1):
        if w.lb(i, S_MODE) not in (1, 2) or w.sb(i, S_OWNER) == s16(skip_owner):
            continue
        trip = s16(w.l16(i, S_TRIP))
        trip -= 500 if w.lb(i, S_MODE) == 1 else 1000
        dest = s16(trip)
        dx, dy = s16(w.tx(dest)), s16(w.ty(dest))
        px, py, count = s16(w.l16(i, S_X)), s16(w.l16(i, S_Y)), 0
        while px != dx or py != dy:
            count += 1
            if count > TRIP_LOOP_LIMIT:
                raise RuntimeError("the trip loop of the arrival times does not end")
            nx, ny, _h, _z = step_position(w, w.sb(i, S_OWNER), px, py, dest, w.lb(i, S_SPEED),
                                           w.lb(i, S_IGNORE_NEBULA) == 0)
            px, py = s16(nx), s16(ny)
        w.set8(i, S_LEFT, count)


# --- retreat: ships ordered back after a battle or out of supply range; ships left on the extra map point ----------------------
def leader_release(w: World, lid: int) -> None:
    """0x944a3: a leader leaves its post (the post's pointer to it is cleared when it still points here); state 0, no timer."""
    r = lid * REC_LEADER
    loc = s16(w.leaders[r + LD_LOC] | w.leaders[r + LD_LOC + 1] << 8)
    if loc != -1 and s8(w.leaders[r + LD_STATE]) != 5:
        if w.leaders[r + LD_KIND] == 0:
            if lid == s16(w.l16(loc, S_OFFICER)):
                w.set16(loc, S_OFFICER, 0xFFFF)
        elif w.leaders[r + LD_KIND] == 1:
            w.stars[loc * REC_STAR + S_LEADER_SLOT + s8(w.leaders[r + LD_EMPLOYER])] = 0xFF
    w.leaders[r + LD_STATE] = 0
    w.leaders[r + LD_TIMER] = 0
    w.leaders[r + LD_LOC:r + LD_LOC + 2] = b"\xff\xff"
    if w.leaders[r + LD_KIND] == 1:
        w.effects.append(("leader_post_cleared",))


def leader_dismiss(w: World, lid: int) -> None:
    """0x941c6: a leader is lost with its ship (state 0xFE): the ship's or star's pointer is cleared unconditionally."""
    r = lid * REC_LEADER
    loc = s16(w.leaders[r + LD_LOC] | w.leaders[r + LD_LOC + 1] << 8)
    if loc >= 0:
        if w.leaders[r + LD_KIND] == 1:
            slot = s8(w.leaders[r + LD_EMPLOYER])
            if -1 < slot < 8:
                w.stars[loc * REC_STAR + S_LEADER_SLOT + slot] = 0xFF
        else:
            w.set16(loc, S_OFFICER, 0xFFFF)
    w.leaders[r + LD_STATE] = 0xFE
    w.leaders[r + LD_TIMER] = 0
    w.leaders[r + LD_LOC:r + LD_LOC + 2] = b"\xff\xff"
    if w.leaders[r + LD_KIND] == 1:
        w.effects.append(("leader_post_cleared",))


def remove_ship(w: World, slot: int) -> None:
    """0xa163a: a ship leaves the game: the first leader posted on it that has a timer above 0 is released, the slot
    becomes free (mode 5, no star)."""
    for lid in range(67):
        r = lid * REC_LEADER
        if (w.leaders[r + LD_KIND] == 0 and (w.leaders[r + LD_LOC] | w.leaders[r + LD_LOC + 1] << 8) == slot & 0xFFFF
                and s8(w.leaders[r + LD_TIMER]) > 0):
            leader_release(w, lid)
            break
    w.set16(slot, S_TRIP, 0xFFFF)
    w.set8(slot, S_MODE, MODE_FREE)


def _lose_leader(w: World, ship: int, stat: list, release_first: bool) -> None:
    """The leader of a ship that is removed: a leader with a timer above 0 is released, otherwise it is lost."""
    lid = s16(w.l16(ship, S_OFFICER))
    if lid == -1:
        return
    r = lid * REC_LEADER
    if s8(w.leaders[r + LD_TIMER]) > 0:
        leader_release(w, lid)
        return
    if release_first:                       # the extra map point case clears the leader's post before the loss
        w.leaders[r + LD_LOC:r + LD_LOC + 2] = b"\xff\xff"
        w.set16(ship, S_OFFICER, 0xFFFF)
    leader_dismiss(w, lid)
    stat[2] = (stat[2] + 1) & 0xFF


def retreat_pass(w: World, rng: Moo2Rng) -> None:
    """0xe6e52 (called at the end of the battle search and for every empire after the supply check): from the last ship to
    the first,
    * a ship standing on the extra map point (star number = star count) goes to a random star that has its empire's bit in
      the jump mask (+0x40; reservoir choice: the k-th candidate replaces the pick when rnd(k) = 1, scanning the stars
      from the last to the first, one pick per empire per pass); with no such star the ship is lost;
    * a ship in mode 9 (retreat) takes every lower-numbered mode 9 ship of the same empire at the same star with it: the
      group goes to the nearest own colony star (0xe6bcd) when the trip planner accepts it (mode 1, 500 + star), otherwise
      the ships (and their leaders) are lost, reason 2 (nothing to go to / not allowed) or 1 (the hyperspace-flux refusal);
    * other ships: owner 8 in orbit is removed, ships of owners 10 (always), 11, 12 and 14 (a 1 in 2 chance) in orbit with
      the flag +0x14 are removed.
    Then one message record per (empire, star) with losses; the ship icon update is not modelled."""
    target = [-1] * 8
    stats: dict = {}                                 # (owner, star) -> [reason, ships lost, leaders lost]
    star_count = w.n_stars
    slot = w.n_ships
    while slot > 0:
        slot -= 1
        i = slot
        star = s16(w.l16(i, S_TRIP))
        owner = w.sb(i, S_OWNER)
        if star == star_count:
            if target[owner] == -1:
                target[owner] = 72
                n = 0
                for k in range(star_count - 1, -1, -1):
                    if (w.stars[k * REC_STAR + T_JUMP_MASK] >> (owner & 31)) & 1:
                        n += 1
                        if rng.rnd(n) == 1:
                            target[owner] = k
            if target[owner] != 72:
                k = target[owner]
                w.set16(i, S_TRIP, k)
                w.set16(i, S_X, w.tx(k))
                w.set16(i, S_Y, w.ty(k))
                w.set8(i, S_MODE, 0)
            else:
                st = stats.setdefault((owner, star_count), [0, 0, 0])
                _lose_leader(w, i, st, True)
                st[1] += 1
                st[0] = 0
                remove_ship(w, i)
            continue
        if w.lb(i, S_MODE) != MODE_RETREAT:
            if owner == 8 and w.lb(i, S_MODE) == 0:
                w.effects.append(("monster_left", w.lb(i, 0x10)))
                remove_ship(w, i)
            elif owner >= 8 and w.lb(i, S_MODE) == 0 and w.lb(i, 0x14) != 0:
                if owner < 0xB:
                    gone = owner == 10
                elif owner in (0xB, 0xC, 0xE):
                    gone = rng.rnd(2) == 1
                else:
                    gone = False
                if gone:
                    remove_ship(w, i)
                    w.effects.append(("owner_left", owner))
            continue
        group = [i]
        w.set8(i, S_AI_TASK, 0)
        for j in range(i - 1, -1, -1):
            if w.lb(j, S_MODE) == MODE_RETREAT and s16(w.l16(j, S_TRIP)) == star and w.sb(j, S_OWNER) == owner:
                group.append(j)
                w.set8(j, S_AI_TASK, 0)
        reason, kill, dest = S_RETREAT_REASON_NONE, False, nearest_colony_star(w, owner, star)
        if dest == -1:
            kill, reason = True, S_RETREAT_REASON_LOST
        else:
            tr = plan_trip(w, group, dest)
            if tr[TR_OK] == 0:
                kill = True
                reason = S_RETREAT_REASON_REFUSED if tr[TR_REFUSED] else S_RETREAT_REASON_LOST
        if not kill:
            set_destination(w, group, dest, bytes(tr))
            for j in reversed(group):
                w.set8(j, S_MODE, 1)
                w.set16(j, S_TRIP, w.l16(j, S_TRIP) - 500)
        else:
            st = stats.setdefault((owner, star), [0, 0, 0])
            for j in reversed(group):
                _lose_leader(w, j, st, False)
                st[1] += 1
                st[0] = reason
                remove_ship(w, j)
    for owner in range(w.n_players - 1, -1, -1):
        for k in range(star_count, -1, -1):
            st = stats.get((owner, k))
            if st and st[1]:
                w.effects.append(("message", owner, k, st[0], st[1], st[2]))


def recall_pass(w: World) -> None:
    """0xed8bf (end-of-turn sequence after the battle search): for every empire from the last to the first, the supply
    check of its parked ships: a ship in orbit (mode 0) is ordered back (mode 9) when its star is outside 1.5 times the
    empire's supply range (+0x324, rounded up half a unit: (3r + 1) / 2), or outside the range itself unless the ship
    has the extended-tank special (special bit 11); then the retreat pass above takes all mode 9 ships (including those
    of battles)."""
    for p in range(w.n_players - 1, -1, -1):
        r = s16(w.p16(p, P_RANGE))
        r15 = cdiv(r * 3 + 1, 2)
        a = [range_ok(w, k, p, r) for k in range(w.n_stars)]
        b = [range_ok(w, k, p, r15) for k in range(w.n_stars)]
        for i in range(w.n_ships - 1, -1, -1):
            if w.lb(i, S_MODE) == 0 and w.sb(i, S_OWNER) == p:
                st = s16(w.l16(i, S_TRIP))
                if not b[st] or (not a[st] and not bit_test(w.ships, i * REC_SHIP + S_SPECIALS, 11)):
                    w.set8(i, S_MODE, MODE_RETREAT)
        retreat_pass(w, w.rng)
