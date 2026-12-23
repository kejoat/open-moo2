# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Attack and invasion missions of the fleet planner (#192; docs/re/ai-fleet-planner.md section 3).

Ported routines (own names, addresses in docs/re/labels.csv), in the original's order and arithmetic:
- `attack_fleets` (0xD97EE): every star with a fleet of the empire runs `attack_from`;
- `attack_from` (0xD94B3): the fleet at a star (`fleet_group`, 0xD93F8) scores every reachable colony of a hostile
  empire (`hostile`, 0xD7669) or of the owner of a given target (`target_score`, 0xD8ED2), keeps the scores of the
  wanted category, drops those below 2/3 of the best and draws the target (weighted, 0xFE92D); with a target
  structure (the invasion plan) it only scores and updates the structure;
- `target_score` (0xD8ED2) and its callees: `attitude` (0xD8DE1), `colony_value` (0xD8D11), `rival_stars_near`
  (0xD8E52), `shield_level` (0xE5AE7), `buy_cost` (0xE1002), the planet defence strengths `planet_defence`
  (0x5F747: `ground_missiles` 0x5F524, `ground_beams` 0x5F5A3, `ground_pd` 0x5F64C) and `orbital_base` (0x5F804 with
  `base_strength` 0x5EB72, `best_missile` 0x56BFA).

Checked by `oracle/check_ai_fleet_attack.py`.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_fleet_colony as FC  # noqa: E402
import ai_fleets as AF  # noqa: E402
import ai_power as PW  # noqa: E402
import economy as E  # noqa: E402
import movement as M  # noqa: E402
import ship_design as S  # noqa: E402
from ai_fleets import s16, s32, u32  # noqa: E402
from economy import tdiv  # noqa: E402

SCORE_SLOTS = 250               # the score table of `attack_from` (colony slots)
MAX_TURNS = 10                  # trips of 10 turns and more are not considered
BASE_HITS = (150, 60, 90, 120)  # hit points of the orbital base kinds 0..3 (hull rows 5..8, word +8; rules ai.base_hits)
MAX_DEFENCE = 0xFA00

COVER: dict = {}


def cover(name: str) -> None:
    """Counts how often a branch of the model ran."""
    COVER[name] = COVER.get(name, 0) + 1


# ---- small tests -----------------------------------------------------------------------------------------------------
def hostile(f: "AF.Fleets", a: int, b: int) -> bool:
    """0xD7669: `a` treats `b` as a target: not itself, treaty state 4..6 and the three per-pair bytes +0x80E, +0x62F,
    +0x637 clear."""
    if s16(a) == s16(b):
        return False
    pl = f.g.players
    if pl.u8(a, 0x80E + b) or pl.u8(a, 0x62F + b) or pl.u8(a, 0x637 + b):
        return False
    return 4 <= pl.u8(a, 0x627 + b) <= 6


def attitude(f: "AF.Fleets", p: int, o: int) -> int:
    """0xD8DE1: 1, except 0 when the treaty state with `o` is outside 4..6 and the empire's byte +0x27 is 4 or 5 (the
    margin the strength tests of `target_score` add)."""
    pl = f.g.players
    if 4 <= pl.u8(p, 0x627 + o) <= 6:
        return 1
    v = pl.u8(p, 0x27)
    if v <= 3:
        return 1
    return 0 if v <= 5 else 1


def colony_value(f: "AF.Fleets", c: int, p: int) -> int:
    """0xD8D11: (owner's base worth x a + own base worth x b) / 6 with (a, b) by the treaty state with the owner:
    6 -> (6, 0), 4 -> (4, 2), else (5, 1); one step towards the own worth when the empire has the pick +0x8B8 and the
    owner has not."""
    g = f.g
    o = g.colonies.i8(c, 0)
    planet = g.colonies.i16(c, 2)
    t = g.players.u8(p, 0x627 + o)
    wo, wp = (6, 0) if t == 6 else (4, 2) if t == 4 else (5, 1)
    if g.players.u8(p, 0x8B8) and not g.players.u8(o, 0x8B8):
        wp += 1
        wo -= 1

    def bw(e: int) -> int:
        """Base worth of the planet for an empire."""
        off = e * 0x2D0 + planet * 2
        return f.base_worth[off] | f.base_worth[off + 1] << 8
    return tdiv(bw(o) * wo + bw(p) * wp, 6)


def rival_stars_near(f: "AF.Fleets", p: int, o: int, star: int) -> int:
    """0xD8E52: stars colonised by `o` within the supply range of `p` (+0x324) of the star, lane not blocked."""
    g = f.g
    rng = g.players.i16(p, 0x324)
    n = 0
    for s in range(g.num_stars - 1, -1, -1):
        if not (g.stars.u8(s, 0x38) >> (o & 31)) & 1:
            continue
        d = M.parsecs_between(g.stars.u16(s, 0xF), g.stars.u16(s, 0x11), g.stars.u16(star, 0xF), g.stars.u16(star, 0x11))
        if d > rng:
            continue
        if M.bit_test(g.stars.data, s * AF.REC_STAR + 0x1F, star):
            continue
        n += 1
    return n


def shield_level(f: "AF.Fleets", c: int) -> int:
    """0xE5AE7: planetary shield level of the colony: 3 (building 23), 2 (24), 1 (28), 0."""
    col = f.g.colonies
    if col.u8(c, 0x14D):
        return 3
    if col.u8(c, 0x14E):
        return 2
    return 1 if col.u8(c, 0x152) else 0


def buy_cost(f: "AF.Fleets", c: int, q: int, prog: int) -> int:
    """0xE1002: BC to buy queue item `q` with `prog` points done (2 per point above half the cost, 5 down to a tenth,
    10 below); 0 for the codes -37 / -38 and -3..-1, and when done."""
    u = q & 0xFFFFFFFF
    if u >= 0xFFFFFFDA and (u <= 0xFFFFFFDB or u >= 0xFFFFFFFD):
        return 0
    cost = s16(E.product_cost(f.g, c, q))
    half, tenth = tdiv(cost, 2), tdiv(cost, 10)
    if cost <= prog:
        return 0
    if half <= prog:
        return (cost - prog) * 2
    v = (cost - half) * 2
    if tenth <= prog:
        return v + (half - prog) * 5
    return v + (half - tenth) * 5 + (tenth - prog) * 10


# ---- planet defence strengths ----------------------------------------------------------------------------------------
def _wmax(f: "AF.Fleets", wid: int) -> int:
    return s16(f.pw.rules["design.weapon"][wid][5])


def best_missile(f: "AF.Fleets", o: int) -> int:
    """0x56BFA: the known missile (kind 1 only) with the largest damage, 14 none; fixed answers for sides 8..14."""
    if o >= 8:
        return {8: 0x11, 10: 0x11, 11: 0x11, 13: 0x11, 14: 0x11, 9: 0x14, 12: 0x28}.get(o, 0xE)
    wd = f.pw.rules["design.weapon"]
    best, top = 0xE, 0
    for k in range(40):
        if f.g.players.u8(o, 0x117 + wd[k][0]) == 3 and wd[k][1] == 1 and top < s16(wd[k][5]):
            best, top = k, s16(wd[k][5])
    return best


def _space(f: "AF.Fleets", o: int, wid: int, count: int, arc: int, ammo: int, mods: int) -> int:
    """Space one weapon mount takes on a ship."""
    return S.weapon_space(f.pw.world, o, wid, count, arc, ammo, mods)


def ground_missiles(f: "AF.Fleets", o: int, foe: int) -> int:
    """0x5F524 (building 26): 90 with Tactical Combat off, else 2 x (best missile damage - foe's shield, at least 0)
    x (300 / space of one launcher with 5 shots)."""
    if f.pw.tactical_off == 1:
        return 0x5A
    m = best_missile(f, o)
    n = tdiv(300, _space(f, o, m, 1, 0x10, 5, 0))
    v = max(0, _wmax(f, m) - s16(PW.shield_value_of(f.pw, foe)))
    v = u32(v * s16(n) * 2)
    return min(v, MAX_DEFENCE)


def ground_beams(f: "AF.Fleets", o: int, foe: int) -> int:
    """0x5F5A3 (building 27): 120 with Tactical Combat off, else (1.5 x best beam damage - foe's shield, at least 0)
    x (225 / space of one heavy beam), x 3 for a beam with flag 8."""
    if f.pw.tactical_off == 1:
        return 0x78
    b = f.pw.lk.beam(o)
    n = s16(tdiv(0xE1, _space(f, o, b, 1, 1, 1, 2)))
    a = max(0, tdiv(_wmax(f, b) * 3, 2) - s16(PW.shield_value_of(f.pw, foe)))
    v = u32(a * n)
    if f.pw.rules["design.weapon_flags"][b][0] & 8:
        v = u32(v * 3)
    return min(v, MAX_DEFENCE)


def ground_pd(f: "AF.Fleets", o: int, foe: int) -> int:
    """0x5F64C (building 47): 120 with Tactical Combat off, else (point defence damage - shield) x w1 + (bomb damage -
    shield) x w2, halved in 16 bits; the weights depend on the technologies 83 (+0x16A) and 31 (+0x136)."""
    pd = PW.best_point_defence_weapon(f.pw, o)
    bomb = f.pw.lk.bomb(o)
    sh = s16(PW.shield_value_of(f.pw, foe))
    if f.pw.tactical_off == 1:
        return 0x78
    pl = f.g.players
    esi, edi, ecx = 0, 0, 10
    if pl.u8(o, 0x16A) == 3:
        esi, ecx = 4, 0
    elif pl.u8(o, 0x136) == 3:
        edi, ecx = 6, 0
    w1 = s16((esi + esi + ecx) * 4)
    w2 = s16((tdiv(s16(esi) * 3, 2) + s16(edi)) * 4)
    a = max(0, _wmax(f, pd) - sh)
    bx = (a * w1) & 0xFFFF
    b = max(0, _wmax(f, bomb) - sh)
    bx = ((bx + b * w2) & 0xFFFF) >> 1
    return min(bx, MAX_DEFENCE)


def planet_defence(f: "AF.Fleets", c: int, foe: int) -> int:
    """0x5F747: sum of the ground defences of the colony (buildings 26, 27, 42 (+200, +500 with Tactical Combat on),
    47) in 16 bits, at most 0xFA00."""
    col = f.g.colonies
    o = col.i8(c, 0)
    v = 0
    if col.u8(c, 0x150):
        v = ground_missiles(f, o, foe)
    if col.u8(c, 0x151):
        v += ground_beams(f, o, foe)
    if col.u8(c, 0x160):
        v += 0xC8 if f.pw.tactical_off == 1 else 0x1F4
    if col.u8(c, 0x165):
        v += ground_pd(f, o, foe)
    v &= 0xFFFF
    return min(v, MAX_DEFENCE)


def base_strength(f: "AF.Fleets", kind: int, o: int, foe: int) -> int:
    """0x5EB72: strength of an orbital base of `kind` (hull row kind + 5) of `o` against `foe`: beams (normal and
    heavy) by the hit chance, missiles; the weapon counts come from the hull table with Tactical Combat off, else from
    the base's space (a quarter for beams, a quarter for heavy beams, half for missiles with 20 shots); with Tactical
    Combat on scaled by the hits modifier and 75 %; at most 0xFA00."""
    if s16(kind) == -1:
        return 0
    hull = f.pw.rules["design.hull"][kind + 5]
    chance = s16(f.pw.lk.attack(o) + 100 - PW.base_defence(f.pw, foe))
    chance = 10 if chance < 10 else 100 if chance > 100 else chance
    beam = f.pw.lk.beam(o)
    miss = best_missile(f, o)
    if f.pw.tactical_off:
        heavy = 0
        n_beam = s16(hull[4])
        n_miss = s16(hull[5])
    else:
        space = s16(hull[1])
        half = tdiv(space, 2)
        rest = s16(space - half)
        n_beam = tdiv(tdiv(half, 4), _space(f, o, beam, 1, 0xF, 0, 0))
        heavy = tdiv(tdiv(half, 2), _space(f, o, beam, 1, 0xF, 0, 2))
        n_miss = tdiv(rest, _space(f, o, miss, 1, 0xF, 0x14, 0))
    sh = s16(PW.shield_value_of(f.pw, foe))
    a1 = max(0, _wmax(f, beam) - sh)
    v = s32(tdiv(s32(chance * s32(s16(n_beam) * a1)), 100))
    a2 = max(0, tdiv(_wmax(f, beam) * 3, 2) - sh)
    v = s32(v + tdiv(s32(s32(a2 * s16(heavy)) * chance), 100))
    a3 = max(0, _wmax(f, miss) - sh)
    v = u32(v + a3 * s16(n_miss))
    if not f.pw.tactical_off:
        hh = BASE_HITS[kind]
        m = s16(PW.strength_hits_modifier(hh))
        t = u32(m * v) // 100
        v = t if t > 1 else 1
        v = u32(v * 0x4B) // 100
    return min(v, MAX_DEFENCE)


def orbital_base(f: "AF.Fleets", c: int, foe: int) -> int:
    """0x5F804: strength of the colony's orbital base (building 40 -> kind 1, 8 -> 2, 41 -> 3, none -> 0)."""
    col = f.g.colonies
    kind = -1
    if col.u8(c, 0x15E):
        kind = 1
    elif col.u8(c, 0x13E):
        kind = 2
    elif col.u8(c, 0x15F):
        kind = 3
    return base_strength(f, kind, col.i8(c, 0), foe)


# ---- the target choice -----------------------------------------------------------------------------------------------
def fleet_group(f: "AF.Fleets", star: int) -> list:
    """0xD93F8: the empire's ships of the fleet list at the star, from the fleet index on (the first always; later ones
    with mission 5 only at the staging star +0x59E)."""
    g, p, fd = f.g, f.p, f.fd
    idx = fd.fleet(p, star)
    out = [fd.ship_at(idx)]
    stage = g.players.i8(p, 0x59E)
    while True:
        idx = s16(idx + 1)
        if idx == s16(fd.ship_list_count):
            break
        j = fd.ship_at(idx)
        if g.ships.i8(j, 0x63) != p or g.ships.u16(j, 0x65) != (star & 0xFFFF):
            break
        if s16(star) != stage and g.ships.u8(j, 0x7F) == 5:
            continue
        out.append(j)
    return out


def target_score(f: "AF.Fleets", c: int, group: list, turns: int, x: int, tgt: bytearray | None):
    """0xD8ED2: score of colony `c` as the target of the group arriving in `turns`; returns (score, category or None,
    weak). Category 1 (the planet can be taken: the fleet beats the reach of the owner plus its orbital base and the
    bombs beat its ground defence), 6 (the same with a wide margin, no target structure), 2 (blockade, the star may
    not belong to a third empire's claim); weak = the fleet is no match (the star's turn marks from `turns` on are
    set). A colony with a pop of the empire's own race is skipped when its pop count is below `x`."""
    g, p, fd = f.g, f.p, f.fd
    col = g.colonies
    o = col.i8(c, 0)
    planet = col.i16(c, 2)
    star = g.planets.u8(planet, 2)
    neb = g.stars.u8(star, 0x6F) != 0
    h = attitude(f, p, o)
    n = col.u8(c, 0xA)
    if n < x and col.u8(c, 6) == 0 and g.players.u8(p, 0x27) != 1:
        for i in range(n - 1, -1, -1):
            if (col.u8(c, 0xC + 4 * i) & 0xF) == p:
                cover("own_people")
                return 0, None, False
    lvl = shield_level(f, c)
    fs = bombs = size = 0
    for j in group:
        fs = u32(fs + fd.strength(j, o, neb))
        bombs = u32(bombs + fd.u16("bomb", j * 8 + lvl * 2))
        size = u32(size + (1 << (g.ships.u8(j, 0x10) & 31)))
    if tgt is None and size > 0x96:
        v = u32((fs // 0x96) * size)
        if v >= fs:
            fs = v
    reach = fd.reach(star, o, p, turns)
    defsum, i, cnt = 0, 0, 0
    money = s32(g.players.u32(o, 0x32))
    prog = col.i16(c, 0x125)
    while i < 7 and s32(money + prog) > 0 and turns > cnt:
        q = col.i16(c, 0x115 + 2 * i)
        if q <= -100:
            j = -(q + 100)
            if g.ships.u8(j, 0x11) == 0:
                cost = g.ships.i16(j, 0x5E)
                if cost <= prog:
                    cover("queue_done")
                    defsum = u32(defsum + FC.live_strength(f, j, p, False))
                    cnt += 1
                    prog -= cost
                else:
                    b = buy_cost(f, c, q, prog)
                    if b <= money:
                        cover("queue_bought")
                        money -= b
                        defsum = u32(defsum + FC.live_strength(f, j, p, False))
                        cnt += 1
                        prog = 0
        i += 1
    reach = u32(reach + defsum)
    if u32(bombs + fs) == 0 or u32(reach << 2) > u32(fs * 3):
        cover("weak")
        for t in range(turns, 10):
            f.star_marks[star * 10 + t] = 1
        return 0, None, True
    base = u32(colony_value(f, c, p))
    ob = orbital_base(f, c, p) & 0xFFFF
    gd = planet_defence(f, c, p) & 0xFFFF
    ecx = u32(ob + reach)
    if ecx < u32(fs + h) and gd < u32(bombs + h):
        cat = 1
        if u32(ecx * 3) < fs:
            fs, ecx = 3, 1
        elif fs == 0:
            fs, ecx = 1, 1
        edi = gd
        if u32(edi * 3) < bombs:
            bombs, edi = 3, 1
        elif bombs == 0:
            bombs, edi = 1, 1
        if tgt is None and fs == 3 and ecx == 1:
            cat = 6
        if ecx >= 0x10000:
            fs, ecx = fs >> 8, ecx >> 8
        if edi >= 0x10000:
            bombs, edi = bombs >> 8, edi >> 8
        score = u32(base * fs) // ecx
        score = u32(score * bombs) // edi
        r = M.isqrt32(u32(rival_stars_near(f, p, o, star) * 100))
        score = u32(r * score) // 10
        if tgt is not None:
            v = u32((u32(fs * 100) // ecx) * bombs) // edi
            tgt[8], tgt[9] = v & 0xFF, (v >> 8) & 0xFF
            if s16(tgt[2] | tgt[3] << 8) >= s16(v):
                cover("target_below")
                score = 0
            else:
                cover("target_set")
                tgt[4], tgt[5] = planet & 0xFF, (planet >> 8) & 0xFF
                tgt[6], tgt[7] = base & 0xFF, (base >> 8) & 0xFF
        cover(f"cat{cat}")
    else:
        cat = 2
        if u32(reach * 3) < fs:
            fs, reach = 3, 1
        elif fs == 0:
            fs, reach = 1, 1
        score = u32(base * fs) // u32(reach * 2)
        if (g.stars.u8(star, 0x2A) >> (o & 31)) & 1:
            m = g.stars.u8(star, 0x2B + o)
            if m & ~(1 << p) or not (m >> p) & 1:
                cover("cat2_claimed")
                score = 0
        cover("cat2")
    if s16(turns) <= 1:
        score = u32(score + score // 6)
    return min(score, 0xFFFF), cat, False


def attack_from(f: "AF.Fleets", star: int, tgt: bytearray | None, kind: int, x: int) -> None:
    """0xD94B3: the fleet at `star` picks a target of category `kind` (see `target_score`) among the colonies of hostile
    empires (or of the target structure's owner, word +0) in its normal range within 10 turns; draws among the scores
    of at least 2/3 of the best and sends the fleet there with mission = the category; the fleet index entry is
    cleared. With a target structure (10 bytes: owner, threshold, planet, base worth, value) nothing moves: the best
    category-1 colony's planet, worth and value are copied into it."""
    g, p, fd = f.g, f.p, f.fd
    local = bytearray(tgt) if tgt is not None else None
    weak = [False] * AF.STAR_SLOTS
    scores = [0] * SCORE_SLOTS
    cats = [None] * SCORE_SLOTS
    group = fleet_group(f, star)
    found, best = False, 0
    for c in range(g.num_colonies - 1, -1, -1):
        o = g.colonies.i8(c, 0)
        if o == -1:
            continue
        if tgt is None:
            if not hostile(f, p, o):
                continue
        elif s16(tgt[0] | tgt[1] << 8) != o:
            continue
        s = FC.colony_star(f, c)
        if weak[s] or not (fd["range"][s] >> p) & 1:
            continue
        tr = f.plan_trip(group, s)
        if not tr[5] or tr[4] >= MAX_TURNS:
            continue
        sc, cat, wk = target_score(f, c, group, tr[4], x, local)
        if cat is not None:
            cats[c] = cat
        if wk:
            weak[s] = True
        scores[c] = sc
        if sc == 0:
            continue
        cat = cats[c]
        if cat == 1:
            if kind == 1:
                if best < sc:
                    best = sc
                    if local is not None and s16(local[4] | local[5] << 8) != -1:
                        cover("target_copied")
                        tgt[4:10] = local[4:10]
                found = True
            else:
                scores[c] = 0
        elif cat in (2, 6):
            if kind == cat:
                best = max(best, sc)
                found = True
            else:
                scores[c] = 0
        else:
            cover("kept_other_category")
    if not found:
        cover("none_found")
        return
    if tgt is not None:
        cover("target_done")
        return
    for i in range(SCORE_SLOTS - 1, -1, -1):
        if scores[i] * 3 < best * 2:
            scores[i] = 0
    pick = weighted_choice(f, scores)
    cat = cats[pick]
    s = FC.colony_star(f, pick)
    fd.set_fleet(p, star, -1)
    tr = f.plan_trip(group, s)
    f.set_destination(group, s, tr)
    for j in reversed(group):
        g.ships.w8(j, 0x7F, cat)
    cover(f"sent_kind{kind}")


def weighted_choice(f: "AF.Fleets", weights: list) -> int:
    """0xFE92D: index drawn with probability weight / sum (u16 weights), -1 when the sum is 0."""
    total = sum(w & 0xFFFF for w in weights)
    if total == 0:
        return -1
    r = f.rng.rnd(total)
    i = 0
    while (weights[i] & 0xFFFF) < r:
        r -= weights[i] & 0xFFFF
        i += 1
    return i


def attack_fleets(f: "AF.Fleets", kind: int, x: int) -> None:
    """0xD97EE: `attack_from` for every star (highest first) where the empire has a fleet."""
    for star in range(f.g.num_stars - 1, -1, -1):
        if f.fd.fleet(f.p, star) != -1:
            attack_from(f, star, None, kind, x)
