# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Research system of Master of Orion II 1.31 as a Python model (issue #73).

Own names throughout. A *field* is one research slot of the tech tree (ids 0..82, the table `tech_tier_cost`: cost, the
next field of its chain, up to four applications); an *app* (application) is one concrete tech (ids 0..211, the table
`tech_flags`: +6 = its field). All state lives in the 0xEA9-byte player record (see docs/re/formats/save.md); every
function here works on a `bytearray` of that record and mirrors one routine of the original (verified against the
original with the routine oracle, original/tools/oracle/check_research.py). Side effects that do not touch the
research state (recomputing colonies, ship design lists, government) are reported in `Effects` instead of simulated.

Rules in words: docs/re/research.md. No game texts or tables are embedded: the tables come from the rule tables.
"""
from __future__ import annotations

from dataclasses import dataclass, field

# --- player record offsets (own names; docs/re/formats/save.md and docs/re/research.md) ------------------------------
OFF_PENDING = 0x30        # u8: 1 = a breakthrough happened, a new choice is pending
OFF_RESEARCH = 0xAC       # s16: research points of the empire per turn
OFF_FIELD_STATE = 0xC4    # u8[83]: 0 unavailable, 1 locked/not yet, 2 researchable now, 3 done
OFF_APP_STATE = 0x117     # u8[212]: 0 not available, 1 selectable, 3 known
OFF_HYPER = 0x1D1         # u8[83] (used for fields 0x4B..0x52): completions of the repeatable fields
OFF_ACC = 0x1EB           # s32: research points collected for the current target
OFF_KNOWN_COST = 0x224    # s32: total cost of all known techs (statistic)
OFF_TARGET = 0x321        # u8: target field (0 = none)
OFF_TARGET_APP = 0x322    # u8: target application
OFF_GAIN_FLAG = 0x323     # u8: set whenever an app is gained (read and cleared by the AI selection)
OFF_GOVERNMENT = 0x89F    # u8: government type (set by some techs)
OFF_PERSONALITY = 0x28    # u8: AI personality (0..5; 100 = special value) -- weights of the AI tech choice
OFF_GOAL_A = 0x205        # u8 0..3: first AI selector of the value routine (kinds that get a bonus)
OFF_GOAL_B = 0x206        # u8 0..6: second AI selector of the value routine
OFF_RANDOM_RESEARCH = 0x8B4    # u8: race pick Random_research (hypothesis: byte order of the picks; apps are revealed one by one)
OFF_FREE_RESEARCH = 0x8B5      # u8: race pick Free_research
REC_SIZE = 0xEA9
N_FIELDS, N_APPS, FIRST_HYPER_FIELD = 83, 212, 0x4B
SPECIAL_FIELDS = frozenset({0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39})   # fields that always give every app
EXTRA_EFFECT_FIELDS = frozenset({0x16, 0x37, 0x39})                 # ... and trigger one extra recalculation
HYPER_STEP = 10000       # extra cost per completion of a repeatable field


def s16(v: int) -> int:
    """Signed views of 16 and 32 bit values."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def cdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero), like the compiler's idiv."""
    q = abs(a) // abs(b)
    return q if (a < 0) == (b < 0) else -q


@dataclass(frozen=True)
class Tables:
    """Static rule tables: per field the cost and the next field, per app its field, plus the app lists of a field."""
    cost: tuple            # [83] research cost in RP
    next_field: tuple      # [83]
    apps: tuple            # [83] of 4-tuples of app ids (0 = empty slot), built like the original's start-up code
    app_field: tuple       # [212] field of the app (-1 = none, 0 = start tech)
    app_flag: tuple        # [212] tech_flags +11 (only read when the Tactical-Combat-off option is on)
    field_tier: tuple = ()  # [83] tech_tier_cost +22 (tier; the AI value routine reads it)
    app_kind: tuple = ()    # [212] tech_flags +9 low byte (kind of the tech: weapons, drives, ... 0..41; the AI reads it)

    @classmethod
    def from_rows(cls, cost_rows, flag_rows) -> "Tables":
        """`cost_rows`: 83 dicts with cost, f8 (next field); `flag_rows`: 212 dicts with f6 (field), flag
        (as returned by ruletables.read for tech_tier_cost / tech_flags; `level` and `w9` are only needed for the AI)."""
        app_field = tuple(s16(r["f6"]) for r in flag_rows)
        slots = [[0, 0, 0, 0] for _ in range(N_FIELDS)]
        for a, f in enumerate(app_field):
            if f in (0, -1, 0x4A):
                continue
            free = [i for i in range(4) if slots[f][i] == 0]
            if not free:
                raise ValueError(f"field {f} has more than 4 apps (app {a})")
            slots[f][free[0]] = a
        return cls(tuple(r["cost"] for r in cost_rows), tuple(r["f8"] for r in cost_rows),
                   tuple(tuple(s) for s in slots), app_field, tuple(r["flag"] for r in flag_rows),
                   tuple(r.get("level", 0) for r in cost_rows), tuple(r.get("w9", 0) & 0xFF for r in flag_rows))


@dataclass
class Options:
    """Game-wide switches the research code reads (own names; the global addresses are in docs/re/research.md)."""
    tactical_combat_off: int = 0   # DAT 0x191CB4 (New Game option, default on): only apps with the tech_flags flag are available
    invader_attacks: int = 0         # DAT 0x191CAF (Race 13 attacks option): app 0x34 only available when set
    civilization_level: int = 0   # DAT 0x191CB5: 0 pre-warp, 1 average, 2 advanced
    difficulty: int = 0           # DAT 0x191CB0 (0 Tutor .. 4 Impossible): 0 = the AI skips the personality threshold
    stardate_x10: int = 35000     # DAT 0x18AFD8 (read as 32 bits by the value routine): early game = first 150 turns


@dataclass
class Effects:
    """Side effects of gaining techs that the model reports but does not simulate."""
    log: list = field(default_factory=list)

    def add(self, *what) -> None:
        """Keeps an effect for the caller and the comparison."""
        self.log.append(what)


# --- record helpers -----------------------------------------------------------------------------------------------
def u8(rec, off): return rec[off]
def u16(rec, off): return rec[off] | rec[off + 1] << 8
def u32(rec, off): return int.from_bytes(rec[off:off + 4], "little")
def put32(rec, off, v): rec[off:off + 4] = (v & 0xFFFFFFFF).to_bytes(4, "little")
def fstate(rec, f): return rec[OFF_FIELD_STATE + f]
def astate(rec, a): return rec[OFF_APP_STATE + a]
def acc_of(rec): return s32(u32(rec, OFF_ACC))
def rp_of(rec): return s16(u16(rec, OFF_RESEARCH))


# --- cost and chance ----------------------------------------------------------------------------------------------
def field_cost(rec, t: Tables, f: int) -> int:
    """Cost of a field (0 for field <= 0); the repeatable fields (>= 0x4B) cost 10000 more per completion."""
    f = s16(f)
    if f <= 0:
        return 0
    c = t.cost[f]
    if f >= FIRST_HYPER_FIELD:
        c += rec[OFF_HYPER + f] * HYPER_STEP
    return s32(c)


def breakthrough_chance(acc: int, cost: int) -> int:
    """Percent chance (0..100) of completing, from the collected points `acc` (already including this turn)."""
    acc, cost = s32(acc), s32(cost)
    if 0 < cost < acc:
        v = cdiv(s32((acc - cost) * 100), cost)
        if v > 100:
            return 100
        return v if v else 1
    return 0


def turns_until(rec, t: Tables, limit: int = 1_000_000):
    """Turns shown for the current target (-1 never, 0 already done); None when the original would not terminate."""
    f = rec[OFF_TARGET]
    if fstate(rec, f) == 3:
        return 0
    rp, cost, acc = rp_of(rec), field_cost(rec, t, f), acc_of(rec)
    if rp == 0 and acc <= cost:
        return -1
    n = steps = 0
    while acc <= cost:
        n += 1
        acc = s32(acc + rp)
        steps += 1
        if steps > limit:
            return None
    total = 0
    while total < 100:
        acc = s32(acc + rp)
        n += 1
        total += breakthrough_chance(acc, cost)
        steps += 1
        if steps > limit:
            return None
    return n


def known_cost(rec, t: Tables) -> int:
    """Total known tech cost (statistic at +0x224): per field cost x (1 for a done field + known apps) / (1 + apps),
    integer division per field, plus the repeatable fields (first completion cost + 10000 per further one)."""
    total = 0
    for f in range(0x4A, -1, -1):
        n = 1 if fstate(rec, f) == 3 else 0
        d = 1
        for slot in (3, 2, 1, 0):
            a = t.apps[f][slot]
            if a > 0:
                d += 1
                if astate(rec, a) == 3:
                    n += 1
        total += cdiv(t.cost[f] * n, d)
    for f in range(FIRST_HYPER_FIELD, 0x53):
        c = rec[OFF_HYPER + f]
        if c > 0:
            total += t.cost[f] + (c - 1) * HYPER_STEP
    return s32(total)


# --- availability (player_may_get_tech) -----------------------------------------------------------------------
def may_get(rec, t: Tables, o: Options, a: int) -> bool:
    """Can the player still obtain app `a` (trade, steal, gift)? Government techs depend on the government."""
    if astate(rec, a) == 3:
        return False
    gov = rec[OFF_GOVERNMENT]
    if a < 0x34:
        if a < 0x20:
            if a == 0:
                return False
        elif a == 0x20:
            return False
        elif a == 0x2A:
            return gov == 0
    elif a == 0x34:
        return bool(o.invader_attacks)
    elif a < 0x4D:
        if a == 0x41:
            return gov == 4
    elif a == 0x4D:
        return gov == 6
    elif a == 0x5C:
        return gov == 2
    if o.tactical_combat_off and t.app_flag[a] == 0:
        return False
    if a >= 0xCC or t.app_field[a] == -1:
        return False
    return True


def is_special_field(f: int) -> bool:
    """Whether the field is one of the special fields."""
    return f in SPECIAL_FIELDS


# --- field completion and gaining techs ---------------------------------------------------------------------------
def advance_chain(rec, t: Tables, f: int, bl: int) -> None:
    """Complete field `f` (unless bl and nothing was counted yet) and move on along the chain while the new current
    field has no selectable app (state 1) and is below 0x4B. With bl=1 a field that still has a selectable app is kept."""
    local = edi = 0
    while True:
        if local > N_FIELDS:   # the original would loop forever (only field 0x4A, a self-loop, can do that)
            raise RuntimeError(f"advance_chain: no end of the chain after {local} fields (field {f})")
        if bl == 0 or local != 0:
            rec[OFF_FIELD_STATE + f] = 3
            f = s16(t.next_field[f])
            rec[OFF_FIELD_STATE + f] = 2
        for slot in (3, 2, 1, 0):
            a = t.apps[f][slot]
            if a > 0 and astate(rec, a) == 1:
                edi += 1
        local += 1
        if edi != 0 or f >= FIRST_HYPER_FIELD:
            return


def reveal_app(rec, t: Tables, o: Options, rng, f: int) -> None:
    """Random_research race: when a field has no selectable app left, one hidden app of it becomes selectable
    (reservoir pick with rnd(k) == 1 for the k-th candidate)."""
    pick, avail, cand = -1, 0, 0
    for slot in (3, 2, 1, 0):
        a = t.apps[f][slot]
        if a <= 0:
            continue
        if astate(rec, a) == 1:
            avail += 1
        elif astate(rec, a) == 0 and ((o.invader_attacks or a != 0x34) and f != 6
                                      and (not o.tactical_combat_off or t.app_flag[a] != 0)):
            cand += 1
            if rng.rnd(cand) == 1:
                pick = a
    if avail == 0 and cand > 0:
        rec[OFF_APP_STATE + pick] = 1


def gain_app(rec, t: Tables, o: Options, rng, a: int, fx: Effects) -> None:
    """player_gain_tech: app becomes known, then the research target is kept consistent."""
    rec[OFF_APP_STATE + a] = 3
    rec[OFF_GAIN_FLAG] = 1
    if a == 0x5C:
        rec[OFF_GOVERNMENT] = 3
    elif a < 0x5C:
        if a == 0x2A:
            rec[OFF_GOVERNMENT] = 1
        elif a == 0x41:
            rec[OFF_GOVERNMENT] = 5
        elif a == 0x4D:
            rec[OFF_GOVERNMENT] = 7
        elif a == 0x18:
            if may_get(rec, t, o, 0xE):
                gain_app(rec, t, o, rng, 0xE, fx)
        else:
            fx.add("recalc_design_lists", a)
    elif a in (0x63, 0xAA, 0xB0, 0xB4):
        fx.add("all_colonies_update", a)
    else:
        fx.add("recalc_design_lists", a)
    fx.add("recalc_colonies")
    tf, ta = rec[OFF_TARGET], rec[OFF_TARGET_APP]
    if a == ta and fstate(rec, tf) == 2:
        found = True
        if rec[OFF_FREE_RESEARCH] != 0 or is_special_field(tf):
            for slot in range(4):
                b = t.apps[tf][slot]
                if b != a and astate(rec, b) == 1:
                    rec[OFF_TARGET_APP] = b & 0xFF
                    found = False
        if found:
            advance_chain(rec, t, tf, 1)
            rec[OFF_TARGET] = 0
            put32(rec, OFF_ACC, 0)
        return
    f = t.app_field[a]
    if rec[OFF_RANDOM_RESEARCH]:
        reveal_app(rec, t, o, rng, f)
    if fstate(rec, f) == 2:
        advance_chain(rec, t, f, 1)


def complete_field(rec, t: Tables, o: Options, rng, f: int, bl: int, fx: Effects) -> None:
    """research_complete_field: a field is researched (breakthrough or reward). Repeatable fields only count up;
    others are completed (chain advances), then the player gets the target app, or every selectable app of the field
    for Free_research and for the special fields."""
    if f >= FIRST_HYPER_FIELD:
        rec[OFF_HYPER + f] = (rec[OFF_HYPER + f] + 1) & 0xFF
        return
    advance_chain(rec, t, f, 0)
    every = rec[OFF_FREE_RESEARCH] != 0 or bl != 0
    extra = False
    if f in SPECIAL_FIELDS:
        every = True
        extra = f in EXTRA_EFFECT_FIELDS
    if every:
        for slot in range(4):
            a = t.apps[f][slot]
            if a > 0 and astate(rec, a) == 1:
                gain_app(rec, t, o, rng, a, fx)
        if extra:
            fx.add("extra_recalc", f)
    else:
        gain_app(rec, t, o, rng, rec[OFF_TARGET_APP], fx)


def check_breakthrough(rec, t: Tables, o: Options, rng, fx: Effects | None = None) -> bool:
    """One turn of research for one player (research_turn_check). Returns True on a breakthrough.
    Draws one rnd(100) per turn whenever a target is set (even at chance 0)."""
    fx = fx if fx is not None else Effects()
    tgt = rec[OFF_TARGET]
    if tgt == 0:
        return False
    acc_new = s32(acc_of(rec) + rp_of(rec))
    chance = breakthrough_chance(acc_new, field_cost(rec, t, tgt))
    rec[OFF_PENDING] = 0
    put32(rec, OFF_ACC, acc_new)
    if rng.rnd(100) <= chance:
        rec[OFF_PENDING] = 1
        put32(rec, OFF_ACC, 0)
        complete_field(rec, t, o, rng, tgt, 0, fx)
        return True
    return False


# --- choices ------------------------------------------------------------------------------------------------------
def selectable_apps(rec, t: Tables, o: Options) -> list:
    """Apps a player may pick as the next target: state 1, in a field below 0x4B that is researchable (state 2); with
    the Tactical-Combat-off option only apps whose tech_flags flag is set. This is the list the AI picks from; the human
    dialog shows a different, per-branch list: human_choices()."""
    out = []
    for a in range(1, N_APPS):
        f = t.app_field[a]
        if (astate(rec, a) == 1 and (not o.tactical_combat_off or t.app_flag[a] != 0)
                and 0 <= f < FIRST_HYPER_FIELD and fstate(rec, f) == 2):
            out.append(a)
    return out


def hyper_app(rng) -> int:
    """Choice when nothing is selectable: a repeatable field's app by weight (rnd(20): 1 -> 0xCC, 2..6 -> 0xCD,
    7..11 -> 0xCE, 12..13 -> 0xCF, 14..17 -> 0xD0, 18 -> 0xD1, 19 -> 0xD2, 20 -> 0xD3)."""
    r = rng.rnd(0x14)
    if r < 0xC:
        if r > 1:
            return 0xCE if r > 6 else 0xCD
        return 0xCC if r == 1 else -1
    if r < 0xE:
        return 0xCF
    if r < 0x12:
        return 0xD0
    return {0x12: 0xD1, 0x13: 0xD2, 0x14: 0xD3}.get(r, -1)


def choose_target(rec, t: Tables, app: int) -> None:
    """Set the target to `app` (the human dialog and the AI do exactly this): field = the app's field."""
    rec[OFF_TARGET_APP] = app & 0xFF
    rec[OFF_TARGET] = t.app_field[app] & 0xFF


# --- the AI's choice of the next research target (issue #80) --------------------------------------------------------
# Own names: a tech has a *kind* (0..41, tech_flags +9) and a *tier* (its field's tier_cost +22). The AI weighs every
# selectable app by a kind weight, the tier and several per-race bytes, scales by research speed and picks by roulette.

@dataclass(frozen=True)
class AiTables:
    """Rule tables of the value routine: base weight and stacking flag per kind (42), weight per tier (23)."""
    kind_weight: tuple    # [42] u8, data 0x175196 + 2 k
    kind_stack: tuple     # [42] u8 0/1, data 0x175197 + 2 k (1 = no "better than what I have" scaling)
    tier_factor: tuple    # [23] u32, data 0x17B60C + 4 t (0, 1, 3, 6, 12, 22, 36, 62, ... 12000)


# global index -> kind whose best tier among the OTHER players it holds (the routine that fills 12 u16 globals)
_RIVAL_ORDER = (0x19, 0x12, 0x0A, 0x13, 0x0C, 0x10, 0x0F, 0x1C, 0x18, 0x1A, 0x15, 0x21)
_NO_PRIOR_SCALE = (0x0E, 0x10, 0x12, 0x18, 0x19, 0x20, 0x27)   # kinds with no tier-gap scaling when the player is ahead


def _sb(v: int) -> int:
    """Signed byte."""
    return v - 256 if v & 0x80 else v


def tier_of(t: Tables, f: int) -> int:
    """Tier of field f (a negative field would make the original read before the table: not modelled)."""
    if f < 0:
        raise ValueError(f"tier of field {f}")
    return t.field_tier[f]


def own_best_tier(rec, t: Tables, kind: int) -> int:
    """Highest tier among the known apps (ids 0..0x4A) of this kind (u8)."""
    best = 0
    for a in range(0x4B):
        if t.app_kind[a] == kind and astate(rec, a) == 3:
            best = max(best, tier_of(t, t.app_field[a]))
    return best


def rival_best_tier(recs, p: int, t: Tables, kind: int) -> int:
    """Highest tier among the known apps (0..0x4A) of this kind over all OTHER players."""
    best = 0
    for q, rec in enumerate(recs):
        if q != p:
            best = max(best, own_best_tier(rec, t, kind))
    return best


def rival_tiers(recs, p: int, t: Tables) -> tuple:
    """The 12 globals the routine fills before a choice (one u16 per entry of _RIVAL_ORDER)."""
    return tuple(rival_best_tier(recs, p, t, k) for k in _RIVAL_ORDER)


def all_special_fields_done(rec) -> bool:
    """Whether every special field is researched."""
    return all(fstate(rec, f) == 3 for f in sorted(SPECIAL_FIELDS))


def _kind_bonus(rec, kind: int, app: int, w: int) -> int:
    """Per-race adjustments of the base weight (the three byte selectors and the per-kind race picks)."""
    ga, gb, pers = rec[OFF_GOAL_A], rec[OFF_GOAL_B], rec[OFF_PERSONALITY]
    if ga == 0:
        if kind in (0x1A, 0x1B, 0x19):
            w = 100
    elif ga == 1:
        if kind == 0x1A:
            w = 50
        elif kind in (0x13, 0x1E):
            w = 100
        elif kind == 0x19:
            w = 20
    elif ga == 2:
        if kind in (0x15, 0x1D, 0x18):
            w = 100
    elif ga == 3:
        if kind == 0x24:
            w = 50
        elif kind == 0x26:
            w = 100
    if gb == 0:
        if kind in (0x12, 0x17):
            w = 50
    elif gb == 1:
        if kind in (0x0F, 0x10):
            w = 20
        elif kind == 0x20:
            w = 50
        elif kind == 0x23:
            w = 100
    elif gb == 2:
        if kind == 0x12:
            w = 50
        elif kind == 0x14:
            w = 100
    elif gb == 3:
        if kind == 0x1C:
            w = 100
        elif kind == 0x1A:
            w = 20
    elif gb == 4:
        if kind == 0x25:
            w = 100
    elif gb == 5:
        if kind in (0x20, 0x1F):
            w = 100
    elif gb == 6:
        if kind in (0x21, 0x22):
            w = 100
    if pers == 0:
        if kind in (0x0C, 0x03, 0x0B):
            w = 100
    elif pers == 1:
        if kind in (0x11, 0x21):
            w = 100
    elif pers == 2:
        if kind == 0x27:
            w = 50
        elif kind in (0x09, 0x0A):
            w = 100
    elif pers == 3:
        if kind == 0x02:
            w = 100
    elif pers == 4:
        if kind in (0x01, 0x04):
            w = 100
    elif pers == 5:
        if kind in (0x00, 0x04):
            w = 100
    # race-pick bytes (signed): +0x8A0.. see docs/re/research.md section 4.2
    b = lambda off: _sb(rec[off])  # noqa: E731
    if kind == 0:
        if b(0x8A1) < 0:
            w = 100
        elif b(0x8A1) > 0:
            w = 10
        if rec[0x8B1]:
            w = 1
        elif rec[0x8B0]:
            w = 20
    elif kind == 1:
        if b(0x8A2) < 0:
            w = 100
    elif kind == 2:
        if b(0x8A3) != 0:
            w = 100
    elif kind == 3:
        if b(0x8A4) < 0:
            w = 100
        elif b(0x8A4) > 0:
            w = 20
    elif kind == 4:
        if b(0x8A2) > 0:
            w = 100
        if rec[0x8B6]:
            w = 1
    elif kind == 6:
        if rec[0x8AC]:
            w = 20
        if b(0x8A0) < 0:
            w = 100
        elif b(0x8A0) > 0:
            w = 5
    elif kind == 0x0C:
        if rec[0x8A8]:
            w = 50
        if cdiv(_sb(rec[OFF_GOVERNMENT]), 2) == 2:
            w = 50
    elif kind == 0x10:
        if b(0x8A7) < 0:
            w = 20
    elif kind == 0x12:
        if b(0x8A5) < 0:
            w = 50
    elif kind == 0x19:
        if b(0x8A6) < 0:
            w = 100
    elif kind == 0x1B:
        if b(0x8A6) > 0:
            w = 100
    elif kind == 0x1C:
        if b(0x8A5) > 0:
            w = 100
    elif kind == 0x25:
        if rec[0x8BB]:
            w = 1
    elif kind == 0x28:
        if cdiv(_sb(rec[OFF_GOVERNMENT]), 2) == 3:
            w = 1
    if app == 5:
        if rec[0x8B8]:
            w = 1
    elif app == 0x83:
        if rec[0x8AA]:
            w = 1
        elif rec[0x8A9]:
            w = 50
    return w


def tech_value(recs, p: int, a: int, t: Tables, ai: AiTables, o: Options, rival=None) -> int:
    """Value of selectable app `a` for player `p` (the AI value routine). 0 = not wanted; u32 result.
    `rival` = rival_tiers(recs, p, t) (computed when omitted)."""
    rec = recs[p]
    if not may_get(rec, t, o, a) or astate(rec, a) == 3 or (rec[OFF_PERSONALITY] != 100 and a == 0x34):
        return 0
    g = rival if rival is not None else rival_tiers(recs, p, t)
    gl_by_slot = {"310C": g[0], "310E": g[1], "3110": g[2], "3112": g[3], "3114": g[4], "3118": g[6], "311A": g[7],
                  "3122": g[11]}
    kind, field_ = t.app_kind[a], t.app_field[a]
    stack = ai.kind_stack[kind]
    tier = tier_of(t, field_)
    w = ai.kind_weight[kind]
    tier_c = min(tier, 0x16)
    ef = ai.tier_factor[tier_c]
    w = _kind_bonus(rec, kind, a, w)
    if rec[OFF_PERSONALITY] == 100:
        w = o.difficulty * o.difficulty * 25 + 50
        if kind in (0x1A, 0x1B, 0x1D, 0x1E, 0x21, 0x15):
            w *= 4
    if stack:
        w = s32(w * ef)
    else:
        prior = 0
        for i in range(0xCC):
            if t.app_kind[i] == kind and astate(rec, i) == 3:
                prior = tier_of(t, t.app_field[i])
        w = s32(w * ef)
        if prior + 3 <= tier_c:
            w = cdiv(s32((tier_c - prior) * w), 3)
        elif kind in _NO_PRIOR_SCALE:
            w = 0
        else:
            w = cdiv(s32(w * 2), prior + 3 - tier_c)
    # the comparisons below put the tier WEIGHT (ef) against a tier of the other players: faithful to the original
    def scale(w, slot):
        gv = gl_by_slot[slot]
        return s32(w * (gv - ef)) if ef < gv else w
    if kind == 0x19:
        w = scale(w, "310E")
    if kind == 0x12:
        w = scale(w, "310C")
    if kind == 0x13:
        w = scale(w, "3110")
    if kind == 0x0A:
        w = scale(w, "3112")
    if kind == 0x0C:
        w = scale(w, "3114")
    if kind == 0x0F:
        w = scale(w, "3118")
    if kind == 8:
        if own_best_tier(rec, t, 0x0F) + own_best_tier(rec, t, 0x10) < (g[6] * 2) & 0xFFFFFFFF:
            w = s32(w * 2)
    ga = rec[OFF_GOAL_A]
    if ga == 2 and kind == 0x18:
        w = scale(w, "311A")
    if ga == 0:
        if kind == 0x1A:
            w = scale(w, "3122")
    elif ga == 1:
        if kind == 0x1A:
            w = scale(w, "3122")
        if kind == 0x13:
            w = scale(w, "3122")
    elif ga == 2:
        if kind == 0x15:
            w = scale(w, "3122")
    if s32(o.stardate_x10 - 35000) < 150 and kind == 0x12:
        w = s32(w * 2)
    w &= 0xFFFFFFFF
    if fstate(rec, field_) == 3:
        w = (w * 5 & 0xFFFFFFFF) >> 2
    if w == 0 and fstate(rec, field_) == 2:
        other = any(i != a and t.app_field[i] == field_ and astate(rec, i) != 3 for i in range(0xCC))
        if not other:
            w = ef * 10 & 0xFFFFFFFF
    return w


def roulette(weights, rng) -> int:
    """Pick an index by weight: rnd(sum), subtract weights in order; -1 when the sum is 0."""
    total = sum(weights) & 0xFFFFFFFF
    if total == 0:
        return -1
    r = rng.rnd(total)
    i = 0
    while weights[i] < r:
        r -= weights[i]
        i += 1
    return i


def ai_choose_target_app(recs, p: int, t: Tables, ai: AiTables, o: Options, rng) -> int:
    """The AI's pick of the next research app for player `p` (weights, speed scaling, personality threshold, roulette).
    Falls back to hyper_app() (one rnd(20)) when no weight is left. The research speed of PLAYER 0 is used for every
    AI (the original reads the first player's total, a quirk kept here)."""
    rec = recs[p]
    rival = rival_tiers(recs, p, t)
    all_done = all_special_fields_done(rec)
    base = [0] * N_APPS
    any_cand = False
    for a in range(1, N_APPS):
        f = t.app_field[a]
        if (astate(rec, a) == 1 and (not o.tactical_combat_off or t.app_flag[a] != 0) and f < FIRST_HYPER_FIELD
                and fstate(rec, f) == 2):
            v = tech_value(recs, p, a, t, ai, o, rival)
            if all_done:
                if f == 4:
                    v = s32(v * 2)
                if a == 0x72:
                    v = s32(v * 2)
                if a == 0x33:
                    v = s32(v * 5)
                if f == 0x49:
                    v = s32(v * 2)
                if v == 0:
                    v = 1
            else:
                v = v + 1 if f in SPECIAL_FIELDS else 0
            any_cand = True
            base[a] = v & 0xFFFFFFFF
    best = 0
    weights = [0] * N_APPS
    if any_cand:
        rp = rp_of(recs[0]) & 0xFFFFFFFF
        if rp == 0:
            rp = 1
        limit, passes = 15, 0
        found = False
        while not found:
            passes += 1
            if passes > 80:
                raise RuntimeError("ai_choose_target_app: no tech finishable at any limit (the original would hang)")
            for a in range(1, N_APPS):
                if base[a] == 0:
                    weights[a] = 0
                    continue
                turns = (t.cost[t.app_field[a]] // rp) & 0xFFFFFFFF
                if turns == 0:
                    turns = 1
                if limit < turns:
                    weights[a] = 0
                    continue
                v = ((base[a] * limit) & 0xFFFFFFFF) // turns
                best = max(best, v)
                found = True
                weights[a] = v
            limit = cdiv(limit * 3, 2)
    if o.difficulty != 0 and best != 0:
        pers = rec[OFF_PERSONALITY]
        for a in range(1, N_APPS):
            if pers in (0, 5):
                keep = (weights[a] * 2) & 0xFFFFFFFF >= best
            elif 1 <= pers <= 2:
                keep = (weights[a] * 6) & 0xFFFFFFFF >= best
            elif 3 <= pers <= 4:
                keep = (weights[a] * 5) & 0xFFFFFFFF >= (best << 2) & 0xFFFFFFFF
            else:
                keep = True
            if not keep:
                weights[a] = 0
    if best == 0:
        return hyper_app(rng)
    return roulette(weights, rng)


def ai_select_target(recs, p: int, t: Tables, ai: AiTables, o: Options, rng) -> bool:
    """Start-of-turn check of the AI (routine ai_tech_select): when its target field is done or a tech was gained,
    clear the flag and pick a new target app. Returns True when a pick was made."""
    rec = recs[p]
    again = fstate(rec, rec[OFF_TARGET]) == 3 or rec[OFF_GAIN_FLAG] != 0
    rec[OFF_GAIN_FLAG] = 0
    if not again:
        return False
    app = ai_choose_target_app(recs, p, t, ai, o, rng) & 0xFF
    rec[OFF_TARGET_APP] = app
    rec[OFF_TARGET] = t.app_field[app] & 0xFF
    if rec[OFF_TARGET] > 0x4A:
        rec[0x59D] = 1
    return True


# --- the list the human choice dialog offers (issue #80) -------------------------------------------------------------
CHAIN_START = (0x00, 0x12, 0x37, 0x39, 0x1D, 0x07, 0x16, 0x1C, 0x0A)   # first field of the chain of column 1..8
COLUMN_ORDER = (4, 2, 6, 8, 7, 1, 3, 5)                                  # screen order of the eight columns


def human_choices(rec, t: Tables) -> list:
    """What the choice dialog lists: per column (in screen order) the FIRST field of its chain that is researchable
    (state 2) and is not the current target, with its apps that are selectable (state 1, at most 4). Returns a list of
    (column, field, [app ids]); a column whose chain has no such field is absent. A field with no selectable app is
    listed with the single placeholder app 0; a repeatable field (>= 0x4B) is listed with its one app (field + 0x81)."""
    out = []
    target = rec[OFF_TARGET]
    for col in COLUMN_ORDER:
        f = CHAIN_START[col]
        steps = 0
        while f != 0 and not (fstate(rec, f) == 2 and f != target):
            f = t.next_field[f]
            steps += 1
            if steps > N_FIELDS:
                raise RuntimeError(f"human_choices: chain of column {col} does not end")
        if f == 0:
            continue
        if f < FIRST_HYPER_FIELD:
            apps = [a for a in t.apps[f] if astate(rec, a) == 1][:4]
            out.append((col, f, apps if apps else [0]))
        else:
            out.append((col, f, [f + 0x81]))
    return out
