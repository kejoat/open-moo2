"""AI initiative of the diplomacy model (issue #101): what the AI empires do on their own at the turn end.

Second part of `diplomacy.py` (rules: docs/re/diplomacy.md section 6). Same conventions: own names, the state is the
`Dip` player table, every function mirrors one routine of the original and is checked against it with the routine oracle
(original/tools/oracle/check_diplomacy_ai.py: whole table, registers and random state, plus a negative control).
Routines that start screens or messages are not part of the model; the choice of a peace partner (`peace_partner`) is a
stand-in that the caller injects (`Dip.peace_partner`).

Routine order of the AI planner pass (`ai_planners`): asks of the human (not ported), tech swap of trading partners,
scare events, reaction to events, AI-AI treaties, war planner, peace ending.
"""
from __future__ import annotations

from diplomacy import (  # noqa: F401
    Dip, O_ATT, O_BOND, O_CONTACT, O_CTL, O_ELIM, O_EV_AMT, O_EV_KIND, O_GROSS, O_OWN, O_PERS, O_PICK_B2, O_REFUSALS,
    O_REL, O_REP, O_V6FF, O_RESEARCH, O_TRADE, O_TREATY, O_TRIBUTE, O_V717, O_V727, O_V7EC, O_V816, break_treaty, declare_war,
    make_peace, refusal_penalty, relation_event, s8, s16, set_tribute, set_treaty, strength_ratio, cdiv)

O_MOOD = 0x60E         # u8 per record: flag the war planner tests (hypothesis: the empire is in a crisis / starving)
O_PLAN = 0x7C7         # s16 per record: AI plan target (-1 none); counts as a running war for the planner
O_FLUX_FLAG = 0x8BC    # u8 per record: while the hyperspace flux event runs only empires with 1 here plan wars (hypothesis)
O_MIL = 0x60C          # s16 per record: a strength count the AI compares in `scare_events` (hypothesis: fleet size)
O_WAR_CAUSE = 0x787    # u8[8]: the third empire whose attack made a pact partner declare war
EV_MESSAGE_ONLY = 10000


def _human(d: Dip, p: int) -> bool:
    return d.u8(p, O_CTL) == 100


def _cdiv(a: int, b: int) -> int:
    return cdiv(a, b)


# --- reaction to relation events (AI against AI) ----------------------------------------------------------------------
def ai_react_events(d: Dip) -> None:
    """The strongest event of the turn between two AIs either raises the refusal counter (bad news, always with a
    treaty, else by a chance of the personality's threat value) or lowers it (good news, chance = 2 x amount percent);
    otherwise the event is forgotten."""
    for a in range(d.n):
        for b in range(d.n):
            if _human(d, a) or _human(d, b):
                continue
            amt = d.i16(a, O_EV_AMT, b)
            if amt == 0 or d.u8(a, 0x64F, b) == 0 or amt == EV_MESSAGE_ONLY:
                continue
            tr = s8(d.u8(a, O_TREATY, b))
            if tr < 1 or tr > 3:
                step = 2 if (d.u8(a, O_TRADE, b) or d.u8(a, O_RESEARCH, b) or d.i16(a, O_TRIBUTE, b) < 0) else 1
            else:
                step = 2
            if amt < 1:
                pers = d.u8(a, O_PERS)
                if pers == 4 and d.u8(a, O_V727, b) == 1:
                    pers = 6
                thr = s16(d.tables.threat_bias[pers] + 2 * -amt)
                if d.rnd(100) < thr or step == 2:
                    v = (d.u8(a, O_REFUSALS, b) + step) & 0xFF
                    d.set8(a, O_REFUSALS, b, v)
                    d.set8(b, O_REFUSALS, a, v)
                else:
                    d.set8(a, 0x64F, b, 0)
            else:
                if d.rnd(100) < s16(amt * 2):
                    v = (d.u8(a, O_REFUSALS, b) - 1) & 0xFF
                    if s8(v) < 0:
                        v = 0
                    d.set8(a, O_REFUSALS, b, v)
                    d.set8(b, O_REFUSALS, a, v)
                else:
                    d.set8(a, 0x64F, b, 0)


# --- scare events ------------------------------------------------------------------------------------------------------
def scare_events(d: Dip) -> None:
    """Every second turn an AI (i) whose strength count is far above the galaxy-size limit frightens every other AI (j)
    that has a strength count of its own and no peace or alliance with it: on 1 in 4 pairs a negative event of kind 8
    on j about i, the larger the gap the harder."""
    if (d.stardate - 35000) % 2 != 0:
        return
    for i in range(d.n):
        for j in range(d.n):
            if i == j or _human(d, i) or _human(d, j):
                continue
            if d.i16(j, O_MIL) <= 0 or d.u8(j, O_TREATY, i) in (2, 3):
                continue
            limit = (d.galaxy_size + 1) * 3
            if d.i16(i, O_MIL) <= limit:
                continue
            if d.rnd(4) != 1:
                continue
            per = _cdiv(-(d.i16(i, O_MIL) - limit), d.galaxy_size + 6 - d.difficulty)
            amount = _cdiv(d.rnd(4) * per, 3)
            amount = s16((amount << 2) & 0xFFFF)
            relation_event(d, _cdiv(amount, 2), i, j, 8, 0, 0)


# --- alliance cascade ----------------------------------------------------------------------------------------------
def ally_attacked(d: Dip, a: int, b: int) -> None:
    """a's ally b is at war with k, a is not and knows k: a joins the war (a message goes to a human k first)."""
    if d.u8(a, O_TREATY, b) != 2:
        return
    for k in range(d.n):
        if k == a:
            continue
        if s8(d.u8(b, O_TREATY, k)) >= 4 and s8(d.u8(a, O_TREATY, k)) < 4 and d.u8(a, O_CONTACT, k) == 1 \
                and d.u8(a, O_OWN, k) == 1:
            if _human(d, k):
                relation_event(d, -10000, k, a, 19, 0, 0)
            d.set8(a, O_WAR_CAUSE, b, k)
            declare_war(d, a, k)


def ally_conflict(d: Dip) -> None:
    """An AI (i) allied with both j and k = i+1 (a fixed second partner: the loop never moves it) while j is at war with
    k: it cancels both alliances."""
    for i in range(d.n):
        k = i + 1
        for j in range(i + 1, d.n):
            if _human(d, i) or _human(d, j):
                continue
            if k >= d.n:
                continue
            if s8(d.u8(j, O_TREATY, k)) >= 4 and d.u8(i, O_TREATY, j) == 2 and d.u8(i, O_TREATY, k) == 2:
                break_treaty(d, i, j)
                break_treaty(d, i, k)


# --- AI-AI treaties ------------------------------------------------------------------------------------------------
def ai_treaties(d: Dip) -> None:
    """The AI-to-AI treaty step: per ordered pair of AIs a 1 in (250 - 40 x difficulty) chance (with contact) to look at
    the relation: a pact (non-aggression, alliance), a research or trade treaty and a tribute arrangement, each by a
    random score against a limit; then the alliance cascade and three refusal penalties (unconditionally)."""
    tb = d.tables.temper_relation
    for i in range(d.n):
        for j in range(d.n):
            if _human(d, i) or _human(d, j) or d.u8(i, 0x8B2) != 0 or d.u8(j, 0x8B2) != 0 or i == j:
                continue
            if d.rnd(250 - 40 * d.difficulty) != 1:
                continue
            if d.u8(i, O_CONTACT, j) != 1:
                continue
            if s8(d.u8(i, O_TREATY, j)) < 4 and d.i16(i, O_REL[0], j) >= -30:
                s = d.i8(i, O_REP, j) + d.i8(i, O_ATT, j)
                tr = d.u8(i, O_TREATY, j)
                if tr == 1:
                    s += 20
                if tr == 2:
                    s += 40
                if d.u8(i, O_TRADE, j) != 0:
                    s += 10
                if d.u8(i, O_TRADE, j) != 0:        # the original tests the trade flag twice (the research flag was meant)
                    s += 10
                for k in range(d.n):
                    if k != i and k != j:
                        if s8(d.u8(i, O_TREATY, k)) >= 4:
                            s += 10
                        if s8(d.u8(j, O_TREATY, k)) >= 4:
                            s += 20
                        if s8(d.u8(j, O_REFUSALS, k)) > 0:
                            s += 5
                wars_h = wars_ai = 0
                for k in range(d.n):
                    if k != i and k != j:
                        for x in (j, i):
                            if s8(d.u8(x, O_TREATY, k)) >= 4:
                                if _human(d, k):
                                    wars_h += 1
                                else:
                                    wars_ai += 1
                t = d.i16(i, O_REL[0], j) + d.rnd(100) + s + wars_h * 50 + tb[d.u8(j, O_PERS)] + tb[d.u8(i, O_PERS)]
                if t >= 200 and d.u8(i, O_TREATY, j) != 2 and d.u8(i, O_TREATY, j) == 1 and wars_ai == 0:
                    set_treaty(d, i, j, 2)
                elif t >= 100 and d.u8(i, O_TREATY, j) not in (1, 2):
                    set_treaty(d, i, j, 1)
                t2 = d.i16(i, O_REL[1], j) + d.rnd(100) + s + tb[d.u8(j, O_PERS)]
                if t2 > 110 and d.u8(i, O_RESEARCH, j) == 0:
                    d.set8(i, O_RESEARCH, j, 1)
                    d.set8(j, O_RESEARCH, i, 1)
                elif t2 > 80 and d.u8(i, O_TRADE, j) == 0:
                    d.set8(i, O_TRADE, j, 1)
                    d.set8(j, O_TRADE, i, 1)
                t3 = d.i16(i, O_REL[0], j) + d.rnd(100) + s + tb[d.u8(j, O_PERS)] + tb[d.u8(i, O_PERS)]
                tribute_owed = d.n > 0 and d.i16(i, O_TRIBUTE, j) < 0
                if t3 > 150 and not tribute_owed:
                    if strength_ratio(d, i, j) < 100 and d.i16(i, O_GROSS) < d.i16(j, O_GROSS):
                        if d.rnd(20) <= d.difficulty + 1:
                            d.rnd(4)
                            set_tribute(d, i, j, 2)
                            relation_event(d, d.rnd(3) + 3, i, j, 14, 0, 0)
            ally_attacked(d, i, j)
            refusal_penalty(d, i, j)
            refusal_penalty(d, i, j)
            refusal_penalty(d, i, j)
    ally_conflict(d)


# --- peace ending ---------------------------------------------------------------------------------------------------
def ai_peace(d: Dip) -> list:
    """An AI at (limited) war with another AI it knows ends the war when `90 - 15 x difficulty - 20 x (humans it is
    at war with besides) < war length`. The peace partner is chosen by an injected routine (`Dip.peace_partner`), -1 =
    plain peace between the two (the other branch opens message screens and is only recorded)."""
    log = []
    for i in range(d.n):
        if _human(d, i) or d.u8(i, O_ELIM) != 0:
            continue
        for j in range(d.n):
            if i == j or _human(d, j) or d.u8(j, O_ELIM) != 0:
                continue
            if d.u8(i, O_TREATY, j) not in (4, 5):
                continue
            if d.u8(i, O_CONTACT, j) != 1:
                continue
            cnt = 0
            for k in range(d.n):
                if _human(d, k) and d.u8(k, O_ELIM) == 0 and k != i and k != j and s8(d.u8(i, O_TREATY, k)) >= 4:
                    cnt += 1
            if 90 - d.difficulty * 15 - cnt * 20 < d.u8(i, O_V717, j):
                third = d.peace_partner(i) if d.peace_partner else -1
                if third == -1:
                    make_peace(d, j, i)
                else:
                    log.append(("peace_talk", i, third))
    return log


# --- war planner ------------------------------------------------------------------------------------------------------
PLAN_NONE, PLAN_CANDIDATE, PLAN_CERTAIN = 0, 1, 2


def war_planner(d: Dip) -> None:
    """Per AI: collect for every other empire a plan kind (0 none, 1 candidate, 2 certain, 3 already at war) and a reason
    code, then declare at most one war: a certain target first, else a random candidate (only when the AI is not at war
    already). Wars on humans first send the "attack announced" message record (kind = the reason code)."""
    tb = d.tables.temper_relation
    for i in range(d.n):
        if _human(d, i) or d.u8(i, O_ELIM) != 0:
            continue
        if d.flux_state in (2, 4, 6) and d.u8(i, O_FLUX_FLAG) != 1:
            continue
        kind = [0] * 8
        why = [0] * 8
        for k in range(d.n):
            kind[k] = 3 if (s8(d.u8(i, O_TREATY, k)) >= 4 and d.u8(i, O_CONTACT, k) == 1 and i != k) else 0
            why[k] = 0
        if d.u8(i, O_PERS) == 3:
            for k in range(d.n):
                if d.u8(i, O_OWN, k) == 1 and s8(d.u8(i, O_BOND, k)) < 1 and d.u8(k, O_ELIM) == 0 and kind[k] == 0 \
                        and i != k:
                    if strength_ratio(d, i, k) >= 100 and not _human(d, k):
                        if d.rnd((d.difficulty * d.difficulty + 1) * 30) == 1:
                            kind[k] = PLAN_CANDIDATE
                            why[k] = 0x14
        for k in range(d.n):
            if not _human(d, k) and d.u8(k, O_ELIM) == 0 and i != k:
                if d.u8(i, O_CONTACT, k) == 1 and d.u8(i, O_OWN, k) == 1 and s8(d.u8(i, O_BOND, k)) < 1:
                    if strength_ratio(d, i, k) >= 100 and kind[k] == 0 and d.stardate % d.n == k:
                        thr = _cdiv(-d.i8(i, O_ATT, k) - 5, 2 * d.difficulty + 1)
                        if d.rnd(100) <= thr:
                            kind[k] = PLAN_CANDIDATE
                            why[k] = 0x44
        if d.u8(i, O_MOOD) == 1:
            _mark_strong_neighbours(d, i, kind, why)
        if d.rnd(100) < d.i16(i, O_V7EC):
            _mark_strong_neighbours(d, i, kind, why)
        for k in range(d.n):
            if not _human(d, k) and d.u8(k, O_ELIM) == 0 and i != k:
                if d.u8(i, O_CONTACT, k) == 1 and d.u8(i, O_OWN, k) == 1 and s8(d.u8(i, O_BOND, k)) < 1 and kind[k] == 0 \
                        and d.i16(i, O_V6FF, k) > 0:
                    kind[k] = PLAN_CERTAIN
                    why[k] = 0x16
        for k in range(d.n):
            if not _human(d, k) and k != i and d.u8(k, O_ELIM) == 0:
                for m in range(d.n):
                    if _human(d, m) and m != i and d.u8(m, O_ELIM) == 0 and s8(d.u8(m, O_TREATY, k)) >= 4:
                        kind[k] = PLAN_NONE
        for k in range(d.n):
            if not _human(d, k) and d.u8(k, O_ELIM) == 0 and i != k:
                if d.u8(i, O_OWN, k) == 1 and kind[k] == 0 and d.stardate % d.n == k and s8(d.u8(i, O_BOND, k)) < 1:
                    pers = d.temper_call(i) if d.temper_call else d.u8(i, O_PERS)
                    v = s16(tb[pers] * 3)
                    v = v + d.rnd(200) + 0x7D + d.difficulty * 0x19
                    if d.u8(i, O_TREATY, k) == 1:
                        v += 0x32
                    if d.u8(i, O_TREATY, k) == 2:
                        v += 0x64
                    if d.u8(i, O_TREATY, k) == 3:
                        v += 0xC8
                    if d.u8(i, O_TRADE, k) != 0:
                        v += 0x32
                    if d.u8(i, O_RESEARCH, k) != 0:
                        v += 0x32
                    if d.i16(i, O_TRIBUTE, k) == 1:
                        v += 0x32
                    if d.i16(i, O_TRIBUTE, k) == 2:
                        v += 0x64
                    for m in range(d.n):
                        if _human(d, m) and d.u8(m, O_ELIM) == 0 and m != k and m != i and d.u8(m, O_OWN, k) == 1:
                            r = strength_ratio(d, m, i)
                            if r > 100:
                                v -= strength_ratio(d, m, i)
                    if strength_ratio(d, i, k) >= s16(v):
                        kind[k] = PLAN_CANDIDATE
                        why[k] = 0x17
        if d.difficulty >= 3:
            for m in range(d.n):
                if not _human(d, m) and m != i and d.u8(m, O_ELIM) == 0:
                    for q in range(d.n):
                        if not _human(d, q) and q != i and q != m and d.u8(q, O_ELIM) == 0 and s8(d.u8(q, O_TREATY, m)) >= 4:
                            kind[m] = PLAN_NONE
        for k in range(d.n):
            if kind[k] == PLAN_CERTAIN and s8(d.u8(i, O_BOND, k)) < 1 and k != i:
                if _human(d, k):
                    relation_event(d, -10000, k, i, why[k], 0, 0)
                declare_war(d, i, k)
        wars = cand = 0
        for k in range(d.n):
            if s8(d.u8(i, O_BOND, k)) < 1 and i != k:
                if s8(d.u8(i, O_TREATY, k)) >= 4:
                    wars += 1
                if d.i16(i, O_PLAN) != -1:
                    wars += 1
                if kind[k] == PLAN_CANDIDATE:
                    cand += 1
        if wars == 0 and cand > 0:
            r = d.rnd(cand)
            for m in range(d.n):
                if kind[m] == PLAN_CANDIDATE and i != m:
                    r = (r - 1) & 0xFFFF
                    if r == 0:
                        if _human(d, m):
                            relation_event(d, -10000, m, i, why[m], 0, 0)
                        declare_war(d, i, m)
                        break


def _mark_strong_neighbours(d: Dip, i: int, kind: list, why: list) -> None:
    """Every known AI that is at least as strong as i and not protected by a bond becomes a candidate (reason 0x71)."""
    for k in range(d.n):
        if not _human(d, k) and d.u8(k, O_ELIM) == 0 and i != k:
            if d.u8(i, O_CONTACT, k) == 1 and d.u8(i, O_OWN, k) == 1:
                if strength_ratio(d, i, k) >= 100 and s8(d.u8(i, O_BOND, k)) < 1 and kind[k] == 0:
                    kind[k] = PLAN_CANDIDATE
                    why[k] = 0x71
