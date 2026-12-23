# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""The AI's main design routine of Master of Orion II 1.31 as a Python model (issue #131, continuation of ship_design.py).

With Tactical Combat on, the AI redesigns one of its five warship classes whenever a technology arrives: it picks a ship
kind (ship_design.ai_design_class), fills the design record with the best hull parts, splits the hull space by a row of
12 weights and lets one helper per weapon family spend its share. Every function here mirrors one routine of the original
(labels `ai_design_*` in docs/re/labels.csv) and is checked against it in the routine oracle
(original/tools/oracle/check_ship_design_ai.py: whole design record, counter and random state compared, plus a control
run). Own names; the original's routine names never appear.

Conventions: `d` is the 99-byte design record being built (bytearray, at least 0x63 bytes), `ctr` a one-element list (the
weapon slot counter the original passes by address), `budget` a space allowance (16-bit signed when it is read), every
helper returns the space it used up. Weapon slot (8 bytes at +0x1C + 8 x slot): id s16, count, count, arc, mods u16, ammo.
"""
from __future__ import annotations

import ship_design as S
from diplomacy import cdiv, s16, s8

SLOT0 = 0x1C
P_THEME2 = 0x206                # second theme byte of the empire: selects the special wish list
P_ACC1, P_ACC2 = 0x8A5, 0x8A6   # two signed bytes of the empire (hit bonuses; the rival's are read)
P_SPECIAL_BLOCK = 0x8BB         # non-zero: special system 31 is never added
THEME_LIST = {0: 3, 1: 1, 2: 0, 3: 4, 4: 2, 5: 5, 6: 6, 100: 4}   # theme byte -> wish list number
LIST_SHIELD_COMPARE = (11, 10)  # wish list used when tier(kind 0x1A) >= tier(kind 0x15), else the other
LIST_H, LIST_EXTRA2, LIST_EXTRA5 = 7, 8, 9
ROUND_SHARE = 50              # beam steps of weight columns 9 and 10 round their share (+50 before the division)
BOMB_CUTOFF_ADD = 2           # (2 x tier of kind 0x21 + 2) / 3 + tier of kind 10
FIGHTER_TECHS = (83, 31)        # technologies of the first two fighter ids (0x1D, 0x1E)
TECH_FASTER_HULL = 25           # tech: hull space +50 percent and special bit 4
TECH_MISSILE_DEFENCE = 59       # tech: missile mods bit 0x2000
TECH_STRING_SPECIAL = 63        # tech: with kind 7 the design gets special bit 11


def _slot(d: bytearray, i: int) -> int:
    return SLOT0 + 8 * i


def put_header(d: bytearray, c: int, wid: int, arc: int, mods: int, ammo: int) -> None:
    """Writes weapon, arc, modifications and ammunition of slot i."""
    o = _slot(d, c)
    d[o:o + 2] = (wid & 0xFFFF).to_bytes(2, "little")
    d[o + 4] = arc & 0xFF
    d[o + 5:o + 7] = (mods & 0xFFFF).to_bytes(2, "little")
    d[o + 7] = ammo & 0xFF


def put_counts(d: bytearray, c: int, n: int) -> None:
    """Writes the two counts of a weapon slot."""
    o = _slot(d, c)
    d[o + 2] = n & 0xFF
    d[o + 3] = n & 0xFF


def fill_stack(d: bytearray, ctr: list, n: int, limit: int, header) -> int:
    """The loop every weapon helper shares: stacks of at most `limit`; every full stack takes one slot; the rest goes into
    the next slot (the counter moves on even when the slots are full). Returns the number of weapons stored."""
    used = 0
    while n > limit and ctr[0] < 8:
        put_counts(d, ctr[0], limit)
        used += limit
        ctr[0] += 1
        n -= limit
        if ctr[0] < 8:
            header(ctr[0])
    if ctr[0] < 8:
        put_counts(d, ctr[0], n)
        used += n
    ctr[0] += 1
    return used


def tier_known(w: S.World, p: int, kind: int) -> int:
    """0x5f8d1: the highest research tier among the known technologies of one technology kind (0 when none). The original
    ignores its player argument and always reads empire 0's technologies (a quirk kept here)."""
    p = 0
    best = 0
    r = w.r
    for t in range(212):
        if r.app_kind[t] == kind and w.state(p, t) == 3:
            f = S.s16(r.app_field[t])
            tier = r.field_tier[f] if f >= 0 else 0
            if tier > best:
                best = tier
    return best


def rival(w: S.World) -> int:
    """The first empire whose byte +0x24 is 0: the opponent the AI sizes its weapons against."""
    q = 0
    while w.p[q * S.PLAYER_REC + S.P_EMPIRE_FLAG] != 0:
        q += 1
    return q


def shield_level_of(w: S.World, q: int) -> int:
    """0x5f871: shield level of an empire (players only here)."""
    return w.r["design.shield"][w.lookups().shield(q)][13]


def shield_space(w: S.World, p: int, shield: int, hull: int) -> int:
    """0x6e38e: space of a shield on a hull class; at least 1 for a real shield."""
    sp = s16(w.r["design.shield"][shield][1 + hull])
    if shield > 0 and sp == 0:
        sp = 1
    return S.space_given_m(sp, S.tech_level(w, p, w.r["design.shield"][shield][0]), 0)


def _tech_known(w: S.World, p: int, tech: int) -> bool:
    return w.state(p, tech) == 3


def _tier_of(w: S.World, tech: int) -> int:
    """Tier of the research field of a technology, 0 when it has none."""
    f = s16(w.r.app_field[tech])
    return w.r.field_tier[f] if f >= 0 else 0


def _sorted_by_tier(ids: list, tiers: list) -> None:
    """The original's bubble sort: ascending tier, equal tiers keep their order."""
    again = True
    while again:
        again = False
        for i in range(len(ids) - 1):
            if tiers[i + 1] < tiers[i]:
                tiers[i], tiers[i + 1] = tiers[i + 1], tiers[i]
                ids[i], ids[i + 1] = ids[i + 1], ids[i]
                again = True


# --- special systems and special weapons (wish lists) ------------------------------------------------------------------
def add_wishes(w: S.World, p: int, d: bytearray, ctr: list, entries: list, budget: int) -> int:
    """0x5fe14: walks a wish list (id, kind 0 special system / 1 weapon) and adds every entry that is known, legal and fits
    the budget; returns the space spent."""
    total = 0
    dup = False
    hull = d[0x10]
    for ident, kind in entries:
        if kind == 0:
            tech = w.r["design.special"][ident][0]
            if not _tech_known(w, p, tech):
                continue
            if not S.special_legal(w, d, ident):
                continue
            if w.p[p * S.PLAYER_REC + P_SPECIAL_BLOCK] != 0 and ident == 0x1F:
                continue
            lvl = S.tech_level(w, p, tech)
            sp = S.space_given_m(s16(w.r["design.special"][ident][1 + hull]), lvl, S.mini_category(w, tech))
            if s16(sp) < s16(budget):
                d[0x17 + (ident >> 3)] |= 1 << (ident & 7)
                total += sp
                budget -= sp
        else:
            if ctr[0] >= 8:
                continue
            if ident == 0x21:
                for j in range(ctr[0]):
                    if int.from_bytes(d[_slot(d, j):_slot(d, j) + 2], "little", signed=True) == 0x21:
                        dup = True
            if not _tech_known(w, p, w.r["design.weapon"][ident][0]) or dup:
                continue
            sp1 = S.weapon_space(w, p, ident, 1, 0x10, 1, 0)
            n = cdiv(s16(budget), sp1)
            if ident == 0x21 and hull * 10 < s16(n):
                n = hull * 10
            used = 0
            if s16(n) > 0:
                n = s16(n)
                c = ctr[0]
                header = lambda i: put_header(d, i, ident, 0x10, 0, 1)   # noqa: E731
                header(c)
                used = fill_stack(d, ctr, n, 99, header)
            sp1 = S.weapon_space(w, p, ident, 1, 0x10, 1, 0)
            total += sp1 * used
            budget -= sp1 * used
    return total


def add_theme_specials(w: S.World, p: int, d: bytearray, ctr: list, budget: int) -> int:
    """0x600bf: the wish list of the empire's second theme byte (themes 0..6 and 100 have one)."""
    theme = w.p[p * S.PLAYER_REC + P_THEME2]
    lst = THEME_LIST.get(theme)
    if lst is None:
        return 0
    return add_wishes(w, p, d, ctr, wish_list(w, lst), budget)


def wish_list(w: S.World, n: int) -> list:
    """The AI's wish list n: rows of the rule table as pairs."""
    return [(row[1], row[2]) for row in w.r["design.ai_wish"] if row[0] == n]


# --- fighters, bombs, missiles --------------------------------------------------------------------------------------
def add_fighters(w: S.World, p: int, d: bytearray, ctr: list, budget: int) -> int:
    """0x601ac: the best fighter the empire knows (a fighter is taken only when at least one fits), 20 per slot."""
    fid = 0x1F
    for tech, ident in zip(FIGHTER_TECHS, (0x1D, 0x1E)):
        if _tech_known(w, p, tech) and cdiv(s16(budget), S.weapon_space(w, p, ident, 1, 0x10, 1, 0)) > 0:
            fid = ident
            break
    n = s16(cdiv(s16(budget), S.weapon_space(w, p, fid, 1, 0x10, 1, 0)))
    used = 0
    if n > 0 and fid != 0 and ctr[0] < 8:
        header = lambda i: put_header(d, i, fid, 0x10, 0, 1)   # noqa: E731
        header(ctr[0])
        used = fill_stack(d, ctr, n, 20, header)
    # the original always prices the last fighter (id 0x1F) here, not the one it chose
    return used * S.weapon_space(w, p, 0x1F, 1, 0x10, 1, 0)


def bomb_choice(w: S.World, p: int) -> int:
    """0x608af: the first bomb (lowest tier first) whose tier plus miniaturization level reaches a cutoff built from the
    rival's technologies, else the highest one; 0 when no bomb is known."""
    r = w.r
    ids, tiers = [], []
    for i in range(1, 0x28):
        wt = r["design.weapon"][i]
        if wt[1] == 3 and not (r["design.weapon_flags"][i][0] & 0x80) and _tech_known(w, p, wt[0]):
            ids.append(i)
            tiers.append(_tier_of(w, wt[0]))
    if not ids:
        return 0
    _sorted_by_tier(ids, tiers)
    q = rival(w)
    cutoff = cdiv(tier_known(w, q, 0x21) * 2 + BOMB_CUTOFF_ADD, 3) + tier_known(w, q, 10)
    i = 0
    while i < len(ids):
        lvl = min(5, s16(S.mini_level(w, p, r["design.weapon"][ids[i]][0])))
        if tiers[i] + lvl < s16(cutoff):
            i += 1
        else:
            break
    return ids[-1] if i == len(ids) else ids[i]


def add_bombs(w: S.World, p: int, d: bytearray, ctr: list, budget: int) -> int:
    """0x60a5d: bombs with the space that is left, 99 per slot (the ammunition byte is 10)."""
    bid = bomb_choice(w, p)
    sp = S.weapon_space(w, p, bid, 1, 1, 0, 0)
    n = s16(cdiv(s16(budget), sp))
    used = 0
    if n > 0 and ctr[0] < 8 and bid != 0:
        header = lambda i: put_header(d, i, bid, 0x10, 0, 10)   # noqa: E731
        header(ctr[0])
        used = fill_stack(d, ctr, n, 99, header)
    return S.weapon_space(w, p, bid, 1, 1, 0, 0) * used


def missile_choice(w: S.World, p: int, hull: int, budget: int, ammo: list, difficulty: int) -> tuple:
    """0x60362: picks the missile (or torpedo) and its modifier word; in the harder difficulty levels it compares damage per
    space against the rival's shield and, when the stack would be too small for the hull, cheapens it (ammunition
    capped at 5, then two modifier bits dropped). `ammo` is a one-element list (the original passes it by address)."""
    r = w.r
    ids, tiers, mods = [], [], []
    for i in range(1, 0x28):
        wt = r["design.weapon"][i]
        if wt[1] in (1, 2) and _tech_known(w, p, wt[0]):
            ids.append(i)
            tiers.append(_tier_of(w, wt[0]))
            mods.append(0)
    if not ids:
        return 0, 0
    _sorted_by_tier(ids, tiers)
    q = rival(w)
    shield = shield_level_of(w, q)
    q_tier = tier_known(w, q, 0x1C)
    fl = r["design.weapon_flags"]
    for i in range(len(ids)):
        wt = r["design.weapon"][ids[i]]
        if s16(wt[5]) < shield + 4:
            ids[i], tiers[i], mods[i] = 0, 0, 0
            continue
        lvl = min(5, s16(S.mini_level(w, p, wt[0])))
        m = mods[i]
        if q_tier > 0 and lvl > 0:
            m += 0x400
        if lvl > 0:
            m += 0x5820
        if lvl > 1:
            m += 0x300
        if w.state(p, TECH_MISSILE_DEFENCE) == 3 and lvl > 1:
            m += 0x2000
        mods[i] = (m & fl[ids[i]][2]) & 0xFFFF
    n = len(ids)
    if difficulty < 2:
        return ids[-1], 0
    if n == 1:
        wid, m = ids[0], mods[0]
    else:
        best, bi = 0, 0
        for i in range(n):
            if ids[i] != 0:
                sp = S.weapon_space(w, p, ids[i], 1, 1, 5, 0)
                v = cdiv((s16(r["design.weapon"][ids[i]][5]) - shield) * 10, sp)
                if v > best:
                    best, bi = v, i
        wid, m = ids[bi], mods[bi] & 0x7FF9
    mn = s16(r["design.ai_hull_min"][hull][0])

    def short() -> bool:
        """Whether the budget does not buy the smallest number of this weapon."""
        return s16(cdiv(s16(budget), S.weapon_space(w, p, wid, 1, 1, ammo[0], s16(m)))) < mn

    if short():
        if ammo[0] > 5:
            ammo[0] = 5
        if short():
            if m & 0x800:
                m ^= 0x800
            if short():
                if m & 0x1000:
                    m ^= 0x1000
    return wid, m


def add_missiles(w: S.World, p: int, d: bytearray, ctr: list, budget: int, ammo: int, difficulty: int) -> int:
    """0x60779: the chosen missile in stacks of at most 20; returns the space used."""
    am = [ammo]
    wid, m = missile_choice(w, p, d[0x10], budget, am, difficulty)
    if wid == 0:
        return 0
    ammo = am[0]
    sp = S.weapon_space(w, p, wid, 1, 1, ammo, s16(m))
    n = s16(cdiv(s16(budget), sp))
    if n <= 0 or ctr[0] >= 8:
        return 0
    header = lambda i: put_header(d, i, wid, 0x10, m, ammo)   # noqa: E731
    header(ctr[0])
    used = fill_stack(d, ctr, n, 20, header)
    return S.weapon_space(w, p, wid, 1, 1, ammo, s16(m)) * used


# --- beams -----------------------------------------------------------------------------------------------------------
def beam_favourite(w: S.World, p: int) -> int:
    """0x56a78: the beam with the best damage-per-space figure among those with allowed-mod bit 4 whose technology is
    miniaturized far enough; the last of equal ones; 3 when none (4 for sides 8 and up, not modelled)."""
    r = w.r
    best, bv = 3, 0
    need = r["design.weapon_mod"][2][0]
    for i in range(0x28):
        wt = r["design.weapon"][i]
        if _tech_known(w, p, wt[0]) and (r["design.weapon_flags"][i][2] & 4) and wt[1] == 0 \
                and s16(S.mini_level(w, p, wt[0])) >= need:
            sp = S.weapon_space(w, p, i, 1, 1, 1, 4)
            v = s16(cdiv(s16(wt[5]) * 100, sp) + s16(wt[5]))
            if v >= bv:
                best, bv = i, v
    return best


def beam_choice(w: S.World, rng, p: int, hull: int, difficulty: int, budget_unused: int = 0) -> tuple:
    """0x60b59: chooses three beam variants (the arc-0 / any / special-flag one) with modifier words and arcs. Returns
    (ids[3], mods[3], arcs[3])."""
    r = w.r
    fl = r["design.weapon_flags"]
    ids, tiers = [], []
    for i in range(1, 0x28):
        wt = r["design.weapon"][i]
        if wt[1] == 0 and _tech_known(w, p, wt[0]):
            ids.append(i)
            tiers.append(_tier_of(w, wt[0]))
    out_id = [0, 0, 0]
    out_mod = [0, 0, 0]
    arc = [0, 0, 0]
    n = len(ids)
    if n == 0:
        return out_id, out_mod, arc          # the original returns here without touching the arcs
    A, B, C = [0] * n, [0] * n, [0] * n
    _sorted_by_tier(ids, tiers)
    q = rival(w)
    qb = q * S.PLAYER_REC
    lk = w.lookups()
    pb = p * S.PLAYER_REC
    atk = s16(r["design.computer"][lk.computer(p)][7])
    cb = s8(w.p[pb + P_ACC2])
    if w.p[pb + 0x28] == 100:
        ref_shield = 1
        drive_term = s8(r["design.drive"][2][15]) + 0x14
    else:
        ref_shield = shield_level_of(w, q)
        drive_term = s8(r["design.drive"][lk.drive(q)][15]) * 5 + s8(w.p[qb + P_ACC1])
    base = (atk + cb) - drive_term
    alt = base + 0x19
    g = [row[0] for row in r["design.weapon_mod"]]
    for i in range(n):
        wt = r["design.weapon"][ids[i]]
        lvl = min(5, s16(S.mini_level(w, p, wt[0])))
        sv = s16(base)
        if g[4] <= lvl:
            A[i] += 0x10
            if sv < 0x32:
                sv = s16(alt)
                B[i] += 0x10
                C[i] += 0x10
        if sv > 0 and g[5] <= lvl:
            B[i] += 0x20
            C[i] += 0x20
        if sv >= 0 and g[7] <= lvl:
            if sv > 0x1E:
                A[i] += 0x80
            B[i] += 0x80
            C[i] += 0x80
        mask = fl[ids[i]][2]
        A[i] = ((A[i] + 4) & mask) & 0xFFFF
        if not (A[i] & 4):
            A[i] = 0
        if g[3] <= lvl:
            B[i] += 8
            C[i] += 8
        if g[6] <= lvl:
            B[i] += 0x40
            C[i] += 0x40
        if g[8] <= lvl:
            B[i] += 0x100
            C[i] += 0x100
        B[i] = (B[i] & mask) & 0xFFFF
        C[i] = ((C[i] + 2) & mask) & 0xFFFF
        if not (C[i] & 2):
            C[i] = 0
    if difficulty < 2:
        j = n - 1
        while j >= 0 and not (fl[ids[j]][2] & 4):
            j -= 1
        out_id[0], out_mod[0] = (0, 0) if j < 0 else (ids[j], 4)
        out_id[1], out_mod[1] = ids[n - 1], 0
        j = n - 1
        while j >= 0 and not (fl[ids[j]][2] & 2):
            j -= 1
        out_id[2], out_mod[2] = (0, 0) if j < 0 else (ids[j], 2)
    elif n == 1:
        if fl[ids[0]][2] & 4:
            out_id[0], out_mod[0] = ids[0], A[0] & 0x7FFD
        else:
            out_id[0] = 0
        out_id[1], out_mod[1] = ids[0], B[0] & 0x7FF9
        if fl[ids[0]][2] & 2:
            out_id[2], out_mod[2] = ids[0], C[0] & 0x7FFB
        else:
            out_mod[2] = 0                   # the id slot keeps its start value (0)
    else:
        fav = beam_favourite(w, p)
        k = 0
        while k < n and ids[k] != fav:
            k += 1
        if k < n:
            out_id[0], out_mod[0] = ids[k], A[k] & 0x7FFD
        else:
            out_id[0] = 0
        for slot, (mods_arg, arr, mask_out, tier3) in enumerate(((0, B, 0x7FF9, False), (2, C, 0x7FFB, True))):
            best, bi = 0, 0
            for i in range(n):
                if ids[i] == 0:
                    continue
                wt = r["design.weapon"][ids[i]]
                sp = S.weapon_space(w, p, ids[i], 1, 1, 1, mods_arg)
                if tier3:
                    top = cdiv(s16(wt[5]) * 3, 2)
                    dmg = top if fl[ids[i]][1] & 1 else top - ref_shield
                else:
                    dmg = s16(wt[5]) if fl[ids[i]][1] & 1 else s16(wt[5]) - ref_shield
                v = cdiv(dmg * 10, sp)
                if fl[ids[i]][0] & 0x20:
                    v = cdiv(v * 3, 2)
                if fl[ids[i]][0] & 4:
                    v = cdiv(v * 5, 4)
                if fl[ids[i]][1] & 4:
                    v = cdiv(v * 5, 4)
                if fl[ids[i]][1] & 2:
                    v *= 2
                if not tier3 and (fl[ids[i]][0] & 0x10) and w.p[qb_self(p) + P_THEME2] == 1:
                    v *= 2
                if v > best:
                    best, bi = v, i
            out_id[1 + slot], out_mod[1 + slot] = ids[bi], arr[bi] & mask_out
    arc = [1, 1, 1]
    tier = tier_known(w, p, 0x12)
    cnt = [sum(1 for m in (8, 16, 32, 64, 128, 256) if out_mod[k] & m) for k in range(3)]
    base_chance = s16((0x14 - tier) * hull)
    if rng.rnd(100) < s16(base_chance) + cnt[0] * 0x14:
        arc[0] = 0x10 if rng.rnd(100) < cnt[0] * 0x14 + cdiv(base_chance, 2) else 2
    if rng.rnd(100) < cdiv(base_chance, 2) + cnt[1] * 0x14:
        arc[1] = 2
    if rng.rnd(100) < cdiv(base_chance, 4) + cnt[2] * 0x14:
        arc[2] = 2
    return out_id, out_mod, arc


def qb_self(p: int) -> int:
    return p * S.PLAYER_REC


def add_beams(w: S.World, rng, p: int, d: bytearray, ctr: list, budget: int, code: int, difficulty: int) -> int:
    """0x6147f: adds the beam variant `code` (0, 1 or 2) in stacks of at most 99; returns the space used."""
    ids, mods, arcs = beam_choice(w, rng, p, d[0x10], difficulty)
    mods = list(mods)
    mods[0] |= 4
    mods[2] |= 2
    wid, m, a = ids[code], mods[code], arcs[code]
    sp = S.weapon_space(w, p, wid, 1, a, 0, m)
    n = s16(cdiv(s16(budget), sp))
    if n <= 0 or ctr[0] >= 8 or wid == 0:
        return 0
    header = lambda i: put_header(d, i, wid, a, m, 0)   # noqa: E731
    header(ctr[0])
    used = fill_stack(d, ctr, n, 99, header)
    return S.weapon_space(w, p, wid, 1, a, 0, m) * used


# --- the main routine ------------------------------------------------------------------------------------------------
# step lists per ship kind: (weight column, step); steps: T theme list, W wish list (picked by the rival's tiers), L n a fixed
# list, D device list, F fighters, M ammo, B arc code, X bombs. Beam steps of weight columns 9 and 10 round (+50) the share.
STEPS = {
    0: ((0, "T"), (3, "W"), (1, ("L", LIST_H)), (7, ("M", 2)), (8, ("B", 2)), (9, ("B", 1)), (11, "X")),
    1: ((0, "T"), (3, "W"), (6, "F"), (8, ("B", 2)), (9, ("B", 1)), (11, "X")),
    2: ((0, "T"), (3, "W"), (7, ("M", 5)), (8, ("B", 2)), (9, ("B", 1)), (11, "X")),
    3: ((0, "T"), (3, "W"), (2, ("L", LIST_EXTRA2)), (7, ("M", 10)), (9, ("B", 1)), (10, ("B", 0)), (11, "X")),
    4: ((0, "T"), (3, "W"), (6, "F"), (9, ("B", 1)), (10, ("B", 0)), (11, "X")),
    5: ((0, "T"), (5, ("D",)), (3, "W"), (8, ("B", 2)), (9, ("B", 1)), (11, "X")),
    6: ((0, "T"), (3, "W"), (4, ("L", LIST_EXTRA5)), (9, ("B", 1)), (8, ("B", 2)), (10, ("B", 0)), (11, "X")),
}


def ai_design_ship(w: S.World, rng, p: int, d: bytearray, hull: int, no_design_global: int = 0, difficulty: int = 2,
                   hull_names: list | None = None) -> None:
    """0x616a5: builds one AI design in the record `d` (hull class `hull`). Names that come from the game's text archives
    (hulls 0..4: made from the empire and picture, kind 7: a stock text) are not modelled and stay empty; hull 5 takes the
    hull's name (`hull_names`)."""
    lk = w.lookups()
    pb = p * S.PLAYER_REC
    kind = S.ai_design_class(w, rng, p, no_design_global)
    if hull == 5 and w.state(p, 174) == 3 and rng.rnd(4) < 4:
        kind = 6
    if w.state(p, 30) == 3 and hull > 3 and rng.rnd(4) < 4:
        kind = 6
    d[0:0x63] = bytes(0x63)
    if hull == 5 and hull_names:
        d[0:len(hull_names[5]) + 1] = hull_names[5] + b"\0"
    d[0x5C] = 0x2B if hull == 5 else (rng.rnd(8) + (hull << 3) - 1) & 0xFF
    d[0x10] = hull
    d[0x11] = 0
    d[0x12] = lk.shield(p) & 0xFF
    d[0x13] = lk.drive(p) & 0xFF
    d[0x14] = S.ftl_speed(w, p, d[0x13]) & 0xFF
    d[0x15] = lk.computer(p) & 0xFF
    d[0x16] = lk.armour(p) & 0xFF
    space = s16(w.r["design.hull"][hull][1])
    if w.state(p, TECH_FASTER_HULL) == 3:
        space = space + cdiv(space, 2)
        d[0x17 + 0] |= 1 << 4
    space -= shield_space(w, p, d[0x12], d[0x10])
    ctr = [0]
    weights = [row for row in w.r["design.ai_weights"]]
    if kind == 7:
        d[0] = 0                                           # the stock text replaces the name
        if w.state(p, TECH_STRING_SPECIAL) == 3:
            d[0x17 + 1] |= 1 << 3                            # special bit 11
            sp = S.space_given_m(s16(w.r["design.special"][11][1]), S.mini_level(w, p, 0x3F), S.mini_category(w, 0x3F))
            space -= sp
        kind = 0
    wts = weights[6 * kind + hull]
    esi = 0
    q = rival(w)
    for col, step in STEPS[kind]:
        wt = wts[col]
        if wt == -1:
            continue
        rnd = ROUND_SHARE if isinstance(step, tuple) and step[0] == "B" and col in (9, 10) else 0
        esi = s16(esi) + cdiv(wt * s16(space) + rnd, 100)
        b = s16(esi)
        if step == "T":
            esi -= add_theme_specials(w, p, d, ctr, b)
        elif step == "W":
            use_b = tier_known(w, q, 0x1A) >= tier_known(w, q, 0x15)
            lst = LIST_SHIELD_COMPARE[0] if use_b else LIST_SHIELD_COMPARE[1]
            esi -= add_wishes(w, p, d, ctr, wish_list(w, lst), b)
        elif step == "F":
            esi -= add_fighters(w, p, d, ctr, b)
        elif step == "X":
            add_bombs(w, p, d, ctr, b)
        elif step[0] == "L":
            esi -= add_wishes(w, p, d, ctr, wish_list(w, step[1]), b)
        elif step[0] == "D":
            esi -= add_wishes(w, p, d, ctr, [tuple(r) for r in w.r["design.ai_devices"]], b)
        elif step[0] == "M":
            esi -= add_missiles(w, p, d, ctr, b, step[1], difficulty)
        elif step[0] == "B":
            esi -= add_beams(w, rng, p, d, ctr, b, step[1], difficulty)
    d[0x60] = w.r["design.drive"][d[0x13]][13 + hull] & 0xFF
    d[0x5D] = p & 0xFF
    cost, _ = S.cost_of_design(w, p, bytes(d))
    d[0x5E:0x60] = (cost & 0xFFFF).to_bytes(2, "little")
    d[0x61:0x63] = (w.stardate & 0xFFFF).to_bytes(2, "little")


# --- design screen: which modifier bits fit which weapon kind; refit price ----------------------------------------------
KIND_MOD_MASKS = (0x1FE, 0x3E00, 0x6520)       # beam, missile, torpedo: allowed modifier bits (bombs, fighters, specials: none)


def mod_bit_allowed(w: S.World, weapon_id: int | None, bit: int) -> bool:
    """0x6678c: the design screen lets a modifier bit be toggled only when it belongs to the selected weapon's kind
    (`weapon_id` None = no weapon slot selected)."""
    if weapon_id is None:
        return False
    kind = w.r["design.weapon"][weapon_id][1]
    if kind >= len(KIND_MOD_MASKS):
        return False
    return bool((KIND_MOD_MASKS[kind] >> (bit & 31)) & 1)


PREVIEW_FLAGS = 15              # modifier flags the screen keeps (bits 0..14)


def preview_arc_space(w: S.World, weapon_id: int | None, bit: int, ammo: int, mods: int) -> int:
    """0x66810: the design screen's preview of the selected weapon with ONE firing arc bit `bit` set instead of its arcs: the
    space of a single such weapon (count 1), with the screen's current ammunition and modifier word (`weapon_id` None = no
    weapon slot selected: 0)."""
    if weapon_id is None:
        return 0
    return S.weapon_space(w, w.cur, weapon_id, 1, s16(1 << (bit & 31)), s16(ammo), s16(mods))


def preview_mod_space(w: S.World, weapon_id: int | None, bit: int, flags: list, arc: int, ammo: int) -> int:
    """0x66870: the preview with the modifier bit `bit` added to the modifiers the screen shows as set (`flags` = the screen's
    15 modifier flags, 1 = set): the space of one such weapon with the screen's current arc and ammunition."""
    if weapon_id is None:
        return 0
    mods = 0
    for i in range(PREVIEW_FLAGS):
        if flags[i] == 1:
            mods |= 1 << i
    mods |= 1 << (bit & 31)
    return S.weapon_space(w, w.cur, weapon_id, 1, arc, s16(ammo), s16(mods))


def build_button_exists(t: bytearray) -> bool:
    """The design screen creates its BUILD button only when the hull space is at least the space used (0x69e62, read as
    hull space >= space used, signed 32 bit): an over-full design shows a negative 'space available' and a greyed button.
    Nothing clamps the template: the initial template of a slot may already be over-full (newer parts, other hull)."""
    hull = S.g32(t, S.T_HULL_SPACE)
    used = S.g32(t, S.T_SPACE_USED)
    hull -= 1 << 32 if hull >= 1 << 31 else 0
    used -= 1 << 32 if used >= 1 << 31 else 0
    return hull >= used


def count_increment_fits(w: S.World, t: bytearray, slot: int) -> bool:
    """The screen's weapon count increase (0x6be83 and the repeat variant 0x6ac72): the space of ONE weapon of the slot at
    count 1 (arc and mods of the slot) plus the space used must not exceed the hull space; otherwise the click does nothing."""
    one = S.weapon_space(w, w.cur, S.g16(t, S.T_W_ID + 2 * slot), 1, t[S.T_W_ARC + slot], t[S.T_W_AMMO + slot],
                         S.g16(t, S.T_W_MODS + 2 * slot))
    return s16(one) + S.g32(t, S.T_SPACE_USED) <= S.g32(t, S.T_HULL_SPACE)


def refit_price(w: S.World, ship_hull: int, new_cost: int, old_cost: int) -> int:
    """The price shown for refitting a ship to the owner's design in slot 5 of the design table (build list REFIT, routine
    behind the button): the larger of a quarter of the hull's cost (truncated) and twice the cost difference of the
    new and the old design; stored as 16 bits in the ship record's cost field. No government discount on the quarter."""
    quarter = cdiv(s16(w.r["design.hull"][ship_hull][0]), 4)
    diff2 = (s16(new_cost) - s16(old_cost)) * 2
    return (diff2 if quarter < diff2 else quarter) & 0xFFFF


def refresh_ai_designs(w: S.World, rng, p: int, ships: bytearray, n_ships: int, hull_names: list, difficulty: int = 2,
                       no_design_global: int = 0) -> None:
    """0x57112 for an AI empire with Tactical Combat on: the ships being built take the best drive and armour, then the five
    warship classes (hull class = design slot 0..4) are designed anew."""
    def design_slot(world: S.World, q: int, slot: int) -> None:
        """Runs the AI's design routine on one design slot of an empire."""
        o = S.slot_off(q, slot)
        rec = bytearray(world.p[o:o + S.DESIGN_REC])
        ai_design_ship(world, rng, q, rec, slot, no_design_global, difficulty, hull_names)
        world.p[o:o + S.DESIGN_REC] = rec[:S.DESIGN_REC]

    w.globals["tactical_off"] = 0
    S.update_player_ship_designs(w, p, ships, n_ships, hull_names, ai_design=design_slot)


# --- the AI's late-game refit of waiting ships ------------------------------------------------------------------------------
REFIT_MIN_STARDATE = 0x88DB       # the refit chance only exists after this stardate (x10)
REFIT_QUEUE_BYTES = 0xBBA         # per empire: s16 count, then 6-byte entries (ship index, two more words)
REFIT_POP_MIN = 8                 # the empire needs a roll above this in rnd(total population)
REFIT_COLONIES_MIN = 2
REFIT_SAFE_TURNS = 3              # no human ship may arrive at the ship's star within this many turns


def ai_ship_upgrade_cheat(w: S.World, rng, p: int, queue: bytearray, ships: bytearray, stars: bytearray,
                          enroute_human: bytearray, empire_colonies: int, difficulty: int, stardate: int,
                          no_design_global: int = 0, hull_names: list | None = None, design_hook=None) -> int:
    """0xd5e19 (empire `p`): late in the game an AI empire may bring ONE waiting ship up to date for free. `queue` is the
    empire's block (s16 count at +0, entries of three s16 from +2: ship index, then two words of which the first is added to
    the roll limit), `ships` the ship table (0x81 bytes each), `stars` the star table (0x71 bytes each), `enroute_human` 10
    bytes per star. Order of the random numbers: rnd(900) when the queue is not empty, then rnd(total population) when the
    empire has two colonies. A ship at a star where no human ship arrives within 3 turns and no other empire is present takes
    the empire's design of its class (classes 0..4: copy of design slot, class 5: designed anew, then the hull's name is copied over the name once more),
    and its entry leaves the queue. Returns the number of refitted ships (0 or 1). `design_hook(p, record)` replaces the
    class 5 design (it fills a fresh 99-byte record, name included): for callers that supply that routine themselves."""
    count = s16(int.from_bytes(queue[0:2], "little"))
    if stardate <= REFIT_MIN_STARDATE or count == 0:
        return 0
    last = 2 + 6 * (count - 1)
    extra = int.from_bytes(queue[last + 2:last + 6], "little")
    limit = (2 * (w.r["design.ai_refit_chance"][difficulty][0] + extra)) & 0xFFFFFFFF
    chance = 1 if rng.rnd(900) <= limit else 0
    if empire_colonies < REFIT_COLONIES_MIN:
        chance = 0
    elif rng.rnd(s16(int.from_bytes(w.p[p * S.PLAYER_REC + 0xA6:p * S.PLAYER_REC + 0xA8], "little"))) <= REFIT_POP_MIN:
        chance = 0
    done = 0
    cnt = count
    i = count
    while i != 0 and chance != 0:
        i -= 1                                              # entry i, counting down
        e = 2 + 6 * i
        sh = s16(int.from_bytes(queue[e:e + 2], "little"))
        rec = sh * S.SHIP_REC
        star = s16(int.from_bytes(ships[rec + 0x65:rec + 0x67], "little"))
        if enroute_human[star * 10 + REFIT_SAFE_TURNS] != 0:
            continue
        if stars[star * 0x71 + 0x38] & ~(1 << (p & 31)) & 0xFF:
            continue
        hull = ships[rec + S.D_HULL]
        if hull < 5:
            o = S.slot_off(p, hull)
            ships[rec:rec + S.DESIGN_REC] = w.p[o:o + S.DESIGN_REC]
        elif design_hook is not None:
            d = bytearray(S.DESIGN_REC)
            design_hook(p, d)
            ships[rec:rec + S.DESIGN_REC] = d
        else:
            d = bytearray(0x100)
            d[:S.SHIP_REC] = ships[rec:rec + S.SHIP_REC]
            ai_design_ship(w, rng, p, d, 5, no_design_global, difficulty, hull_names)
            ships[rec:rec + 0x63] = d[:0x63]
            if hull_names:                                  # the routine copies the hull's name again (after the design's own)
                nm = hull_names[5] + b"\0"
                ships[rec:rec + len(nm)] = nm
        cnt -= 1
        queue[0:2] = (cnt & 0xFFFF).to_bytes(2, "little")
        n = (cnt - i) * 6
        if n > 0:
            queue[e:e + n] = queue[e + 6:e + 6 + n]
        chance -= 1
        done += 1
    return done
