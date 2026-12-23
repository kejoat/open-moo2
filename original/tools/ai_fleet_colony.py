# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Colony ships of the fleet planner (#192; docs/re/ai-fleet-planner.md section 4).

Ported routines (own names, addresses in docs/re/labels.csv), in the original's order and arithmetic:
- `colonisable_planets` (0xD76B8 + the library sort with the comparator 0xD7662): every free planet (colony -1,
  kind 3) at a star of the empire's extended range with its neighbourhood worth, sorted by worth (best last);
- `drop_assigned_planets` (0xD7764): planets claimed by own colony ships on the way that cannot be re-ordered, and
  by own colonies that build an outpost base (a base without a free planet at its star gets the queue head -2);
- `colony_ships` (0xD896F): the colony ship dispatch from the best planet down, with the callees
  `nearest_colony_ship` (0xD7B48), `trip_via_colony` (0xD7923), `threat_at` (0xD7C04), `ship_strength_at`
  (0xD7D53), `escort` (0xD7FF7), `other_ship_to` (0xD87BB), `monster_in_orbit` (0xD892B) and the staging star
  comparator `staging_compare` (0xD8847);
- `can_order` (0xFF6BE): a ship on the way may be re-ordered (inside supply or with the technologies).

Checked by `oracle/check_ai_fleet_colony.py`.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import movement as M  # noqa: E402
from ai_colonies import wc_qsort  # noqa: E402
from ai_fleets import s16, s32, u32  # noqa: E402
from espionage import shuffle  # noqa: E402

NO_TURNS = 0x7FFF               # "no trip" turn count of the colony routines
ESCORT_MISSION = 4              # ship +0x7F of the escorts that go with a colony ship
OUTPOST_ITEM = 0x0B             # the queue item that builds an outpost base
OUTPOST_NONE = 0xFFFE           # queue head left when the outpost base has no free planet at its star

COVER: dict = {}


def cover(name: str) -> None:
    """Counts how often a branch of the model ran."""
    COVER[name] = COVER.get(name, 0) + 1


# ---- small helpers on the tables ------------------------------------------------------------------------------------
def can_order(f: "AF.Fleets", i: int) -> bool:
    """0xFF6BE: the ship may get new orders: in orbit or ordered (mode 0, 2), or on its way (mode 1) when the owner has
    the technology of +0x172, or one of +0x1CB / +0x1C7 and an own colony star (+0x3C) is within 5 parsecs or an own
    star of +0x3B within 2."""
    g = f.g
    owner = g.ships.i8(i, 0x63)
    if owner >= g.num_players:
        return False
    mode = g.ships.u8(i, 0x64)
    if mode in (0, 2):
        return True
    if mode != 1:
        return False
    if g.players.u8(owner, 0x172) == 3:
        return True
    if g.players.u8(owner, 0x1CB) != 3 and g.players.u8(owner, 0x1C7) != 3:
        return False
    bit = (1 << (owner & 31)) & 0xFF
    sx, sy = g.ships.u16(i, 0x67), g.ships.u16(i, 0x69)
    for k in range(g.num_stars - 1, -1, -1):
        d = M.parsecs_between(g.stars.u16(k, 0xF), g.stars.u16(k, 0x11), sx, sy)
        if d > 5:
            continue
        if g.stars.u8(k, 0x3C) & bit:
            return True
        if d <= 2 and g.stars.u8(k, 0x3B) & bit:
            return True
    return False


def live_strength(f: "AF.Fleets", ship: int, foe: int, nebula: bool) -> int:
    """0x5EF09 (nebula, no shields) / 0x5EF17: the strength computed now (low 16 bits, what the callers keep)."""
    if nebula:
        return PW.strength_in_nebula(f.pw, ship, foe) & 0xFFFF
    return PW.strength_vs_ships(f.pw, ship, foe) & 0xFFFF


def planet_star(f: "AF.Fleets", planet: int) -> int:
    """Star of a planet."""
    return f.g.planets.u8(planet, 2)


def colony_star(f: "AF.Fleets", c: int) -> int:
    """Star of a colony."""
    return f.g.planets.u8(f.g.colonies.i16(c, 2), 2)


# ---- 1. the colonisable list ----------------------------------------------------------------------------------------
def colonisable_planets(f: "AF.Fleets") -> None:
    """0xD76B8 and the planner's sort (comparator 0xD7662: worth difference, ascending; the best planet is last)."""
    g, p = f.g, f.p
    rng_ext = f.fd["range_ext"]
    lst = []
    for k in range(f.num_planets - 1, -1, -1):
        if g.planets.i16(k, 0) != -1 or g.planets.u8(k, 4) != 3:
            continue
        if not (rng_ext[g.planets.u8(k, 2)] >> (p & 31)) & 1:
            continue
        off = (p * 0x2D0 + k * 2) & 0xFFFFFFFF
        lst.append([k, f.worth[off] | f.worth[off + 1] << 8])
    wc_qsort(lst, lambda a, b: s32(a[1] - b[1]), size=6)
    f.colonisable = lst


def drop_assigned_planets(f: "AF.Fleets") -> None:
    """0xD7764: drops claimed planets from the list (the last match of each claim, one per ship / colony)."""
    g, p, lst = f.g, f.p, f.colonisable
    if g.players.u8(p, 0x172) != 3:
        for i in range(g.num_ships - 1, -1, -1):
            if g.ships.i8(i, 0x63) != p or g.ships.u8(i, 0x11) != 1 or g.ships.u8(i, 0x64) != 1:
                continue
            if can_order(f, i):
                continue
            dest = (g.ships.u16(i, 0x65) - 500) & 0xFFFF
            for k in range(len(lst) - 1, -1, -1):
                if planet_star(f, lst[k][0]) == dest:
                    cover("drop_ship")
                    del lst[k]
                    break
    if g.players.u8(p, 0x28) == AF.HUMAN:
        return
    for c in range(g.num_colonies - 1, -1, -1):
        if g.colonies.i8(c, 0) != p or g.colonies.u16(c, 0x115) != OUTPOST_ITEM:
            continue
        star = colony_star(f, c)
        found = False
        for k in range(len(lst) - 1, -1, -1):
            if planet_star(f, lst[k][0]) == star:
                del lst[k]
                found = True
                break
        if not found:
            cover("outpost_none")
            g.colonies.w16(c, 0x115, OUTPOST_NONE)
        else:
            cover("drop_outpost")


# ---- 2. colony ship callees -----------------------------------------------------------------------------------------
def monster_in_orbit(f: "AF.Fleets", star: int) -> bool:
    """0xD892B: a monster (owner 8 and above) sits in orbit (mode 0) of the star."""
    sh = f.g.ships
    for i in range(f.g.num_ships - 1, -1, -1):
        if sh.i8(i, 0x63) >= 8 and sh.i16(i, 0x65) == star and sh.u8(i, 0x64) == 0:
            return True
    return False


def other_ship_to(f: "AF.Fleets", others: list, star: int) -> int:
    """0xD87BB: index (in `others`) of a colony ship in orbit of the star (the last one at once), else of the one on
    its way there (500 / 1000 + star) with the fewest turns left; -1 none."""
    sh = f.g.ships
    best, res = NO_TURNS, -1
    for k in range(len(others) - 1, -1, -1):
        i = others[k]
        loc = sh.i16(i, 0x65)
        if (loc & 0xFFFF) == (star & 0xFFFF):
            return k
        if loc - 500 == star or loc - 1000 == star:
            eta = sh.u8(i, 0x6D)
            if eta < best:
                best, res = eta, k
    return res


def trip_via_colony(f: "AF.Fleets", ships: list, dest: int) -> tuple[int, int]:
    """0xD7923: (star, turns) of the trip of the group: the destination itself when the direct trip works, else the
    own colony star with the shortest trip there plus the trip on from it (the group is put at that star for the second
    plan and then back at the first ship's place: every ship gets the first ship's place, a quirk)."""
    g, p = f.g, f.p
    sh = g.ships
    s0 = ships[0]
    loc0, x0, y0 = sh.u16(s0, 0x65), sh.u16(s0, 0x67), sh.u16(s0, 0x69)
    tr = f.plan_trip(ships, dest)
    if tr[5]:
        return dest, tr[4]
    best, best_star = NO_TURNS, -1
    for c in range(g.num_colonies - 1, -1, -1):
        if g.colonies.i8(c, 0) != p:
            continue
        s = colony_star(f, c)
        if s == loc0 or s == (dest & 0xFFFF):
            continue
        tr = f.plan_trip(ships, s)
        if not tr[5] or tr[4] >= best:
            continue
        first = tr[4]
        for i in ships:
            sh.w16(i, 0x65, s)
            sh.w16(i, 0x67, g.stars.u16(s, 0xF))
            sh.w16(i, 0x69, g.stars.u16(s, 0x11))
        tr = f.plan_trip(ships, dest)
        for i in reversed(ships):
            sh.w16(i, 0x65, loc0)
            sh.w16(i, 0x67, x0)
            sh.w16(i, 0x69, y0)
        if tr[5]:
            tot = s16(first + tr[4])
            if tot < best:
                best, best_star = tot, s
    if best_star != -1 and best < NO_TURNS:
        cover("via_colony")
        return best_star, best
    return -1, NO_TURNS


def nearest_colony_ship(f: "AF.Fleets", own: list, star: int) -> None:
    """0xD7B48: the own colony ship with the shortest trip (`trip_via_colony`) goes; it leaves the list."""
    best, best_k, best_dest = NO_TURNS, -1, -1
    for k in range(len(own) - 1, -1, -1):
        s, t = trip_via_colony(f, [own[k]], star)
        if s != -1 and t < best:
            best, best_k, best_dest = t, k, s
    if best_k == -1:
        cover("nearest_none")
        return
    cover("nearest_sent")
    ships = [own[best_k]]
    tr = f.plan_trip(ships, best_dest)
    f.set_destination(ships, best_dest, tr)
    own[best_k] = own[-1]
    own.pop()


def threat_at(f: "AF.Fleets", star: int) -> tuple[list, list]:
    """0xD7C04: per turn 0..9 the strength against the empire of every other side's ship in orbit (turn 0) or arriving
    at the star (by its turns left), and the running sum."""
    g, p, fd = f.g, f.p, f.fd
    neb = g.stars.u8(star, 0x6F) != 0
    tmp = [0] * 10
    sh = g.ships
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, 0x63) == p or sh.i8(i, 0x64) >= 3:
            continue
        loc = sh.i16(i, 0x65)
        if (loc & 0xFFFF) == (star & 0xFFFF):
            tmp[0] = u32(tmp[0] + fd.strength(i, p, neb))
        elif loc == star + 500 or loc == star + 1000:
            eta = sh.u8(i, 0x6D)
            if eta < 10:
                tmp[eta] = u32(tmp[eta] + fd.strength(i, p, neb))
    cum = [tmp[0]] + [0] * 9
    for t in range(1, 10):
        cum[t] = u32(cum[t - 1] + tmp[t])
    return tmp, cum


def ship_strength_at(f: "AF.Fleets", ship: int, star: int) -> int:
    """0xD7D53: what an own ship is worth at the star: against a monster in orbit the smaller of its strength now and
    the weakest rival there, else the rounded-up mean of the weakest and the average strength against the rivals whose
    extended range holds the star (normal range or human), else against the met empires (info +0xE + foe, count +0xC),
    else the hull class + 1. 32 bits; the callers keep the low 16 bits signed."""
    g, p, fd = f.g, f.p, f.fd
    neb = g.stars.u8(star, 0x6F) != 0
    ext, rng = fd["range_ext"][star], fd["range"][star]
    min1, sum1, cnt1, min2, sum2 = 0xFFFFFFFF, 0, 0, 0xFFFFFFFF, 0
    for q in range(g.num_players - 1, -1, -1):
        if q == p:
            continue
        if (ext >> q) & 1 and ((rng >> q) & 1 or g.players.u8(q, 0x28) == AF.HUMAN):
            v = fd.strength(ship, q, neb)
            cnt1 += 1
            sum1 = u32(sum1 + v)
            min1 = min(min1, v)
        if fd.u8("info", p * 0x3A + 0xE + q):
            v = fd.strength(ship, q, neb)
            sum2 = u32(sum2 + v)
            min2 = min(min2, v)
    mon = f.monster_at[star]
    if mon:
        cover("strength_monster")
        return min(min1, live_strength(f, ship, mon, neb))
    if cnt1 > 0:
        return u32(u32((min1 + 2) * cnt1) + sum1 - 1) // u32(2 * cnt1)
    c = fd.info16(p, 0xC)
    if c > 0:
        cover("strength_met")
        return u32(u32((min2 + 2) * c) + sum2 - 1) // u32(2 * c)
    cover("strength_hull")
    return g.ships.u8(ship, 0x10) + 1


def same_place(f: "AF.Fleets", a: int, b: int) -> bool:
    """Whether two ships are at one place with the same state."""
    sh = f.g.ships
    return (sh.u16(a, 0x65) == sh.u16(b, 0x65) and sh.i8(a, 0x64) < 3 and sh.u16(a, 0x67) == sh.u16(b, 0x67)
            and sh.u16(a, 0x69) == sh.u16(b, 0x69))


def escort(f: "AF.Fleets", own: list, star: int, eta_limit: int) -> bool:
    """0xD7FF7: sends the own colony ship that reaches the star soonest and safely, with escorts: (0) one already on
    its way there with the own ships flying with it strong enough, (1) one in flight that turns there via
    `trip_via_colony` with the ships flying with it (all get mission 4), (2) one in orbit with ships of the fleet at
    its star added one by one (mission 4). Strong enough = more than the arrivals counted up to two turns after it,
    not below the arrivals of every later turn, and (orbit) not below both the rivals' reach and the fleet's strength.
    `eta_limit` = turns of another side's colony ship to the star (0x7FFF none). Returns whether one was sent."""
    g, p, fd = f.g, f.p, f.fd
    sh = g.ships
    tmp, threat = threat_at(f, star)
    foe_reach = [0] * 10
    for q in range(g.num_players - 1, -1, -1):
        if q == p:
            continue
        t = g.players.u8(p, 0x627 + q)
        if 1 <= t <= 3 and g.players.u8(q, 0x28) != AF.HUMAN:
            continue
        for turn in range(9, -1, -1):
            foe_reach[turn] = u32(foe_reach[turn] + fd.reach(star, q, p, turn))
    best_eta, best_k, kind, best_dest, esc, cnt_at = NO_TURNS, -1, 0xFF, -1, -1, -1
    n_list = fd.ship_list_count
    k = len(own)
    while k > 0:
        k -= 1
        cs = own[k]
        cnt1 = 0
        loc = sh.i16(cs, 0x65)
        if loc < 72:
            s = loc
            fidx = fd.fleet(p, s)
            if fidx == -1:
                continue
            sum_a = sum_b = 0
            need = eta_limit < 10 or threat[9] > 0
            i = fidx
            while s16(i) < s16(n_list):
                j = fd.ship_at(i)
                if sh.i8(j, 0x63) != p or sh.u16(j, 0x65) != (s & 0xFFFF):
                    break
                sum_b = s32(sum_b + s16(ship_strength_at(f, j, star)))
                cnt1 += 1
                i += 1
            group = [cs]
            idx = fidx
            while True:
                if not s16(n_list) > s16(idx):
                    break
                j = fd.ship_at(idx)
                if sh.i8(j, 0x63) != p or sh.u16(j, 0x65) != (s & 0xFFFF):
                    break
                sum_a = s32(sum_a + s16(ship_strength_at(f, j, star)))
                idx += 1
                group.append(j)
                os_, ot = trip_via_colony(f, group, star)
                if os_ == -1 or ot > eta_limit:
                    break
                if not need and s32(2 * sum_a) < sum_b:
                    continue
                if ot >= 10 or ot >= best_eta:
                    break
                t = min(ot + 2, 9)
                if not threat[t] >= u32(sum_a):
                    ok = not (u32(sum_a) < foe_reach[ot] and sum_a < sum_b)
                    u = ot + 1
                    while u < 10 and ok:
                        if u32(sum_a) < tmp[u]:
                            ok = False
                        else:
                            u += 1
                    if ok:
                        cover("escort_orbit_ok")
                        best_eta, best_k, best_dest, esc, kind, cnt_at = ot, k, os_, len(group) - 1, 2, cnt1
                if not need and not s32(2 * sum_a) < sum_b:
                    break
        else:
            sum_t = 0
            group = [cs]
            for j in range(g.num_ships - 1, -1, -1):
                if sh.i8(j, 0x63) == p and same_place(f, j, cs):
                    sum_t = s32(sum_t + s16(ship_strength_at(f, j, star)))
                    group.append(j)
            if loc - 500 == star:
                eta = sh.u8(cs, 0x6D)
                if eta >= 10 or eta > eta_limit or eta >= best_eta or threat[eta] >= u32(sum_t):
                    continue
                ok, u = True, eta + 1
                while u < 10 and ok:
                    if u32(sum_t) > tmp[u]:
                        u += 1
                    else:
                        ok = False
                if ok:
                    cover("escort_enroute_ok")
                    best_eta, best_k, kind, best_dest = eta, k, 0, star
                    esc = cnt_at = len(group) - 1
            else:
                os_, ot = trip_via_colony(f, group, star)
                if os_ == -1 or ot >= 10 or ot > eta_limit or ot >= best_eta or threat[ot] >= u32(sum_t):
                    continue
                ok, u = True, ot + 1
                while u < 10 and ok:
                    if u32(sum_t) > tmp[u]:
                        u += 1
                    else:
                        ok = False
                if ok:
                    cover("escort_flight_ok")
                    best_eta, best_k, best_dest, kind = ot, k, os_, 1
                    esc = cnt_at = len(group) - 1
    if best_k == -1:
        cover("escort_none")
        return False
    cs = own[best_k]
    group = [cs]
    if kind == 1:
        for j in range(g.num_ships - 1, -1, -1):
            if sh.i8(j, 0x63) == p and same_place(f, j, cs):
                sh.w8(j, 0x7F, ESCORT_MISSION)
                group.append(j)
    elif kind == 2:
        s = sh.i16(cs, 0x65)
        fidx = fd.fleet(p, s)
        for jj in range(esc):
            j = fd.ship_at(fidx + jj)
            sh.w8(j, 0x7F, ESCORT_MISSION)
            group.append(j)
        if esc < cnt_at:
            fd.set_fleet(p, s, s16(fidx + esc))
        else:
            fd.set_fleet(p, s, -1)
    if kind != 0:
        tr = f.plan_trip(group, best_dest)
        f.set_destination(group, best_dest, tr)
    cover(f"escort_kind{kind}")
    own[best_k] = own[-1]
    own.pop()
    return True


def staging_compare(f: "AF.Fleets", a: int, b: int) -> int:
    """0xD8847: staging stars by the smallest turn-0 reach of the rivals whose normal range holds star `a` (no rival:
    0), ascending; the same rivals are read for `b`."""
    g, p, fd = f.g, f.p, f.fd
    ma = mb = 0xFFFFFFFF
    for q in range(g.num_players - 1, -1, -1):
        if q == p:
            continue
        if not (fd["range"][a] >> q) & 1:
            continue
        ma = min(ma, fd.reach(a, p, q, 0))
        mb = min(mb, fd.reach(b, p, q, 0))
    ma = 0 if ma == 0xFFFFFFFF else ma
    mb = 0 if mb == 0xFFFFFFFF else mb
    return -1 if ma < mb else 1 if mb < ma else 0


# ---- 3. the dispatch ------------------------------------------------------------------------------------------------
def colony_ships(f: "AF.Fleets") -> None:
    """0xD896F: own colony ships that may get orders go to the colonisable planets from the best down (a star no rival
    reaches and not yet claimed (star info +6): the nearest ship, at difficulty 2+, at 1 for personality 2, or inside
    the normal range; a star with a monster or reached by a rival: `escort`; another side's colony ship already on
    its way there leaves the list when no own ship was sent); the rest go to staging stars (star +0x41, not colonised)
    in random order, the one with the largest rival reach first."""
    g, p, fd = f.g, f.p, f.fd
    sh = g.ships
    own, others = [], []
    for i in range(g.num_ships - 1, -1, -1):
        if sh.u8(i, 0x11) != 1:
            continue
        if sh.i8(i, 0x63) == p and can_order(f, i):
            own.append(i)
            continue
        if sh.i8(i, 0x64) < 3:
            others.insert(0, i)
    lst = f.colonisable
    while lst and own:
        star = planet_star(f, lst[-1][0])
        alone = (fd["range_ext"][star] & ~(1 << p)) == 0 and fd.u8("star_info", star * 0x31 + 6 + p * 6) == 0
        if alone and not monster_in_orbit(f, star):
            if (f.difficulty >= 2 or (f.difficulty >= 1 and g.players.u8(p, 0x28) == 2)
                    or (fd["range"][star] >> p) & 1):
                cover("send_nearest")
                nearest_colony_ship(f, own, star)
            else:
                cover("send_none")
        else:
            k = other_ship_to(f, others, star)
            eta = NO_TURNS if k == -1 else sh.u8(others[k], 0x6D)
            if not escort(f, own, star, eta) and k != -1:
                cover("drop_other")
                others[k] = others[0]
                del others[0]
        lst.pop()
    if not own:
        return
    cand = []
    for s in range(g.num_stars - 1, -1, -1):
        if (g.stars.u8(s, 0x41) >> p) & 1 and not (g.stars.u8(s, 0x2A) >> p) & 1:
            cand.append(s)
    m = len(own)
    while m > 0:
        shuffle(f.rng, cand)
        m -= 1
        wc_qsort(cand, lambda a, b: staging_compare(f, a, b), size=1)
        for i in range(len(cand) - 1, -1, -1):
            ships = [own[m]]
            tr = f.plan_trip(ships, cand[i])
            if tr[5]:
                cover("staging_sent")
                f.set_destination(ships, cand[i], tr)
                cand[i] = cand[-1]
                cand.pop()
                break
