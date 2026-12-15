"""AI talk of the diplomacy model, part 3 (issue #110): tech swap, choice of a peace partner, the offer assembly, the
war-time talk, the AI's own wishes, the ask of the human and the audience answer.

Third part of `diplomacy.py` / `diplomacy_ai.py` (rules: docs/re/diplomacy.md sections 6 and 7). Same conventions: own
names, the state is the `Dip` player table, every function mirrors one routine of the original and is checked against it
with the routine oracle (original/tools/oracle/check_diplomacy_talk.py: whole table, random state, in a second pass the
argument of every draw, plus a negative control). Helpers that reach into the galaxy tables (systems seen by an empire,
a system to offer) are injected (`Dip.seen_systems`, `Dip.star_offer`, `Dip.star_offer_ok`).
"""
from __future__ import annotations

import research as R
from diplomacy import (
    O_ATT, O_CONTACT, O_CTL, O_ELIM, O_OWN, O_POP, O_POWER, O_TREATY, O_V6FF, REC, Dip, cdiv, s8, s16, s32)
from galaxygen import watcom_qsort

O_PICK_B2 = 0x8B2         # u8: race pick that never talks to others (kept from diplomacy.py)
O_COUNCIL_VOTE = 0xE72    # s8: empire this one votes for / follows (-1 none; hypothesis: Galactic Council vote)
O_APP_STATE = 0x117
O_GOV = 0x89F


def _human(d: Dip, p: int) -> bool:
    return d.u8(p, O_CTL) == 100


def recs_of(d: Dip) -> list:
    """The player records as the research routines see them (copies)."""
    return [bytearray(d.t[i * REC:(i + 1) * REC]) for i in range(d.n)]


def _options(d: Dip) -> R.Options:
    return R.Options(tactical_combat_off=d.tech_options[0], invader_attacks=d.tech_options[1], difficulty=d.difficulty,
                     stardate_x10=d.stardate & 0xFFFFFFFF)


def council_free(d: Dip, a: int, i: int) -> bool:
    """0xE4CD2: true when `i` does not follow `a` and `a` follows nobody."""
    if d.i8(i, O_COUNCIL_VOTE) == a:
        return False
    return d.i8(a, O_COUNCIL_VOTE) == -1


# --- tech swap -------------------------------------------------------------------------------------------------------------
def tech_price(d: Dip, k: int) -> int:
    """Value the swap compares: the cost of the tech's research field, x 1000 for kind 0x27 techs (u32 wrap)."""
    rt = d.research[0]
    v = rt.cost[rt.app_field[k]]
    if rt.app_kind[k] == 0x27:
        v = (v * 1000) & 0xFFFFFFFF
    return v


def tech_swap(d: Dip) -> None:
    """End of the AI planner pass: on the turn that matches an AI's index, for every other AI it has met, with chance
    `attitude + 50` percent and then `rnd(4) <= difficulty`, both give each other the most valuable tech (research cost) that
    the other one lacks and may get; it only happens when both sides have one."""
    rt, _ai = d.research
    ro = _options(d)
    for i in range(d.n):
        if _human(d, i) or d.u8(i, O_PICK_B2) != 0:
            continue
        if d.stardate - cdiv(d.stardate, d.n) * d.n != i:
            continue
        for j in range(d.n):
            if j == i or _human(d, j) or d.u8(j, O_PICK_B2) != 0:
                continue
            if d.u8(i, O_CONTACT, j) == 0:
                continue
            if not d.rnd(100) < d.i8(i, O_ATT, j) + 50:
                continue
            if d.rnd(4) > d.difficulty:
                continue
            ri, rj = d.t[i * REC:(i + 1) * REC], d.t[j * REC:(j + 1) * REC]
            best_i = best_j = -1
            val_i = val_j = 0
            for k in range(1, 0xCC):
                if ri[O_APP_STATE + k] == 3 and rj[O_APP_STATE + k] != 3 and R.may_get(rj, rt, ro, k):
                    v = tech_price(d, k)
                    if v > val_i:
                        val_i, best_i = v, k
                if rj[O_APP_STATE + k] == 3 and ri[O_APP_STATE + k] != 3 and R.may_get(ri, rt, ro, k):
                    v = tech_price(d, k)
                    if v > val_j:
                        val_j, best_j = v, k
            if best_i != -1 and best_j != -1:
                gain_tech(d, i, best_j)
                gain_tech(d, j, best_i)


def gain_tech(d: Dip, p: int, k: int) -> None:
    """0xE4204 on the table (the research model); recalculation effects are only reported."""
    rec = d.t[p * REC:(p + 1) * REC]
    rec = bytearray(rec)
    R.gain_app(rec, d.research[0], _options(d), d.rng, k, R.Effects())
    d.t[p * REC:(p + 1) * REC] = rec


# --- choice of a peace partner ---------------------------------------------------------------------------------------------
def peace_partner(d: Dip, a: int) -> int:
    """0x27A3D: the empire an AI asks to broker a peace, -1 for none (a human, before turn 150, or when a roll against the
    AI's relative weakness fails). The three fall-back passes look for a smaller one but start from 0, so only a negative
    population could win (kept as in the original)."""
    if _human(d, a) or d.stardate - 35000 < 0x96:
        return -1
    n = d.n
    maxpop = 1
    for i in range(n):
        if i != a and d.u8(i, O_ELIM) == 0 and d.i16(i, O_POP) > maxpop:
            maxpop = d.i16(i, O_POP)
    cnt = 0
    tot = 0
    for x in range(n):
        if x != a and d.u8(a, O_CONTACT, x) == 1 and d.u8(x, O_ELIM) == 0:
            cnt += 1
            tot = s32(tot + d.i32(a, O_POWER, x))
    avg = cdiv(tot, cnt) if cnt > 0 else tot
    s1 = cdiv(d.i16(a, O_POP) * 100, maxpop)
    s2 = cdiv(s32(avg * 100), maxpop)
    score = 0
    if s1 < 26 or s2 < 26:
        score = 5
        if s1 < 26:
            score = cdiv(s32((26 - s1) * score), 12)
        if s2 < 26:
            score = cdiv(s32((26 - s2) * score), 12)
    pop = max(1, d.i16(a, O_POP))
    sv = 0
    for x in range(n):
        if x != a:
            sv = s16(sv + d.i16(a, O_V6FF, x))
    den = pop + sv
    v = cdiv(cdiv(s32(sv * sv * 100), den), den)
    if v > score:
        score = v
    if score < d.rnd(100):
        return -1
    best = -1
    bp = 0
    for i in range(n):
        if d.u8(a, O_CONTACT, i) == 1 and i != a and d.u8(i, O_ELIM) == 0 and council_free(d, a, i) \
                and not _human(d, i) and s8(d.u8(a, O_TREATY, i)) < 4 and d.i16(i, O_POP) >= bp:
            best, bp = i, d.i16(i, O_POP)
    if best == -1:
        bp = 0
        for i in range(n):
            if d.u8(a, O_CONTACT, i) == 1 and i != a and d.u8(i, O_ELIM) == 0 and not _human(d, i) \
                    and council_free(d, a, i) and d.i16(i, O_POP) < bp:
                best, bp = i, d.i16(i, O_POP)
    if best == -1 and d.difficulty < 3:
        bp = 0
        for i in range(n):
            if d.u8(a, O_CONTACT, i) == 1 and i != a and d.u8(i, O_ELIM) == 0 and council_free(d, a, i) \
                    and s8(d.u8(a, O_TREATY, i)) < 4 and d.i16(i, O_POP) < bp:
                best, bp = i, d.i16(i, O_POP)
    if best == -1 and d.difficulty < 3:
        bp = 0
        for i in range(n):
            if d.u8(a, O_CONTACT, i) == 1 and i != a and d.u8(i, O_ELIM) == 0 and council_free(d, a, i) \
                    and d.i16(i, O_POP) > bp:
                best, bp = i, d.i16(i, O_POP)
    return best


# --- the offer assembly ----------------------------------------------------------------------------------------------------
O_UPKEEP = 0xB4           # u32: upkeep the BC offer scales with
O_TREASURY = 0x32         # s32: treasury (BC)
TECH_MAX = 0xC343CB00     # upper bound passed to the tech list by the assembly (no limit in practice)


def tech_offer_list(d: Dip, a: int, b: int, lo: int, hi: int, sort: bool) -> list:
    """0x27094: the techs `b` knows that `a` could get, each with `a`'s value of it (the AI value routine; the government
    techs only for the matching government), kept when `lo <= value <= hi`; sorted by value, highest first, with the C
    library's sort (so equal values end in the library's order). Returns [(tech, value)]."""
    rt, ai = d.research
    ro = _options(d)
    recs = recs_of(d)
    rb, ra = recs[b], recs[a]
    out = []
    rival = R.rival_tiers(recs, a, rt)
    for k in range(0xCC):
        if rb[O_APP_STATE + k] != 3:
            continue
        v = R.tech_value(recs, a, k, rt, ai, ro, rival)
        gov = ra[O_GOV]
        if (k == 0x2A and gov != 0) or (k == 0x5C and gov != 2) or (k == 0x41 and gov != 4) or (k == 0x4D and gov != 6):
            v = 0
        if not R.may_get(ra, rt, ro, k):
            v = 0
        if v != 0 and lo <= v <= hi:
            out.append((k, v))
    if sort and out:
        watcom_qsort(out, lambda x, y: s32(y[1] - x[1]), True)
    return out


def offer_assembly(d: Dip, a: int, b: int, level: int, kind4: int, tech_ok: int, bc_ok: int, star_ok: int) -> int:
    """0x4F93B: what the AI `a` asks of empire `b` (or offers, by the caller's argument order): one of a treaty (kind 4),
    BC (kind 1), a system (kind 3) or a tech (kind 2), chosen among the allowed ones by `level` (1..10; the larger,
    the more it is worth). Returns 1 and leaves the result in the four globals (`d.offer_globals` = (BC word 0x193580,
    tech byte 0x193587), `d.offer_extra` = (system word 0x193582, treaty byte 0x193584)), else 0."""
    d.offer_globals = (0, 0)
    d.offer_extra = (0xFFFF, 0)
    lvl = min(s16(level), 10)
    rt, _ai = d.research
    tier = d.tables.tier_rank
    count = 0
    lst = []
    ratio = 0
    if tech_ok == 1:
        lst = tech_offer_list(d, a, b, 0, TECH_MAX, True)
        count = len(lst)
        ra, rb = d.t[a * REC:(a + 1) * REC], d.t[b * REC:(b + 1) * REC]
        ma = mb = 1
        for k in range(0xCC):
            f = rt.app_field[k]
            if ra[O_APP_STATE + k] == 3 and tier[f + 1] > ma:
                ma = tier[f + 1]
            if rb[O_APP_STATE + k] == 3 and tier[f + 1] > mb:
                mb = tier[f + 1]
        ratio = 10 if mb >= ma else (mb * 10) // ma
        if s16(ratio) < 1:
            ratio = 1
    bc_ratio = 0
    if bc_ok == 1:
        up = d.u32(a, O_UPKEEP)
        if up < 10:
            up = 10
        tr = d.i32(b, O_TREASURY)
        bc_ratio = 0 if tr == 0 else cdiv(cdiv(tr, s32(up)), 10)
        if s16(bc_ratio) > 10:
            bc_ratio = 10
    if lvl == 0:
        return 0
    if lvl > 6:
        kind4 = 0
    if tech_ok == 1 and lvl > s16(ratio):
        tech_ok = 0
    if count == 0:
        tech_ok = 0
    if bc_ok == 1 and lvl > s16(bc_ratio):
        bc_ok = 0
    if lvl < 6:
        star_ok = 0
    base = kind4 + tech_ok + bc_ok
    if base + star_ok == 0:
        return 0
    choice = 0
    if star_ok == 1 and (d.rnd(3) == 1 or base == 0):
        choice = 3
    if choice == 0 and tech_ok == 1 and (d.rnd(3) == 1 or kind4 + bc_ok == 0):
        choice = 2
    if choice == 0 and kind4 == 1 and (d.rnd(2) == 1 or bc_ok == 0):
        choice = 4
    if choice == 0 and bc_ok != 0:
        choice = 1
    if choice == 4:
        d.offer_extra = (0xFFFF, (1 if lvl >= 3 else 0) + 1)
        return 1
    if choice == 1:
        up = d.u32(a, O_UPKEEP)
        if up < 10:
            up = 10
        v = s32(up * (lvl * 10))
        tr = d.i32(b, O_TREASURY)
        if v > tr:
            v = tr
        v = cdiv(v, 10) * 10 if v < 100 else cdiv(v, 100) * 100
        if v == 0:
            return 0
        if v > 0x7D00:
            v = 0x7D00
        d.offer_globals = (v & 0xFFFF, 0)
        return 1
    if choice == 3:
        star = s16(d.star_offer(b, a, 1 if lvl > 6 else 0))
        if star != -1 and d.star_offer_ok(star, b, a):
            d.offer_extra = (s8(star & 0xFF) & 0xFFFF, 0)
            return 1
        return 0
    if choice == 2:
        x = cdiv(count * lvl, s16(ratio)) + d.rnd(3) - 2
        idx = s16(count - 1 - x)
        if idx < 0:
            idx = 0
        if idx >= count:
            idx = count - 1
        d.offer_globals = (0, lst[idx][0])
        return 1
    return 0


def build_offer_call(d: Dip, eax: int, edx: int, ecx: int, ebx: int, stack: tuple) -> int:
    """The offer assembly with the register / stack argument order of the original (what the callers pass)."""
    return offer_assembly(d, eax, edx, ebx, ecx, *stack)


# --- the war-time talk -----------------------------------------------------------------------------------------------------
O_V717 = 0x717
O_V7EE = 0x7EE
O_REP = 0x6D7
O_MSG = 0x657


def war_talk(d: Dip, a: int, b: int) -> None:
    """0x4F694: the AI `a` at war with `b` for 10 or more turns (counter +0x717) may try to end it: a score of the war
    (partners, strength, systems seen, reputation, trade, personality, third empires) gives a chance to open the talk; a
    low score asks for something (message 0x55, an offer queued), a high one offers something (0x54), else message 0x53.
    The counter is reset whenever the chance roll passes."""
    from economy import int_sqrt
    from diplomacy import strength_ratio, temper, trade_volume_ratio, war_partners
    v = d.u8(a, O_V717, b)
    if v < 10:
        return
    w = v - 9
    seen = d.seen_systems
    e = s16(war_partners(d, a, b)) * 5 - s16(war_partners(d, b, a)) * 5
    e += cdiv(strength_ratio(d, a, b), 10)
    e = e - 10 + seen(a, b) * 40 - seen(b, a) * 20
    e += d.i8(a, O_V7EE, b) + cdiv(d.i8(a, O_REP, b), 2) + cdiv(s16(trade_volume_ratio(d, a, b)), 10)
    e -= cdiv(d.tables.temper_relation[s16(temper(d, a, b))], 5)
    for k in range(d.n):
        if k != a and k != b:
            e += seen(k, b) * 20
    e = s32(e)
    sc = s16(e)
    if sc >= 0:
        thr = cdiv(s16(w), int_sqrt(sc + 3))
    else:
        thr = s16(-e * w)
    if d.rnd(100) > thr:
        return
    build = d.build_offer or (lambda *args: build_offer_call(d, *args))
    if sc < -10:
        x = s16(cdiv(-sc - 10, 5) + 2)
        if s16(build(b, a, 1, x, (1, 1, 1))) == 1:
            d.set8(a, O_MSG, b, 0x55)
            d.effects.append(("queue_offer", a, b))
        else:
            d.set8(a, O_MSG, b, 0x53)
    elif sc > 10:
        x = s16(cdiv(sc - 10, 5) + 2)
        if s16(build(a, b, 1, x, (1, 1, 1))) == 1:
            d.set8(a, O_MSG, b, 0x54)
            d.effects.append(("queue_offer", a, b))
        else:
            d.set8(a, O_MSG, b, 0x53)
    else:
        d.set8(a, O_MSG, b, 0x53)
    d.set8(a, O_V717, b, 0)
