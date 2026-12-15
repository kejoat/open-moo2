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
