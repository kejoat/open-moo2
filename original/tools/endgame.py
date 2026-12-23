# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""End of the game, part 2, of Master of Orion II 1.31 as a Python model (issue #123): the final score, the star owner mark
the council trigger counts, and the bodies of absorption, hand-over and elimination.

Own names throughout. The tables are those of `economy.Game` (players, colonies, planets, stars, leaders, ships) plus the
few globals in `End`. Every function mirrors one routine of the original and is verified against it with the routine
oracle (original/tools/oracle/check_endgame.py: whole tables, globals and effect lists compared, plus a negative control).
Callees outside the end-of-game code (colony hand-over, star recalculation, colony and ship removal, leader release, tech
gain, the fleet screens) are recorded in `End.effects`, in call order, as tuples whose first item names the effect.

The only data read from outside the tables is the race-pick cost record of the race table archive (`End.race_costs`: the
importer takes it from the player's own data); every other rule value is a number below. Rules and layouts: docs/re/council.md
section 8 and docs/re/endgame.md.
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from economy import Game, s8, s16, tdiv  # noqa: E402

# --- table layouts (own names) --------------------------------------------------------------------------------------------
STAR_MARK, STAR_ORBIT, STAR_MASK, STAR_AUX, STAR_LEADER, STAR_HAND = 0x14, 0x4A, 0x38, 0x37, 0x42, 0x67
STAR_PRESENT = 0x33
STAR_ORBITS = 5
PL_COLONY, PL_STAR = 0, 2
COL_OWNER, COL_PLANET, COL_FLAG6, COL_POP = 0, 2, 6, 0x0A
SH_OWNER, SH_LEADER = 0x63, 0x74
LD_SLOT, LD_REF, LD_STATE, LD_OWNER, LD_KIND, LD_AUX = 0x35, 0x35, 0x39, 0x3A, 0x23, 0x37
LEADERS = 67
P_ELIM, P_CONTACT, P_TREATY, P_TREATY2, P_TREATY3, P_TREATY4, P_SEE_ALL, P_SEE_ALL2 = 0x24, 0x584, 0x627, 0x62F, 0x637, 0x63F, 0xE75, 0x8BA
P_TREASURY, P_TOTAL_A, P_TOTAL_B, P_KILLER, P_MASTER, P_SPIES = 0x32, 0x36, 0x40, 0x204, 0xE72, 0xE57
P_AREAS, P_FLAGS_8, P_ORION, P_ANTARES, P_COUNCIL, P_CONQUERED, P_CAPTURED = 0xC4, 0x21C, 0x1EF, 0x1F0, 0x1F1, 0x1F2, 0x202
P_PICKS, P_TECH_FLAG, P_TECH_STATE = 0x89F, 0x155, 0x117
AREAS, FLAGS_8 = 0x53, 8

# --- rule values (numbers read from the code) -----------------------------------------------------------------------------
AREA_POINTS, FLAG_POINTS = 3, 5          # score: per finished research area, per set flag byte of +0x21C
CONQUEST_POINTS = 50                     # score: per empire this one eliminated
ANTARES_POINTS, ORION_POINTS, COUNCIL_POINTS = 250, 100, 100
TIME_BASE, TIME_PER_SIZE = 0x50, 0x14    # time part: ((size + 1) x 20 + 80) x empires - turns
TURN_BASE = 35000                        # stardate counter at the first turn
PICK_BUDGET = 10                         # race builder points
PICK_BONUS_POINTS = 4                    # extra points when the byte +0x155 of the empire equals 3
PICK_UNIT, PICK_FLAT = 10, 100           # score percent 100 + 10 x unspent points
MAX_SPIES = 63                           # the count field of a spy byte is 6 bits wide
# the nine pick codes (three signed values each) the first nine pick bytes are compared with; the match gives cost column 1..3
PICK_CODES = ((-50, 50, 100), (-1, 2, 4), (-1, 1, 2), (-1, 1, 2), (-1, 1, 2), (-20, 25, 50), (-20, 20, 50), (-10, 10, 20),
              (-10, 10, 20))
COST_TOTAL_AT, COST_FLAGS_AT = 0x1B, 0x1F  # offsets in the cost record: the byte rows (after 9 x 3 cost bytes) and the flag costs


def u16(v: int) -> int:
    return v & 0xFFFF


@dataclass
class End:
    """The globals these routines read, plus the effect list."""
    g: Game
    current: int = 0                 # 0x19199C: the empire whose turn it is
    num_stars: int = 0               # 0x19199A
    galaxy_size: int = 0             # 0x191CB2 (u8)
    stardate: int = TURN_BASE        # 0x18AFD8 (low 16 bits are read)
    race_costs: bytes = bytes(64)    # the race-pick cost record (archive entry loaded by the score routine)
    spy_hook_may_get: object = None  # tech availability test of the absorbing empire: callable(master, tech) -> bool
    effects: list = field(default_factory=list)

    # --- table shorthands ---
    @property
    def n(self) -> int:
        return self.g.num_players

    def eff(self, *t) -> None:
        """Records an effect for the caller and the comparison."""
        self.effects.append(t)


def p_i8(w: End, p: int, o: int) -> int:
    return w.g.players.i8(p, o)


def p_u8(w: End, p: int, o: int) -> int:
    return w.g.players.u8(p, o)


# === the final score (0x9D977 and helpers) ==============================================================================
def pick_states(picks: bytes) -> list:
    """0x5B4CD, first half: the nine pick bytes after the first one become cost columns 1..3 (0 = no match), entry 9 is the
    first byte halved (toward zero). `picks` = the 31 bytes at player +0x89F."""
    st = [0] * 10
    for i in range(9):
        b = picks[i + 1]
        for k, code in enumerate(PICK_CODES[i]):
            if b == code & 0xFF:
                st[i] = k + 1
                break
    b0 = s8(picks[0])
    st[9] = tdiv(b0, 2)
    return st


def pick_flags(picks: bytes) -> list:
    """0x5B4CD, second half: words 10..31 from pick bytes 10..30 (the byte 15 is split in two words)."""
    a = [0] * 32
    off = 0
    for j in range(10, 31):
        a[off + j] = s8(picks[j])
        if j == 15:
            if a[15] == -1:
                a[15], a[16] = 0, 1
            else:
                a[16] = 0
            off = 1
    return a


def race_modifier(w: End, e: int) -> int:
    """0x58F4A: score percent of empire e: 100, or 100 + 10 x the race builder points left (the budget 10 less the costs of the
    picks; +4 when the byte +0x155 is 3). The cost record `w.race_costs` is the race table's own data."""
    pl = w.g.players
    picks = bytes(pl.data[pl.off(e, P_PICKS):pl.off(e, P_PICKS) + 31])
    st = pick_states(picks)
    fl = pick_flags(picks)
    rec = w.race_costs
    left = PICK_BUDGET
    for i in range(9):
        if st[i] != 0:
            left -= s8(rec[3 * i + st[i] - 1])
    left -= s8(rec[st[9] + COST_TOTAL_AT])
    for i in range(22):
        if fl[10 + i] == 1:
            left -= s8(rec[COST_FLAGS_AT + i])
    left = s16(left)
    if pl.u8(e, P_TECH_FLAG) == 3:
        left = s16(left + PICK_BONUS_POINTS)
    if left > 0:
        return PICK_UNIT * left + PICK_FLAT
    return PICK_FLAT


def colony_population(w: End, e: int) -> int:
    """0x9E9DA: the people on the empire's colonies (16-bit sum)."""
    t = 0
    co = w.g.colonies
    for c in range(w.g.num_colonies):
        if co.i8(c, COL_OWNER) == s16(e):
            t = u16(t + co.u8(c, COL_POP))
    return t


def conquest_points(w: End, e: int) -> int:
    """0x9E84C: 50 per empire (of the first `n`) that this empire eliminated (stamp word at +0x1F2 + 2k not 0)."""
    t = 0
    pl = w.g.players
    for k in range(w.n):
        if pl.u16(e, P_CONQUERED + 2 * k) != 0:
            t += CONQUEST_POINTS
    return t


def tech_counts(w: End, e: int) -> tuple:
    """0x9E90B: (finished research areas, set flag bytes of +0x21C)."""
    pl = w.g.players
    a = sum(1 for i in range(AREAS) if pl.u8(e, P_AREAS + i) == 3)
    b = sum(1 for i in range(FLAGS_8) if pl.u8(e, P_FLAGS_8 + i) != 0)
    return a, b


def final_score(w: End, e: int) -> dict:
    """0x9D977: the parts and the total of empire e's final score (all words are 16 bits wide, like the original's)."""
    pl = w.g.players
    parts = {}
    parts["conquest"] = u16(conquest_points(w, e))
    a, b = tech_counts(w, e)
    parts["tech"] = u16(AREA_POINTS * a + FLAG_POINTS * b)
    parts["antares"] = ANTARES_POINTS if pl.u8(e, P_ANTARES) else 0
    parts["orion"] = ORION_POINTS if pl.u8(e, P_ORION) else 0
    parts["council"] = COUNCIL_POINTS if pl.u8(e, P_COUNCIL) else 0
    cap = pl.u16(e, P_CAPTURED)
    parts["captured"] = u16(tdiv(cap * 2, (w.galaxy_size & 0xFF) + 1))
    pop = colony_population(w, e)
    parts["people"] = pop
    t = ((w.galaxy_size & 0xFF) + 1) * TIME_PER_SIZE + TIME_BASE
    t = t * w.n - s16(w.stardate - TURN_BASE)
    parts["time"] = 0 if pop == 0 else u16(t)
    total = 0
    for k in ("orion", "time", "conquest", "tech", "antares", "council", "captured", "people"):
        total = u16(total + parts[k])
    parts["total"] = total
    pct = race_modifier(w, e)
    parts["percent"] = pct
    parts["score"] = u16(tdiv(s16(total) * s16(pct) + 0x32, 100))
    return parts


# === the star owner mark the council trigger counts (0x7A1A8 via 0x8A4C4) ===============================================
def star_colony_counts(w: End, star: int, restrict: bool) -> list:
    """0x799F7: colonies per empire on the planets of one star (the empires the current empire may see when `restrict`)."""
    g = w.g
    arr = [0] * 8
    for j in range(STAR_ORBITS):
        pi = g.stars.i16(star, STAR_ORBIT + 2 * j)
        if pi <= -1:
            continue
        ci = g.planets.i16(pi, PL_COLONY)
        if ci <= -1:
            continue
        own = g.colonies.i8(ci, COL_OWNER)
        if own <= -1:
            continue
        if not restrict or own == w.current:
            vis = True
        elif own >= w.n:
            vis = False
        else:
            vis = g.players.u8(w.current, P_CONTACT + own) != 0
        if vis and own < 8:
            arr[own] += 1
    return arr


def star_mark(w: End, star: int) -> int:
    """0x7A1A8: the mark of a star: the current empire when it has a colony there, else the visible empire with the most
    colonies there (the lowest number on a tie), else -1 (stored as 0xFF)."""
    pl = w.g.players
    restrict = not (pl.u8(w.current, P_SEE_ALL) or pl.u8(w.current, P_SEE_ALL2))
    arr = star_colony_counts(w, star, restrict)
    if arr[w.current & 7] > 0:
        return w.current
    best, who = 0, -1
    for k in range(w.n):
        if best < arr[k]:
            best, who = arr[k], k
    return who


def ship_icons_update(w: End) -> None:
    """0x8A4C4: refresh every star's mark, then two fleet-screen updates (recorded)."""
    for s in range(w.num_stars):
        w.g.stars.w8(s, STAR_MARK, star_mark(w, s) & 0xFF)
    w.eff("fleet_update_a")
    w.eff("fleet_update_b")


def marked_stars(w: End) -> int:
    """The count the council trigger compares with half the star count: stars whose mark byte is not 0xFF."""
    return sum(1 for s in range(w.num_stars) if w.g.stars.u8(s, STAR_MARK) != 0xFF)


# === spies (accessors 0x1026CF / 0x10278D / 0x1019F0) =====================================================================
def spy_count(w: End, p: int, o: int) -> int:
    return w.g.players.u8(p, P_SPIES + o) & 0x3F


def spy_set_count(w: End, p: int, o: int, n: int) -> None:
    """Sets the number of spies of p against o, keeping the two mode bits."""
    pl = w.g.players
    pl.w8(p, P_SPIES + o, (pl.u8(p, P_SPIES + o) & 0xC0) | (n & 0x3F))


def spy_return_home(w: End, a: int, b: int) -> None:
    """Sends the spies of a against b home, up to the most an empire can keep."""
    n = spy_count(w, a, b)
    if n != 0:
        n += spy_count(w, a, a)
        spy_set_count(w, a, a, min(n, MAX_SPIES))
        spy_set_count(w, a, b, 0)


# === elimination (0xE45FF) =================================================================================================
def empire_eliminate(w: End, e: int) -> None:
    """Sets the eliminated byte, destroys its colonies (those with the byte +6 set), frees its leaders, scraps its ships,
    clears its spies and treaty bytes both ways and zeroes its totals; the empire that did it is stamped in the killer's table."""
    g = w.g
    pl, co, ld, sh, st = g.players, g.colonies, g.leaders, g.ships, g.stars
    pl.w8(e, P_ELIM, 1)
    for c in range(g.num_colonies - 1, -1, -1):
        if co.i8(c, COL_OWNER) == s16(e) and co.u8(c, COL_FLAG6) != 0:
            w.eff("colony_destroy", c, -1)
    for k in range(LEADERS - 1, -1, -1):
        if ld.i8(k, LD_OWNER) == s16(e):
            ld.w8(k, LD_STATE, 0xFE)
            ref = ld.i16(k, LD_REF)
            ld.w8(k, LD_AUX, 0)
            if ref != -1:
                if ld.u8(k, LD_KIND) == 0:
                    sh.w16(ref, SH_LEADER, 0xFFFF)
                else:
                    st.w8(ref, STAR_LEADER + e, 0xFF)
                ld.w16(k, LD_REF, 0xFFFF)
            ld.w8(k, LD_OWNER, 0xFF)
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, SH_OWNER) == s16(e):
            w.eff("ship_remove", i)
    ship_icons_update(w)
    for k in range(w.n - 1, -1, -1):
        spy_set_count(w, e, k, 0)
        if k != e:
            spy_return_home(w, k, e)
        for base in (P_TREATY, P_TREATY2, P_TREATY3):
            pl.w8(k, base + e, 0)
            pl.w8(e, base + k, 0)
        pl.w16(k, P_TREATY4 + 2 * e, 0)
        pl.w16(e, P_TREATY4 + 2 * k, 0)
    pl.w16(e, P_TOTAL_A, 0)
    pl.w16(e, P_TOTAL_B, 0)
    struct.pack_into("<I", pl.data, pl.off(e, P_TREASURY), 0)
    killer = pl.u8(e, P_KILLER)
    if killer < 8:
        pl.w16(killer, P_CONQUERED + 2 * e, w.stardate)


# === absorption (0xE4B5F) ====================================================================================================
def absorb_empire(w: End, e: int, master: int) -> None:
    """Its ships and the officers on them pass to the master, its known techs are given to the master, its colonies pass over
    (each star is refreshed), its spies are recalled into the master's pool, its treasury and totals are added to the
    master's, the master byte is cleared and the empire is eliminated."""
    g = w.g
    pl, co, sh = g.players, g.colonies, g.ships
    for i in range(g.num_ships - 1, -1, -1):
        if sh.i8(i, SH_OWNER) == s16(e):
            sh.w8(i, SH_OWNER, master)
            lead = sh.i16(i, SH_LEADER)
            if lead != -1:
                w.eff("leader_release", lead)
                sh.w16(i, SH_LEADER, 0xFFFF)
    ship_icons_update(w)
    for t in range(AREAS - 1, -1, -1):
        if pl.u8(e, P_TECH_STATE + t) == 3:
            if w.spy_hook_may_get(master, t):
                w.eff("gain_tech", master, t)
    for c in range(g.num_colonies - 1, -1, -1):
        if co.i8(c, COL_OWNER) == s16(e):
            w.eff("colony_transfer", c, master)
            star = g.planets.u8(co.i16(c, COL_PLANET), PL_STAR)
            w.eff("star_refresh", star)
    total = spy_count(w, master, master)
    for k in range(w.n, 0, -1):
        total += s16(spy_count(w, e, k - 1))
    spy_set_count(w, master, master, min(total, MAX_SPIES))
    pl.w16(master, P_TOTAL_A, pl.u16(master, P_TOTAL_A) + pl.u16(e, P_TOTAL_A))
    tv = struct.unpack_from("<I", pl.data, pl.off(master, P_TREASURY))[0] + struct.unpack_from("<I", pl.data, pl.off(e, P_TREASURY))[0]
    struct.pack_into("<I", pl.data, pl.off(master, P_TREASURY), tv & 0xFFFFFFFF)
    pl.w8(e, P_MASTER, 0xFF)
    empire_eliminate(w, e)


# === star hand-over (0xE493A) ==================================================================================================
def star_handover(w: End, star: int, e: int, new: int) -> None:
    """Moves an empire's presence at one star to another: its colonies there pass to `new`, the star's mask bits and present
    bits follow, the star is refreshed, the empire's leader slot at the star is freed and its hand-over mark is cleared."""
    g = w.g
    st = g.stars
    for j in range(STAR_ORBITS - 1, -1, -1):
        pi = st.i16(star, STAR_ORBIT + 2 * j)
        if pi == -1:
            continue
        ci = g.planets.i16(pi, PL_COLONY)
        if ci == -1:
            continue
        if g.colonies.i8(ci, COL_OWNER) == s16(e):
            w.eff("colony_transfer", ci, new)
    m = st.u8(star, STAR_MASK) & ~((1 << (e & 31)) & 0xFF) & 0xFF
    m |= (1 << (new & 31)) & 0xFF
    st.w8(star, STAR_MASK, m)
    st.w8(star, STAR_PRESENT, st.u8(star, STAR_PRESENT) | ((1 << (new & 31)) & 0xFF))
    w.eff("star_refresh", star)
    st.w8(star, STAR_AUX, 0xFF)
    lead = st.i8(star, STAR_LEADER + e)
    if lead != -1:
        w.eff("leader_to_pool", lead)
        st.w8(star, STAR_LEADER + e, 0xFF)
    st.w8(star, STAR_HAND + e, 0xFF)
