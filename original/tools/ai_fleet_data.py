# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""The AI data pass tables the fleet planner reads (turn step 5, the rest of 0xD3D34; #192, docs/re/ai-fleet-planner.md
section 2) and the composition of the whole data pass.

`data_pass(f)` runs the whole pass on the model state: the parts ported before (`ai_data.compute`: colony records,
star counters, empire info, ships en route, star ranges, surrender step, arrival mask clearing) and then `data_tables`,
the rest in the original's order:

1. strength loop over the ships (last first, modes 0..2): per living foe the strength against ships, in a nebula and
   the bomb strengths, the strength sums in the empire info (+0x1A + 4 foe), the strength at the ship's star by the
   turns it still needs (`at_star`), the star sighting table (`visible`);
2. the players' strength sums (+0x5EC + 4 foe), the cumulation of `at_star` over the turn slots;
3. the travel turn table (`turns`, ai_travel), the cache of turns_with_stop cleared, `ship_turns` (ships on the way:
   turns to their destination and, when they may still be ordered, the trip eta to every star of the owner's extended
   range);
4. the base and neighbourhood planet worth (ai_worth, ai_data), the empire ratings (ai_tech, 100 rnd(2) draws and
   the best free planet search);
5. the warship list (owner, mode < 3, not on mission 4) with the refit gains of the ships in orbit, the refit lists
   sorted per empire, the list sorted by owner and place, the first list index per empire and star (`fleet`);
6. `reach`: per listed ship, foe and star of the foe's extended range the strength from the turn it can be there;
7. `colony_worth`, then per colonised star and empire the star value and threat, then the stage weights (ai_stage).

Quirks kept: the info sums of monster ships (owner 8 and above) land behind the info table in the original (in the
star table that is cleared later); a ship whose place gives no star (mode 2 away from a star, negative modes) indexes
star -1 (before the tables) - the model skips those star-indexed writes. Order: `ai_data.compute` runs first; none of
its parts reads what the strength loop or the travel tables write and vice versa, so the result equals the original's
interleaved order.
"""
from __future__ import annotations

import struct
import sys
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_colonies as AC  # noqa: E402
import ai_data as D  # noqa: E402
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import ai_stage as ST  # noqa: E402
import ai_tech as T  # noqa: E402
import ai_travel as V  # noqa: E402
import ai_worth as W  # noqa: E402
import movement as M  # noqa: E402
from ai_fleets import s8, s16, s32, u32  # noqa: E402

HUMAN = 100
P_ALIVE, P_KIND, P_NO_SIGHTING, P_POWER, P_TREATY, P_LANES = 0x24, 0x28, 0x8BB, 0x5EC, 0x627, 0x172
S_NEBULA = 0x6F
SH_SPECIALS, SH_DAMAGED = 0x17, 0x76
STEALTH_SPECIALS = (0x1F, 6, 0x17)       # cloaking / stealth specials that hide a ship from the sighting table
SPECIAL_ANY_STOP = 0xB                   # the ship special that lets reach use the any-star answer of turns_with_stop
REFIT_REC, REFIT_BLOCK = 6, 0xBBA
FLEET_ROW = 0x92                         # 73 s16 per empire: stars 0..71 and "elsewhere" (index num_stars)


def bit(b: bytes | bytearray, base: int, n: int) -> int:
    """0x1276F0: bit n of the bit field at `base`."""
    return b[base + (n >> 3)] >> (n & 7) & 1


def ship_has_working_special(g, i: int, sp: int) -> bool:
    """0x5D393: the ship's design has the special and it is not damaged."""
    o = i * AF.REC_SHIP
    return bool(bit(g.ships.data, o + SH_SPECIALS, sp)) and not bit(g.ships.data, o + SH_DAMAGED, sp)


def ship_hidden(g, i: int) -> bool:
    """0x5D3DB: one of the three hiding specials works."""
    return any(ship_has_working_special(g, i, sp) for sp in STEALTH_SPECIALS)


def can_order_ship(g, num_stars: int, i: int) -> bool:
    """0xFF6BE: the ship may still get orders (modes 0 and 2; mode 1 with the lane technology or near a supply star)."""
    sh, pl, st = g.ships, g.players, g.stars
    owner = sh.i8(i, 0x63)
    if owner >= g.num_players:
        return False
    mode = sh.u8(i, 0x64)
    if mode in (0, 2):
        return True
    if mode != 1:
        return False
    if pl.u8(owner, P_LANES) == 3:
        return True
    if pl.u8(owner, 0x1CB) != 3 and pl.u8(owner, 0x1C7) != 3:
        return False
    mask = (1 << (owner & 31)) & 0xFF
    for k in range(num_stars - 1, -1, -1):
        d = D.parsecs_xy(st.i16(k, 0xF), st.i16(k, 0x11), sh.i16(i, 0x67), sh.i16(i, 0x69))
        if d > 5:
            continue
        if st.u8(k, 0x3C) & mask or (d <= 2 and st.u8(k, 0x3B) & mask):
            return True
    return False


def best_free_planet(g, worth: bytes, range_ext: bytes, num_stars: int, num_planets: int, p: int) -> int:
    """0xD8C79: the best uncolonised planet of kind 3 in p's extended range (worth after the neighbourhood correction)
    that no colony ship on its way (0xD7764: owner p, +0x11 == 1, mode 1, no longer orderable) or outpost base in a
    queue already takes; an outpost base queued at a star without a free planet is reset to "nothing" (0xFFFE)."""
    pln, col, sh = g.planets, g.colonies, g.ships
    lst = []
    for k in range(num_planets - 1, -1, -1):                       # 0xD76B8
        if pln.u16(k, 0) == 0xFFFF and pln.u8(k, 4) == 3 and (range_ext[pln.u8(k, 2)] >> (p & 31)) & 1:
            lst.append((k, struct.unpack_from("<H", worth, p * 0x2D0 + 2 * k)[0]))
    AC.wc_qsort(lst, lambda a, b: s32(a[1] - b[1]), size=6)        # comparator 0xD7662
    if g.players.u8(p, P_LANES) != 3:                              # 0xD7764
        for i in range(g.num_ships - 1, -1, -1):
            if (sh.i8(i, 0x63) == p and sh.u8(i, 0x11) == 1 and sh.u8(i, 0x64) == 1
                    and not can_order_ship(g, num_stars, i)):
                dest = (sh.u16(i, 0x65) - 500) & 0xFFFF
                for k in range(len(lst) - 1, -1, -1):
                    if pln.u8(lst[k][0], 2) == dest:
                        del lst[k]
                        break
    if g.players.u8(p, P_KIND) != HUMAN:
        for c in range(g.num_colonies - 1, -1, -1):
            if col.i8(c, 0) != p or col.u16(c, 0x115) != 0xB:
                continue
            star = pln.u8(col.i16(c, 2), 2)
            for k in range(len(lst) - 1, -1, -1):
                if pln.u8(lst[k][0], 2) == star:
                    del lst[k]
                    break
            else:
                col.w16(c, 0x115, 0xFFFE)
    return lst[-1][0] if lst else -1


def _add32(t: bytearray, off: int, v: int) -> None:
    struct.pack_into("<I", t, off, (struct.unpack_from("<I", t, off)[0] + v) & 0xFFFFFFFF)


def _place(f: "AF.Fleets", i: int, num_stars: int) -> tuple[int, int]:
    """Star and turns of a ship as the strength loop reads them: mode 0 its star, mode 1 the destination and the turns
    left, mode 2 the star at its position (-1 none); a negative mode byte gives star -1 (quirk)."""
    sh = f.g.ships
    m = sh.u8(i, 0x64)
    if m == 0:
        return sh.i16(i, 0x65), 0
    if m == 1:
        return sh.i16(i, 0x65) - 500, sh.u8(i, 0x6D)
    if m == 2:
        return M.star_at(f.world, sh.i16(i, 0x67), sh.i16(i, 0x69)), 0
    return -1, -1


def strength_loop(f: "AF.Fleets", info: bytearray, num_stars: int, stats: dict | None = None) -> None:
    """The ship loop at the start of the pass (the en-route marks it also sets are `ai_data.compute`'s)."""
    g, fd, pw = f.g, f.fd, f.pw
    sh, pl, st = g.ships, g.players, g.stars
    npl = g.num_players
    stats = {} if stats is None else stats
    for name in ("strength", "strength_neb", "bomb", "at_star", "visible"):
        fd.t[name][:] = bytes(len(fd.t[name]))
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, 0x64) >= 3:
            continue
        owner = sh.i8(i, 0x63)
        star, turns = _place(f, i, num_stars)
        if star >= num_stars:
            continue
        ok_star = 0 <= star < AF.STAR_SLOTS
        if not ok_star:
            stats["star -1"] = stats.get("star -1", 0) + 1
        neb = st.u8(star, S_NEBULA) if ok_star else 0
        for foe in range(npl - 1, -1, -1):
            if foe == owner or pl.u8(foe, P_ALIVE) != 0:
                continue
            if sh.u8(i, 0x11) == 0:
                v = PW.strength_vs_ships(pw, i, foe) & 0xFFFF
                fd.w16("strength", i * 16 + foe * 2, v)
                if 0 <= owner < 8:                  # monsters: behind the info table in the original (cleared later)
                    _add32(info, owner * D.INFO_STRIDE + 0x1A + 4 * foe, v)
                fd.w16("strength_neb", i * 16 + foe * 2, PW.strength_in_nebula(pw, i, foe))
                for k, b in enumerate(PW.strength_vs_planetary_shield(pw, i)):
                    fd.w16("bomb", i * 8 + 2 * k, b)
                if 0 <= owner < 8 and turns < 10 and ok_star:
                    s = fd.u16("strength_neb" if neb else "strength", i * 16 + foe * 2)
                    _add32(fd.t["at_star"], star * 0xA00 + owner * 0x140 + foe * 0x28 + turns * 4, s)
                    stats["at_star nebula" if neb else "at_star"] = stats.get("at_star nebula" if neb else "at_star", 0) + 1
            if 0 <= owner < 8 and ok_star:
                if pl.u8(owner, P_NO_SIGHTING) == 0 and fd.t["visible"][star * 8 + owner] == 0:
                    if not ship_hidden(g, i):
                        fd.t["visible"][star * 8 + owner] = 1
                    else:
                        stats["hidden"] = stats.get("hidden", 0) + 1


def power_sums(f: "AF.Fleets") -> None:
    """Player +0x5EC + 4 foe: the strength of the empire's ships against each foe (cleared for every player first)."""
    g, fd = f.g, f.fd
    pl = g.players.data
    for p in range(g.num_players - 1, -1, -1):
        o = p * AF.REC_PLAYER + P_POWER
        pl[o:o + 0x20] = bytes(0x20)
    for i in range(g.num_ships - 1, -1, -1):
        owner = g.ships.i8(i, 0x63)
        if not 0 <= owner < 8:
            continue
        for foe in range(g.num_players - 1, -1, -1):
            _add32(pl, owner * AF.REC_PLAYER + P_POWER + 4 * foe, fd.u16("strength", i * 16 + foe * 2))


def cumulate_at_star(f: "AF.Fleets", num_stars: int) -> None:
    """at_star[s][p][q][t + 1] += at_star[s][p][q][t] for t = 0..8 (strength there within t turns)."""
    t = f.fd.t["at_star"]
    npl = f.g.num_players
    for s in range(num_stars - 1, -1, -1):
        for p in range(npl - 1, -1, -1):
            for q in range(npl - 1, -1, -1):
                base = s * 0xA00 + p * 0x140 + q * 0x28
                for k in range(9):
                    _add32(t, base + 4 * k + 4, struct.unpack_from("<I", t, base + 4 * k)[0])


def ship_turns(f: "AF.Fleets", num_stars: int, range_ext: bytes) -> None:
    """Ships on the way (mode 1): [ship][destination] = turns left; an orderable ship also gets the trip eta to every
    other star of its owner's extended range (0xFF = no trip)."""
    g, fd = f.g, f.fd
    t = fd.t["ship_turns"]
    t[:] = b"\xff" * len(t)
    fd.t["ship_turns2"][:] = b"\xff" * len(fd.t["ship_turns2"])
    sh = g.ships
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, 0x64) >= 5 or sh.u8(i, 0x64) != 1:
            continue
        dest = s16(sh.u16(i, 0x65) - 500)
        if 0 <= i * 0x48 + dest < len(t):           # flat index as in the original
            t[i * 0x48 + dest] = sh.u8(i, 0x6D)
        if not can_order_ship(g, num_stars, i):
            continue
        mask = (1 << (sh.u8(i, 0x63) & 31)) & 0xFF
        for c in range(num_stars - 1, -1, -1):
            if range_ext[c] & mask and c != dest:
                t[i * 0x48 + c] = f.plan_trip([i], c)[4]


def refit_and_ship_list(f: "AF.Fleets", num_stars: int, rules) -> None:
    """The warship list with the refit gains of the ships in orbit, the sorted refit lists, the sorted list and the
    first list index per empire and star."""
    g, fd = f.g, f.fd
    sh = g.ships
    npl = g.num_players
    refit, gain = fd.t["refit_list"], fd.t["refit_gain"]
    refit[:] = bytes(len(refit))
    gain[:] = bytes(len(gain))
    lst: list[int] = []
    for i in range(g.num_ships - 1, -1, -1):
        if sh.u8(i, 0x11) != 0 or sh.i8(i, 0x63) >= npl or sh.i8(i, 0x64) >= 3 or sh.u8(i, 0x7F) == 4:
            continue
        lst.append(i)
        if sh.u8(i, 0x64) != 0:
            continue
        owner = sh.i8(i, 0x63)
        v = u32(T.refit_desirability(rules, bytes(fd.t["tech"]), bytes(g.players.data), g.ships.record(i)))
        struct.pack_into("<I", gain, i * 4, v)
        if owner < 0:                                # (before the table in the original)
            continue
        base = owner * REFIT_BLOCK
        n = struct.unpack_from("<h", refit, base)[0]
        struct.pack_into("<I", refit, base + n * REFIT_REC + 4, v)
        if v != 0:
            struct.pack_into("<H", refit, base + n * REFIT_REC + 2, i)
            struct.pack_into("<h", refit, base + 0, n + 1)
    for p in range(npl - 1, -1, -1):                 # comparator 0xD356F: ascending gain
        base = p * REFIT_BLOCK
        n = struct.unpack_from("<h", refit, base)[0]
        recs = [struct.unpack_from("<HI", refit, base + 2 + REFIT_REC * k) for k in range(n)]
        AC.wc_qsort(recs, lambda a, b: s32(a[1] - b[1]), size=REFIT_REC)
        for k, (ship, v) in enumerate(recs):
            struct.pack_into("<HI", refit, base + 2 + REFIT_REC * k, ship, v)
    fd.t["fleet"][:] = b"\xff" * len(fd.t["fleet"])
    AC.wc_qsort(lst, lambda a, b: cmp_ships(g, a, b), size=2)
    fd.t["ship_list"][:] = bytes(len(fd.t["ship_list"]))
    for k, i in enumerate(lst):
        struct.pack_into("<h", fd.t["ship_list"], 2 * k, i)
    fd.ship_list_count = len(lst)
    fl = fd.t["fleet"]
    for k, i in enumerate(lst):
        loc = sh.i16(i, 0x65)
        off = sh.i8(i, 0x63) * FLEET_ROW + 2 * (loc if loc < 0x48 else num_stars)
        if 0 <= off < len(fl) - 1 and struct.unpack_from("<h", fl, off)[0] == -1:
            struct.pack_into("<h", fl, off, k)


def cmp_ships(g, a: int, b: int) -> int:
    """0xD3318: by owner, then stars before places away from stars (star number ascending), then x, then y."""
    sh = g.ships
    oa, ob = sh.i8(a, 0x63), sh.i8(b, 0x63)
    if oa != ob:
        return -1 if oa < ob else 1
    la, lb = sh.i16(a, 0x65), sh.i16(b, 0x65)
    if la < lb and la < 0x48:
        return -1
    if lb < la and lb < 0x48:
        return 1
    if la < 0x48 and lb < 0x48:
        return 0
    for off in (0x67, 0x69):
        va, vb = sh.i16(a, off), sh.i16(b, off)
        if va != vb:
            return -1 if va < vb else 1
    return 0


def reach_table(f: "AF.Fleets", num_stars: int, turns: bytes, cache: bytearray, range_ext: bytes, rng: bytes,
                stats: dict | None = None) -> None:
    """reach[star][owner][foe][t] += strength of a listed ship against `foe` for every turn slot t from the turns it
    needs to that star (turns left + turns_with_stop) to 9; stars of the foe's extended range and the ship's own."""
    g, fd = f.g, f.fd
    sh, st = g.ships, g.stars
    r = fd.t["reach"]
    r[:] = bytes(len(r))
    stats = {} if stats is None else stats
    for k in range(fd.ship_list_count - 1, -1, -1):
        i = fd.ship_at(k)
        any_star = bool(bit(sh.data, i * AF.REC_SHIP + SH_SPECIALS, SPECIAL_ANY_STOP))
        loc, owner = sh.i16(i, 0x65), sh.i8(i, 0x63)
        if sh.u8(i, 0x64) == 10 or loc < num_stars:
            star, left = loc, 0
        elif loc >= 1000:
            star, left = M.star_at(f.world, sh.i16(i, 0x67), sh.i16(i, 0x69)), 0
        else:
            star, left = loc - 500, sh.u8(i, 0x6D)
        if not 0 <= star < AF.STAR_SLOTS or owner < 0:
            stats["reach star -1"] = stats.get("reach star -1", 0) + 1
            continue
        neb = st.u8(star, S_NEBULA)
        for foe in range(g.num_players - 1, -1, -1):
            if foe == owner:
                continue
            v = fd.strength(i, foe, bool(neb))
            for s in range(num_stars - 1, -1, -1):
                if not ((range_ext[s] >> foe) & 1 or s == star):
                    continue
                tt, _ = V.turns_with_stop(f.world, turns, cache, range_ext, rng, num_stars, owner, star, s, False,
                                          any_star)
                total = left + s16(tt)
                if total < 10:
                    stats["reach adds"] = stats.get("reach adds", 0) + 1
                for slot in range(total, 10):
                    _add32(r, s * 0xA00 + owner * 0x140 + foe * 0x28 + slot * 4, v)


def colony_worth(f: "AF.Fleets", base: bytes, num_planets: int) -> None:
    """[planet][owner] = the base worth of a colonised planet to its owner."""
    g = f.g
    t = f.fd.t["colony_worth"]
    t[:] = bytes(len(t))
    for k in range(num_planets - 1, -1, -1):
        c = g.planets.i16(k, 0)
        if c == -1:
            continue
        o = g.colonies.i8(c, 0)
        if o < 0:                                     # (row k - 1 / before the base table in the original)
            continue
        t[k * 16 + o * 2:k * 16 + o * 2 + 2] = base[o * 0x2D0 + 2 * k:o * 0x2D0 + 2 * k + 2]


def star_value_and_threat(f: "AF.Fleets", num_stars: int, num_planets: int, turns: bytes, cache: bytearray,
                          range_ext: bytes, rng: bytes, info: bytes, stats: dict | None = None) -> None:
    """Per colonised star and empire with a colony there: value = best own colony worth at the star + worth of the
    empire's colonies within 2 turns / 16; threat = (the hostile empires' strength at stars within their turn limit,
    each divided by turns + 1, + 7) / 8 x (value + 7) / 8. Hostile = the humans while the empire is at war with
    someone, every other empire while it is at war with none."""
    g, fd = f.g, f.fd
    st, pln, col, pl = g.stars, g.planets, g.colonies, g.players
    npl = g.num_players
    sv, sthr = fd.t["star_value"], fd.t["star_threat"]
    sv[:] = bytes(len(sv))
    sthr[:] = bytes(len(sthr))
    stats = {} if stats is None else stats
    best_pl = [[-1] * 8 for _ in range(AF.STAR_SLOTS)]
    best_w = [[0] * 8 for _ in range(AF.STAR_SLOTS)]
    hostile = [[0] * 8 for _ in range(8)]
    for p in range(npl - 1, -1, -1):
        war = False
        for q in range(npl - 1, -1, -1):
            if pl.u8(q, P_KIND) == HUMAN:
                hostile[p][q] = 1
            if 4 <= pl.u8(p, P_TREATY + q) <= 6:
                war = True
        if not war:
            hostile[p] = [1] * 8
        hostile[p][p] = 0
        stats["at war" if war else "at peace"] = stats.get("at war" if war else "at peace", 0) + 1

    def cw(planet: int, e: int) -> int:
        return fd.u16("colony_worth", planet * 16 + e * 2)

    def info6(e: int) -> int:
        return struct.unpack_from("<h", info, e * D.INFO_STRIDE + 6)[0]

    for s in range(num_stars - 1, -1, -1):
        if st.u8(s, 0x38) == 0:
            continue
        for k in range(4, -1, -1):
            planet = st.i16(s, 0x4A + 2 * k)
            if planet == -1 or pln.i16(planet, 0) == -1:
                continue
            o = col.i8(pln.i16(planet, 0), 0)
            if o < 0:
                continue
            if best_w[s][o] < cw(planet, o):
                best_pl[s][o] = planet
                best_w[s][o] = s16(cw(planet, o))
        for e in range(npl - 1, -1, -1):
            bp = best_pl[s][e]
            if bp == -1:
                continue
            threat = own = 0
            for q in range(npl - 1, -1, -1):
                if not hostile[e][q]:
                    continue
                limit = 8
                if info6(q) * 5 < info6(e):
                    limit = 1 if info6(q) == 1 else 4
                stats[f"threat limit {limit}"] = stats.get(f"threat limit {limit}", 0) + 1
                for t in range(num_stars - 1, -1, -1):
                    r = fd.reach(t, q, e, 0)
                    if r == 0:
                        continue
                    tt = s16(V.turns_with_stop(f.world, turns, cache, range_ext, rng, num_stars, q, t, s, False,
                                               True)[0])
                    if tt < limit:
                        threat = u32(threat + r // (tt + 1))
                        stats["threat terms"] = stats.get("threat terms", 0) + 1
            for k in range(num_planets - 1, -1, -1):
                if k == bp:
                    continue
                tt = s16(V.turns_with_stop(f.world, turns, cache, range_ext, rng, num_stars, e, s, pln.u8(k, 2),
                                           False, False)[0])
                if tt <= 2:
                    own = u32(own + cw(k, e))
            value = u32((own >> 4) + best_w[s][e])
            struct.pack_into("<I", sv, s * 0x20 + e * 4, value)
            threat = u32(threat + 7) >> 3
            struct.pack_into("<I", sthr, s * 0x20 + e * 4, u32(threat * (u32(value + 7) >> 3)))


def data_tables(f: "AF.Fleets", a: "D.AiDataTables", num_stars: int | None = None, ground_rules=None,
                stats: dict | None = None) -> None:
    """Fill f.fd (and the player power sums, the planet worths, the stage marks) after `ai_data.compute` (`a`)."""
    import combat_rules
    g, fd = f.g, f.fd
    ns = g.num_stars if num_stars is None else num_stars
    stats = {} if stats is None else stats
    rules = f.pw.rules
    info = a.player_info
    strength_loop(f, info, ns, stats)
    power_sums(f)
    cumulate_at_star(f, ns)
    range_ext, rng = bytes(a.star_range_ext), bytes(a.star_range)
    fd.t["turns"][:] = V.fill_turn_table(f.world, range_ext, ns, g.num_players)
    cache = fd.t["stop_cache"]
    cache[:] = b"\xff" * len(cache)
    ship_turns(f, ns, range_ext)
    base = W.base_planet_values(g, a, range_ext, f.difficulty, f.num_planets)
    f.base_worth = bytes(base)
    f.worth = bytes(D.neighbourhood_planet_worth(g, base, f.num_planets))
    ground = combat_rules.read_rules()[1] if ground_rules is None else ground_rules

    def best(p: int) -> int:
        """Best free planet for the empire, counting the calls."""
        stats["best planet calls"] = stats.get("best planet calls", 0) + 1
        return best_free_planet(g, f.worth, range_ext, ns, f.num_planets, p)
    fd.t["tech"][:] = T.compute_empire_ratings(rules, ground, bytes(g.players.data), g.num_players, f.difficulty,
                                               f.rng, best)
    refit_and_ship_list(f, ns, rules)
    turns = bytes(fd.t["turns"])
    reach_table(f, ns, turns, cache, range_ext, rng, stats)
    colony_worth(f, base, f.num_planets)
    star_value_and_threat(f, ns, f.num_planets, turns, cache, range_ext, rng, bytes(info), stats)
    for p in range(g.num_players - 1, -1, -1):
        ST.defensive_stage_points(g, p, fd.t["star_threat"], bytes(fd.t["star_value"]), turns, rng)
    for name, src in (("colony_info", a.colony_info), ("info", info), ("star_info", a.star_info),
                      ("range", a.star_range), ("range_ext", a.star_range_ext), ("enroute", a.enroute_ships),
                      ("enroute_human", a.enroute_human)):
        fd.t[name][:] = bytes(src)


def data_pass(f: "AF.Fleets", num_stars: int | None = None,
              may_surrender: Callable[[int, int, int], bool] | None = None, ground_rules=None,
              stats: dict | None = None) -> "D.AiDataTables":
    """The whole AI data pass (0xD3D34) on the model state. `may_surrender` defaults to the surrender test and hand-over
    of the original (`ai_data.may_surrender_star` / `surrender_star`)."""
    g = f.g
    ns = g.num_stars if num_stars is None else num_stars
    if may_surrender is None:
        def may_surrender(s: int, p: int, other: int) -> bool:
            return D.may_surrender_star(g, s, p, other)
    a = D.compute(g, ns, may_surrender=may_surrender)
    data_tables(f, a, ns, ground_rules, stats)
    return a
