# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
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
    answer_class, trade_volume_ratio, war_partners, O_PREV_TREATY, O_GOV, O_PICK_CHARM, O_PERS, O_EV_AMT, O_EV_KIND, O_EV_POOL, O_BOND, O_V7EC, O_REFUSALS, make_peace, strength_ratio, temper,
    O_ATT, O_CONTACT, O_CTL, O_ELIM, O_OWN, O_POP, O_POWER, O_TREATY, O_V6FF, REC, Dip, cdiv, s8, s16, s32)
from galaxygen import watcom_qsort

O_PICK_B2 = 0x8B2         # u8: race pick that never talks to others (kept from diplomacy.py)
O_COUNCIL_VOTE = 0xE72    # s8: empire this one votes for / follows (-1 none; hypothesis: Galactic Council vote)
O_APP_STATE = 0x117
CONTROL = 0               # the oracle check's negative control sets 1: three rule values change and the check must fail
O_TECH_GOV = 0x89F       # u8: government byte the research model reads


def _human(d: Dip, p: int) -> bool:
    """Whether the empire is a human player."""
    return d.u8(p, O_CTL) == 100


def recs_of(d: Dip) -> list:
    """The player records as the research routines see them (copies)."""
    return [bytearray(d.t[i * REC:(i + 1) * REC]) for i in range(d.n)]


def _options(d: Dip) -> R.Options:
    """The game options the research model needs."""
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


# --- the AI asks the human (0x53EDB with its helper 0x544A1) --------------------------------------------------------------
O_PLAN = 0x7C7            # s16 per record: AI plan target (-1 none)
O_PLAN_REASON = 0x7C9     # u8 per record: reason code of that plan
O_PLAN_WAR = 0x7CB        # u8 per record: empire an AI plans to attack (set by the "ask" kind 4)
O_ASK_COUNTER = 0x88F     # u8[8]: turns since the AI last asked / was answered by this empire
O_ASK_TIMER = 0x816       # u8 per record: wait before the AI speaks up again
O_MEMORY_TARGET = 0x837   # s16[8]: remembered war target for this empire (-1 none)
O_MEMORY_COUNT = 0x847    # s16[8]: counter of that memory
O_MEMORY_VALUE = 0x857    # s32[8]: value of that memory
O_ASK_REASON = 0x887      # u8[8]: reason code of the last ask
O_V6CF = 0x6CF
O_V60E = 0x60E
O_V627 = 0x627
O_HIST = 0xB9B            # u8 per record: statistics by turn (array read by the ask routine)


def _add16(ebx: int, w: int) -> int:
    """`ADD BX, w`: only the low half of the register changes."""
    e = ebx & 0xFFFFFFFF
    return s32((e & 0xFFFF0000) | ((e + w) & 0xFFFF))


def _hist(d: Dip, p: int, i: int) -> int:
    """A byte of the empire's statistics; IndexError outside the table."""
    pos = p * REC + O_HIST + i
    if not 0 <= pos < len(d.t):
        raise IndexError(f"statistics index {i} of empire {p} outside the table")
    return d.t[pos]


def ask_choice(d: Dip, a: int, h: int):
    """0x544A1: what AI `a` wants to ask of human `h` this turn. Returns (kind, limit, reason): kind 0 nothing, 1 a request
    about the relation (reason code in `reason`), 2 the AI acts on its stored war target, 3 and 4 other requests; `limit` and
    `reason` are None for kind 0. The score sums the AI's mood, its pressure (refusal counter), its fear, the stored war
    memory and the human's strength; the chance to speak is a function of it and of the turns since the last talk."""
    tb = d.tables
    att = d.i8(a, O_ATT, h)
    best = ebx = cdiv(att, 5 if att >= 50 else 10)
    reason, limit = 0x43, 200
    ref = d.i8(a, O_REFUSALS, h)
    if ref > 0 and d.u8(a, O_V6CF, h) != 0:
        t = cdiv(ref * -10, s16(tb.threat_cap[temper(d, a, h)]))
        if s16(t) < s16(ebx):
            best = t
            reason = d.u8(a, O_V6CF, h) + 0x46
        ebx = s32(ebx + t)
    if d.u8(a, O_V60E) == 1:
        if d.u8(a, O_CTL) == 2 or d.i16(a, O_POP) > cdiv(s16(d.colony_total(h)), 2):
            best = ebx = -0x96
            reason = 0x72
    if d.u8(a, O_PERS) == 3 and d.rnd(200) <= d.difficulty + 1:
        best = ebx = -0x96
        reason = 0x6D
        limit = 100
    if d.rnd(100) < d.i16(a, O_V7EC):
        best = ebx = -0x96
        reason = 0x77
    if d.u8(a, O_PERS) == 1:
        if strength_ratio(d, a, h) >= 100 and d.i32(a, O_MEMORY_VALUE, h) >= 200 and d.i16(a, O_MEMORY_TARGET, h) != -1:
            v = cdiv(s32(-d.i32(a, O_MEMORY_VALUE, h)), 20)
            if s16(v) < s16(best):
                reason = 0x73
                best = v
            ebx = s32(ebx + v)
    if d.u8(a, O_PERS) == 0:
        x = s16(d.star_overlap(a, h))
        if d.rnd(400) <= x:
            best = ebx = -0x96
            reason = 0x79
    v = cdiv(d.i8(a, O_V7EE, h) * 3, 5)
    if s16(v) < s16(best) and s8(d.u8(a, 0x7F6, h)) != -1:
        best = v
        reason = 0xB1 if s8(d.u8(a, 0x7F6, h)) == a else 0xB0
    ebx = s32(ebx + v)
    sr = strength_ratio(d, a, h)
    if sr >= 300 or d.i16(a, O_POP) <= 0:
        if d.u8(a, O_PERS) != 5:
            v = cdiv(-strength_ratio(d, a, h), 40)
            if s16(v) < s16(best):
                reason = 0x70
                best = v
            limit = 150
            ebx = s32(ebx + v)
    cnt = 0
    maxpop = 0
    for k in range(d.n):
        if not _human(d, k) and d.u8(k, O_ELIM) == 0:
            cnt += 1
            if k != a and s16(maxpop) < d.i16(k, O_POP):
                maxpop = d.i16(k, O_POP)
    if (cnt < 3 and d.i16(a, O_POP) > s16(maxpop)) or cnt == 1:
        if -10 < s16(best):
            reason = 0xB2
            best = -10
        limit = 150
        ebx = s32(ebx - 10)
    t = s16((d.stardate & 0xFFFF) - 0x88B9)
    if t >= 100:
        t2 = 0x135 if t >= 0x15E else s16(t - 0x28)
        sa = s16(_hist(d, a, t) - _hist(d, a, t2))
        sb = s16(_hist(d, h, t) - _hist(d, h, t2))
        if sb > sa:
            v = cdiv(-(sb - sa), 2)
            if s16(v) < s16(best):
                reason = 0x75
                best = v
            ebx = s32(ebx + v)
    tr = d.u8(a, O_V627, h)
    if tr == 1:
        ebx = s32(ebx + 10)
    if tr == 2:
        ebx = s32(ebx + 20)
    ebx = _add16(ebx, tb.ask_bias[temper(d, a, h)])
    if d.u8(h, O_GOV) == 3:
        ebx = s32(ebx + 5)
    if d.u8(h, O_PICK_CHARM) == 1:
        ebx = s32(ebx + 10)
    ebx = s32(ebx + (d.leader_bonus(h) if d.leader_bonus else 0))
    ebx = s32(ebx + 0xF - d.difficulty)
    s = s16(ebx)
    counter = d.u8(a, O_ASK_COUNTER, h)
    if s >= 0:
        from economy import int_sqrt
        chance = s16(counter // int_sqrt((s * s * s + 5) & 0xFFFFFFFF))
    else:
        chance = s16(counter * (-ebx))
    if tr in (1, 2) and temper(d, a, h) == 4:
        chance = 0
    lvl = d.rnd(3) + cdiv(strength_ratio(d, a, h), 40) - 1
    if lvl < 1:
        lvl = 1
    build = d.build_offer or (lambda *args: build_offer_call(d, *args))
    if (build(a, h, 1, lvl, (1, 1, 1)) & 0xFFFF) == 0:
        lvl = 0
    if d.rnd(100) > chance:
        return 0, None, None
    if d.u8(a, O_ASK_COUNTER, h) < 10:
        return 0, None, None
    if d.rnd(16) + d.difficulty < 16 and lvl > 0 and s16(best) != -0x96:
        flag = True
        for k in range(d.n):
            if d.i16(a, O_POP) < d.i16(k, O_POP) and k != a:
                flag = False
        if d.rnd(4) <= 3 and flag and s16(d.mode) == 1 and lvl > 3:
            return 4, limit, reason
        if d.u8(a, O_PICK_B2) != 0 or d.u8(h, O_PICK_B2) != 0:
            return 0, None, None
        from economy import int_sqrt
        r = d.rnd(4)
        return (1 if r <= int_sqrt(lvl + 4) else 3), limit, reason
    return 2, limit, reason


def ai_ask_human(d: Dip) -> None:
    """0x53EDB, first step of the AI planner pass: every AI that has no plan and is at war with no human looks at each human
    it has met (not at war, not in a treaty change of the last turn): `ask_choice` says what it wants. Kind 2 stores the
    war target of the memory as the plan (and may make peace with the AIs it fights), kinds 1, 3 and 4 queue a message with an
    offer; a bond (treaty protection) lets the AI speak only with the chance the personality gives."""
    n = d.n
    for a in range(n):
        if _human(d, a) or d.u8(a, O_ELIM) != 0:
            continue
        hum_war = ai_war = 0
        for k in range(n):
            if s8(d.u8(a, O_TREATY, k)) >= 4:
                if _human(d, k):
                    hum_war += 1
                else:
                    ai_war += 1
        if not (d.i16(a, O_PLAN) == -1 and hum_war <= 0):
            if d.u8(a, O_ASK_TIMER) == 0:
                d.set16(a, O_PLAN, 0, -1)
            continue
        for k in range(n):
            if d.i16(a, O_MEMORY_TARGET, k) == -1:
                d.set16(a, O_MEMORY_COUNT, k, 0)
                d.t[a * REC + O_MEMORY_VALUE + 4 * k:a * REC + O_MEMORY_VALUE + 4 * k + 4] = bytes(4)
        kind = [0] * 8
        lim = [0] * 8
        why = [0] * 8
        for k in range(n):
            if _human(d, k) and s8(d.u8(a, O_TREATY, k)) < 4 and d.u8(a, O_OWN, k) == 1 and d.u8(a, O_CONTACT, k) == 1 \
                    and d.u8(k, O_ELIM) == 0 and d.u8(a, O_PREV_TREATY, k) not in (1, 2, 3):
                kk, lm, rs = ask_choice(d, a, k)
                kind[k] = kk
                if lm is not None:
                    lim[k], why[k] = s16(lm), rs & 0xFFFF
        for k in range(n):
            if d.u8(a, O_BOND, k) != 0:
                if not d.rnd(100) <= s16(d.tables.break_peace_pct[temper(d, a, k)]) and kind[k] != 0:
                    d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x14)
                    continue
            kd = kind[k]
            if kd == 2 and temper(d, a, k) != 4:
                d.set8(a, O_ASK_COUNTER, k, 0)
                d.set8(k, O_ASK_COUNTER, a, 0)
                tgt = d.i16(a, O_MEMORY_TARGET, k)
                if tgt == -1 or d.i32(a, O_MEMORY_VALUE, k) <= lim[k]:
                    d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x14)
                    if ai_war > 0 and d.rnd(4) < d.difficulty:
                        _peace_all(d, a)
                elif d.i16(a, O_MEMORY_COUNT, k) > 0:
                    d.set16(a, O_PLAN, 0, tgt)
                    d.set8(a, O_PLAN_REASON, 0, why[k])
                    d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x14)
                    if ai_war > 0:
                        _peace_all(d, a)
                continue
            if kd == 1:
                d.set8(a, O_ASK_COUNTER, k, 0)
                d.set8(k, O_ASK_COUNTER, a, 0)
                d.set8(a, O_ASK_REASON, k, why[k])
                d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x14)
                msg = 0x6A
            elif kd == 3:
                d.set8(a, O_ASK_COUNTER, k, 0)
                d.set8(k, O_ASK_COUNTER, a, 0)
                msg = 0x69
                d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x0A)
            elif kd == 4:
                d.set8(a, O_PLAN_WAR, 0, k)
                d.set8(a, O_ASK_COUNTER, k, 0)
                d.set8(k, O_ASK_COUNTER, a, 0)
                msg = 0x7C
                d.set8(a, O_ASK_TIMER, 0, d.rnd(20) + 0x14)
            else:
                continue
            d.set16(a, O_EV_AMT, k, 10000)
            d.set8(a, O_EV_KIND, k, 0)
            d.set8(a, O_EV_POOL, k, msg)
            d.effects.append(("queue_offer", a, k))


def _peace_all(d: Dip, a: int) -> None:
    """Make peace with every AI the empire is at war with (the helper 0x524FB per pair)."""
    for b in range(d.n):
        if not _human(d, b) and s8(d.u8(a, O_TREATY, b)) >= 4:
            make_peace(d, a, b)


# --- the answer of an AI to a proposal of the human in an audience (0x5272D) ---------------------------------------------------
def _refusal_message(d: Dip, a: int, h: int) -> int:
    """Class 0 (flat refusal) of every proposal: up to four chances of 1 in 4, each for one reason, else the plain refusal."""
    if d.rnd(4) == 1 and d.u8(a, 0x6DF, h) != 0:
        return 0x8B
    if d.rnd(4) == 1 and d.u8(a, O_PERS) == 4 and d.u8(a, 0x727, h) != 0:
        return 0x8C
    if d.rnd(4) == 1 and d.u8(a, O_V7EE, h) != 0:
        return 0x8D
    if d.rnd(4) == 1 and d.u8(a, O_V6CF, h) != 0:
        return d.u8(a, O_V6CF, h) + 0x8D
    return 0x8A


def _counter_offer(d: Dip, a: int, h: int, level: int, treaty_ok: int, stack: tuple, out: dict) -> bool:
    """Build the offer (0x4F93B) the AI makes back and fill the out parameters; one queue call per part of the offer."""
    build = d.build_offer or (lambda *args: build_offer_call(d, *args))
    if (build(a, h, treaty_ok, level, stack) & 0xFFFF) != 1:
        return False
    bc, tech = d.offer_globals
    star, treaty = d.offer_extra
    if treaty != 0:
        out["kind"], out["treaty"] = 3, s8(treaty)
        d.effects.append(("queue_offer", a, h))
    if bc != 0:
        out["kind"], out["bc"] = 1, bc
        d.effects.append(("queue_offer", a, h))
    if s16(star) != -1:
        out["kind"], out["star"] = 2, star
        d.effects.append(("queue_offer", a, h))
    if tech != 0:
        out["kind"], out["tech"] = 4, tech
        d.effects.append(("queue_offer", a, h))
    return True


def audience_answer(d: Dip, a: int, h: int, kind: int):
    """0x5272D: AI `a` answers the proposal `kind` (1 pact, 2 alliance, 3 peace, 7 trade, 8 research; others give no answer) of
    human `h`. Returns (class, message, out): the answer class (0 flat refusal, 1 reluctant, 2 refusal, 3 accepts), the
    number of the reply message (None when the routine leaves it untouched), and the counter-offer the AI makes (`out`: key
    "kind" 0 none, 1 BC, 2 system, 3 treaty, 4 tech, plus the value under "bc" / "star" / "treaty" / "tech", the last one set
    wins; "kind" is always written). A counter-offer of a class 1 / 2 answer is queued once per part."""
    out = {"kind": 0}
    msg = None
    cls = 0
    if kind not in (1, 2, 3, 7, 8):
        return 0, None, out
    if kind == 1:
        cls = answer_class(d, a, h, 0x4B, 0)
    elif kind == 2:
        cls = answer_class(d, a, h, s16(d.i8(a, 0x6D7, h) + 0x7D), 0)
        if d.i8(a, O_ATT, h) < 0x32:
            cls = 0
    elif kind == 3:
        seen = d.seen_systems
        c = 100 - 25 * s16(war_partners(d, a, h))
        acc = 25 * s16(war_partners(d, h, a)) + c + cdiv(strength_ratio(d, a, h) - 100, 2)
        acc += seen(a, h) * 100
        acc -= seen(h, a) * 50
        acc = acc - d.i8(a, O_V7EE, h) - d.i8(a, 0x6D7, h) - s16(trade_volume_ratio(d, a, h))
        hard = s16((acc & 0xFFFF) - d.u8(a, 0x717, h) + 9 + d.i8(a, O_ATT, h))
        cls = answer_class(d, a, h, hard, 0)
        if d.u8(a, 0x717, h) < 10:
            cls = 0
    else:
        cls = answer_class(d, a, h, 0x3C if kind == 7 else 0x28, 0)
    cls &= 0xFFFF
    if cls > 3:
        return cls, msg, out
    if cls == 0:
        return cls, _refusal_message(d, a, h), out
    if cls == 3:
        if kind in (2, 3):                    # no alliance-partner remark for these two
            msg = 0x89 if d.rnd(4) == 1 and d.u8(h, 0x6E7, a) != 0 else (0x84 if kind == 2 else 0x87)
        else:
            if d.rnd(3) == 1 and d.u8(a, O_TREATY, h) == 2:
                return cls, 0x88, out
            if d.rnd(4) == 1 and d.u8(h, 0x6E7, a) != 0:
                msg = 0x89
            else:
                msg = {1: 0x83, 3: 0x87, 7: 0x85, 8: 0x86}[kind]
        return cls, msg, out
    # classes 1 and 2: a counter-offer (level 4 / 8) or nothing
    if kind == 7:
        return 0, None, out
    if kind == 8:
        return 0, 0x8A, out
    level = 8 if cls == 2 else 4
    if kind in (1, 2):
        if d.rnd(2 if kind == 1 else 4) != 1:
            return 0, 0x8A, out
        ok = _counter_offer(d, a, h, level, 0, (1, 1, 0), out)
    else:
        ok = _counter_offer(d, a, h, level, 1, (1, 1, 1), out)
    if not ok:
        return 0, 0x8A, out
    return cls, 0xAA if out["kind"] else None, out
