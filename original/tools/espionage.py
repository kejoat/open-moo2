# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Espionage and sabotage rules of Master of Orion II 1.31 as a Python model (issue #102).

Own names throughout. The state is the table of up to eight 0xEA9-byte player records (as in `diplomacy.py`, whose `Dip`
object carries the table, the empire count, the generator and the difficulty), the leader table (67 x 59 bytes), the colony
table (0x169 bytes per colony) and a few globals. Every function mirrors one routine of the original and is verified
against it with the routine oracle (original/tools/oracle/check_espionage.py: whole player table, leader table, colony
table, globals, effect lists and random state compared, plus a negative control). Rules and field layout:
docs/re/espionage.md, docs/re/formats/save.md part 3.

Routines that only open screens or post messages are reported through `World.effects`; the tech gain (`player_gain_tech`)
is reported, not applied (it is checked on its own in research.py).
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable

import research as R
from diplomacy import Dip, REC, O_ELIM, O_CTL, O_CONTACT, O_TREATY, O_PERS, O_TRADE, O_RESEARCH, relation_event, s8, s16

# --- player record fields (own names) --------------------------------------------------------------------------------
O_TECH = 0x117         # u8[212]: 3 = technology known
O_TARGET_FIELD = 0x321  # u8: research field the empire is working on
O_NOCONTACT_CD = 0x806  # u8[8]: countdown; the AI sends no spies to an empire while it is not 0
O_GOVERNMENT = 0x89F   # u8
O_PICK_SPY = 0x8A8     # s8: race pick, added to both spy skill values
O_PICK_SPY10 = 0x8B8   # s8: race pick, x10 added to both skill values
O_PICK_FAMOUS = 0x8BD  # u8: leaders reach level 5
O_SPIES = 0xE57        # u8[8]: [o] = spies this empire has against empire o (low 6 bits = count, top 2 bits = mode);
#                        [self] = spies at home (pool and counter-espionage)

MODE_ESPIONAGE, MODE_SABOTAGE, MODE_HIDE = 0, 1, 2
MAX_SPIES = 63

# --- leader record (59 bytes) ----------------------------------------------------------------------------------------
LEADERS = 67
LREC = 59
L_EXP = 0x24           # u16 experience
L_SKILL_CHANCE = 0x26  # byte: bit 1 (0x02) = the skill that makes the leader hunt spies
L_SKILL_ATT = 0x27     # byte: 0x80 = master spy (attack value 3 x (level + 1)), 0x40 = spy (2 x (level + 1))
L_SKILL_DEF = 0x28     # byte: 0x02 = defence value 3 x level, 0x01 = 2 x level
L_STATUS = 0x39        # 0 idle, 1 assigned, 2 limbo, 3.. not employed
L_EMPLOYER = 0x3A      # s8

CLR = 0x169            # colony record size
C_OWNER, C_PLANET, C_BUILDINGS = 0, 2, 0x136
BUILDINGS = 49         # ids 0..48; id 9 can never be destroyed

GOV_DEFENCE = (0, 0, 10, 15, -10, -10, 15, 15)    # added to the defence value by the government 0..7
TECH_BONUS = ((43, 10), (114, 10), (147, 10), (173, 10), (182, 5))   # (tech id, value): each known tech adds to both values

M32 = 0xFFFFFFFF


def u32(v: int) -> int:
    return v & M32


@dataclass
class World:
    """Everything the espionage routines read besides the player table (which lives in `d.t`)."""
    d: Dip
    leaders: bytearray                       # 67 x 59 bytes
    colonies: bytearray                      # colony table, 0x169 bytes each
    ncol: int                                # colony count (global 0x191996)
    rt: R.Tables                             # research tables (field cost, app field)
    ro: R.Options                            # research options (tech-availability switches)
    building_cost: tuple                     # [49] u32 weights of the sabotage pick (cost column of the building table)
    skills: list = field(default_factory=lambda: [0] * 16)   # global 0x1A4E78: [2p] attack value, [2p + 1] defence value (s16)
    star_stat: list = field(default_factory=lambda: [0] * 8)   # s16 per empire at +10 of the table at 0x1A2204 (the AI starts spying only if > 0)
    blackout: Callable[[int], bool] = lambda lid: False   # leader on a mission at a blacked-out star (injected)
    effects: list = field(default_factory=list)
    rule_tweak: int = 0                      # negative control only: changes one rule value

    @property
    def rng(self):
        return self.d.rng

    def rnd(self, n: int) -> int:
        return self.d.rng.rnd(n)


# --- spy counts and modes (accessor routines) --------------------------------------------------------------------------
def spies(d: Dip, p: int, o: int) -> int:
    """0x1026cf: spies of empire p against empire o (p == o: the spies at home)."""
    return d.u8(p, O_SPIES, o) & 0x3F


def mode(d: Dip, p: int, o: int) -> int:
    """0x1026f1: mission mode of p's spies against o (0 espionage, 1 sabotage, 2 hide)."""
    return d.u8(p, O_SPIES, o) >> 6


def set_spies(d: Dip, p: int, o: int, n: int) -> None:
    """0x10278d: sets the count (low 6 bits of `n`), keeps the mode."""
    d.set8(p, O_SPIES, o, (d.u8(p, O_SPIES, o) & 0xC0) | (n & 0x3F))


def set_mode(d: Dip, p: int, o: int, m: int) -> None:
    """0x1027b5: sets the mode (top two bits), keeps the count."""
    d.set8(p, O_SPIES, o, (d.u8(p, O_SPIES, o) & 0x3F) | ((m << 6) & 0xFF))


def add_spy(d: Dip, p: int, o: int) -> int:
    """0x10294b: one more spy at slot o (the production of a spy adds one at home); the mode bits are cleared. Returns the new
    count, 0 when the slot is full (63)."""
    n = (d.u8(p, O_SPIES, o) & 0x3F) + 1
    if n > MAX_SPIES:
        return 0
    d.set8(p, O_SPIES, o, n)
    return n


def return_spies(d: Dip, a: int, b: int) -> None:
    """0x1019f0: all spies of a that sit at b go home (pool capped at 63); used when b is eliminated."""
    n = spies(d, a, b)
    if n != 0:
        n += spies(d, a, a)
        set_spies(d, a, a, min(n, MAX_SPIES))
        set_spies(d, a, b, 0)


def release_lost_contacts(d: Dip) -> None:
    """Tail of the contact recalculation (0xEB192, address range 0xEB3FB..0xEB4BA): for every ordered pair without contact the
    trade and research treaty flags of the pair are cleared and the spies of both sides that sit at the other come home."""
    for p in range(d.n - 1, -1, -1):
        for o in range(d.n - 1, -1, -1):
            if d.u8(p, O_CONTACT, o) == 0:
                d.set8(p, O_TRADE, o, 0)
                d.set8(p, O_RESEARCH, o, 0)
                return_spies(d, p, o)
                return_spies(d, o, p)


# --- strength values ---------------------------------------------------------------------------------------------------
def spy_power(n: int) -> int:
    """0x101483: strength of n spies: 2n up to 5, n + 5 up to 10, then (n - 10) / 2 + 15 (truncated toward zero)."""
    if n <= 5:
        return n + n
    if n <= 10:
        return n + 5
    return (n - 10) // 2 + 15


def tech_bonus(d: Dip, p: int) -> int:
    """0x100a3e: 10 for each of four known technologies, 5 for a fifth."""
    return sum(v for t, v in TECH_BONUS if d.u8(p, O_TECH, t) == 3)


def leader_level(w: World, lid: int) -> int:
    """0x94951: level 0..5 from the experience; the top level needs the employer's pick (never for leader 66)."""
    e = s16(w.leaders[lid * LREC + L_EXP] | w.leaders[lid * LREC + L_EXP + 1] << 8)
    famous = lid != 66 and w.d.u8(s8(w.leaders[lid * LREC + L_EMPLOYER]), O_PICK_FAMOUS) != 0
    if e < 60:
        lv = 0
    elif e < 150:
        lv = 1
    elif e < 300:
        lv = 2
    elif e < 500:
        lv = 3
    else:
        lv = 5 if e >= 1000 and famous else 4
    return min(lv, 5)


def skills_of(w: World, p: int) -> tuple:
    """0x100a83: (attack, defence) of empire p. Base = tech bonus + pick +0x8A8 + 10 x pick +0x8B8; the attack adds the best
    spy leader (employed by p, status < 3, not at a blackout), the defence the best defence leader and the government value."""
    d = w.d
    base = tech_bonus(d, p) + s8(d.u8(p, O_PICK_SPY)) + 10 * s8(d.u8(p, O_PICK_SPY10))
    best_att = best_def = 0
    for lid in range(LEADERS - 1, -1, -1):
        rec = lid * LREC
        if s8(w.leaders[rec + L_EMPLOYER]) != p or w.leaders[rec + L_STATUS] >= 3 or w.blackout(lid):
            continue
        a = 0
        if w.leaders[rec + L_SKILL_ATT] & 0x80:
            a = 3 * (leader_level(w, lid) + 1)
        elif w.leaders[rec + L_SKILL_ATT] & 0x40:
            a = 2 * leader_level(w, lid) + 2
        best_att = max(best_att, a)
        df = 0
        if w.leaders[rec + L_SKILL_DEF] & 0x02:
            df = 3 * leader_level(w, lid)
        elif w.leaders[rec + L_SKILL_DEF] & 0x01:
            df = 2 * leader_level(w, lid)
        best_def = max(best_def, df)
    gov = d.u8(p, O_GOVERNMENT)
    if gov > 7:
        raise ValueError(f"government {gov} outside 0..7 (the original reads past its 8-entry table)")
    return s16(base + best_att), s16(base + best_def + GOV_DEFENCE[gov] + w.rule_tweak)


# --- helper routines ---------------------------------------------------------------------------------------------------
def weighted_pick(rng, weights) -> int:
    """0xFE96F: one rnd(sum) over u32 weights, walked from the front (an entry equal to the remaining number is taken);
    -1 when the sum is 0."""
    total = sum(weights) & M32
    if total == 0:
        return -1
    r = rng.rnd(total)
    i = 0
    while r > weights[i]:
        r -= weights[i]
        i += 1
    return i


def shuffle(rng, items: list) -> None:
    """0xFE9B5: swap item i with a random later one (in-place shuffle from the front)."""
    n = len(items)
    for i in range(n):
        j = rng.rnd(n - i) + i - 1
        items[i], items[j] = items[j], items[i]


def pick_framed(w: World, a: int, v: int, tech: int, framed: int) -> tuple:
    """0x100BC5: the empire that gets the blame for a spy deed of `a` against `v`: one of the empires (not a, not v) that know
    both a and v and (tech >= 0) do not have that technology. Each is drawn with a reservoir pick inside its treaty class
    (treaty of a with it); the most hostile class wins in the order 6, 5, 4, 0, 1, 3, 2. Returns (found, framed); `framed`
    stays as passed when nobody qualifies."""
    d = w.d
    count = [0] * 7
    pick = [-1] * 7
    found = 0
    for c in range(d.n - 1, -1, -1):
        if c == a or c == v:
            continue
        if d.u8(c, O_CONTACT, a) == 0 or d.u8(c, O_CONTACT, v) == 0:
            continue
        if tech != -1 and d.u8(c, O_TECH, tech) == 3:
            continue
        k = d.u8(a, O_TREATY, c)
        if k > 6:
            raise ValueError(f"treaty value {k} outside 0..6 (the original writes beyond its 7-byte counters)")
        count[k] += 1
        found += 1
        if w.rnd(count[k]) == 1:
            pick[k] = c
    for k in (6, 5, 4, 0, 1, 3, 2):
        if pick[k] != -1:
            return found > 0, pick[k]
    return found > 0, framed


def steal_tech(w: World, a: int, v: int, flag: int) -> None:
    """0x10119C: empire a steals one technology from v. Candidates are the techs v has, a may still get, outside the field a is
    researching and with a positive field cost; one is drawn with the field cost as weight. A success gives a the tech,
    optionally (`flag`) blames a third empire, and v's attitude toward the thief (or the blamed empire) drops by
    rnd(15) + rnd(5)."""
    d = w.d
    acc = 0
    got = -1
    rec_a = d.t[a * REC:(a + 1) * REC]
    for t in range(0xCC):
        if d.u8(v, O_TECH, t) != 3 or not R.may_get(rec_a, w.rt, w.ro, t):
            continue
        f = w.rt.app_field[t]
        if f == 0 or d.u8(a, O_TARGET_FIELD) == f:
            continue
        c = R.s32(w.rt.cost[f])
        if c <= 0:
            continue
        acc += c
        if w.rnd(acc) <= c:
            got = t
    if got < 0:
        return
    w.effects.append(("gain_tech", a, got))
    framed = a
    if flag:
        _, framed = pick_framed(w, a, v, got, framed)
    r15 = w.rnd(15)
    r5 = w.rnd(5)
    kind = (1 if framed != a else 0) + 1
    relation_event(d, -r15 - r5, framed, v, kind, 0, got)
    shown = 0xFF if framed == a else framed
    w.effects.append(("news", bytes([1, a & 0xFF, a >> 8, 0, shown & 0xFF, v & 0xFF, got & 0xFF, got >> 8])))
    w.effects.append(("news", bytes([2, v & 0xFF, v >> 8, 0, framed & 0xFF, framed >> 8, got & 0xFF, got >> 8])))


def sabotage(w: World, a: int, v: int, framed: int) -> None:
    """0x10130A: empire a destroys one building of v. The candidates are every building of every colony of v (id 9 never),
    drawn with the building cost as weight."""
    acc = 0
    pc = pb = -1
    for ci in range(w.ncol):
        base = ci * CLR
        if s8(w.colonies[base + C_OWNER]) != v:
            continue
        for b in range(BUILDINGS):
            if b == 9 or w.colonies[base + C_BUILDINGS + b] == 0:
                continue
            wt = w.building_cost[b]
            acc += wt
            if w.rnd(acc) <= wt:
                pc, pb = ci, b
    if pc < 0:
        return
    w.effects.append(("destroy_building", pc, pb))
    base = pc * CLR
    planet = s16(w.colonies[base + C_PLANET] | w.colonies[base + C_PLANET + 1] << 8)
    r15 = w.rnd(15)
    r5 = w.rnd(5)
    kind = (1 if framed != a else 0) + 3
    relation_event(w.d, -r15 - r5, framed, v, kind, planet, pb)
    shown = 0xFF if framed == a else framed
    pl = w.colonies[base + C_PLANET]
    w.effects.append(("news", bytes([1, a & 0xFF, a >> 8, 1, shown & 0xFF, v & 0xFF, pl, pb])))
    w.effects.append(("news", bytes([2, v & 0xFF, v >> 8, 1, framed & 0xFF, (framed >> 8) & 0xFF, pl, pb])))


def counter_intel(w: World, me: int) -> None:
    """0x1014A4: the yearly contest of every empire o that has spies against `me`. Per attacker (descending o):
    x = power(o's spies) + rnd(100) + attack[o] - (rnd(100) + defence[me] + power(my home spies)) (+ difficulty - 2 when o
    is an AI and me a human). Espionage mode: x >= 80 (or a roll of 100) steals a technology, x >= 90 also blames a third
    empire; sabotage mode: x >= 70 destroys a building, x >= 90 blames a third empire. A second contest (two more rolls,
    my side + 20, hide mode + 20 for the attacker): y <= -80 (or a defender roll of 100) kills one of o's spies, y >= 80
    (or an attacker roll of 100) kills one of my home spies after the loop."""
    d = w.d
    home = spies(d, me, me)
    defence_power = spy_power(home)
    hits = 0
    for o in range(d.n - 1, -1, -1):
        if o == me:
            continue
        k = spies(d, o, me)
        power = spy_power(k)
        if k == 0:
            continue
        r1 = w.rnd(100)
        r2 = w.rnd(100)
        x = r1 + w.skills[2 * o] + power - (r2 + w.skills[2 * me + 1] + defence_power)
        if d.u8(o, O_CTL) != 100 and d.u8(me, O_CTL) == 100:
            x += d.difficulty - 2
        m = mode(d, o, me)
        if m == MODE_ESPIONAGE:
            if (x >= 60 or r1 == 100) and (x >= 80 or r1 == 100):
                steal_tech(w, o, me, 1 if (x >= 90 or r1 == 100) else 0)
        elif m == MODE_SABOTAGE:
            if x >= 70 or r1 == 100:
                framed = o
                if x >= 90 or r1 == 100:
                    _, framed = pick_framed(w, o, me, -1, framed)
                sabotage(w, o, me, framed)
        r3 = w.rnd(100)
        r4 = w.rnd(100)
        y = r3 + w.skills[2 * o] + power - (r4 + w.skills[2 * me + 1] + defence_power + 20)
        if mode(d, o, me) == MODE_HIDE:
            y += 20
        if y >= 80 or r3 == 100:
            hits += 1
        if y <= -80 or r4 == 100:
            set_spies(d, o, me, k - 1)
            w.effects.append(("message", o, bytes([0x0A, 0, me & 0xFF, me >> 8]) + bytes(14)))
    if hits > 0:
        left = max(home - hits, 0)
        set_spies(d, me, me, left)
        lost = home - left
        if lost > 0:
            w.effects.append(("message", me, bytes([0x0B, 0]) + lost.to_bytes(2, "little") + bytes(14)))


def leader_spy_event(w: World, lid: int) -> None:
    """0x101768: an employed spy-hunting leader (employer e) uncovers one enemy spy. Candidates, scanned from the last
    empire down (not e, not eliminated): the spies of s that sit at e, weighted by their count; while no such candidate was
    found, also the home spies of s when e has spies against s. One spy of the pick is removed, e and s get a message."""
    d = w.d
    e = s8(w.leaders[lid * LREC + L_EMPLOYER])
    x = y = -1
    acc1 = acc2 = 0
    for s in range(d.n - 1, -1, -1):
        if s == e or d.u8(s, O_ELIM) != 0:
            continue
        k = spies(d, s, e)
        if k > 0:
            acc1 += k
            if w.rnd(acc1) <= k:
                x, y = s, e
        if acc1 != 0:
            continue
        if spies(d, e, s) <= 0:
            continue
        k = spies(d, s, s)
        if k <= 0:
            continue
        acc2 += k
        if w.rnd(acc2) <= k:
            x, y = s, s
    if x == -1:
        return
    rec = (0x0F, x & 0xFF, y & 0xFF, lid & 0xFF, e & 0xFF)     # byte 1 of the record is never set
    w.effects.append(("message_leader", e, rec))
    w.effects.append(("message_leader", x, rec))
    set_spies(d, x, y, spies(d, x, y) - 1)


def leader_pass(w: World) -> None:
    """0x1018A3: every employed leader (status 0 or 1) with the spy-hunting skill gets a chance of 3 x (level + 1) percent
    per turn (the original's second skill test repeats the first and never fires) to run `leader_spy_event`."""
    d = w.d
    for lid in range(LEADERS - 1, -1, -1):
        rec = lid * LREC
        e = s8(w.leaders[rec + L_EMPLOYER])
        if e == -1:
            continue
        st = w.leaders[rec + L_STATUS]
        if st != 0 and st != 1:
            continue
        chance = 0
        if w.leaders[rec + L_SKILL_CHANCE] & 0x02:
            chance = 3 * (leader_level(w, lid) + 1)
        if chance == 0:
            continue
        if w.rnd(100) <= chance:
            leader_spy_event(w, lid)


def ai_spies(w: World, p: int) -> None:
    """0x100D19: the yearly spy plan of an AI empire p (not for the human, not at difficulty 0). All spies come home, then
    (1) with none at all an empire may start with one spy (chance by difficulty, a roll or two), (2) the home
    guard is the smaller of the total and the largest spy force a human (difficulty > 2) or any rival has against p, at most
    63 (all spies stay home when p's attack value is negative), (3) the rest is split into chunks of at most 63 over the
    rivals p knows and that are not on a countdown, drawn with a weight per rival; personality 3 sends a chunk on a sabotage
    mission with chance 1/8, every other chunk does espionage."""
    d = w.d
    if d.u8(p, O_ELIM) != 0 or d.difficulty == 0:
        return
    total = 0
    max_h = max_a = 0
    for c in range(d.n - 1, -1, -1):
        q = spies(d, c, p)
        total += spies(d, p, c)
        set_spies(d, p, c, 0)
        if q > 0 and c != p:
            if d.u8(c, O_CTL) == 100:
                max_h = max(max_h, q)
            else:
                max_a = max(max_a, q)
    ctl = d.u8(p, O_CTL)
    pick = s8(d.u8(p, O_PICK_SPY))
    if total == 0 and w.star_stat[p] > 0 and d.stardate > 0x88D6:
        diff = d.difficulty
        start = False
        if diff == 4:
            if ctl != 0:
                w.rnd(8)
            if pick > 0:
                w.rnd(5)
            start = True
        elif diff == 3:
            if ctl == 0 and w.rnd(7) == 1:
                start = True
            elif w.rnd(0x19) == 1:
                start = True
            elif pick > 0 and w.rnd(6) == 1:
                start = True
        elif diff == 2:
            if ctl == 0 and w.rnd(0xD) == 1:
                start = True
            elif pick > 0 and w.rnd(0xD) == 1:
                start = True
        if start:
            total = 1
    if total <= 0:
        return
    if w.skills[2 * p] >= 0:
        cap = max_h if d.difficulty > 2 else max(max_h, max_a)
        home = cap if total >= cap else total
    else:
        home = total
    home = min(home, MAX_SPIES)
    set_spies(d, p, p, home)
    if home >= total:
        return
    rest = total - home
    weights = [0] * 8
    for c in range(d.n - 1, -1, -1):
        if c == p or d.u8(p, O_CONTACT, c) == 0 or d.u8(p, O_NOCONTACT_CD, c) != 0:
            continue
        q = spies(d, c, c)
        tot = 0
        rec_p = d.t[p * REC:(p + 1) * REC]
        for t in range(0xCC):
            if d.u8(c, O_TECH, t) == 3 and R.may_get(rec_p, w.rt, w.ro, t):
                f = w.rt.app_field[t]
                if f != 0:
                    tot = u32(tot + (w.rt.cost[f] & M32))
        if tot == 0:
            continue
        if q > 0:
            others = sum(spies(d, j, c) for j in range(d.n - 1, -1, -1) if j != c)
            if s16(others) > 0:
                tot = u32(u32((s16(others) + rest) * tot) // rest)
            dv = w.skills[2 * c + 1]
            tot = u32(u32((100 - dv) * tot) // 100)
            if dv >= 0x19:
                tot = u32(u32((0x7D - dv) * tot) // 100)
            tot = tot // q
        if rest > q:
            tot = u32(tot * (rest - q))
        tot = u32(tot + 1)
        weights[c] = tot
    while rest > 0:
        t = weighted_pick(w.rng, weights[:d.n])
        if t == -1:
            if home + rest < MAX_SPIES:
                set_spies(d, p, p, home + rest)
            else:
                set_spies(d, p, p, MAX_SPIES)
            rest = 0
            break
        if rest <= MAX_SPIES:
            set_spies(d, p, t, rest)
            rest = 0
        else:
            set_spies(d, p, t, MAX_SPIES)
            rest -= MAX_SPIES
        if d.u8(p, O_PERS) == 3 and w.rnd(8) == 1:
            set_mode(d, p, t, 1)
        else:
            set_mode(d, p, t, 0)


def turn(w: World) -> None:
    """0x10192B: the espionage step of a turn. Leaders first, then the attack / defence values of every live empire
    (descending), the order of the live empires is shuffled, every AI empire plans its spies (shuffled order from the back),
    the order is shuffled again and every empire runs its contests."""
    d = w.d
    leader_pass(w)
    order = []
    for c in range(d.n, 0, -1):
        p = c - 1
        if d.u8(p, O_ELIM) != 0:
            continue
        order.append(p)
        a, de = skills_of(w, p)
        w.skills[2 * p] = a
        w.skills[2 * p + 1] = de
    shuffle(w.rng, order)
    for i in range(len(order) - 1, -1, -1):
        p = order[i]
        if d.u8(p, O_CTL) != 100:
            ai_spies(w, p)
    shuffle(w.rng, order)
    for i in range(len(order) - 1, -1, -1):
        counter_intel(w, order[i])
