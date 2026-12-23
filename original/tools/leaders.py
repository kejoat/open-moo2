# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Leader rules of Master of Orion II 1.31 as a Python model (issue #112): the hiring pool (offers), experience and
levels, hiring and releasing, travel timers, death, and the assignment of a leader to a ship or a colony.

Own names throughout. The state is the leader table (67 records of 59 bytes, layout in docs/re/formats/save.md part 2
and 4), the eight 0xEA9-byte player records (as in `diplomacy.py`), the ship table (0x81 bytes per ship: owner +0x63,
leader +0x74) and the star table (0x71 bytes per star: special +0x28, colony leader of empire n at +0x42 + n), plus the
stardate and the empire count. Every function mirrors one routine of the original and is checked against it with the
routine oracle (original/tools/oracle/check_leaders.py: whole leader / player / ship / star tables, effect lists and
random state compared, plus a negative control). Rules: docs/re/leaders.md.

What leaves the leader code is reported through `World.effects`, not applied: the recalculation of the colonies of a
star or an empire after a level change or an assignment (`recalc_star`, `recalc_empire`), and the technologies a hired
leader brings (`gain_tech`, decided by `World.tech_gate`, the original's availability test, which research.py checks on
its own).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable

from diplomacy import Dip, REC, s8, s16, cdiv

# --- leader record (59 bytes, own names) -----------------------------------------------------------------------------
LEADERS = 67
LREC = 59
L_KIND = 0x23           # 0 ship officer, 1 colony leader
L_EXP = 0x24            # u16 experience (add and cap in s16 arithmetic)
L_SKILLS = 0x26         # u32 common skill bits
L_SPECIAL = 0x2A        # u32 special skill bits (officer or colony skills by the leader's kind)
L_GIFT = 0x2E           # u8[3] technologies the leader brings when hired
L_HIRE_VALUE = 0x32     # u16
L_ASSIGNED = 0x35       # s16 ship number (kind 0) or star number (kind 1), -1 none
L_TIMER = 0x37          # s8 offer age (status 4) / travel turns left (status 1)
L_LEVEL_CHANGED = 0x38  # u8
L_STATUS = 0x39         # u8 0xFF none, 0xFE dead, 0 idle, 1 assigned, 2 limbo, 3, 4 offered, 5 marooned
L_EMPLOYER = 0x3A       # s8 empire, -1 none

ST_NONE, ST_DEAD, ST_IDLE, ST_ASSIGNED, ST_LIMBO, ST_OFFERED, ST_MAROONED = 0xFF, 0xFE, 0, 1, 2, 4, 5
OFFER_LIFETIME = 29     # an offer is withdrawn when its timer passes this value
MAX_PER_KIND = 4        # offers + hires of one kind per empire
MAX_TOTAL = 8           # the roll for a new offer needs fewer than this many (both kinds, status 0 / 1 / 3 / 4)
LEVEL_START = (0, 60, 150, 300, 500, 1000)   # experience at which level 0..5 starts (a release resets to the next one)
MAX_EXP = 30000
LEADER_NEVER_OFFERED = (0x41, 0x42)

# --- player record fields -------------------------------------------------------------------------------------------
O_GOVERNMENT = 0x89F    # u8 (class = government / 2)
O_PICK_BIG = 0x8B3      # u8: race pick that raises the offer pool (+10 candidates, +5 chance)
O_PICK_SMALL = 0x8B2    # u8: race pick that lowers it (half the pool, -10 chance); also the start-of-game pool order
O_PICK_FAMOUS = 0x8BD   # u8: leaders reach level 5
O_PENDING_OFFER = 0x5A1  # s8: the leader offered to the empire this turn, -1 none
O_LAST_HIRE = 0xE6A     # u16 stardate x 10 of the last offer / hire
O_HIRED_FLAG = 0xE75    # u8

# --- skill table (54 entries of 18 bytes at 0x175215): mask at +4, kind at +8 (0 common word, 1 officer, 2 colony) -----
SKILL_FAMOUS_A, SKILL_FAMOUS_B = 0x40, 0x80          # common word, idx 10 / 11
BOOST_CHANCE_MASKS = (0x40, 0x80)                    # the same two bits raise the offer chance

M32 = 0xFFFFFFFF
START_STARDATE = 35000
GOV_GIFT_TECH = {0: 0x2A, 1: 0x5C, 2: 0x41, 3: 0x4D}   # leader 0x2f brings the tech of the empire's government class


def level_of_exp(exp: int, famous: bool) -> int:
    """0..5 by experience (s16): below 60 / 150 / 300 / 500 levels 0..3, otherwise 4, and 5 from 1000 with the flag."""
    e = s16(exp)
    if e < 60:
        return 0
    if e < 150:
        return 1
    if e < 300:
        return 2
    if e < 500:
        return 3
    return 5 if e >= 1000 and famous else 4


@dataclass
class World:
    """The tables the leader rules work on."""
    d: Dip                                   # player table (d.t), empire count (d.n), generator (d.rng)
    leaders: bytearray                       # 67 x 59
    ships: bytearray                         # nships x 0x81
    stars: bytearray                         # nstars x 0x71
    nstars: int = 0
    stardate: int = 35000                    # global 0x18AFD8 (u16 meaning in places: stardate x 10)
    tech_gate: Callable[[int, int], bool] = lambda p, t: True
    effects: list = field(default_factory=list)
    rule_tweak: int = 0                      # negative control only

    @property
    def rng(self):
        return self.d.rng

    def rnd(self, n: int) -> int:
        return self.d.rng.rnd(n)

    # field access -----------------------------------------------------------------------------------------------
    def lb(self, lid: int, off: int) -> int:
        return self.leaders[lid * LREC + off]

    def sb(self, lid: int, off: int) -> int:
        return s8(self.leaders[lid * LREC + off])

    def set_lb(self, lid: int, off: int, v: int) -> None:
        self.leaders[lid * LREC + off] = v & 0xFF

    def l16(self, lid: int, off: int) -> int:
        """Read and write fields of the leader, player and ship records."""
        r = lid * LREC + off
        return self.leaders[r] | self.leaders[r + 1] << 8

    def set_l16(self, lid: int, off: int, v: int) -> None:
        r = lid * LREC + off
        self.leaders[r] = v & 0xFF
        self.leaders[r + 1] = (v >> 8) & 0xFF

    def l32(self, lid: int, off: int) -> int:
        r = lid * LREC + off
        return int.from_bytes(self.leaders[r:r + 4], "little")

    def pb(self, p: int, off: int) -> int:
        return self.d.t[p * REC + off]

    def set_pb(self, p: int, off: int, v: int) -> None:
        self.d.t[p * REC + off] = v & 0xFF

    def set_p16(self, p: int, off: int, v: int) -> None:
        self.d.t[p * REC + off] = v & 0xFF
        self.d.t[p * REC + off + 1] = (v >> 8) & 0xFF

    def p16(self, p: int, off: int) -> int:
        return self.d.t[p * REC + off] | self.d.t[p * REC + off + 1] << 8

    # ship / star fields
    def ship16(self, i: int, off: int) -> int:
        r = i * 0x81 + off
        return self.ships[r] | self.ships[r + 1] << 8

    def set_ship16(self, i: int, off: int, v: int) -> None:
        r = i * 0x81 + off
        self.ships[r] = v & 0xFF
        self.ships[r + 1] = (v >> 8) & 0xFF


# --- levels ---------------------------------------------------------------------------------------------------------
def officer_level(w: World, lid: int) -> int:
    """0x94951: level 0..5 of a leader: the famous flag is the employer's pick +0x8BD (none without an employer or for
    leader 66), capped at 5 (the routine returns the capped level)."""
    famous = False
    if lid != 66:
        e = w.sb(lid, L_EMPLOYER)
        famous = w.pb(e & 0xFF, O_PICK_FAMOUS) != 0
    return min(level_of_exp(w.l16(lid, L_EXP), famous), 5)


def level_for_roll(w: World, lid: int) -> int:
    """The level the offer routines use: an unemployed leader counts without the famous flag, others by 0x94951."""
    if w.sb(lid, L_EMPLOYER) == -1:
        return min(level_of_exp(w.l16(lid, L_EXP), False), 5)
    return officer_level(w, lid)


# --- counting -------------------------------------------------------------------------------------------------------
def counts_towards_limit(w: World, lid: int) -> bool:
    """0x9773f: status 0, 1, 4 or 3 (hired, travelling, offered, one more state)."""
    return w.lb(lid, L_STATUS) in (0, 1, 4, 3)


def count_kind(w: World, p: int, kind: int) -> int:
    """0x9776c (kind 0) and 0x977af (kind 1): leaders of the kind that belong to empire p and count towards the limit."""
    n = 0
    for lid in range(LEADERS):
        if w.sb(lid, L_EMPLOYER) == p and w.lb(lid, L_KIND) == kind and counts_towards_limit(w, lid):
            n += 1
    return n


def turns_played(w: World) -> int:
    """0x64395: stardate global minus 35000 (one per turn)."""
    return w.stardate - START_STARDATE


# --- the offer roll -------------------------------------------------------------------------------------------------
def offer_chance(w: World, p: int) -> int:
    """0x9781d: percent chance that empire p is offered a new leader this turn (0 in the first four turns).

    score = turns since the last offer (or since the start, when none was made) + 1, +5 with pick 0x8B3, -10 with pick
    0x8B2; plus for every employed leader (status 0 or 1) of the empire with a famous-hero skill: level + 1 (first
    skill) or (level + 1) x 15 / 10 (second); divided by (officers + colony leaders + 1), at least 1."""
    nship = count_kind(w, p, 0)
    ncol = count_kind(w, p, 1)
    t = turns_played(w)
    if t < 5:
        return 0
    last = w.p16(p, O_LAST_HIRE)
    base = t if last == 0 else (w.stardate - last) & 0xFFFF
    score = s16(base + 1)
    if w.pb(p, O_PICK_BIG):
        score = s16(score + 5)
    if w.pb(p, O_PICK_SMALL):
        score = s16(score - 10)
    for lid in range(LEADERS):
        lvl = level_for_roll(w, lid) + 1
        if w.sb(lid, L_EMPLOYER) == p and w.lb(lid, L_STATUS) in (0, 1):
            sk = w.l32(lid, L_SKILLS)
            if sk & SKILL_FAMOUS_A:
                score = s16(score + lvl)
            elif sk & SKILL_FAMOUS_B:
                score = s16(s16(score) + cdiv(lvl * 15, 10))
    den = max(nship + ncol + 1, 1)
    return cdiv(s16(score), den)


def offer_candidate(w: World, lid: int) -> bool:
    """0x97c2d: unemployed, status 0xFF, not one of the two reserved records (0x41, 0x42)."""
    return w.sb(lid, L_EMPLOYER) == -1 and lid not in LEADER_NEVER_OFFERED and w.lb(lid, L_STATUS) == 0xFF


def offer_pick(w: World, p: int) -> int:
    """0x97b2d: pick the leader to offer: up to 101 draws of rnd(range) - 1, the range = turns / 5 + 10 + empires (+10
    with pick 0x8B3, halved with pick 0x8B2, at most 0x43); a draw is taken when the record is a candidate and its kind
    still has room (fewer than 4 of that kind for the empire). Returns the record or -1."""
    nship = count_kind(w, p, 0)
    ncol = count_kind(w, p, 1)
    rng_ = s16(cdiv(turns_played(w), 5)) + 10 + s16(w.d.n)
    if w.pb(p, O_PICK_BIG):
        rng_ += 10
    elif w.pb(p, O_PICK_SMALL):
        rng_ = s16(rng_)
        rng_ = (rng_ - (1 if rng_ < 0 else 0)) >> 1
    rng_ = s16(rng_)
    rng_ = rng_ if rng_ < 0x43 else 0x43
    found, tries, result = False, 0, -1
    while not found:
        lid = s16(w.rnd(rng_) - 1)
        room = (w.lb(lid, L_KIND) == 0 and nship < MAX_PER_KIND) or (w.lb(lid, L_KIND) == 1 and ncol < MAX_PER_KIND)
        if room and offer_candidate(w, lid):
            found = True
            result = lid
        tries += 1
        if tries > 100:
            found = True
    return result


def offer_make(w: World, p: int) -> int:
    """0x97ad4: choose a leader for empire p and mark it: the empire's pending offer (+0x5A1) = the record, the last
    offer stardate (+0xE6A) = now, the record's employer = p (status stays 0xFF until the empire's turn start, see
    `ai_step` / the offer window). Returns the record (-1: nothing found, the pending offer is cleared)."""
    lid = offer_pick(w, p)
    w.set_pb(p, O_PENDING_OFFER, lid)
    if lid > -1:
        w.set_p16(p, O_LAST_HIRE, w.stardate)
        w.set_lb(lid, L_EMPLOYER, p)
    return lid


def offer_roll(w: World, p: int) -> None:
    """0x97a66 (once per empire at the end of the turn): with fewer than 8 leaders (both kinds) and a chance above 0, a
    draw of rnd(100) - 1 below the chance makes an offer."""
    chance = offer_chance(w, p)
    total = count_kind(w, p, 0) + count_kind(w, p, 1)
    hit = False
    if total < MAX_TOTAL:
        if chance > 0 and s16(w.rnd(100) - 1) < s16(chance):
            hit = True
        if hit:
            offer_make(w, p)


# --- experience ------------------------------------------------------------------------------------------------------
def add_experience(w: World, p: int, lid: int, amount: int) -> None:
    """0x97c64: experience += amount (s16 wrap, then capped at 30000: values above 30000 become 30000); when the level
    changes, a colony leader with a star gets that star's colonies recalculated, and the record's flag +0x38 is set."""
    before = level_for_roll(w, lid)
    e = s16(w.l16(lid, L_EXP) + amount)
    w.set_l16(lid, L_EXP, e if e < 0x7531 else MAX_EXP)
    after = level_for_roll(w, lid)
    if after != before:
        if w.lb(lid, L_KIND) == 1 and s16(w.l16(lid, L_ASSIGNED)) != -1:
            w.effects.append(("recalc_star", s16(w.l16(lid, L_ASSIGNED)), p))
        w.set_lb(lid, L_LEVEL_CHANGED, 1)


def experience_pass(w: World) -> None:
    """0x92fda (every turn): each employed leader (status 0 or 1, with an employer) gains 1 experience."""
    for lid in range(LEADERS):
        if w.lb(lid, L_STATUS) in (0, 1) and w.sb(lid, L_EMPLOYER) != -1:
            add_experience(w, w.sb(lid, L_EMPLOYER), lid, 1)


# --- release, death, timers ------------------------------------------------------------------------------------------
def reset_experience(w: World, lid: int) -> None:
    """0x979a0: a released leader's experience is set to the start of the next level (nothing at level 5)."""
    famous = False
    e = w.sb(lid, L_EMPLOYER)
    if e != -1:
        famous = w.pb(e & 0xFF, O_PICK_FAMOUS) != 0
    lvl = level_of_exp(w.l16(lid, L_EXP), famous)
    if lvl + 1 < 6:
        w.set_l16(lid, L_EXP, LEVEL_START[lvl + 1])


def release(w: World, lid: int) -> None:
    """0x933f2: the leader goes back to the pool (status 0xFF, no employer, no assignment, timer 0); its experience is
    raised to the next level's start; a ship officer is taken off its ship, a colony leader off the star slot of the
    employer (a marooned one also clears the star's special)."""
    emp = w.sb(lid, L_EMPLOYER)
    reset_experience(w, lid)
    kind = w.lb(lid, L_KIND)
    asg = s16(w.l16(lid, L_ASSIGNED))
    if kind == 1:
        if asg != -1:
            if w.lb(lid, L_STATUS) == ST_MAROONED:
                w.stars[asg * 0x71 + 0x28] = 0
            if emp != -1 and s8(w.stars[asg * 0x71 + 0x42 + emp]) == lid:
                w.stars[asg * 0x71 + 0x42 + emp] = 0xFF
    elif kind == 0:
        if emp != -1 and asg != -1:
            if w.ships[asg * 0x81 + 0x63] == emp and s16(w.ship16(asg, 0x74)) == lid:
                w.set_ship16(asg, 0x74, 0xFFFF)
    w.set_lb(lid, L_TIMER, 0)
    w.set_lb(lid, L_STATUS, 0xFF)
    w.set_l16(lid, L_ASSIGNED, 0xFFFF)
    w.set_lb(lid, L_EMPLOYER, 0xFF)


def timers(w: World) -> None:
    """0x934cf (every turn): an offered leader (status 4) ages by one and is withdrawn when the age passes 29; a leader on
    the way (status 1) with a positive timer counts down, and a colony leader that arrives (0) recalculates its
    star's colonies."""
    for lid in range(LEADERS):
        st = w.lb(lid, L_STATUS)
        if st == ST_OFFERED:
            w.set_lb(lid, L_TIMER, w.lb(lid, L_TIMER) + 1)
            if w.sb(lid, L_TIMER) > OFFER_LIFETIME:
                release(w, lid)
        elif st == ST_ASSIGNED and w.sb(lid, L_TIMER) > 0:
            w.set_lb(lid, L_TIMER, w.lb(lid, L_TIMER) - 1)
            if w.lb(lid, L_TIMER) == 0 and w.lb(lid, L_KIND) == 1:
                w.effects.append(("recalc_star", s16(w.l16(lid, L_ASSIGNED)), w.sb(lid, L_EMPLOYER)))


def unassign(w: World, lid: int) -> None:
    """0x944a3: back to idle (status 0, timer 0, no assignment), clearing the ship's or the star slot's leader field; a
    colony leader recalculates the empire (the assignment byte of the star slot is the employer)."""
    emp = w.sb(lid, L_EMPLOYER)
    asg = s16(w.l16(lid, L_ASSIGNED))
    kind = w.lb(lid, L_KIND)
    if asg != -1 and w.lb(lid, L_STATUS) != ST_MAROONED:
        if kind == 0:
            if lid == s16(w.ship16(asg, 0x74)):
                w.set_ship16(asg, 0x74, 0xFFFF)
        elif kind == 1:
            w.stars[asg * 0x71 + 0x42 + emp] = 0xFF
    w.set_lb(lid, L_STATUS, 0)
    w.set_lb(lid, L_TIMER, 0)
    w.set_l16(lid, L_ASSIGNED, 0xFFFF)
    if w.lb(lid, L_KIND) == 1:
        w.effects.append(("recalc_empire", emp))


def die(w: World, lid: int) -> None:
    """0x941c6: the leader's ship or star slot loses it, status 0xFE (dead), timer 0, no assignment; a colony leader
    recalculates the empire."""
    asg = s16(w.l16(lid, L_ASSIGNED))
    emp = w.sb(lid, L_EMPLOYER)
    kind = w.lb(lid, L_KIND)
    if asg > -1:
        if kind == 1:
            if -1 < emp < 8:
                w.stars[asg * 0x71 + 0x42 + emp] = 0xFF
        else:
            w.set_ship16(asg, 0x74, 0xFFFF)
    w.set_lb(lid, L_STATUS, ST_DEAD)
    w.set_lb(lid, L_TIMER, 0)
    w.set_l16(lid, L_ASSIGNED, 0xFFFF)
    if w.lb(lid, L_KIND) == 1:
        w.effects.append(("recalc_empire", emp))


def clear_limbo(w: World) -> None:
    """0x94376: every leader in limbo (status 2) becomes idle (status 0, timer 0)."""
    for lid in range(LEADERS):
        if w.lb(lid, L_STATUS) == ST_LIMBO:
            w.set_lb(lid, L_STATUS, 0)
            w.set_lb(lid, L_TIMER, 0)


# --- hiring ----------------------------------------------------------------------------------------------------------
def gift_techs(w: World, p: int, lid: int) -> None:
    """0x99223: a hired leader brings technologies (those the empire may get, by the availability test): the three ids at
    +0x2E..+0x30, or for leader 0x2f the tech of the empire's government class. A hired ship officer with one of the two
    skills (officer skill table entries 18 / 19) sets the empire's `hired flag` (+0xE75)."""
    if lid == 0x2F:
        tech = GOV_GIFT_TECH.get(cdiv(s8(w.pb(p, O_GOVERNMENT)), 2) & 0xFF, 0)
        if w.tech_gate(p, tech):
            w.effects.append(("gain_tech", p, tech))
    else:
        for k in range(3):
            t = w.lb(lid, L_GIFT + k)
            if t != 0 and w.tech_gate(p, t):
                w.effects.append(("gain_tech", p, t))
    if w.lb(lid, L_KIND) == 0 and (w.l32(lid, L_SPECIAL) & 0x10 or w.l32(lid, L_SPECIAL) & 0x20):
        w.set_pb(p, O_HIRED_FLAG, 1)


def commit(w: World, lid: int, p: int, hire: bool) -> None:
    """0x9718f: give leader `lid` to empire p, either as an offer (status 4) or hired (status 0, with the gift
    technologies). Of the other leaders of the same kind and employer (status not dead / not in play), at most 4 may
    exist: with 4 already there the oldest offer (largest positive timer) is released to make room, and with none
    to release nothing happens. A hired or offered colony leader recalculates the empire's colonies."""
    oldest, age, n = -1, 0, 0
    kind = w.lb(lid, L_KIND)
    for i in range(LEADERS):
        if i != lid and w.sb(i, L_EMPLOYER) == p and w.lb(i, L_STATUS) not in (0xFE, 0xFF) and w.lb(i, L_KIND) == kind:
            if w.lb(i, L_STATUS) == ST_OFFERED and s8(w.lb(i, L_TIMER)) > age:
                age = s8(w.lb(i, L_TIMER))
                oldest = i
            n += 1
    if n == MAX_PER_KIND:
        if oldest == -1:
            return
        release(w, oldest)
    w.set_lb(lid, L_TIMER, 0)
    w.set_lb(lid, L_EMPLOYER, p)
    w.set_lb(lid, L_STATUS, 0 if hire else ST_OFFERED)
    if hire:
        gift_techs(w, p, lid)
    if w.lb(lid, L_KIND) == 1:
        w.effects.append(("recalc_empire", p))


def assign_colony(w: World, p: int, lid: int, star: int, travel: int) -> None:
    """0x98ceb: send colony leader `lid` of empire p to `star`: the star's previous leader of the empire (if any) goes
    idle, the leader's old star slot is cleared, and the leader is on the way (status 1, timer = travel turns)."""
    prev = s8(w.stars[star * 0x71 + 0x42 + p])
    if 0 <= prev < 0x43:
        w.set_lb(prev, L_TIMER, 0)
        w.set_lb(prev, L_STATUS, 0)
        w.set_l16(prev, L_ASSIGNED, 0xFFFF)
    old = s16(w.l16(lid, L_ASSIGNED))
    if old > -1:
        w.stars[old * 0x71 + 0x42 + p] = 0xFF
    w.set_l16(lid, L_ASSIGNED, star)
    w.set_lb(lid, L_TIMER, travel)
    w.set_lb(lid, L_STATUS, 1)
    w.stars[star * 0x71 + 0x42 + p] = lid


def assign_ship(w: World, lid: int, ship: int, travel: int) -> None:
    """0x98dad: put officer `lid` on ship `ship` (status 1, timer = travel turns); the ship's previous officer goes idle,
    the officer's previous ship loses it."""
    prev = s16(w.ship16(ship, 0x74))
    if -1 < prev < 0x43:
        w.set_lb(prev, L_STATUS, 0)
        w.set_l16(prev, L_ASSIGNED, 0xFFFF)
        w.set_lb(prev, L_TIMER, 0)
    old = s16(w.l16(lid, L_ASSIGNED))
    if old > -1:
        w.set_ship16(old, 0x74, 0xFFFF)
    w.set_lb(lid, L_STATUS, 1)
    w.set_lb(lid, L_TIMER, travel)
    w.set_l16(lid, L_ASSIGNED, ship)
    w.set_ship16(ship, 0x74, lid)


# --- hire cost (checked in economy.py as well) ------------------------------------------------------------------------
SKILL_COST_DOUBLE, SKILL_NO_UPKEEP = 0x100, 0x200
FAMOUS_VALUE = {SKILL_FAMOUS_A: 600, SKILL_FAMOUS_B: 900}


def famous_bonus(w: World, p: int) -> int:
    """0x9488f: the largest famous-hero discount among the empire's employed leaders: (level + 1) x 60 (first skill) or
    x 90 (second skill), level by 0x94951."""
    best = 0
    for lid in range(LEADERS):
        if w.sb(lid, L_EMPLOYER) == p and w.lb(lid, L_STATUS) in (0, 1):
            sk = w.l32(lid, L_SKILLS)
            for mask, value in FAMOUS_VALUE.items():
                if sk & mask:
                    best = max(best, s16(cdiv((officer_level(w, lid) + 1) * value, 10)))
                    break
    return best


def officer_cost(w: World, p: int, lid: int) -> int:
    """0x97a2d: hire value x (level + 1) x 10 (level from experience without the famous flag, at most 5), doubled with
    the cost-double or no-upkeep skill, minus the famous-hero discount, at least 0."""
    level = min(level_of_exp(w.l16(lid, L_EXP), False), 5)
    cost = s16(s16(w.l16(lid, L_HIRE_VALUE)) * ((level + 1) * 10))
    bonus = famous_bonus(w, p)
    sk = w.l32(lid, L_SKILLS)
    if sk & SKILL_COST_DOUBLE or sk & SKILL_NO_UPKEEP:
        cost = s16(cost * 2)
    return max(cost - bonus, 0)


# --- the AI's turn start ----------------------------------------------------------------------------------------------
O_CONTROL = 0x28          # u8: 100 = human
O_NO_RESEARCH_FLAG = 0x59D  # u8: the AI wants research leaders only while this is 0
O_TREASURY = 0x32         # s32 BC


def ai_wants_leader(w: World, p: int, lid: int) -> bool:
    """Part of 0xd7439: an AI empire takes an offered leader when it has one of: a wealth skill (common bits 0x100 /
    0x200), a research skill (0x1000 / 0x2000, only while the empire's flag +0x59D is 0), a spy-attack skill (0x4000 /
    0x8000), a spy-defence skill (special-word bits 0x10000 / 0x20000), a spy-hunt skill (0x01 / 0x02), a famous-hero
    skill (0x40 / 0x80), a command-point skill (0x400 / 0x800), one of the two upper skills 0x80000 / 0x40000 while the
    empire's pick +0x8B2 is 0, or (for a ship officer) a helm or weapons skill (special 0x40 / 0x80, 0x4000 / 0x8000)."""
    b = lambda off, mask: (w.lb(lid, off) & mask) != 0  # noqa: E731
    if b(0x27, 0x02) or b(0x27, 0x01):
        return True
    if (b(0x27, 0x20) or b(0x27, 0x10)) and w.pb(p, O_NO_RESEARCH_FLAG) == 0:
        return True
    if b(0x27, 0x80) or b(0x27, 0x40) or b(0x28, 0x02) or b(0x28, 0x01):
        return True
    if b(0x26, 0x02) or b(0x26, 0x01) or b(0x26, 0x80) or b(0x26, 0x40) or b(0x27, 0x08) or b(0x27, 0x04):
        return True
    if (b(0x28, 0x08) or b(0x28, 0x04)) and w.pb(p, O_PICK_SMALL) == 0:
        return True
    if w.lb(lid, L_KIND) == 0 and (b(0x2B, 0x80) or b(0x2B, 0x40) or b(0x2A, 0x80) or b(0x2A, 0x40)):
        return True
    return False


def rescue_marooned(w: World, star: int, p: int) -> bool:
    """0x97f8d: the first leader marooned at `star` (status 5, assigned = star). The empire takes it (employer p, hired
    at once with its gift technologies, then idle) when it has fewer than 4 leaders of that kind; otherwise the leader
    goes back to the pool (and the star's special is cleared). Returns whether the empire had room."""
    room, found, freed, found_lid = False, False, -1, -1
    lid = 0
    while lid < LEADERS and not found:
        if w.lb(lid, L_STATUS) == ST_MAROONED and s16(w.l16(lid, L_ASSIGNED)) == star:
            n = count_kind(w, p, 0) if w.lb(lid, L_KIND) == 0 else count_kind(w, p, 1)
            found = True
            if n < MAX_PER_KIND:
                room = True
                found_lid = lid
            else:
                freed = lid
        lid += 1
    if freed != -1:
        release(w, freed)
    elif found and room:
        w.set_lb(found_lid, L_EMPLOYER, p)
        w.set_l16(found_lid, L_ASSIGNED, 0xFFFF)
        commit(w, found_lid, p, True)
        unassign(w, found_lid)
    return room


def ai_offers(w: World) -> None:
    """The first two parts of 0xd7439: every AI empire (control byte not 100), highest index first, decides about the
    leader offered to it (player +0x5A1): wanted (`ai_wants_leader`) and affordable (cost + 50 below the treasury) means
    hire (the cost is paid); wanted but too dear, or unwanted, means the leader stays offered (status 4). The pending offer is cleared. Then every star whose special is
    0x50 + an AI empire rescues the marooned leader there."""
    p = w.d.n
    while p > 0:
        p -= 1
        if w.pb(p, O_CONTROL) == 100:
            continue
        lid = s8(w.pb(p, O_PENDING_OFFER))
        if lid != -1:
            hire = False
            if ai_wants_leader(w, p, lid):
                cost = s16(officer_cost(w, p, lid))
                treasury = w.d.t[p * REC + O_TREASURY:p * REC + O_TREASURY + 4]
                tr = int.from_bytes(treasury, "little", signed=True)
                if cost + 0x32 < tr:
                    hire = True
                    tr = (tr - cost + (1 << 31)) % (1 << 32) - (1 << 31)
                    w.d.t[p * REC + O_TREASURY:p * REC + O_TREASURY + 4] = (tr & M32).to_bytes(4, "little")
            commit(w, lid, p, hire)
        w.set_pb(p, O_PENDING_OFFER, 0xFF)
    i = w.nstars
    while i > 0:
        i -= 1
        sp = s8(w.stars[i * 0x71 + 0x28])
        if 0x50 <= sp < 0x5A:
            p = sp - 0x50
            if w.pb(p, O_CONTROL) != 100:
                rescue_marooned(w, i, p)


# --- new game ---------------------------------------------------------------------------------------------------------
def initial_offers(w: World) -> None:
    """0x98489 (new game): two shuffles of the 67 records (10 and 25 random swaps). The empires with pick +0x8B2 get one
    leader offered (status 4) from the first shuffle, all others get two (the first two records of the second shuffle not
    yet used)."""
    used = [False] * LEADERS
    perm = list(range(LEADERS))
    for _ in range(10):
        a, b = w.rnd(10) - 1, w.rnd(10) - 1
        if a != b:
            perm[a], perm[b] = perm[b], perm[a]
    k = 0
    for p in range(w.d.n):
        if w.pb(p, O_PICK_SMALL) != 0:
            lid = perm[k]
            k += 1
            if lid > -1:
                w.set_lb(lid, L_STATUS, ST_OFFERED)
                w.set_lb(lid, L_EMPLOYER, p)
                used[lid] = True
    perm = list(range(LEADERS))
    for _ in range(25):
        a, b = w.rnd(25) - 1, w.rnd(25) - 1
        if a != b:
            perm[a], perm[b] = perm[b], perm[a]
    for p in range(w.d.n):
        if w.pb(p, O_PICK_SMALL) == 0:
            for _ in range(2):
                k = 0
                while used[perm[k]]:
                    k += 1
                lid = perm[k]
                if lid > -1:
                    w.set_lb(lid, L_STATUS, ST_OFFERED)
                    w.set_lb(lid, L_EMPLOYER, p)
                    used[lid] = True


# --- the per-turn driver ----------------------------------------------------------------------------------------------
def turn(w: World) -> None:
    """The leader steps of one turn in the original's order (0x136b3): the AI offers and rescues (0xd7439, first
    part), experience (0x92fda), timers (0x934cf), then one offer roll per empire, empire 0 first (0x97a66)."""
    ai_offers(w)
    experience_pass(w)
    timers(w)
    for p in range(w.d.n):
        offer_roll(w, p)
