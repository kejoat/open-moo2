# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Random events of Master of Orion II 1.31 as a Python model (issue #109).

Own names throughout. The 36 event slots (9 bytes each, one per event kind) live in `Game.events`; the model mirrors
the routines that create an event (once per turn), run its effect and end it, plus the helpers that pick victims,
colonies, stars and ships. Every function names the routine it mirrors and is verified against the original with the
routine oracle (original/tools/oracle/check_events.py: whole tables, event slots, globals and random state compared,
plus a negative control). Rules and field layout: docs/re/events.md, docs/re/formats/save.md part 4.

Routines that only reach other subsystems (colony recalculation, tech gain, damage to a colony, relation changes, the
fleet and tech pickers, the max population) are injected through `Ev.hooks` and recorded in `Ev.effects`. No game
data is embedded: the only rule values are the numeric ones below.
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
from economy import Game, s8, s16, tdiv  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

KINDS = 36
SLOT = 9
EV_FREE, EV_NEW, EV_RUNNING, EV_DONE, EV_RUN_NEWS, EV_DONE_NEWS, EV_NEW_NEWS = 0, 1, 2, 3, 4, 5, 6
NONE16 = 0xFFFF

# good (1) / bad (0) kind, 36 entries (the 29 random kinds, then the message-only kinds count as good)
GOOD = (1, 1, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        1, 1, 1, 1, 1, 1, 1, 1)
PLANET_FOOD = (0, 0, 0, 1, 1, 2, 2, 1, 2, 3)          # food per farmer by planet type (the type change adds the delta)
STAR_OWNER, STAR_MASK, STAR_ORBIT = 0x14, 0x38, 0x4A  # star record
COL_OWNER, COL_PLANET, COL_DEAD, COL_POP, COL_RESEARCH, COL_BUILDINGS, COL_FLAG13F = 0, 2, 6, 0x0A, 0xEB, 0x136, 0x13F
PL_COLONY, PL_STAR, PL_TYPE, PL_RICH, PL_FOOD = 0, 2, 8, 0x0A, 0x0B
P_ELIM, P_CTL, P_TREASURY, P_THREAT, P_STRENGTH, P_POP = 0x24, 0x28, 0x32, 0x36, 0x3C, 0xA6
P_RESEARCH_ACC, P_RESEARCH_TARGET = 0x1EB, 0x321
P_CONTACT, P_TREATY, P_POLLUTION_PROOF, P_EVENT_LUCK_PICK, P_EVENT_LUCK_COUNT = 0x584, 0x627, 0x8B6, 0x8B9, 0xE73
SH_OWNER, SH_MODE, SH_STAR, SH_COUNT, SH_LEADER = 0x63, 0x64, 0x65, 0x10, 0x74


def u16(v: int) -> int:
    return v & 0xFFFF


class Hooks:
    """Stand-ins for routines outside the event code; the oracle check plugs the same functions into both sides."""

    def tech_choices(self, player: int) -> list[int]:
        """Stand-in of the hooks: the technologies to choose from (none)."""
        return []

    def fleet_pick(self, player: int) -> tuple[int, int, int]:
        """Stand-in: the fleet an event picks."""
        return (0, 0, 0)

    def max_pop(self, colony: int, player: int) -> int:
        """Stand-in: the largest population of a colony."""
        return 0

    def damage(self, req: bytes) -> bytes:
        """Stand-in: the result of a damage request."""
        return bytes(0x49)


@dataclass
class Ev:
    """Game tables plus the globals the event code reads and writes."""
    g: Game
    stardate: int = 35000
    difficulty: int = 0
    opt_events: int = 1             # Random Events option
    opt_invaders: int = 1           # Race 13 attacks option
    mode: int = 0                   # byte pair at 0x1920E2 (0 = normal)
    last_event: int = 35000         # u32 stardate of the last random event
    delay: int = 5                  # u16 evaluations since the last event
    num_stars: int = 0
    news_flag: int = 0              # 0x192CF0
    rng: Moo2Rng = field(default_factory=Moo2Rng)
    hooks: Hooks = field(default_factory=Hooks)
    effects: list = field(default_factory=list)
    trace: list = field(default_factory=list)       # debugging: steps of determine_event
    stats: dict = field(default_factory=dict)       # coverage counters of the checks (kind -> uses)

    # --- slot access ---
    def st(self, k: int) -> int:
        return self.g.events.u8(k, 1)

    def set_st(self, k: int, v: int) -> None:
        """State of the event kind k (its record holds subject, state, timer, target and two values)."""
        self.g.events.w8(k, 1, v)

    def subj(self, k: int) -> int:
        return self.g.events.u8(k, 0)

    def timer(self, k: int) -> int:
        return s8(self.g.events.u8(k, 2))

    def tgt(self, k: int) -> int:
        return self.g.events.i16(k, 3)

    def a(self, k: int) -> int:
        return self.g.events.i16(k, 5)

    def b(self, k: int) -> int:
        return self.g.events.i16(k, 7)

    def w16(self, k: int, off: int, v: int) -> None:
        self.g.events.w16(k, off, v)

    def cancel(self, k: int) -> None:
        self.set_st(k, EV_FREE)
        self.g.events.w8(k, 0, 0xFF)

    def rnd(self, n: int) -> int:
        """One draw of the game's generator."""
        return self.rng.rnd(n)

    def running(self, k: int) -> bool:
        return self.st(k) in (EV_RUNNING, EV_RUN_NEWS, EV_NEW_NEWS)


# --- table access shorthands ----------------------------------------------------------------------------------------
def p_u8(w: Ev, p: int, o: int) -> int:
    return w.g.players.u8(p, o)


def p_i16(w: Ev, p: int, o: int) -> int:
    return w.g.players.i16(p, o)


def p_i32(w: Ev, p: int, o: int) -> int:
    return struct.unpack_from("<i", w.g.players.data, w.g.players.off(p, o))[0]


def p_w32(w: Ev, p: int, o: int, v: int) -> None:
    struct.pack_into("<I", w.g.players.data, w.g.players.off(p, o), v & 0xFFFFFFFF)


def num_players(w: Ev) -> int:
    return w.g.num_players


def col_planet(w: Ev, c: int) -> int:
    return w.g.colonies.i16(c, COL_PLANET)


def col_star(w: Ev, c: int) -> int:
    return w.g.planets.u8(col_planet(w, c), PL_STAR)


def star_orbit(w: Ev, star: int, k: int) -> int:
    return w.g.stars.i16(star, STAR_ORBIT + 2 * k)


def star_mask_has(w: Ev, star: int, p: int) -> bool:
    return (w.g.stars.u8(star, STAR_MASK) >> (p & 31)) & 1 != 0


# === event_luck race counter and roll (0x245c4, 0x24511) ================================================================
def event_luck_tick(w: Ev) -> None:
    """0x245c4: every living empire with the event_luck pick gains one turn on its counter."""
    pl = w.g.players
    for p in range(num_players(w)):
        if pl.u8(p, P_ELIM) == 0 and pl.u8(p, P_EVENT_LUCK_PICK) == 1:
            pl.w16(p, P_EVENT_LUCK_COUNT, pl.u16(p, P_EVENT_LUCK_COUNT) + 1)


def event_luck_divisor(w: Ev) -> int:
    """Divisor of the event chance, by the settings for events and invaders."""
    if w.opt_events == 0:
        return 10 if w.opt_invaders == 0 else 12
    return 6 if w.opt_invaders == 0 else 8


def event_luck_roll(w: Ev) -> int:
    """0x24511: first event_luck empire whose rnd(1000) <= counter / divisor (counter reset), else -1."""
    d = event_luck_divisor(w)
    pl = w.g.players
    res = -1
    p = 0
    while p < num_players(w) and res == -1:
        if pl.u8(p, P_ELIM) == 0 and pl.u8(p, P_EVENT_LUCK_PICK) == 1:
            if w.rnd(1000) <= tdiv(pl.i16(p, P_EVENT_LUCK_COUNT), d):
                pl.w16(p, P_EVENT_LUCK_COUNT, 0)
                res = p
        p += 1
    return res


# === slot queries ================================================================================================
def player_has_bad_event(w: Ev, p: int) -> bool:
    """0x230b6: an unfinished bad event of kind 0..35 already targets this empire."""
    for k in range(KINDS):
        s = w.st(k)
        if s != 0 and s != 3 and s8(w.subj(k)) == p and GOOD[k] == 0:
            return True
    return False


def slot9_running(w: Ev) -> bool:
    """0x233fa: the hyperspace disturbance (kind 9) is running."""
    return w.st(9) in (2, 4, 6)


def colony_event(w: Ev, c: int) -> int:
    """0x23e60: kind of an active event bound to colony c (2, 16, 17) or to its star (25, 14, 24), else -1."""
    def act(k):
        """Whether the event kind is active."""
        return w.st(k) in (2, 4, 6)
    if act(2) and c == w.tgt(2):
        return 2
    if act(16) and c == w.tgt(16):
        return 16
    if act(17) and c == w.tgt(17):
        return 17
    star = col_star(w, c)
    if act(25) and star == w.tgt(25):
        return 25
    if act(14) and star == w.tgt(14):
        return 14
    if act(24) and star == w.tgt(24):
        return 24
    return -1


def star_event(w: Ev, star: int) -> int:
    """0x242fc: kind of an active event bound to this star, else -1 (kinds 2, 16, 17 through their colony)."""
    def act(k):
        """Whether the event kind is active."""
        return w.st(k) in (2, 4, 6)
    for k in (2, 16, 17):
        if act(k) and col_star(w, w.tgt(k)) == star:
            return k
    for k in (25, 14, 24):
        if act(k) and star == w.tgt(k):
            return k
    return -1


def clear_events_of_colony(w: Ev, c: int) -> None:
    """0x2401f: the colony is gone: its colony events end at once; star events end when fewer than two empires see
    the star."""
    for k in (2, 16, 17):
        if w.st(k) in (2, 4, 6) and c == w.tgt(k):
            w.set_st(k, EV_DONE)
            w.g.events.w8(k, 0, 0xFF)
    star = col_star(w, c)
    for k in (25, 14, 24):
        if w.st(k) in (2, 4, 6) and star == w.tgt(k):
            cnt = sum(1 for p in range(num_players(w)) if star_mask_has(w, star, p))
            if cnt < 2:
                w.set_st(k, EV_DONE)
                w.g.events.w8(k, 0, 0xFF)


# === random pickers (reservoir sampling with rnd(count) == 1) ==============================================================
def pick_colony(w: Ev, player: int, need_free: bool = False) -> int:
    """0x23d44 (any colony of the player) / 0x23da0 (also flag +0x13F clear): random living colony or -1."""
    res, cnt = -1, 0
    for c in range(w.g.num_colonies):
        co = w.g.colonies
        if co.i8(c, COL_OWNER) == player and co.u8(c, COL_DEAD) == 0 and (not need_free or co.u8(c, COL_FLAG13F) == 0):
            cnt += 1
            if w.rnd(cnt) == 1:
                res = c
    return res


def pick_colony_where(w: Ev, player: int, free: bool, pred: Callable[[int], bool]) -> int:
    """0x2310c / 0x231b4 / 0x2325e / 0x232bb: up to 200 random picks that satisfy pred, then the first such colony."""
    res = -1
    t = 0
    while res == -1 and t < 200:
        c = pick_colony(w, player, free)
        if c != -1 and pred(c):
            res = c
        t += 1
    return res


def pick_colony_habitable(w: Ev, player: int) -> int:
    """0x2310c: planet type < 8, falls back to the first colony of the player with such a planet."""
    pred = lambda c: w.g.planets.u8(col_planet(w, c), PL_TYPE) < 8
    res = pick_colony_where(w, player, False, pred)
    if res == -1:
        for c in range(w.g.num_colonies):
            if res == -1 and w.g.colonies.i8(c, COL_OWNER) == player and pred(c):
                res = c
    return res


def pick_colony_not_barren(w: Ev, player: int) -> int:
    """0x231b4: planet type > 1 (random free colony, then the first colony of the player)."""
    pred = lambda c: w.g.planets.u8(col_planet(w, c), PL_TYPE) > 1
    res = pick_colony_where(w, player, True, pred)
    if res == -1:
        for c in range(w.g.num_colonies):
            if res == -1 and w.g.colonies.i8(c, COL_OWNER) == player and pred(c):
                res = c
    return res


def pick_colony_rich(w: Ev, player: int) -> int:
    """0x2325e: free colony on a planet of richness > 3 (random tries only)."""
    return pick_colony_where(w, player, True, lambda c: w.g.planets.u8(col_planet(w, c), PL_RICH) > 3)


def pick_colony_poor(w: Ev, player: int) -> int:
    """0x232bb: any colony on a planet of richness < 4 (random tries only)."""
    return pick_colony_where(w, player, False, lambda c: w.g.planets.u8(col_planet(w, c), PL_RICH) < 4)


def pick_contact(w: Ev, player: int) -> int:
    """0x23b7d: random living other empire that bit k of the player's +0x584 bytes marks (bit test of the first byte)."""
    res, cnt = -1, 0
    pl = w.g.players
    for p in range(num_players(w)):
        if pl.u8(p, P_ELIM) == 0:
            bit = (pl.u8(player, P_CONTACT + (p >> 3)) >> (p & 7)) & 1
            if bit and p != player:
                cnt += 1
                if w.rnd(cnt) == 1:
                    res = p
    return res


def pick_star_owned(w: Ev, player: int) -> int:
    """0x23bec: random star owned by the player (+0x14) that has a living colony of the player on an orbit."""
    res, cnt = -1, 0
    for s in range(w.num_stars):
        if w.g.stars.i8(s, STAR_OWNER) == player:
            for k in range(5):
                pn = star_orbit(w, s, k)
                if pn == -1:
                    continue
                c = w.g.planets.i16(pn, PL_COLONY)
                if c == -1:
                    continue
                if w.g.colonies.u8(c, COL_DEAD) != 0 or w.g.colonies.i8(c, COL_OWNER) != player:
                    continue
                cnt = s16(cnt + 1)
                if cnt == 0 or w.rnd(cnt) == 1:
                    res = s
    return res


def pick_ship(w: Ev, player: int) -> int:
    """0x23ced: random ship of the player in mode 0 or 1."""
    res, cnt = -1, 0
    sh = w.g.ships
    for i in range(w.g.num_ships):
        if sh.i8(i, SH_OWNER) == player and sh.u8(i, SH_MODE) in (0, 1):
            cnt += 1
            if w.rnd(cnt) == 1:
                res = i
    return res


def pick_leader(w: Ev, player: int) -> int:
    """0x23ca1: random leader of the player (owner +0x3A, state +0x39 >= 0)."""
    res, cnt = -1, 0
    ld = w.g.leaders
    for i in range(0x43):
        if ld.i8(i, 0x3A) == player and ld.i8(i, 0x39) >= 0:
            cnt += 1
            if w.rnd(cnt) == 1:
                res = i
    return res


def pick_star_colonized(w: Ev) -> int:
    """0x23a5f: random star (rnd of the star count) that has a living colony with flag +0x13F clear; 1000 tries."""
    st = w.g.stars
    pl, co = w.g.planets, w.g.colonies
    idx = w.rnd(w.num_stars) - 1
    found = False
    t = 0
    while not found and t < 1000:
        if st.u8(idx, STAR_MASK) == 0:
            idx = w.rnd(w.num_stars) - 1
        else:
            for k in range(5):
                pn = star_orbit(w, idx, k)
                if pn == -1:
                    continue
                c = pl.i16(pn, PL_COLONY)
                if c != -1 and co.u8(c, COL_DEAD) == 0 and co.u8(c, COL_FLAG13F) == 0:
                    found = True
        t += 1
    if t > 0x3DE:
        idx = -1
    return idx


def ships_in_orbit(w: Ev, star: int) -> int:
    """0x23b28: sum of (+0x10 count + 1) of the ships in orbit (mode 0) at the star."""
    tot = 0
    sh = w.g.ships
    for i in range(500):
        if sh.u16(i, SH_STAR) == (star & 0xFFFF) and sh.u8(i, SH_MODE) == 0:
            tot += sh.u8(i, SH_COUNT) + 1
    return tot


def colony_research(w: Ev, c: int) -> int:
    """0x23b64: the colony's research output (s16 at +0xEB), as a u16 value."""
    return w.g.colonies.u16(c, COL_RESEARCH)


def pirate_strength(w: Ev, star: int) -> int:
    """0x2448f: sum of the strength (+0x3C) of the empires that see the star, scaled by difficulty (x1 x2 x3 .. / 5)."""
    x = 0
    for p in range(num_players(w)):
        if star_mask_has(w, star, p):
            x = u16(x + w.g.players.u16(p, P_STRENGTH))
    x = s16(x)
    d = w.difficulty
    mul = {0: 1, 1: 2, 2: 3, 4: 4}.get(d)
    if mul is not None:
        x = tdiv(x * mul, 5)
    x = s16(x)
    return 0 if x < 5 else x


def victim_weights_pick(w: Ev, wts: list[int], n: int) -> int:
    """0x586d4: weighted pick of an index; the weights are halved while their running sum reaches 0x200."""
    while True:
        tot = 0
        i = 0
        restart = False
        while i < n:
            tot += wts[i]
            if tot >= 0x200:
                for j in range(n):
                    wts[j] >>= 1
                restart = True
                break
            i += 1
        if not restart:
            break
    if tot == 0:
        return 0
    r = w.rnd(tot) - wts[0]
    idx = 0
    while r > 0 and idx < n - 1:
        idx += 1
        r -= wts[idx]
    return idx


def pick_victim(w: Ev, good: int) -> int:
    """0x22d57: the empire an event happens to. Bad events (good=0): empires without a bad event running, weighted by
    the squared population distance to the smallest one (the smallest is left out); event_luck empires are spared.
    Good events: all empires, weighted by the squared distance to the largest (the largest is left out)."""
    pl = w.g.players
    ids = [-1] * 8
    wts = [0] * 8
    n = 0
    idx = 0
    if good == 0:
        for p in range(num_players(w)):
            if pl.u8(p, P_ELIM) == 0 and not player_has_bad_event(w, p):
                ids[n], wts[n] = p, pl.u16(p, P_POP)
                n += 1
        mn = 32000
        for i in range(n):
            if s16(pl.u16(ids[i], P_POP)) < s16(mn):
                idx, mn = i, pl.u16(ids[i], P_POP)
        for i in range(idx, n - 1):
            ids[i], wts[i] = ids[i + 1], wts[i + 1]
        for i in range(n - 1):
            wts[i] = u16((wts[i] - mn) * (wts[i] - mn))
    else:
        for p in range(num_players(w)):
            if pl.u8(p, P_ELIM) == 0:
                ids[n], wts[n] = p, pl.u16(p, P_POP)
                n += 1
        mx = 0
        for i in range(n):
            if s16(mx) < s16(pl.u16(ids[i], P_POP)):
                idx, mx = i, pl.u16(ids[i], P_POP)
        for i in range(idx, n - 1):
            ids[i], wts[i] = ids[i + 1], wts[i + 1]
        for i in range(n - 1):
            d = s16(mx) - wts[i]
            sg = 0xFFFF if d < 0 else 0
            ab = u16(((d & 0xFFFF) ^ sg) - sg)
            wts[i] = u16(ab * ab)
    k = victim_weights_pick(w, wts, n - 1)
    v = ids[k]
    if good == 0 and pl.u8(v, P_EVENT_LUCK_PICK) == 1:
        return -1
    return v


# === creation of an event (0x2230a) =================================================================================
def trigger_chance(w: Ev) -> int:
    """The part of 0x2230a before the roll: stardate distance to the last event, scaled by difficulty (can be 0)."""
    c = w.stardate - w.last_event
    if w.stardate < w.last_event or w.stardate - 35000 < 50 or c < 0:
        c = 0
    if s16(w.delay) < 5:
        w.delay = u16(w.delay + 1)
        c = 0
    d = w.difficulty
    if d == 0:
        c = c >> 1 if c >= 0 else -((-c) >> 1)
    elif d == 1:
        c = tdiv(c * 2, 3)
    elif d == 2:
        c = tdiv(c * 3, 4)
    elif d == 3:
        c = tdiv(c * 4, 5)
    elif d == 4:
        c = tdiv(c * 5, 6)
    return c


def domination_tally(w: Ev) -> None:
    """0x23563 (called after every event attempt): counts per empire the stars it alone holds with a living colony;
    when the best empire holds enough, slot 30 (a record the tally uses as its own storage: subject = empire,
    state 6, target = star count, signed word +5 = number of announcements so far; -1 in a
    slot never used, which starts the tally at a quarter of the stars) is updated."""
    cnt = [0] * 8
    half = tdiv(w.num_stars, 2)
    ev = w.g.events
    phase = ev.i16(30, 5)
    if phase < 3:
        for s in range(w.num_stars):
            m = w.g.stars.u8(s, STAR_MASK)
            if m < 8:
                if m < 2:
                    if m != 1:
                        continue
                    who = 0
                elif m < 3:
                    who = 1
                else:
                    if m != 4:
                        continue
                    who = 2
            elif m < 9:
                who = 3
            elif m < 0x20:
                if m != 0x10:
                    continue
                who = 4
            elif m < 0x21:
                who = 5
            elif m < 0x40:
                continue
            elif m < 0x41:
                who = 6
            else:
                if m != 0x80:
                    continue
                who = 7
            has = False
            for k in range(5):
                pn = star_orbit(w, s, k)
                if pn != -1:
                    c = w.g.planets.i16(pn, PL_COLONY)
                    if c != -1 and w.g.colonies.u8(c, COL_DEAD) == 0:
                        has = True
            if has:
                cnt[who] += 1
        best, who_best = 0, 0
        for p in range(num_players(w)):
            if best < cnt[p]:
                who_best, best = p, cnt[p]
        lim = tdiv((phase + 2) * half, 4)
        if lim <= best or (phase == 2 and half - 2 <= best and best < half and w.mode == 0):
            ev.w8(30, 1, 6)
            ev.w16(30, 5, phase + 1)
            ev.w8(30, 0, who_best & 0xFF)
            ev.w16(30, 3, best & 0xFFFF)


def monster_event(w: Ev, mtype: int, star: int, player: int) -> None:
    """0x2332c: a monster of type 10..14 appears (star >= 0) or is reported lost (star == -1)."""
    if not 10 <= mtype <= 14:
        return
    k = 19 + (mtype - 10)
    ev = w.g.events
    ev.w8(k, 0, player & 0xFF)
    if s16(star) != -1:
        ev.w16(k, 3, star)
    else:
        ev.w16(k, 5, player)
        if s16(player) == -1:
            ev.w8(k, 2, 0x14)
    ev.w8(k, 1, EV_RUN_NEWS)


def set_message_event(w: Ev, k: int, subject: int, target: int | None = None) -> None:
    """0x233ab .. 0x233e6: message-only kinds 29..33 (subject = AL, state 1; kinds 32 / 33 also store a word)."""
    w.g.events.w8(k, 1, 1)
    w.g.events.w8(k, 0, subject & 0xFF)
    if target is not None:
        w.g.events.w16(k, 5, target)


def reset_slots(w: Ev) -> None:
    """0x201a4: all 36 slots to the empty record; the evaluation counters restart."""
    w.delay = 0
    w.last_event = w.stardate
    ev = w.g.events
    for k in range(KINDS):
        ev.w8(k, 0, 0xFF)
        ev.w8(k, 1, 0)
        ev.w8(k, 2, 0)
        ev.w16(k, 3, NONE16)
        ev.w16(k, 5, NONE16)
        ev.w16(k, 7, NONE16)


def periodic_reset(w: Ev) -> None:
    """0x201f9: every 20 stardates, when no slot is free, all slots are emptied."""
    if w.stardate % 20 == 0:
        if not any(w.st(k) == 0 for k in range(KINDS)):
            reset_slots(w)


def determine_event(w: Ev) -> None:
    """0x2230a: the per-turn decision: a event_luck empire or the random roll starts one event of a random kind."""
    g = w.g
    pl = g.players
    event_luck_tick(w)
    event_luck = event_luck_roll(w)
    trig = 0
    if event_luck != -1:
        trig = 1
        if w.stardate - 35000 < 50:
            trig = 0
    if w.opt_events == 1 and trig == 0:
        if w.rnd(0x200) <= trigger_chance(w):
            trig = 1
    if trig != 1:
        return
    turn = w.stardate - 35000
    kind = -1
    tries = 0
    victim = -1
    tech_list: list[int] = []
    fleet = (0, 0, 0)
    ship = 0xFFFF
    col = -1
    other = 0
    while tries < 5 and kind == -1:
        kind = w.rnd(29) - 1
        w.trace.append(('roll', kind, w.rng.state))
        if w.difficulty == 0 and GOOD[kind] == 0:
            kind = -1
            tries += 1
            continue
        if w.st(kind) == 0:
            victim = -1
            if event_luck == -1:
                if kind != 9 and kind != 0x18:
                    victim = pick_victim(w, GOOD[kind])
                    if victim == -1:
                        kind = -1
            else:
                if GOOD[kind] != 1:
                    kind = -1
                else:
                    victim = event_luck
        else:
            kind = -1
        if turn < 200 and kind in (2, 0x18):
            kind = -1
        if kind == 2 and not slot9_running(w):
            kind = -1
        for lim, kk in ((100, 0x13), (150, 0x16), (200, 0x14), (250, 0x17), (300, 0x15)):
            if turn < lim and kind == kk and not slot9_running(w):
                kind = -1
        w.trace.append(('victim', kind, victim))
        if kind == 0:
            tech_list = w.hooks.tech_choices(victim)
            w.effects.append(("tech_choices", victim, tuple(tech_list)))
            if len(tech_list) < 1:
                kind = -1
        if kind == 0xF and p_i32(w, victim, P_TREASURY) < 100:
            kind = -1
        if kind == 1:
            col = pick_colony_habitable(w, victim)
            if col == -1:
                kind = -1
        if kind in (4, 5):
            other = pick_contact(w, victim)
            if other == -1 or pl.u8(victim, P_TREATY + other) >= 4:
                kind = -1
        if kind == 8:
            ship = pick_ship(w, victim)
            if ship == -1:
                kind = -1
        if kind == 10:
            if pl.u8(victim, P_POLLUTION_PROOF) == 1:
                kind = -1
            else:
                col = pick_colony_not_barren(w, victim)
                if col == -1:
                    kind = -1
        if kind == 0xB:
            col = pick_colony_rich(w, victim)
            if col == -1:
                kind = -1
        if kind == 0xC:
            col = pick_colony_poor(w, victim)
            if col == -1:
                kind = -1
        if kind == 0xE and pl.i16(victim, P_THREAT) < 4:
            kind = -1
        if kind == 0xD:
            kind = -1
        if kind == 0x10:
            col = pick_colony(w, victim, True)
            if col == -1 or colony_event(w, col) != -1:
                kind = -1
        if kind == 0x11:
            col = pick_colony(w, victim, False)
            ok = False
            if col != -1:
                busy = colony_event(w, col) != -1          # kind 16 / 25 / 14 / 24 / 2 already on it: refused
                mp = w.hooks.max_pop(col, victim)
                w.effects.append(("max_pop", col, victim, mp))
                ok = (mp & 0xFFFF) != g.colonies.u8(col, COL_POP) and not busy
            if not ok:
                kind = -1
        if kind == 0x1C:
            fleet = w.hooks.fleet_pick(victim)
            w.effects.append(("fleet_pick", victim, fleet))
            if fleet[0] == 0:
                kind = -1
        if kind in (0x1A, 0x1B):
            ship = pick_ship(w, victim)
            if ship == -1:
                kind = -1
        if kind == -1:
            tries += 1
            continue
        _fill_slot(w, kind, victim, tech_list, col, other, ship, fleet)
        w.stats[('new', kind)] = w.stats.get(('new', kind), 0) + 1
        if w.st(kind) == 0:
            w.stats[('cancel', kind)] = w.stats.get(('cancel', kind), 0) + 1
        tries += 1
    domination_tally(w)
    if w.rnd(0x28) == 1 and w.stardate - 35000 > 50 and w.mode == 0:
        w.g.events.w8(31, 1, 6)
        w.g.events.w16(31, 5, u16(w.rnd(4) - 1))


def _fill_slot(w: Ev, kind: int, victim: int, tech_list: list[int], col: int, other: int, ship: int,
               fleet: tuple) -> None:
    """Writes a new event of this kind into its slot."""
    g, ev, pl = w.g, w.g.events, w.g.players
    ev.w8(kind, 1, 1)
    ev.w8(kind, 2, 0xFF)
    ev.w16(kind, 3, NONE16)
    w.last_event = w.stardate
    ev.w16(kind, 5, NONE16)
    ev.w16(kind, 7, NONE16)
    w.delay = 0
    ev.w8(kind, 0, victim & 0xFF)
    done = False
    if kind == 0:
        ev.w16(kind, 3, tech_list[0])
        ev.w16(kind, 5, 0)
        if len(tech_list) > 1:
            ev.w16(kind, 5, tech_list[1])
    elif kind == 1:
        ev.w16(kind, 3, g.colonies.u16(col, COL_PLANET))
    elif kind == 2:
        c = pick_colony(w, victim, True)
        ev.w16(kind, 3, c)
        if c != -1 and colony_event(w, c) == -1:
            amt = u16((w.rnd(5) + 10 + w.difficulty) * 10)
            ev.w16(kind, 5, amt)
            ev.w16(kind, 7, amt)
            ev.w8(kind, 2, (w.rnd(5) + 10 - w.difficulty) & 0xFF)
        else:
            w.set_st(kind, EV_FREE)
            ev.w8(kind, 0, 0xFF)
    elif kind == 3:
        if p_i32(w, victim, P_RESEARCH_ACC) < 10:
            w.cancel(kind)
    elif kind in (4, 5):
        ev.w16(kind, 3, other)
    elif kind == 6:
        ev.w16(kind, 3, tdiv(w.stardate - 35000, 20) * 100 + 100)
    elif kind == 7:
        c = pick_colony(w, victim, True)
        ev.w16(kind, 3, c)
        if c == -1:
            w.cancel(kind)
    elif kind == 8:
        ev.w16(kind, 3, ship)
    elif kind == 9:
        ev.w8(kind, 2, 0)
    elif kind in (10, 0xB, 0xC):
        ev.w16(kind, 3, g.colonies.u16(col, COL_PLANET))
    elif kind == 0xE:
        st = pick_star_owned(w, victim)
        ev.w16(kind, 3, st)
        if st == -1 or star_event(w, st) != -1:
            w.cancel(kind)
        else:
            a = pirate_strength(w, st)
            ev.w16(kind, 5, a)
            ev.w16(kind, 7, a)
            if s16(a) - 1 < 0:
                w.cancel(kind)
    elif kind == 0xF:
        st = pick_star_owned(w, victim)
        ev.w16(kind, 3, st)
        if st != -1:
            amt = (pl.u32(victim, P_TREASURY) * (w.rnd(0x15) + 0x1D) & 0xFFFFFFFF) // 100
            ev.w16(kind, 5, amt)
        else:
            w.cancel(kind)
    elif kind == 0x10:
        ev.w16(kind, 3, col)
        r = 2 * w.difficulty + w.rnd(8)
        a = s16(colony_research(w, col) * r)
        ev.w16(kind, 5, a)
        ev.w16(kind, 7, a)
        if a < 1:
            w.cancel(kind)
    elif kind == 0x11:
        ev.w8(kind, 2, 0)
        ev.w16(kind, 3, col)
    elif 0x13 <= kind <= 0x17:
        st = pick_star_owned(w, victim)
        ev.w16(kind, 3, st)
        if st == -1:
            w.set_st(kind, EV_FREE)
        ev.w8(kind, 0, 0xFF)
    elif kind == 0x18:
        st = pick_star_colonized(w)
        ev.w16(kind, 3, st)
        if st == -1 or star_event(w, st) != -1:
            w.cancel(kind)
        else:
            t = (w.rnd(5) + 10 - w.difficulty) & 0xFF
            ev.w8(kind, 2, t)
            ev.w16(kind, 5, 0)
            tot = 0
            for k in range(5):
                pn = star_orbit(w, st, k)
                if pn != -1 and g.planets.i16(pn, PL_COLONY) != -1:
                    tot = s16(tot + colony_research(w, g.planets.i16(pn, PL_COLONY)))
            ev.w16(kind, 5, u16(s8(t) * tot))
            ev.w16(kind, 7, u16(s8(t) * tot))
    elif kind == 0x19:
        st = pick_star_owned(w, victim)
        ev.w16(kind, 3, st)
        ev.w8(kind, 2, 0)
        if st == -1 or star_event(w, st) != -1:
            w.cancel(kind)
    elif kind == 0x1A:
        ev.w8(kind, 2, 0)
    elif kind == 0x1B:
        ev.w8(kind, 1, 3)
        ev.w8(kind, 2, 0)
        ev.w16(kind, 3, ship)
    elif kind == 0x1C:
        ev.w16(kind, 3, fleet[1])
        ev.w16(kind, 5, fleet[2])


# === per-turn effects (0x206a2) =====================================================================================
def damage_request(w: Ev, kind: str, colony: int) -> bytes:
    """0x23780 (impact), 0x23833 (industrial accident), 0x238a8 (quake): the damage request given to the colony damage
    routine (0x49 bytes): byte 0 = 0xFF, byte 1 = colony, byte 2 = 1, and the strength."""
    g = w.g
    req = bytearray(0x49)
    req[0], req[1], req[2] = 0xFF, colony & 0xFF, 1
    pop = g.colonies.u8(colony, COL_POP)
    nb = sum(1 for i in range(0x31) if g.colonies.u8(colony, COL_BUILDINGS + i) != 0)
    if kind == "impact":
        r = w.rnd(3) + w.rnd(3)
        d = tdiv(s16(r * s16(nb + pop)), 10)
        struct.pack_into("<H", req, 3, u16(d if s16(d) != 0 else 1))
    elif kind == "accident":
        req[3], req[4], req[5] = 1, 0, 1
        r = w.rnd(3) + w.rnd(3)
        struct.pack_into("<H", req, 6, u16(tdiv(r * pop, 10)))
    else:
        r = w.rnd(3) + w.rnd(2)
        d = tdiv(s16(r * s16(nb + pop)), 10)
        struct.pack_into("<H", req, 3, u16(d if s16(d) != 0 else 1))
    return bytes(req)


def apply_damage(w: Ev, kind: str, colony: int) -> bytes:
    """Asks the hooks for the damage to a colony and records the request."""
    req = damage_request(w, kind, colony)
    w.effects.append(("damage", req))
    return w.hooks.damage(req)


def quake_step(w: Ev, k: int) -> None:
    """0x238a8 and the code after it: the quake's damage is run; a = low word of the result, b = number of building
    flags that came back as 1 (counted over 49 entries)."""
    c = w.tgt(k)
    resp = apply_damage(w, "quake", c)
    w.g.events.w16(k, 5, struct.unpack_from("<H", resp, 0x0C)[0])
    w.g.events.w16(k, 7, sum(1 for i in range(0x31) if resp[0x0E + i] == 1))


def recalc(w: Ev, colony: int) -> None:
    """Records that the colony has to be recalculated."""
    w.effects.append(("recalc", colony))


def turn_effects(w: Ev) -> None:
    """0x206a2: the state machine and the effect of every kind, run once per turn after the creation."""
    g, ev, pl = w.g, w.g.events, w.g.players
    if ev.u8(19, 1) == 4:
        ev.w8(19, 1, 3)
    for k in range(KINDS):
        s = w.st(k)
        if s == 5:
            w.set_st(k, 3)
        s = w.st(k)
        if s in (4, 6):
            w.set_st(k, 2)
        if w.st(k) not in (1, 2):
            continue
        if w.st(k) == 1:
            w.set_st(k, 6)
        _effect(w, k)


def _effect(w: Ev, k: int) -> None:
    """Carries out the running event of kind k for this turn."""
    w.stats[('run', k)] = w.stats.get(('run', k), 0) + 1
    g, ev, pl = w.g, w.g.events, w.g.players
    subj = s8(w.subj(k))
    tgt = w.tgt(k)

    def done():
        """Ends the event with its news still to show."""
        w.set_st(k, EV_DONE_NEWS)

    def tick_end(roll_state: bool = True):
        """timer > 4: 1 in 20 ends it; timer > 20 ends it; the timer counts up."""
        if roll_state and w.timer(k) > 4:
            if w.rnd(20) == 1:
                done()
        if w.timer(k) > 20:
            done()
        ev.w8(k, 2, ev.u8(k, 2) + 1)

    if k == 0:
        w.effects.append(("gain_tech", subj, tgt))
        if w.a(k) != 0:
            w.effects.append(("gain_tech", subj, w.a(k)))
        done()
    elif k == 1:
        p = g.planets
        old = p.u8(tgt, PL_TYPE)
        p.w8(tgt, PL_TYPE, 8)
        p.w8(tgt, PL_FOOD, p.u8(tgt, PL_FOOD) + PLANET_FOOD[8] - PLANET_FOOD[old])
        c = p.i16(tgt, PL_COLONY)
        if c != -1:
            recalc(w, c)
            w.effects.append(("planet_changed", c, 0x2C))
        done()
    elif k == 2:
        if w.st(k) != EV_NEW_NEWS:
            star = g.planets.u8(col_planet(w, tgt), PL_STAR)
            ev.w16(k, 5, w.a(k) - ships_in_orbit(w, star))
            if w.a(k) < 1:
                done()
            else:
                ev.w8(k, 2, ev.u8(k, 2) - 1)
                if w.timer(k) <= 0:
                    apply_damage(w, "impact", tgt)
                    done()
            if w.rnd(20) == 1:
                if w.b(k) != w.a(k):
                    w.set_st(k, EV_RUN_NEWS)
    elif k == 3:
        v = s16(w.rnd(50) + 0x32)
        acc = p_i32(w, subj, P_RESEARCH_ACC)
        if v > acc:
            v = s16(acc)
        ev.w16(k, 3, v)
        ev.w16(k, 5, pl.u8(subj, P_RESEARCH_TARGET))
        p_w32(w, subj, P_RESEARCH_ACC, acc - v)
        done()
    elif k in (4, 5):
        w.effects.append(("relation", -100 if k == 4 else 100, subj, tgt, 0))
        done()
    elif k == 6:
        p_w32(w, subj, P_TREASURY, p_i32(w, subj, P_TREASURY) + tgt)
        done()
    elif k == 7:
        done()
        quake_step(w, k)
        if w.a(k) < 1 and w.b(k) < 1:
            w.cancel(k)
        recalc(w, tgt)
    elif k == 8:
        ld = g.ships.i16(tgt, SH_LEADER)
        if ld != -1:
            ev.w16(k, 5, ld)
            w.effects.append(("leader_lost", ld))
        w.effects.append(("ship_lost", tgt))
        done()
    elif k == 9:
        if w.st(k) == EV_RUNNING:
            if w.timer(k) > 4 and w.rnd(20) == 1:
                done()
            if w.timer(k) > 20:
                done()
            ev.w8(k, 2, ev.u8(k, 2) + 1)
    elif k == 10:
        c = g.planets.i16(tgt, PL_COLONY)
        if c != -1:
            apply_damage(w, "accident", c)
            recalc(w, g.planets.i16(tgt, PL_COLONY))
        done()
    elif k in (11, 12):
        r = g.planets.u8(tgt, PL_RICH)
        if k == 11:
            nr = r - 1 if r - 1 > 0 else 0
        else:
            nr = r + 2 if r + 2 <= 4 else 4
        g.planets.w8(tgt, PL_RICH, nr)
        c = g.planets.i16(tgt, PL_COLONY)
        if c != -1:
            recalc(w, c)
        done()
    elif k == 14:
        if w.st(k) != EV_NEW_NEWS:
            pct = s16(tdiv(w.a(k) * 100, w.b(k)))
            if w.rnd(100) <= pct:
                for p in range(num_players(w)):
                    if star_mask_has(w, tgt, p) and pl.i16(p, P_THREAT) > 0:
                        pl.w16(p, P_THREAT, pl.u16(p, P_THREAT) - 1)
            ev.w16(k, 5, w.a(k) - ships_in_orbit(w, tgt))
            if w.a(k) <= 0:
                done()
    elif k == 15:
        p_w32(w, subj, P_TREASURY, p_i32(w, subj, P_TREASURY) - w.a(k))
        if p_i32(w, subj, P_TREASURY) < 0:
            p_w32(w, subj, P_TREASURY, 0)
        done()
    elif k == 16:
        if w.st(k) != EV_NEW_NEWS:
            ev.w16(k, 5, w.a(k) - s16(colony_research(w, tgt)))
            recalc(w, tgt)
            if w.a(k) < 1:
                done()
            if w.timer(k) > 4 and w.rnd(20) == 1:
                w.set_st(k, EV_RUN_NEWS)
            ev.w8(k, 2, ev.u8(k, 2) + 1)
    elif k == 17:
        if w.st(k) == EV_RUNNING:
            recalc(w, tgt)
            tick_end()
    elif k == 18:
        ev.w16(k, 3, pl.u8(subj, P_RESEARCH_TARGET))
        w.effects.append(("research_complete", subj, pl.u8(subj, P_RESEARCH_TARGET), 1))
        p_w32(w, subj, P_RESEARCH_ACC, 0)
        pl.w8(subj, P_RESEARCH_TARGET, 0)
        done()
    elif 19 <= k <= 23:
        if w.st(k) == EV_NEW_NEWS:
            w.effects.append(("spawn_monster", 10 + k - 19, tgt, 1))
        else:
            if w.timer(k) > 4:
                done()
            if w.a(k) != -1:
                done()
    elif k == 24:
        if w.st(k) != EV_NEW_NEWS:
            for o in range(5):
                pn = star_orbit(w, tgt, o)
                if pn != -1:
                    c = g.planets.i16(pn, PL_COLONY)
                    if c != -1:
                        ev.w16(k, 5, w.a(k) - s16(colony_research(w, c)))
                        recalc(w, c)
            if w.a(k) < 1:
                done()
            else:
                ev.w8(k, 2, ev.u8(k, 2) - 1)
                if w.timer(k) <= 0:
                    for o in range(5):
                        pn = star_orbit(w, tgt, o)
                        if pn != -1:
                            g.planets.w8(pn, PL_TYPE, 1)
                            c = g.planets.i16(pn, PL_COLONY)
                            if c != -1:
                                w.effects.append(("colony_dies", c, -1))
                    done()
            if w.rnd(20) == 1 and w.st(k) != EV_DONE_NEWS:
                w.set_st(k, EV_RUN_NEWS)
    elif k == 25:
        if w.st(k) == EV_RUNNING:
            for o in range(5):
                pn = star_orbit(w, tgt, o)
                if pn != -1:
                    c = g.planets.i16(pn, PL_COLONY)
                    if c != -1:
                        recalc(w, c)
            tick_end()
    elif k == 26:
        if w.st(k) == EV_RUNNING:
            if w.timer(k) > 4 and w.rnd(20) == 1:
                done()
            if w.timer(k) > 20:
                done()
            if w.st(k) != EV_DONE_NEWS:
                w.effects.append(("ship_lost_of", subj))
                ev.w8(k, 0, pick_victim(w, GOOD[k]) & 0xFF)
            ev.w8(k, 2, ev.u8(k, 2) + 1)
    elif k == 27:
        if w.st(k) == EV_RUNNING:
            tick_end()
    elif k >= 28:
        done()
