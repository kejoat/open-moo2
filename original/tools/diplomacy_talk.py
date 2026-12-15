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
CONTROL = 0               # the oracle check's negative control sets 1: three rule values change and the check must fail
O_TECH_GOV = 0x89F       # u8: government byte the research model reads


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
                and not _human(d, i) and s8(d.u8(a, O_TREATY, i)) < 4 and d.i16(i, O_POP) >= bp + CONTROL:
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
        gov = ra[O_TECH_GOV]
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
        x = cdiv(count * lvl, s16(ratio)) + d.rnd(3) - 2 + CONTROL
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
    w = v - 9 + CONTROL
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


# --- the AI's own wishes ---------------------------------------------------------------------------------------------------
O_V817 = 0x817            # s16[8]: wish pressure the AI's own wishes reset
O_V827 = 0x827            # s16[8]: wish pressure factor (weighted x 3 in the gate)
O_OFFER_WORD = 0x7CC      # s16[8]: BC amount of an offer the AI made
O_OFFER_BYTE = 0x7DC      # u8[8]: tech of an offer the AI made
O_OFFER_THIRD = 0x7E4     # u8[8]: third empire of the offer
O_GIFT_PRICE = 0x78F      # s32[8]: price the AI asks for the tech it wants (swap offer)
O_GIFT_TECH = 0x7AF       # u8[8]: the tech the AI wants
O_V6EF = 0x6EF


def willingness(d: Dip, first: int, second: int) -> int:
    """0x26FBA: how much `first` is inclined to deal with `second`: one draw 1..150, `first`'s reputation hit about
    `second`, minus 25 per difficulty step, +50 for race pick 0x8B3 of `first`, +50 for government 3 of `first`, plus the
    relation bias of `second`'s personality; positive values +100, negative ones 10000 / (100 - value)."""
    from diplomacy import O_GOV as GOV, O_PERS, O_PICK_CHARM, O_REP as REP, O_V727
    r = d.rnd(150)
    v = d.i8(first, REP, second) - d.difficulty * 25 + r
    if d.u8(first, O_PICK_CHARM) != 0:
        v += 0x32
    if d.u8(first, GOV) == 3:
        v += 0x32
    if d.u8(second, O_PERS) == 4 and d.u8(second, O_V727, first) == 1:
        v += d.tables.temper_relation[6]
    else:
        v += d.tables.temper_relation[d.u8(second, O_PERS)]
    if v >= 0:
        return v + 100
    return cdiv(10000, 100 - v)


def wish_gate(d: Dip, a: int, b: int) -> bool:
    """0x2736E: the chance that an AI `a` not at war with `b` voices a wish at all: a score of the relation, reputation,
    attitude, the diplomacy officer of `b`, the wish pressure, difficulty and personality (reduced when `b` has a treaty
    with `a`, and for `b`'s government 3), squared into a chance `pressure / (score^2 / 50 + 1)` percent."""
    from diplomacy import O_GOV as GOV, O_PERS, O_REL, O_REP as REP
    if s8(d.u8(a, O_TREATY, b)) >= 4:
        return False
    lb = d.leader_bonus(b) if d.leader_bonus else 0
    s = 10 - cdiv(d.i16(a, O_REL[0], b), 20) - cdiv(d.i8(a, REP, b), 20) + cdiv(d.i8(a, O_ATT, b), 20) - cdiv(lb, 15)
    s += d.i16(a, O_V827, b) * 3
    s += d.difficulty * 4
    s -= cdiv(d.tables.temper_relation[d.u8(a, O_PERS)], 5)
    if d.u8(b, O_TREATY, a) == 1:
        s -= 4
    if d.u8(b, O_TREATY, a) == 2:
        s -= 8
    if d.u8(b, GOV) == 3:
        s -= 5
    s = max(0, min(s, 0x28))
    q = cdiv(d.i16(a, O_V817, b), cdiv(s * s, 50) + 1)
    return d.rnd(100) <= q


def clear_wish_pressure(d: Dip, a: int, b: int) -> None:
    """0x27507: the wish pressure of both sides about the other is reset."""
    d.set16(a, O_V817, b, 0)
    d.set16(b, O_V817, a, 0)


def gift_tech(d: Dip, a: int, b: int) -> None:
    """0x2720F: AI `a` (no message queued, not at war with `b`) picks a tech `b` knows (value to `a` doubled, one of the better
    half chosen by a draw) and asks a price for it: that value x `willingness(b, a)` / 100; when `a` has a tech `b`
    values at most that price it queues message 0x65 with the price and the tech wanted."""
    if d.u8(a, O_MSG, b) != 0 or s8(d.u8(a, O_TREATY, b)) >= 4:
        return
    w = max(10, willingness(d, b, a))
    rt, ai = d.research
    ro = _options(d)
    recs = recs_of(d)
    rival = R.rival_tiers(recs, a, rt)
    rb, ra = recs[b], recs[a]
    items = []
    for k in range(0xCC):
        if rb[O_APP_STATE + k] == 3:
            v = R.tech_value(recs, a, k, rt, ai, ro, rival)
            v = (v * 2) & 0xFFFFFFFF
            if v != 0:
                items.append((k, v))
    if not items:
        return
    watcom_qsort(items, lambda x, y: s32(y[1] - x[1]), True)
    n = len(items)
    pick = items[(d.rnd((n + 1) // 2) - 1)]
    price = cdiv(s32(pick[1] * w), 100)
    if tech_offer_list(d, b, a, 0, price & 0xFFFFFFFF, False):
        d.set8(a, O_MSG, b, 0x65)
        d.t[a * REC + O_GIFT_PRICE + 4 * b:a * REC + O_GIFT_PRICE + 4 * b + 4] = (price & 0xFFFFFFFF).to_bytes(4, "little")
        d.set8(a, O_GIFT_TECH, b, pick[0])


def ai_wish(d: Dip, a: int, b: int) -> None:
    """0x501CA: AI `a` (not at war with `b`) may voice a wish of its own: after the gate, three tries of a draw 1..20 pick
    one wish (the last one wins): 1..5 a tech swap (message 0x65), 6..9 an alliance request when the treaty is none
    (message 0x61, by strength and difficulty), 10..12 a trade treaty (0x63, by upkeep ratio), 13..15 a research treaty (0x64,
    by score ratio), 16..18 a non-aggression pact become alliance (0x62), 19..20 a third empire to complain about (offer 0x7D).
    The wish pressure of the pair is reset at the end."""
    from diplomacy import O_PERS, O_REL, strength_ratio
    from economy import int_sqrt  # noqa: F401
    if s8(d.u8(a, O_TREATY, b)) >= 4:
        return
    if not wish_gate(d, a, b):
        return
    pick = 0
    for _ in range(3):
        r = d.rnd(20)
        if r < 10:
            if r != 0:
                if r <= 5:
                    pick = 5
                elif d.u8(a, O_TREATY, b) == 0:
                    pick = 2
        elif r <= 12:
            if d.i8(a, O_ATT, b) >= 0 and d.u8(a, 0x62F, b) == 0:
                pick = 1
        elif r < 0x10:
            if d.i8(a, O_ATT, b) >= 0 and d.u8(a, 0x637, b) == 0:
                pick = 4
        elif r <= 0x12:
            if d.u8(a, O_TREATY, b) == 1:
                pick = 3
        elif r <= 0x14:
            if d.u8(a, O_TREATY, b) != 2 and d.rnd(3) == 1 and d.i8(a, O_ATT, b) >= 0:
                pick = 6
    tb = d.tables.temper_relation[d.u8(a, O_PERS)]
    if pick == 5:
        gift_tech(d, a, b)
        if d.u8(a, O_MSG, b) != 0:
            clear_wish_pressure(d, a, b)
            return
    if pick == 2:
        v = strength_ratio(d, a, b)
        if d.rnd((500 - d.difficulty * 50 + tb * 2) & 0xFFFFFFFF) >= v:
            d.set8(a, O_MSG, b, 0x61)
            clear_wish_pressure(d, a, b)
            return
    if pick == 3:
        v = strength_ratio(d, a, b)
        if d.rnd((0x15E - d.difficulty * 50 + tb * 2) & 0xFFFFFFFF) >= v:
            d.set8(a, O_MSG, b, 0x62)
            clear_wish_pressure(d, a, b)
            return
    tw = (tb * 2) & 0xFFFF            # the original loads the table word unsigned and uses the low 16 bits
    if pick == 4:
        num = (d.i16(a, 0x5E8) * 100) & 0xFFFFFFFF
        den = (d.i16(b, 0x5E8) + 1) & 0xFFFFFFFF
        thr = num // den + 1 + d.difficulty * 50 - tw
        if d.u8(a, O_TREATY, b) == 1:
            thr -= 25
        if d.u8(a, O_TREATY, b) == 2:
            thr -= 50
        if s16(thr) <= d.rnd(300):
            d.set8(a, O_MSG, b, 0x64)
            clear_wish_pressure(d, a, b)
            return
    if pick == 1:
        num = (d.u32(a, 0xB4) * 100) & 0xFFFFFFFF
        den = (d.u32(b, 0xB4) + 1) & 0xFFFFFFFF
        thr = num // den + 1 + d.difficulty * 50 - tw
        if d.u8(a, O_TREATY, b) == 1:
            thr -= 25
        if d.u8(a, O_TREATY, b) == 2:
            thr -= 50
        if s16(thr) <= d.rnd(300):
            d.set8(a, O_MSG, b, 0x63)
            clear_wish_pressure(d, a, b)
            return
    if pick == 1:
        cand = []
        for k in range(d.n):
            if k == a or k == b:
                continue
            if d.u8(a, O_CONTACT, k) == 1 and d.u8(b, O_CONTACT, k) == 1 and s8(d.u8(b, O_TREATY, k)) < 4 \
                    and d.i8(a, O_ATT, k) <= -0x32 and d.i16(a, O_V6EF, k) > d.i16(k, O_V6EF, a) and d.u8(a, O_PERS) != 0 \
                    and d.u8(a, 0x717, k) >= 0x14 and d.i16(a, O_V6EF, k) > 0:
                cand.append(k)
        if cand:
            third = cand[d.rnd(len(cand)) - 1]
            # the original divides the values of the record after the last empire (a stray register holds the loop's end
            # value there instead of the chosen third empire); the slot exists and is empty in a real game
            lvl = s16(cdiv(d.i16(a, O_V6EF, d.n), d.i16(d.n, O_V6EF, a) + 1))
            if lvl > 6:
                lvl = 6
            build = d.build_offer or (lambda *args: build_offer_call(d, *args))
            if s16(build(b, a, 0, lvl, (1, 1, 0))) == 1:
                d.set8(a, O_MSG, b, 0x7D)
                d.set16(a, O_OFFER_WORD, b, d.offer_globals[0])
                d.set8(a, O_OFFER_BYTE, b, d.offer_globals[1])
                d.set8(a, O_OFFER_THIRD, b, third)
                clear_wish_pressure(d, a, b)
                d.effects.append(("queue_offer", a, b))
                return
    clear_wish_pressure(d, a, b)
