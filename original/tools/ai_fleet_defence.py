# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Defence moves of the fleet planner (0xD9F85 and its callees, #192; docs/re/ai-fleet-planner.md section 5).

`defence` (0xD9F85) collects the empire's threatened stars: per own colonised star a record of the empires whose ships
arrive within the ten turns of the en-route table (seen: en route already at turn 0 or visible there) with the
cumulated threat per turn, plus the monsters in orbit of or flying to own colonised stars (seven monster classes).
`assign_defenders` (0xD9A7E) then drops the stars the empire cannot hold (`drop_hopeless`, 0xD983F; they get all ten
star marks), gives every movable warship (`defenders`, 0xD99D8) the threatened star it reaches first (ties: the star
whose assigned strength covers the smaller share of its threat, `compare_ratios` 0xFEB70), and repeats with one record
less until every remaining record is covered in some turn (or the empire is weak: fewer than four colonised stars);
then the moves are given. Pure integer code in the original's order and widths.

Original bug (undefined value): a record that is never covered while the weak flag is set leaves its byte of the
"first covered turn" table unwritten, and the moves then read whatever an earlier routine left on the stack there (a
positive value larger than the trip's turns keeps a parked defender home and stops a defender with a fresh order).
The model takes those 72 bytes as `stale_first_cover`; the default 0xFF (like 0, the most frequent stack value in
emulated planner runs) lets the defenders go. The oracle check passes the emulator's real stack bytes.
Second quirk: a defender between stars (no star at its position) clears fleet index entry -1 of its empire, i.e. the
previous empire's last entry; for empire 0 the original writes two bytes in front of the table (not modelled).
"""
from __future__ import annotations

import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_data as D  # noqa: E402
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import ai_travel as TR  # noqa: E402
import movement as M  # noqa: E402

TURNS = 10                      # the planner's horizon (turns 0..9)
MONSTER_CLASSES = 7             # owners 8..14
MOVABLE_MISSIONS = (0, 2, 3, 5, 7)   # +0x7F values a movable warship may have (the jump table of 0xD99D8)
MISSION_DEFEND = 5
COVER: dict[str, int] = {}      # branch counters for the oracle check


def _c(name: str) -> None:
    """Counts how often a branch of the model ran."""
    COVER[name] = COVER.get(name, 0) + 1


@dataclass
class Threat:
    """One 0x3F-byte record of the original: star (+0), mask of the threatening empires / monster classes (+4, bit 8 +
    class for monsters), first turn (+6), threat per turn (+7, 10 x u32), per empire (+0x2F + 2e) a flag and its
    turn."""
    star: int
    mask: int = 0
    first: int = 0xFF
    threat: list = field(default_factory=lambda: [0] * TURNS)
    foe_flag: list = field(default_factory=lambda: [0] * 8)
    foe_turn: list = field(default_factory=lambda: [0] * 8)


# ---- helpers --------------------------------------------------------------------------------------------------------
def can_order_ship(f: "AF.Fleets", ship: int) -> bool:
    """0xFF6BE: the ship may still get orders (mode 0 / 2; mode 1 with the lane technology or a supply star nearby)."""
    g = f.g
    owner = g.ships.i8(ship, 0x63)
    if owner >= g.num_players:
        return False
    mode = g.ships.u8(ship, 0x64)
    if mode in (0, 2):
        return True
    if mode != 1:
        return False
    if g.players.u8(owner, 0x172) == 3:
        return True
    if g.players.u8(owner, 0x1CB) != 3 and g.players.u8(owner, 0x1C7) != 3:
        return False
    bit = (1 << owner) & 0xFF
    x, y = g.ships.i16(ship, 0x67), g.ships.i16(ship, 0x69)
    for k in range(g.num_stars - 1, -1, -1):
        d = D.parsecs_xy(g.stars.i16(k, 0xF), g.stars.i16(k, 0x11), x, y)
        if d > 5:
            continue
        if g.stars.u8(k, 0x3C) & bit or (d <= 2 and g.stars.u8(k, 0x3B) & bit):
            return True
    return False


def ship_destination(f: "AF.Fleets", ship: int) -> int:
    """0x1003F2: the star the ship is at or flying to (mode 1: place - 500, mode 2: place - 1000, else the place)."""
    loc = f.g.ships.u16(ship, 0x65)
    mode = f.g.ships.u8(ship, 0x64)
    if mode == 1:
        loc -= 500
    elif mode == 2:
        loc -= 1000
    return AF.s16(loc)


def compare_ratios(a: int, b: int, c: int, d: int) -> int:
    """0xFEB70: sign of a/b - c/d for unsigned 32-bit values (by continued fractions; b and d must not be 0 when
    reached)."""
    while True:
        if a == 0:
            return -1 if c != 0 else 0
        if c == 0:
            return 1
        if a < b:
            if c >= d:
                return -1
            q1, q2 = d // c, b // a
            if q2 > q1:
                return -1
            if q2 < q1:
                return 1
            a, b, c, d = d % c, c, b % a, a
        else:
            if d > c:
                return 1
            q1, q2 = a // b, c // d
            if q2 > q1:
                return -1
            if q2 < q1:
                return 1
            a, c = a % b, c % d


def fleet_strength_at(f: "AF.Fleets", ship: int, mask: int, star: int) -> int:
    """0xD7F34: the ship's smallest strength against the empires (table) and monster classes (live) of `mask`;
    0x7FFF when the mask is empty. Inside a nebula star the strengths without shields count."""
    neb = f.g.stars.u8(star, 0x6F)
    best = 0x7FFF
    if mask & 0xFF:
        for foe in range(f.g.num_players - 1, -1, -1):
            if mask >> foe & 1:
                v = f.fd.strength(ship, foe, nebula=bool(neb))
                if v < AF.s16(best):
                    best = v
    if mask >> 8 & 0xFF:
        for k in range(8, 15):
            if mask >> k & 1:
                fn = PW.strength_in_nebula if neb else PW.strength_vs_ships
                v = fn(f.pw, ship, k) & 0xFFFF
                if v < AF.s16(best):
                    best = v
    return best


def turns_with_stop(f: "AF.Fleets", owner: int, a: int, b: int, any_star: int) -> tuple[int, int]:
    """0xD3576 on the fleet data tables (ai_travel.turns_with_stop), the output word always requested."""
    fd = f.fd
    return TR.turns_with_stop(f.world, fd["turns"], fd["stop_cache"], fd["range_ext"], fd["range"], f.g.num_stars,
                              owner, a, b, True, bool(any_star))


def ship_turns(f: "AF.Fleets", ship: int, star: int) -> tuple[int, int]:
    """0xD383F: turns of a ship to a star and the first hop (0xFFFF none), cached in `ship_turns2` [ship][star]
    (turns, hop; hop 0xFF = not computed, 0x48 = none). A ship at a star or with a fresh order uses 0xD3576 from its
    star; a ship in flight tries every allowed intermediate star (its own turns there plus the star-to-star turns)."""
    g, fd = f.g, f.fd
    e = ship * 0x90 + star * 2
    t2 = fd["ship_turns2"]
    any_star = M.bit_test(g.ships.data, ship * AF.REC_SHIP + 0x17, 11)
    hop_word = None
    if t2[e + 1] == 0xFF:
        loc = g.ships.i16(ship, 0x65)
        owner = g.ships.i8(ship, 0x63)
        if loc < 0x48 or loc >= 1000:
            frm = loc if loc < 0x48 else M.star_at(f.world, g.ships.i16(ship, 0x67), g.ships.i16(ship, 0x69))
            if frm < 0:
                raise RuntimeError(f"ship {ship} with a fresh order is not at a star (the original reads outside)")
            turns, hop_word = turns_with_stop(f, owner, AF.s16(frm), star, any_star)
            t2[e] = turns & 0xFF
            t2[e + 1] = hop_word & 0xFF
        else:
            _c("ship turns in flight")
            dest = loc - 500
            sx, sy = g.ships.i16(ship, 0x67), g.ships.i16(ship, 0x69)
            k = g.num_stars - 1
            while t2[e] > 1 and k >= 0:
                if (fd.in_range(k, owner) or (fd.in_range_ext(k, owner) and any_star)) and (
                        k == star or k == dest or (
                        g.stars.u8(k, 0x16) != 6 and g.stars.u8(k, 0x28) != 9
                        and (g.stars.u8(k, 0x38) >> owner & 1 or g.stars.u8(k, 0x38) == 0))):
                    if not M.path_near_black_hole(f.world, sx, sy, g.stars.i16(k, 0xF), g.stars.i16(k, 0x11)):
                        u = fd["ship_turns"][ship * 0x48 + k] + fd["turns"][k * 0x240 + star * 8 + owner]
                        if u < t2[e]:
                            _c("ship turns via a star")
                            t2[e] = u & 0xFF
                            t2[e + 1] = k
                k -= 1
            if t2[e + 1] == 0xFF:
                t2[e + 1] = 0x48
    hop = t2[e + 1] if t2[e + 1] < 0x48 else 0xFFFF
    return t2[e], hop


# ---- 0xD99D8, 0xD983F -----------------------------------------------------------------------------------------------
def defenders(f: "AF.Fleets", index: bytes) -> list[int]:
    """0xD99D8: the empire's warships of the ship list (last first) that may move: orderable ones with a mission of
    `MOVABLE_MISSIONS`, others when they fly to a threatened star (`index` [star] != -1)."""
    g, fd, out = f.g, f.fd, []
    for k in range(fd.ship_list_count - 1, -1, -1):
        ship = fd.ship_at(k)
        if AF.s16(g.ships.i8(ship, 0x63)) != f.p:
            continue
        if can_order_ship(f, ship):
            if g.ships.u8(ship, 0x7F) in MOVABLE_MISSIONS:
                out.append(ship)
        else:
            _c("unorderable defender")
            dest = ship_destination(f, ship)
            if not 0 <= dest < 72:
                raise RuntimeError(f"ship {ship} flies to {dest} (the original reads outside the star index)")
            if AF.s8(index[dest]) != -1:
                out.append(ship)
    return out


def drop_hopeless(f: "AF.Fleets", recs: list, weak: bool) -> None:
    """0xD983F: a star whose threat (sum of the threatening empires' strength there) is at least the smallest strength
    the empire can bring against one of them in every turn is given up (record removed, all ten star marks set);
    with the weak flag the last record stays."""
    fd, p = f.fd, f.p
    for r in range(len(recs) - 1, -1, -1):
        rec = recs[r]
        ok, t = False, 0
        while not ok and t < TURNS:
            least, total = 0xFFFFFFFF, 0
            for foe in range(f.g.num_players - 1, -1, -1):
                if rec.foe_flag[foe]:
                    v = fd.reach(rec.star, p, foe, t)
                    if v < least:
                        least = v
                    total = AF.u32(total + fd.at_star(rec.star, foe, p, t))
            if total < least:
                ok = True
            t += 1
        if ok:
            continue
        if weak and len(recs) <= 1:
            _c("hopeless kept (weak)")
            continue
        _c("hopeless dropped")
        del recs[r]
        for i in range(TURNS):
            f.star_marks[rec.star * TURNS + i] = 1


# ---- 0xD9A7E --------------------------------------------------------------------------------------------------------
def assign_defenders(f: "AF.Fleets", recs: list, index: bytes, weak: bool,
                     stale_first_cover: bytes | None = None) -> None:
    """0xD9A7E: per round every defender picks the record it reaches first (fewer than ten turns; ties: the smaller
    assigned / threat share at the first turn either record has a threat) and adds its strength from its arrival turn
    on; a record never covered (assigned >= threat in some turn) costs the round its last record (not when weak).
    `need` = first turn with assigned > 4 x (threat + 2) (10 = never), `first_cover` = first covered turn. Then each
    defender whose trip (to the first hop) takes at most `need` turns gets mission 5 and the order; one that would
    arrive before `first_cover` only goes when already in flight (mode 1), a fresh order (mode 2) is cancelled."""
    g, fd, p = f.g, f.fd, f.p
    ships = defenders(f, index)
    drop_hopeless(f, recs, weak)
    first_cover = bytearray(stale_first_cover if stale_first_cover is not None else b"\xff" * 72)
    need = bytearray(72)
    str_at = [0] * 72
    done = False
    while not done and len(recs) > 0:
        rec_star = bytearray(b"\xff" * 500)
        via = bytearray(b"\xff" * 500)
        best_turn = bytearray(500)
        assigned = [[0] * TURNS for _ in range(72)]
        for ship in reversed(ships):
            any_star = M.bit_test(g.ships.data, ship * AF.REC_SHIP + 0x17, 11)
            best_turn[ship] = TURNS
            best = -1
            for r in range(len(recs) - 1, -1, -1):
                rec = recs[r]
                str_at[rec.star] = fleet_strength_at(f, ship, rec.mask, rec.star) & 0xFFFF
                if g.ships.i16(ship, 0x65) < 0x48:
                    turns, hop = turns_with_stop(f, p, g.ships.i16(ship, 0x65), rec.star, any_star)
                else:
                    turns, hop = ship_turns(f, ship, rec.star)
                turns = AF.s16(turns)
                if turns >= TURNS:
                    continue
                better = False
                bt = best_turn[ship]
                if bt > turns:
                    better = True
                elif bt == turns:
                    if best == -1:
                        better = True
                    else:
                        _c("tie")
                        b = recs[best]
                        t = bt
                        while rec.threat[t] == 0 and b.threat[t] == 0:
                            t += 1
                        if rec.threat[t] != 0:
                            if b.threat[t] == 0:
                                better = True
                            elif compare_ratios(assigned[rec.star][t], rec.threat[t],
                                                assigned[b.star][t], b.threat[t]) < 0:
                                _c("tie by ratio")
                                better = True
                if better:
                    best = r
                    best_turn[ship] = turns
                    rec_star[ship] = rec.star & 0xFF
                    via[ship] = hop & 0xFF
            if best != -1:
                b = recs[best]
                add = AF.s16(str_at[b.star])
                for i in range(best_turn[ship], TURNS):
                    assigned[b.star][i] = AF.u32(assigned[b.star][i] + add)
        drop = False
        for r in range(len(recs) - 1, -1, -1):
            rec = recs[r]
            s = rec.star
            covered = False
            need[s] = TURNS
            t = 0
            while need[s] == TURNS and t < TURNS:
                if rec.threat[t] != 0 or rec.threat[TURNS - 1] == 0:
                    if rec.threat[t] <= assigned[s][t]:
                        if not covered:
                            first_cover[s] = t
                        covered = True
                        if AF.u32((rec.threat[t] + 2) * 4) < assigned[s][t]:
                            _c("overwhelming")
                            need[s] = t
                t += 1
            if not covered and weak:
                _c("uncovered, weak")
            if not covered and not weak:
                drop = True
                first_cover[s] = 0xFF
        if drop:
            _c("record dropped")
            recs.pop()
            continue
        done = True
        for ship in reversed(ships):
            if via[ship] == 0xFF:
                continue
            if not can_order_ship(f, ship):
                continue
            dest = AF.s8(via[ship])
            trip = f.plan_trip([ship], dest)
            rs = AF.s8(rec_star[ship])
            if AF.s8(need[rs]) < trip[M.TR_ETA]:
                _c("too late")
                continue
            pt = M.star_at(f.world, g.ships.i16(ship, 0x67), g.ships.i16(ship, 0x69))
            g.ships.w8(ship, 0x7F, MISSION_DEFEND)
            go = True
            if AF.s8(first_cover[rs]) > trip[M.TR_ETA]:
                mode = g.ships.u8(ship, 0x64)
                _c(f"early, mode {mode}")
                go = mode == 1
                if mode == 2:
                    g.ships.w16(ship, 0x65, pt)
                    g.ships.w8(ship, 0x64, 0)
            if not go:
                continue
            _c("move" if pt >= 0 else "move from between stars")
            f.set_destination([ship], dest, trip)
            # quirk: a ship between stars (pt -1) clears the previous empire's last entry; for empire 0 the original
            # writes two bytes in front of the table (not modelled)
            if p * 0x92 + pt * 2 >= 0:
                fd.set_fleet(p, pt, -1)


# ---- 0xD9F85 --------------------------------------------------------------------------------------------------------
def threats(f: "AF.Fleets") -> tuple[list, bytearray]:
    """The records of 0xD9F85 and the star -> record index map (0xFF = none)."""
    g, fd, p = f.g, f.fd, f.p
    recs: list[Threat] = []
    index = bytearray(b"\xff" * 72)
    for s in range(g.num_stars - 1, -1, -1):
        if not g.stars.u8(s, 0x38) >> p & 1:
            continue
        for foe in range(g.num_players - 1, -1, -1):
            if foe == p:
                continue
            base = s * 0x50 + foe * TURNS
            if fd.u8("enroute", base + 9) == 0:
                continue
            if fd.u8("enroute", base) == 0 and fd.u8("visible", s * 8 + foe) == 0:
                continue
            t = 0
            while fd.u8("enroute", base + t) == 0:
                t += 1
            _c("empire threat")
            if index[s] == 0xFF:
                index[s] = len(recs)
                recs.append(Threat(s))
            rec = recs[index[s]]
            rec.mask = (rec.mask | 1 << foe) & 0xFFFF
            if rec.first > t:
                rec.first = t
            for i in range(t, TURNS):
                rec.threat[i] = AF.u32(rec.threat[i] + fd.at_star(s, foe, p, i))
            rec.foe_flag[foe] = 1
            rec.foe_turn[foe] = t
        if index[s] != 0xFF:
            rec = recs[index[s]]
            for i in range(rec.first, TURNS):
                if rec.threat[i] == 0:
                    rec.threat[i] = 1
    # monsters at or flying to own colonised stars, by class (owner - 8): [star][class] (turn, strength)
    mon = [[[0, 0] for _ in range(MONSTER_CLASSES)] for _ in range(72)]
    seen = False
    for i in range(g.num_ships - 1, -1, -1):
        owner = g.ships.i8(i, 0x63)
        if owner < 8 or g.ships.u8(i, 0x14) == 0:
            continue
        mode = g.ships.u8(i, 0x64)
        if mode == 0:
            s = g.ships.i16(i, 0x65)
        elif mode in (1, 2):
            s = AF.s16(g.ships.i16(i, 0x65) - (500 if mode == 1 else 1000))
        else:
            continue
        if not g.stars.u8(s, 0x38) >> p & 1:
            continue
        e = mon[s][owner - 8]
        e[1] = AF.u32(e[1] + (PW.strength_vs_ships(f.pw, i, p) & 0xFFFF))
        if e[1] == 0:
            e[1] = 1
        if mode == 0:
            e[0] = 0
        elif g.ships.u8(i, 0x6D) < e[0]:
            e[0] = g.ships.u8(i, 0x6D)
        seen = True
    if seen:
        for cls in range(MONSTER_CLASSES - 1, -1, -1):
            bit = 1 << (cls + 8)
            for s in range(g.num_stars - 1, -1, -1):
                turn, strength = mon[s][cls]
                if strength == 0:
                    continue
                _c("monster threat")
                if index[s] == 0xFF:
                    index[s] = len(recs)
                    recs.append(Threat(s))
                rec = recs[index[s]]
                rec.mask = (rec.mask | bit) & 0xFFFF
                if turn < rec.first:
                    rec.first = turn
                for k in range(rec.first, TURNS):
                    rec.threat[k] = AF.u32(rec.threat[k] + strength)
    return recs, index


def defence(f: "AF.Fleets", stale_first_cover: bytes | None = None) -> None:
    """0xD9F85: the defence moves of empire `f.p`."""
    recs, index = threats(f)
    if recs:
        weak = f.fd.info16(f.p, 6) <= 3
        assign_defenders(f, recs, index, weak, stale_first_cover)
