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
OFF_UNCREATIVE = 0x8B4    # u8: race pick Uncreative (hypothesis: byte order of the picks; apps are revealed one by one)
OFF_CREATIVE = 0x8B5      # u8: race pick Creative
REC_SIZE = 0xEA9
N_FIELDS, N_APPS, FIRST_HYPER_FIELD = 83, 212, 0x4B
SPECIAL_FIELDS = frozenset({0x16, 0x17, 0x1C, 0x1D, 0x37, 0x39})   # fields that always give every app
EXTRA_EFFECT_FIELDS = frozenset({0x16, 0x37, 0x39})                 # ... and trigger one extra recalculation
HYPER_STEP = 10000       # extra cost per completion of a repeatable field


def s16(v: int) -> int:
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

    @classmethod
    def from_rows(cls, cost_rows, flag_rows) -> "Tables":
        """`cost_rows`: 83 dicts with cost, f8 (next field); `flag_rows`: 212 dicts with f6 (field), flag
        (as returned by ruletables.read for tech_tier_cost / tech_flags)."""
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
                   tuple(tuple(s) for s in slots), app_field, tuple(r["flag"] for r in flag_rows))


@dataclass
class Options:
    """Game-wide switches the research code reads (own names; the global addresses are in docs/re/research.md)."""
    tactical_combat_off: int = 0   # DAT 0x191CB4 (New Game option, default on): only apps with the tech_flags flag are available
    invader_attacks: int = 0         # DAT 0x191CAF (Race 13 attacks option): app 0x34 only available when set
    civilization_level: int = 0   # DAT 0x191CB5: 0 pre-warp, 1 average, 2 advanced


@dataclass
class Effects:
    """Side effects of gaining techs that the model reports but does not simulate."""
    log: list = field(default_factory=list)

    def add(self, *what) -> None:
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
    """Uncreative race: when a field has no selectable app left, one hidden app of it becomes selectable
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
        if rec[OFF_CREATIVE] != 0 or is_special_field(tf):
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
    if rec[OFF_UNCREATIVE]:
        reveal_app(rec, t, o, rng, f)
    if fstate(rec, f) == 2:
        advance_chain(rec, t, f, 1)


def complete_field(rec, t: Tables, o: Options, rng, f: int, bl: int, fx: Effects) -> None:
    """research_complete_field: a field is researched (breakthrough or reward). Repeatable fields only count up;
    others are completed (chain advances), then the player gets the target app, or every selectable app of the field
    for Creative and for the special fields."""
    if f >= FIRST_HYPER_FIELD:
        rec[OFF_HYPER + f] = (rec[OFF_HYPER + f] + 1) & 0xFF
        return
    advance_chain(rec, t, f, 0)
    every = rec[OFF_CREATIVE] != 0 or bl != 0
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
    dialog lists the same apps (hypothesis for the dialog: it was not read)."""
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
