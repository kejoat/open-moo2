# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Invasion plan, transports, idle fleets, gathering and monster moves of the fleet pass (#192; docs/re/ai-fleet-planner.md
sections 6 and 7).

The original's routines in its order and arithmetic (addresses in docs/re/labels.csv):

| routine | address | model |
|---|---|---|
| star marks of the enemies' colonised stars | 0xDB3E5 | `mark_enemy_stars` |
| invasion plan (staging fleet leaves, war declaration) | 0xDB257 | `invasion_plan` |
| transports (troops landed at own colonies, transports follow the attack fleets) | 0xDA99C | `transports` |
| idle warships sent to the own stars that need them most | 0xDA485 | `idle_fleets` |
| warships gathered at unvisited stars | 0xDAFD4 | `gather_fleets` |
| monsters: breeding, new targets, leaving | 0xDB8D8 | `monster_moves` |

Helpers: `dest_star` 0x1003F2, `can_order_ship` 0xFF6BE, `collect_fleet` 0xD93F8, `best_stop` 0xD7923,
`strength_at` 0xD7D53, `enemy_by_turn` 0xD7C04, `land_troops` 0xED6B7 (with `infantry_limit` 0xED59D), `frac_cmp`
0xFEB70, `monster_target` 0xDB6D2, `monster_design` 0x57D14 (the roaming variant), `create_ship` 0x100010.
The routines 0xD93F8, 0xD7923, 0xD7D53 and 0xD7C04 are shared with the attack / colony parts; until those parts are
merged this module keeps its own copy (marked "shared").

Messages to the players are effects (`Fleets.effects`): ("monster_message", kind, star).
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_colonies as AC  # noqa: E402
import ai_fleets as AF  # noqa: E402
import ai_needs as AN  # noqa: E402
import ai_power as PW  # noqa: E402
import ai_travel as AT  # noqa: E402
import diplomacy as DP  # noqa: E402
import economy as E  # noqa: E402
import movement as M  # noqa: E402

s8, s16, s32 = AF.s8, AF.s16, AF.s32
NO_SHIP = -1
EVENT_SLOW_FLEETS = 26          # event record whose running state (2/4/6) is read by 0x234E5
TRANSPORT_KIND, WARSHIP_KIND = 2, 0
MISSION_ATTACK, MISSION_INVADE, MISSION_IDLE, MISSION_GATHER = 1, 6, 3, 7
MONSTER_BREEDER = 13            # owner of the monsters that breed
BREED_TURNS = 30                # turns a breeding monster waits at a star
BREED_LIMIT = 4                 # no new monster while this many breeders live
MONSTER_REACH = 15              # parsecs: monsters pick a target colony closer than this
MONSTER_PICKS = 7               # targets considered (the first ones of the sorted list)
MSG_MONSTER_BORN, MSG_MONSTER_LEFT = 0x12, 0x13
FREE_SLOT_OWNER = 8             # 0x100010 reuses only freed slots whose owner byte is 8
COVER: dict = {}                # branch counters for the oracle check


def cover(name: str) -> None:
    """Counts how often a branch of the model ran."""
    COVER[name] = COVER.get(name, 0) + 1


# ---- small helpers ------------------------------------------------------------------------------------------------
def dest_star(g: "E.Game", i: int) -> int:
    """0x1003F2: the star a ship is at or on its way to (mode 1: location - 500, mode 2: - 1000)."""
    loc = g.ships.u16(i, M.S_TRIP)
    mode = g.ships.u8(i, M.S_MODE)
    if mode == 1:
        loc -= 500
    elif mode == 2:
        loc -= 1000
    return s16(loc)


def has_special11(g: "E.Game", i: int) -> bool:
    """Bit 11 of the ship's special bits (+0x17) (the AI may send such ships outside the normal range)."""
    return M.bit_test(g.ships.data, i * AF.REC_SHIP + M.S_SPECIALS, 11) != 0


def mark(f: "AF.Fleets", idx: int) -> int:
    """A byte of the star mark table; index -1 is the byte before the table (the planner's stack: in practice 0)."""
    if idx == -1:
        return 0
    if not 0 <= idx < AF.STAR_SLOTS * 10:
        raise IndexError(f"star mark index {idx} outside the table")
    return f.star_marks[idx]


def can_order_ship(f: "AF.Fleets", i: int) -> bool:
    """0xFF6BE: mode 0 and 2 yes; mode 1 only with the lane technology (+0x172) or, with one of the supply
    technologies (+0x1CB / +0x1C7), near a star of the empire's supply masks (+0x3C within 5 parsecs, +0x3B within 2)."""
    g = f.g
    owner = g.ships.i8(i, M.S_OWNER)
    if owner >= g.num_players:
        return False
    mode = g.ships.u8(i, M.S_MODE)
    if mode in (0, 2):
        return True
    if mode != 1:
        return False
    pl = g.players
    if pl.u8(owner, 0x172) == 3:
        return True
    if pl.u8(owner, 0x1CB) != 3 and pl.u8(owner, 0x1C7) != 3:
        return False
    bit = (1 << owner) & 0xFF
    sx, sy = g.ships.i16(i, M.S_X), g.ships.i16(i, M.S_Y)
    for k in range(g.num_stars - 1, -1, -1):
        d = M.parsecs_between(g.stars.i16(k, M.T_X), g.stars.i16(k, M.T_Y), sx, sy)
        if d > 5:
            continue
        if g.stars.u8(k, 0x3C) & bit or (d <= 2 and g.stars.u8(k, 0x3B) & bit):
            return True
    return False


def fleet_slot(f: "AF.Fleets", p: int, star: int) -> int:
    """Entry of the [empire][star] fleet table; IndexError where the original would read outside."""
    off = p * 0x92 + star * 2
    if not 0 <= off < len(f.fd["fleet"]) - 1:
        raise IndexError(f"fleet index of empire {p} at star {star} outside the table")
    return f.fd.i16("fleet", off)


def collect_fleet(f: "AF.Fleets", p: int, star: int) -> list:
    """0xD93F8 (shared): the empire's warships at a star from the fleet index: the first one, then the following
    entries of the sorted ship list while they belong to the empire and stand at that star; ships on a guard mission
    (+0x7F = 5) stay unless the star is the staging star."""
    fd, g = f.fd, f.g
    k = fleet_slot(f, p, star)
    out = [fd.ship_at(k)]
    staging = s8(f.player(f.p, 0x59E))
    while True:
        k = s16(k + 1)
        if k == s16(fd.ship_list_count):
            break
        s = fd.ship_at(k)
        if g.ships.i8(s, M.S_OWNER) != p or g.ships.u16(s, M.S_TRIP) != star & 0xFFFF:
            break
        if star == staging or g.ships.u8(s, M.S_AI_TASK) != 5:
            out.append(s)
    return out


def best_stop(f: "AF.Fleets", ships: list, star: int) -> tuple[int, int]:
    """0xD7923 (shared): (first stop, turns) of a fleet to a star: the star itself with the trip's eta when the trip
    is possible, else the own colony star (not the fleet's star, not the target) with the smallest sum of the two
    etas. The second leg is planned by moving the whole fleet to that star for the moment.
    Quirk: a stop is only looked at while the best sum so far is above the trip's ok byte (1), and the fleet goes
    back to the first ship's place (all ships)."""
    g = f.g
    sh = g.ships
    first = ships[0]
    loc0, x0, y0 = sh.u16(first, M.S_TRIP), sh.u16(first, M.S_X), sh.u16(first, M.S_Y)
    trip = f.plan_trip(ships, star)
    if trip[M.TR_OK]:
        cover("stop.direct")
        return star, trip[M.TR_ETA]
    best, best_stop_ = 0x7FFF, -1
    for c in range(g.num_colonies - 1, -1, -1):
        if g.colonies.i8(c, 0) != f.p:
            continue
        s = g.planets.u8(g.colonies.i16(c, 2), 2)
        if s == loc0 or s == star & 0xFFFF:
            continue
        trip = f.plan_trip(ships, s)
        if not trip[M.TR_OK] or not trip[M.TR_OK] < s16(best):
            continue
        first_leg = trip[M.TR_ETA]
        for i in ships:
            sh.w16(i, M.S_TRIP, s)
            sh.w16(i, M.S_X, g.stars.u16(s, M.T_X))
            sh.w16(i, M.S_Y, g.stars.u16(s, M.T_Y))
        trip = f.plan_trip(ships, star)
        for i in reversed(ships):
            sh.w16(i, M.S_TRIP, loc0)
            sh.w16(i, M.S_X, x0)
            sh.w16(i, M.S_Y, y0)
        if trip[M.TR_OK]:
            cover("stop.via")
            total = s16(first_leg + trip[M.TR_ETA])
            if total < s16(best):
                best, best_stop_ = total, s
    if best_stop_ != -1 and best < 0x7FFF:
        return best_stop_, best
    return -1, 0x7FFF


def strength_at(f: "AF.Fleets", ship: int, star: int) -> int:
    """0xD7D53 (shared): the strength the AI counts for a ship at a star (u32; callers keep 16 bits): against a monster
    there its strength against that monster (at most the smallest against the rivals in range), else the mean of the
    smallest and the average strength against the rivals whose extended range covers the star (normal range or
    human), else the same against the empires of the info flags (+0x0E), else the hull size + 1."""
    g, fd, p = f.g, f.fd, f.p
    neb = g.stars.u8(star, 0x6F) != 0
    cnt = sum1 = sum2 = 0
    min1 = min2 = 0xFFFFFFFF
    for i in range(g.num_players - 1, -1, -1):
        if i == p:
            continue
        if fd.in_range_ext(star, i) and (fd.in_range(star, i) or g.players.u8(i, 0x28) == AF.HUMAN):
            v = fd.strength(ship, i, neb)
            cnt += 1
            sum1 = (sum1 + v) & 0xFFFFFFFF
            min1 = min(min1, v)
        if fd.u8("info", p * 0x3A + 0x0E + i):
            v = fd.strength(ship, i, neb)
            sum2 = (sum2 + v) & 0xFFFFFFFF
            min2 = min(min2, v)
    monster = f.monster_at[star]
    if monster:
        cover("strength.monster")
        v = (PW.strength_in_nebula if neb else PW.strength_vs_ships)(f.pw, ship, monster) & 0xFFFF
        return min(min1, v)
    if cnt > 0:
        cover("strength.rivals")
        return ((((min1 + 2) * cnt) + sum1 - 1) & 0xFFFFFFFF) // (cnt * 2)
    k = fd.info16(p, 0x0C)
    if k > 0:
        cover("strength.info")
        return ((((min2 + 2) * k) + sum2 - 1) & 0xFFFFFFFF) // (k * 2)
    cover("strength.size")
    return g.ships.u8(ship, 0x10) + 1


def enemy_by_turn(f: "AF.Fleets", star: int) -> list:
    """0xD7C04 (shared): strength of the other empires' ships against the planner's empire that are at the star (turn 0)
    or arrive within 9 turns, summed up to each turn (10 u32)."""
    g, fd, p = f.g, f.fd, f.p
    neb = g.stars.u8(star, 0x6F) != 0
    tmp = [0] * 10
    for i in range(g.num_ships - 1, -1, -1):
        if g.ships.i8(i, M.S_OWNER) == p or s8(g.ships.u8(i, M.S_MODE)) >= 3:
            continue
        loc = g.ships.u16(i, M.S_TRIP)
        if loc == star & 0xFFFF:
            tmp[0] = (tmp[0] + fd.strength(i, p, neb)) & 0xFFFFFFFF
        elif s16(loc) in (star + 500, star + 1000) and g.ships.u8(i, M.S_LEFT) < 10:
            t = g.ships.u8(i, M.S_LEFT)
            tmp[t] = (tmp[t] + fd.strength(i, p, neb)) & 0xFFFFFFFF
    out = [tmp[0]]
    for t in range(1, 10):
        out.append((out[-1] + tmp[t]) & 0xFFFFFFFF)
    return out


def turns_via(f: "AF.Fleets", a: int, b: int, any_star: bool) -> tuple[int, int]:
    """0xD3576 through the verified model (cache in the data table `stop_cache`): (turns, first hop or -1)."""
    fd = f.fd
    t, hop = AT.turns_with_stop(f.world, fd["turns"], fd["stop_cache"], fd["range_ext"], fd["range"],
                                f.g.num_stars, f.p, a, b, True, any_star)
    return t, s16(hop)


def frac_cmp(a: int, b: int, c: int, d: int) -> int:
    """0xFEB70: sign of a/b - c/d for unsigned 32-bit numbers by a continued fraction (no products); 0 only when a and
    c are both 0. The original divides by zero for b = 0 or d = 0 in the a >= b branch (Python raises the same)."""
    a, b, c, d = a & 0xFFFFFFFF, b & 0xFFFFFFFF, c & 0xFFFFFFFF, d & 0xFFFFFFFF
    while True:
        if a == 0:
            return -1 if c != 0 else 0
        if c == 0:
            return 1
        if a < b:
            if c >= d:
                return -1
            q2, q1 = d // c, b // a
            if q1 > q2:
                return -1
            if q1 < q2:
                return 1
            a, b, c, d = d % c, c, b % a, a
        else:
            if d > c:
                return 1
            q1 = a // b
            q2 = c // d
            if q2 > q1:
                return -1
            if q2 < q1:
                return 1
            a, c = a % b, c % d


def move(f: "AF.Fleets", ships: list, dest: int) -> None:
    """Trip plan and move order without looking at the plan's ok flag (as the original does in these places)."""
    if dest < 0:
        raise IndexError(f"move order to star {dest}")
    f.set_destination(ships, dest, f.plan_trip(ships, dest))


# ---- 0xDB3E5 -------------------------------------------------------------------------------------------------------
def mark_enemy_stars(f: "AF.Fleets") -> None:
    """Every star colonised by an empire the planner's empire treats as an enemy (player +0x80E + k) gets all ten turn
    marks, unless its first mark is already set; empires last first, stars last first."""
    g, p = f.g, f.p
    for k in range(g.num_players - 1, -1, -1):
        if not f.player(p, 0x80E + k):
            continue
        for s in range(g.num_stars - 1, -1, -1):
            if f.star_marks[s * 10] == 0 and g.stars.u8(s, M.T_COLONIZED) >> k & 1:
                cover("marks.star")
                for t in range(9, -1, -1):
                    f.star_marks[s * 10 + t] = 1


# ---- 0xDB257 -------------------------------------------------------------------------------------------------------
def invasion_plan(f: "AF.Fleets") -> None:
    """The invasion target (player +0x7C7 planet, +0x7CA its owner) is dropped while the empire is at war with anybody
    (war level 0xD1006 above 0). While the target planet is still the owner's colony and a fleet stands at the staging
    star (+0x59E), that fleet (0xD93F8) gets invasion missions (+0x7F = 6) and the move order to the target's star when
    the trip is possible; its fleet index entry is cleared. Then war is declared on the owner (0x51078) when that
    owner has strength at the target's star next turn (data table at_star, turn 1)."""
    g, p, fd = f.g, f.p, f.fd
    pl = g.players
    if pl.i16(p, 0x7C7) != -1 and AN.war_level(g, p) != 0:
        cover("invade.dropped")
        pl.w16(p, 0x7C7, 0xFFFF)
    t = pl.i16(p, 0x7C7)
    if t == -1:
        return
    owner = pl.i8(p, 0x7CA)
    c = g.planets.i16(t, 0)
    if c != -1 and g.colonies.i8(c, 0) == owner:
        st = pl.i8(p, 0x59E)
        if fleet_slot(f, p, st) != -1:
            dest = g.planets.u8(t, 2)
            ships = collect_fleet(f, p, st)
            trip = f.plan_trip(ships, dest)
            cover("invade.trip")
            if trip[M.TR_OK]:
                cover("invade.go")
                for s in reversed(ships):
                    g.ships.w8(s, M.S_AI_TASK, MISSION_INVADE)
                f.set_destination(ships, dest, trip)
                fd.set_fleet(p, st, -1)
    star = g.planets.u8(t, 2)
    if fd.at_star(star, p, owner, 1) != 0:
        cover("invade.war")
        f.effects.append(("war_declared", p, owner))
        d = DP.Dip(pl.data, g.num_players, g.rng, difficulty=f.difficulty)
        DP.declare_war(d, p, owner)
        f.effects.extend(d.effects)


# ---- 0xDA99C -------------------------------------------------------------------------------------------------------
def infantry_limit(g: "E.Game", c: int) -> int:
    """0xED59D: ground troops a colony may hold: by planet size, halved without the pick +0x8BD, at least 1."""
    v = E.PLANET_MAX_POP_TABLE[g.planets.u8(g.planet_of(c), 5)]
    if g.players.u8(g.owner(c), E.P_FAMOUS) == 0:
        v //= 2
    return v or 1


def land_troops(f: "AF.Fleets", c: int, ships: list, count: int) -> int:
    """0xED6B7: transports of the list land at the colony while its troops (+0x130) are below the limit: each ship
    leaves the game (0xA163A) and adds 4 troops; then the owner's empire sums (0xE2710). Returns the ships landed."""
    g = f.g
    limit = infantry_limit(g, c)
    n = 0
    while g.colonies.i16(c, 0x130) < limit and n < count:
        cover("transport.land")
        M.remove_ship(f.world, ships[n])
        n += 1
        g.colonies.w16(c, 0x130, g.colonies.i16(c, 0x130) + 4)
    E.player_stats(g, g.owner(c))
    return n


def transports(f: "AF.Fleets") -> None:
    """Troop transports (kind 2) of the empire: in orbit at an own colonised star they land at the first colony there
    (orbits 4..0) that needs troops (colony info +5 set, or troops below twice the info +6), from difficulty 1 for a
    personality-1 empire and from difficulty 2 for all. The others follow the attack (+0x7F 1) and invasion (6)
    fleets: per star the turns until the first fleet of each mission is there (1 = in orbit). See the doc, section 6."""
    g, p, fd = f.g, f.p, f.fd
    sh = g.ships
    # the three byte arrays lie next to each other on the original's stack: index overruns reach the next one
    buf = bytearray(AF.STAR_SLOTS * 2) + bytearray([0xFF]) * AF.STAR_SLOTS
    A1, A6, DST = 0, AF.STAR_SLOTS, 2 * AF.STAR_SLOTS

    def at(base: int, star: int) -> int:
        """Checked index into the original's transport arrays."""
        k = base + star
        if not 0 <= k < len(buf):
            raise IndexError(f"transport table index {star} outside the stack arrays")
        return k

    tl: list = []
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, M.S_OWNER) != p or s8(sh.u8(i, M.S_MODE)) > 2:
            continue
        kind = sh.u8(i, M.S_KIND)
        if kind == WARSHIP_KIND:
            task = sh.u8(i, M.S_AI_TASK)
            if task == MISSION_ATTACK:
                base = A1
            elif task == MISSION_INVADE:
                base = A6
            else:
                continue
            loc = sh.i16(i, M.S_TRIP)
            if loc < 0x48:
                buf[at(base, loc)] = 1
                buf[at(DST, loc)] = loc & 0xFF
            else:
                k = at(base, dest_star(g, i))
                left = sh.u8(i, M.S_LEFT)
                if buf[k] == 0 or left + 1 < buf[k]:
                    buf[k] = (left + 1) & 0xFF
            continue
        if kind != TRANSPORT_KIND:
            continue
        loc = sh.i16(i, M.S_TRIP)
        if loc < 0x48:
            if (f.difficulty >= 1 and g.stars.u8(loc, M.T_COLONIZED) >> p & 1
                    and (f.difficulty >= 2 or f.player(p, 0x28) == 1)):
                for k in range(4, -1, -1):
                    planet = g.stars.i16(loc, 0x4A + 2 * k)
                    if planet == -1:
                        continue
                    c = g.planets.i16(planet, 0)
                    if c == -1 or g.colonies.i8(c, 0) != p or g.colonies.u8(c, 6) != 0:
                        continue
                    ci = c * 7
                    if fd["colony_info"][ci + 5] == 0 and not fd["colony_info"][ci + 6] * 2 > g.colonies.i16(c, 0x130):
                        continue
                    if land_troops(f, c, [i], 1) == 1:
                        break
        if sh.u8(i, M.S_MODE) != M.MODE_FREE:
            tl.append(i)
    while tl:
        ship = tl.pop()
        loc = sh.i16(ship, M.S_TRIP)
        if loc >= 0x48:
            continue
        one = [ship]
        d = s8(buf[at(DST, loc)])
        if d != -1:
            stop, turns = best_stop(f, one, d)
            if stop != -1:
                cover("transport.follow")
                if buf[at(A6, d)] - 1 > turns:
                    if buf[at(A1, d)] - 1 == turns:
                        move(f, one, stop)
                else:
                    move(f, one, stop)
                continue
        best, flag, pick = 0x7FFF, 0, -1
        for s in range(g.num_stars - 1, -1, -1):
            a1, a6 = buf[at(A1, s)], buf[at(A6, s)]
            if a1 == 0 and a6 == 0:
                continue
            if not (a1 >= 11 or buf[at(A1, loc)] < 2 or mark(f, s * 10 + a1 - 1) == 0):
                continue
            if not (a6 >= 11 or buf[at(A6, loc)] < 2 or mark(f, s * 10 + a6 - 1) == 0):
                continue
            stop, t = best_stop(f, one, s)
            if stop == -1:
                continue
            cl, skip = 0, False
            if t < a6 - 1 or t < a1 - 1:
                val, cl = s16(a1 - 1), 1
            else:
                val = t
                if t > a1 - 1 and a6 == 0:
                    skip = True
                elif t >= 10 or mark(f, s * 10 + t) != 0:
                    skip = True
            if not skip and val < s16(best):
                best, flag, pick = val, cl, stop
        if pick != -1:
            cover("transport.search.wait" if flag else "transport.search.go")
            if not flag:
                move(f, one, pick)
            continue
        st = f.g.players.i8(p, 0x59E)
        if st < 0:
            raise IndexError(f"staging star {st} outside the table")
        moved = False
        if mark(f, st * 10 + 9) == 0 and not g.stars.u8(st, 0x2A) >> p & 1 and loc != st:
            trip = f.plan_trip(one, st)
            if trip[M.TR_OK]:
                cover("transport.staging")
                moved = True
                f.set_destination(one, st, trip)
        if moved or mark(f, loc * 10 + 1) == 0:
            continue
        best, pick = 0x7FFF, -1
        for s in range(g.num_stars - 1, -1, -1):
            if mark(f, s * 10 + 9) != 0 or not g.stars.u8(s, M.T_COLONIZED) >> p & 1:
                continue
            trip = f.plan_trip(one, s)
            if not trip[M.TR_OK]:
                continue
            eta = trip[M.TR_ETA]
            if fd["star_info"][s * 0x31 + p * 6 + 6] != 0:
                cover("transport.bonus")
                eta = (eta - 24) & 0xFF        # quirk: a byte, so a bonus of 24 turns wraps for trips below 24
            if eta < best:
                best, pick = eta, s
        if pick != -1:
            cover("transport.colony")
            move(f, one, pick)


# ---- 0xDA485 -------------------------------------------------------------------------------------------------------
def idle_fleets(f: "AF.Fleets") -> None:
    """Warships without a mission (+0x7F not 1, 2, 4, 5, 6, 7) go one by one to the own stars that need them (star
    +0x41 bit of the empire, last turn mark free), the star with the worst ratio of ships there to threat first.
    The staging star's threat grows by the sum of all threats times (war level + 1). See the doc, section 6."""
    g, p, fd = f.g, f.p, f.fd
    sh = g.ships
    slowed = g.event_active(EVENT_SLOW_FLEETS) and f.player(p, 0x8B9) == 0
    index_of = bytearray([0xFF]) * AF.STAR_SLOTS
    entries: list = []                        # [star, ship strength there or on the way (u32)]
    total = 0
    for s in range(g.num_stars - 1, -1, -1):
        if mark(f, s * 10 + 9) == 0 and g.stars.u8(s, 0x41) >> p & 1:
            index_of[s] = len(entries) & 0xFF
            entries.append([s, 0])
            total = (total + fd.u32("star_threat", s * 0x20 + p * 4)) & 0xFFFFFFFF
    st = f.g.players.i8(p, 0x59E)
    if not 0 <= st < AF.STAR_SLOTS:
        raise IndexError(f"staging star {st} outside the table")
    off = st * 0x20 + p * 4
    fd.w32("star_threat", off, fd.u32("star_threat", off) + total * (AN.war_level(g, p) + 1))
    free: list = []
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, M.S_OWNER) != p or s8(sh.u8(i, M.S_MODE)) > 2 or sh.u8(i, M.S_KIND) != 0:
            continue
        if sh.u8(i, M.S_AI_TASK) in (1, 2, 4, 5, 6, 7):
            continue
        if can_order_ship(f, i):
            free.append(i)
            continue
        d = dest_star(g, i)
        if not 0 <= d < AF.STAR_SLOTS:
            raise IndexError(f"destination {d} of ship {i} outside the table")
        k = s8(index_of[d])
        if k != -1:
            cover("idle.enroute")
            entries[k][1] = (entries[k][1] + s16(strength_at(f, i, d))) & 0xFFFFFFFF
    n = len(entries)
    if n == 0:
        return
    if n == 1:
        cover("idle.one")
        dest = entries[0][0]
        for j in range(len(free) - 1, -1, -1):
            ship = free[j]
            special = has_special11(g, ship)
            loc = sh.i16(ship, M.S_TRIP)
            if loc < 0x48:
                _, stop = turns_via(f, loc, dest, special)
            else:
                stop, _ = best_stop(f, [ship], dest)
            if stop == -1:
                continue
            sh.w8(ship, M.S_AI_TASK, MISSION_IDLE)
            trip = f.plan_trip([ship], stop)
            cover("idle.one.order" if trip[M.TR_ETA] <= 1 or not slowed else "idle.one.slowed")
            if trip[M.TR_ETA] <= 1 or not slowed:
                f.set_destination([ship], stop, trip)
        return
    E.shuffle(g, free, len(free))
    while free and n > 0:
        best_k, best_val, best_threat = -1, 0xFFFFFFFF, 1
        for k in range(n - 1, -1, -1):
            val = entries[k][1]
            threat = fd.u32("star_threat", entries[k][0] * 0x20 + p * 4)
            if best_k == -1:
                sel = True
            else:
                r = frac_cmp(val, threat, best_val, best_threat)
                cover(f"idle.cmp{r}")
                sel = r == -1 or (r == 0 and best_threat < threat)
            if sel:
                best_k, best_val, best_threat = k, val, threat
        dest = entries[best_k][0]
        limit = 2 if slowed else 0xFF
        pick, pick_stop = -1, -1
        for j in range(len(free) - 1, -1, -1):
            ship = free[j]
            special = has_special11(g, ship)
            loc = sh.i16(ship, M.S_TRIP)
            if loc == dest:
                cover("idle.there")
                limit, pick_stop, pick = 0, dest, j
            elif loc < 0x48:
                t, stop = turns_via(f, loc, dest, special)
                if t < limit:
                    pick, pick_stop, limit = j, stop, t
            else:
                stop, t = best_stop(f, [ship], dest)
                if t < limit:
                    pick, pick_stop, limit = j, stop, t
        if pick == -1:
            cover("idle.drop")
            # quirk: meant to drop the chosen star, the original copies an entry of the star index table (never read
            # again) and so drops the last entry instead
            n -= 1
            continue
        cover("idle.send")
        ship = free[pick]
        sh.w8(ship, M.S_AI_TASK, MISSION_IDLE)
        move(f, [ship], pick_stop)
        v = s16(strength_at(f, ship, dest))
        entries[best_k][1] = (entries[best_k][1] + v) & 0xFFFFFFFF
        free[pick] = free[-1]
        free.pop()


# ---- 0xDAFD4 -------------------------------------------------------------------------------------------------------
def gather_fleets(f: "AF.Fleets") -> None:
    """Free warships in orbit (mode 0, mission 0 or 3) go to the stars of the extended range that the empire has not
    visited (star +0x33) and where none of its ships is or goes (from difficulty 1 also colonised stars): the ship
    with the fewest turns below 10 where no enemy strength arrives by then (0xD7C04), mission 7. The move order is
    given even when the trip plan fails."""
    g, p, fd = f.g, f.p, f.fd
    sh = g.ships
    occupied = bytearray(AF.STAR_SLOTS)

    def occ(star: int) -> None:
        """Marks a star as taken for gathering."""
        if not 0 <= star < AF.STAR_SLOTS:
            raise IndexError(f"gather mark index {star} outside the table")
        occupied[star] = 1

    cands: list = []
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, M.S_OWNER) != p:
            continue
        mode = sh.u8(i, M.S_MODE)
        loc = sh.i16(i, M.S_TRIP)
        if mode == 0:
            if sh.u8(i, M.S_AI_TASK) in (0, MISSION_IDLE) and sh.u8(i, M.S_KIND) == 0:
                cands.append(i)
            occ(loc)
        elif mode == 1:
            occ(loc - 500)
        elif mode == 2:
            occ(loc - 1000)
    for s in range(g.num_stars - 1, -1, -1):
        if not fd.in_range_ext(s, p) or g.stars.u8(s, M.T_VISITED) >> p & 1 or occupied[s]:
            continue
        if f.difficulty == 0 and g.stars.u8(s, M.T_COLONIZED) != 0:
            continue
        arr = enemy_by_turn(f, s)
        if not cands:
            return
        best_t, best_k = 0xFF, -1
        for k in range(len(cands) - 1, -1, -1):
            ship = cands[k]
            if not has_special11(g, ship) and not fd.in_range(s, p):
                continue
            t = fd.u8("turns", sh.i16(ship, M.S_TRIP) * 0x240 + s * 8 + p)
            if t < best_t and t < 10 and arr[t] == 0:
                best_t, best_k = t, k
        if best_k != -1:
            cover("gather.send")
            ship = cands[best_k]
            cands[best_k] = cands[-1]
            cands.pop()
            trip = f.plan_trip([ship], s)
            sh.w8(ship, M.S_AI_TASK, MISSION_GATHER)
            f.set_destination([ship], s, trip)


# ---- 0xDB8D8 -------------------------------------------------------------------------------------------------------
def monster_target(f: "AF.Fleets", ship: int, marked: bytearray) -> int:
    """0xDB6D2: a colony star near the monster (below 15 parsecs, not its own star, no other monster there or on the
    way): the stars sorted by kind of owner (stars with a colony of an empire with +0x8B9 set last), distance in steps
    of 8 parsecs, the strongest owners first (value from treasury, +0x5EA, +0x5E8, +0x60C), then the distance; one of the first 7 is drawn (each next one replaces the pick with
    chance 1/k). -1 none."""
    g = f.g
    loc = g.ships.i16(ship, M.S_TRIP)
    val: list = [None] * 8
    for i in range(g.num_players - 1, -1, -1):
        pl = g.players
        if pl.u8(i, 0x24) != 0:
            continue
        v = E.int_sqrt(E.int_sqrt(pl.u32(i, 0x32))) + pl.i16(i, 0x5EA)
        v += int(pl.i16(i, 0x5E8) / 4) + pl.i16(i, 0x60C) * 4
        val[i] = v & 0xFFFFFFFF
    # per star: [star, parsecs, owner with +0x8B9 seen, other owner seen, best value of the first kind, of the other]
    rec = [[0, 0, 0, 0, 0, 0] for _ in range(AF.STAR_SLOTS)]
    for c in range(g.num_colonies - 1, -1, -1):
        owner = g.colonies.i8(c, 0)
        if owner == -1:
            continue
        s = g.planets.u8(g.colonies.i16(c, 2), 2)
        if s == loc or marked[s]:
            continue
        if val[owner] is None:
            raise ValueError(f"colony {c} of the dead empire {owner}: the original reads an unset value")
        e = rec[s]
        if g.players.u8(owner, 0x8B9):
            e[2] = 1
            e[4] = max(e[4], val[owner])
        else:
            e[3] = 1
            e[5] = max(e[5], val[owner])
        e[0] = s
        e[1] = M.parsecs_between(g.stars.u16(loc, M.T_X), g.stars.u16(loc, M.T_Y),
                                 g.stars.u16(s, M.T_X), g.stars.u16(s, M.T_Y)) & 0xFF

    def cmp(a: list, b: list) -> int:
        """Sort order of the gathering candidates."""
        r = (a[2] - a[3]) - (b[2] - b[3])
        if r:
            return r
        r = a[1] // 8 - b[1] // 8
        if r:
            return r
        r = s32(b[5] - a[5])
        if r:
            return r
        r = s32(b[4] - a[4])
        if r:
            return r
        return a[1] - b[1]

    items = rec[:g.num_stars]
    AC.wc_qsort(items, cmp, size=12)
    best, k = -1, 0
    for e in items:
        if k >= MONSTER_PICKS:
            break
        if e[1] != 0 and e[1] < MONSTER_REACH:
            k += 1
            cover("monster.candidate")
            if g.rng.rnd(k) == 1:
                best = e[0]
    return best


def monster_design(f: "AF.Fleets") -> bytearray:
    """0x57D14 with variant 1 (the roaming breeder): the design record (0x63 bytes) of a new monster; the name is the
    player's data text (`Fleets.monster_name`)."""
    d = bytearray(0x63)
    name = bytes(f.monster_name)
    end = name.find(b"\0")
    name = (name if end < 0 else name[:end]) + b"\0"
    d[:len(name)] = name[:0x63]
    d[0x11] = d[0x12] = 0
    d[0x15] = 4
    d[0x10] = 3                                   # hull class
    d[0x13] = 6                                   # drive: the best of side 13 (0x56726)
    d[0x16] = 0
    d[0x14] = 1                                   # roaming
    d[0x17 + (0x13 >> 3)] |= 1 << (0x13 & 7)      # special bit 0x13
    d[0x1C], d[0x1D] = 0x2C, 0
    d[0x20], d[0x21], d[0x22], d[0x23] = 0x0F, 0, 0, 0
    d[0x1E] = d[0x1F] = 2
    d[0x5C] = 0x0B
    d[0x60] = (f.pw.rules.t["design.drive"][d[0x13]][13 + d[0x10]] + 8) & 0xFF
    d[0x5E] = d[0x5F] = 0
    d[0x5D] = 0x0D
    return d


def create_ship(f: "AF.Fleets", owner: int, design: bytes, x: int, y: int) -> int:
    """0x100010: a new ship in the first slot with the owner byte 8 that is free (mode 5) or above the ship count;
    -1 when there is none. The record starts as the design, mode 0, owner, built stardate (+0x61), no officer."""
    g = f.g
    sh = g.ships
    for i in range(AF.SHIP_SLOTS):
        if sh.u8(i, M.S_OWNER) == FREE_SLOT_OWNER and (sh.u8(i, M.S_MODE) == M.MODE_FREE or g.num_ships <= i):
            break
    else:
        cover("monster.no_slot")
        return -1
    cover("monster.slot")
    if g.num_ships <= i:
        g.num_ships = i + 1
        f.world.n_ships = g.num_ships
    r = i * AF.REC_SHIP
    sh.data[r:r + AF.REC_SHIP] = bytes(AF.REC_SHIP)
    sh.data[r:r + 0x63] = design[:0x63]
    sh.w8(i, M.S_MODE, 0)
    sh.w8(i, M.S_OWNER, owner)
    sh.w8(i, 0x5D, owner)
    star = M.star_at(f.world, x, y)
    sh.w16(i, M.S_OFFICER, 0xFFFF)
    sh.w16(i, M.S_TRIP, star)
    sh.w16(i, M.S_X, x)
    sh.w16(i, M.S_Y, y)
    sh.w16(i, M.S_BUILT, f.stardate)
    return i


def monster_moves(f: "AF.Fleets") -> None:
    """After all empires: every roaming monster (owner 8 and above, +0x14 set). On the way it marks its destination;
    in orbit a breeder (owner 13) counts +0x61 up and at 30 turns starts it again and, while fewer than 4 breeders
    live, a new one is born at its star (message 0x12); the second breeder at a star and every other roaming monster
    in orbit pick a new target (0xDB6D2) and fly there, or leave the game (message 0x13) when there is none."""
    g = f.g
    sh = g.ships
    seen = bytearray(AF.STAR_SLOTS)
    marked = bytearray(AF.STAR_SLOTS)

    def star_idx(v: int) -> int:
        """Checked star index of a monster."""
        if not 0 <= v < AF.STAR_SLOTS:
            raise IndexError(f"monster star index {v} outside the table")
        return v

    breeders = -1
    i = g.num_ships
    while i > 0:
        i -= 1
        if sh.i8(i, M.S_OWNER) < 8 or sh.u8(i, 0x14) == 0:
            continue
        mode = sh.u8(i, M.S_MODE)
        if mode == 1:
            marked[star_idx(sh.i16(i, M.S_TRIP) - 500)] = 1
            continue
        if mode != 0:
            continue
        retarget = True
        if sh.i8(i, M.S_OWNER) == MONSTER_BREEDER:
            loc = star_idx(sh.i16(i, M.S_TRIP))
            retarget = seen[loc] != 0
            seen[loc] = 1
            marked[loc] = 1
            sh.w16(i, M.S_BUILT, sh.u16(i, M.S_BUILT) + 1)
            if sh.u16(i, M.S_BUILT) == BREED_TURNS:
                cover("monster.breed")
                dest = monster_target(f, i, marked)
                sh.w16(i, M.S_BUILT, 0)
                if dest != -1 and breeders == -1:
                    breeders = 0
                    for j in range(g.num_ships - 1, -1, -1):
                        if (sh.i8(j, M.S_OWNER) == MONSTER_BREEDER and sh.u8(j, 0x14) != 0
                                and s8(sh.u8(j, M.S_MODE)) < 5):
                            breeders += 1
                if breeders < BREED_LIMIT:
                    star = sh.i16(i, M.S_TRIP)
                    new = create_ship(f, MONSTER_BREEDER, monster_design(f), g.stars.i16(star, M.T_X),
                                      g.stars.i16(star, M.T_Y))
                    if new != -1:
                        f.effects.append(("monster_message", MSG_MONSTER_BORN, sh.u8(i, M.S_TRIP)))
                        sh.w16(new, M.S_BUILT, 0)
                    breeders += 1
        if not retarget:
            continue
        dest = monster_target(f, i, marked)
        if dest == -1:
            cover("monster.leave")
            f.effects.append(("monster_message", MSG_MONSTER_LEFT, sh.u8(i, M.S_TRIP)))
            M.remove_ship(f.world, i)
            continue
        cover("monster.move")
        move(f, [i], dest)
