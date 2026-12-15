r"""Writes tests/sim/diplomacy_*_cases.inc: synthetic diplomacy and espionage cases for the C++ unit tests (issue #128).

    py -3 -I original/tools/diplomacy_unit_cases.py [--part core|ai|talk|espionage|all] [--random N] [--outdir DIR]

Every case is a small world (2..6 empires of invented values, no game data), the game globals, the answers of the injected
galaxy lookups (a table of numbers) and a generator seed, plus a list of operations, each with the result of the model
(diplomacy.py, diplomacy_ai.py, diplomacy_talk.py, espionage.py; verified against the original by the routine oracle) on
a fresh copy of the world: the return value, a list, the generator state afterwards, the record bytes that changed and
the effects. The numbers come from data/rules/classic-1.31/*.rules, the same files the C++ port reads. An operation where
the model raises RuntimeError (the original would not terminate) is written with the error flag; any other exception
(a table read outside its bounds, a division by zero: not modelled) leaves the operation out. The C++ test replays every
operation and must reproduce the results exactly.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import diplomacy as D  # noqa: E402
import diplomacy_ai as AI  # noqa: E402
import diplomacy_rules as DR  # noqa: E402
import diplomacy_talk as T  # noqa: E402
import research as R  # noqa: E402
import research_rules as RR  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

REC = D.REC
OUT_DIR = Path(__file__).resolve().parents[2] / "tests" / "sim"

# --- the answers of the injected galaxy lookups, as one list of numbers ---------------------------------------------------
H_LEADER, H_SEEN, H_OVERLAP, H_COLONY, H_STAR0, H_STAR1, H_STAROK, H_NEAR = 0, 8, 72, 136, 144, 208, 272, 336
H_SIZE = 336 + 64 * 5


def make_hooks(hk: list) -> dict:
    """The injected lookups of `Dip` as pure functions of the table `hk` (the C++ test builds the same functions)."""
    def at(i):
        return hk[i] if 0 <= i < H_SIZE else 0

    def near(a, b):
        base = H_NEAR + (a * 8 + b) * 5
        return (at(base + 1), at(base + 2), at(base + 3), at(base + 4)) if at(base) else None
    return dict(
        leader_bonus=lambda p: at(H_LEADER + p),
        near_colony=near,
        seen_systems=lambda a, b: at(H_SEEN + a * 8 + b),
        star_offer=lambda g, t, f: at((H_STAR1 if f else H_STAR0) + g * 8 + t),
        star_offer_ok=lambda s, t, g: at(H_STAROK + (s + t + g) % 64) != 0,
        colony_total=lambda e: at(H_COLONY + e),
        star_overlap=lambda a, b: at(H_OVERLAP + a * 8 + b))


def rand_hooks(rng: random.Random) -> list:
    hk = [0] * H_SIZE
    for i in range(8):
        hk[H_LEADER + i] = rng.choice([0, 0, 10, 20, 30, 45, 60, -5])
        hk[H_COLONY + i] = rng.choice([0, 20, 100, 300, 1000])
    for i in range(64):
        hk[H_SEEN + i] = rng.choice([0, 0, 0, 1, 2, 3, 5])
        hk[H_OVERLAP + i] = rng.choice([0, 0, 10, 100, 400, 1000])
        hk[H_STAR0 + i] = rng.choice([-1, -1, 0, 3, 17, 40, 255])
        hk[H_STAR1 + i] = rng.choice([-1, 2, 9, 33, 255])
        hk[H_STAROK + i] = rng.choice([0, 1, 1])
        base = H_NEAR + i * 5
        hk[base] = rng.choice([0, 0, 1, 1])
        hk[base + 1] = rng.choice([-1, 3, 12])
        hk[base + 2] = rng.choice([-1, 5, 30, 60])
        hk[base + 3] = rng.choice([50, 101, 200, 900])
        hk[base + 4] = rng.choice([2, 4, 5, 9, 14])
    return hk


# --- random worlds ---------------------------------------------------------------------------------------------------------
def put(t: bytearray, p: int, off: int, size: int, idx: int, v: int) -> None:
    a = p * REC + off + size * idx
    t[a:a + size] = (v & ((1 << (8 * size)) - 1)).to_bytes(size, "little")


def rand_rec(rng: random.Random, t: bytearray, p: int, n: int, human: bool) -> None:
    """Fills the diplomacy fields of player record p with invented values (a mix of small and extreme values)."""
    def pick(*xs):
        return rng.choice(xs)

    def pair(off, size, f):
        for o in range(8):
            put(t, p, off, size, o, f())
    put(t, p, D.O_ELIM, 1, 0, pick(0, 0, 0, 0, 0, 1))
    put(t, p, D.O_RACE, 1, 0, rng.randrange(14))
    put(t, p, D.O_PERS, 1, 0, rng.choice([0, 1, 2, 3, 4, 4, 5]))
    put(t, p, D.O_CTL, 1, 0, 100 if human else pick(0, 0, 1, 2, 3))
    put(t, p, D.O_POP, 2, 0, pick(0, 1, 40, 200, 1000, 5000, -3))
    put(t, p, D.O_GROSS, 2, 0, pick(0, 50, 400, 3000, -20))
    put(t, p, D.O_FOODNET, 2, 0, pick(-30, -1, 0, 5, 80))
    put(t, p, D.O_UPKEEP, 4, 0, pick(0, 1, 30, 400, 5000, 70000))
    put(t, p, D.O_GOV, 1, 0, pick(0, 1, 2, 3, 3, 4, 5, 6, 7))
    put(t, p, 0x32, 4, 0, pick(0, 5, 100, 900, 20000, 100000, -50))
    pair(D.O_CONTACT, 1, lambda: pick(0, 1, 1, 1))
    pair(D.O_OWN, 1, lambda: pick(0, 1, 1))
    put(t, p, D.O_SCORE, 2, 0, pick(0, 5, 100, 1000, 9000, -4))
    pair(D.O_POWER, 4, lambda: pick(0, 1, 10, 100, 500, 4000, 100000, 20000000, -5))
    pair(D.O_WARFLAG, 1, lambda: pick(0, 0, 1))
    pair(D.O_ATT, 1, lambda: rng.choice([0, 0, 10, -10, 40, -60, 70, 100, -100, 127, -128, rng.randrange(256)]))
    pair(D.O_ATT_TARGET, 1, lambda: rng.choice([0, 10, -10, 50, -50, 100, -100, rng.randrange(256)]))
    pair(D.O_TREATY, 1, lambda: pick(0, 0, 0, 1, 2, 3, 4, 5, 6) if rng.random() < 0.8 else pick(0, 0, 1, 2, 7))
    pair(D.O_TRADE, 1, lambda: pick(0, 0, 1, 2))
    pair(D.O_RESEARCH, 1, lambda: pick(0, 0, 1, 2))
    pair(D.O_TRIBUTE, 2, lambda: pick(0, 0, 0, 1, 2, -1, -2, 500))
    pair(D.O_EV_KIND, 1, lambda: pick(0, 0, 1, 2, 5, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 30))
    pair(D.O_EV_POOL, 1, lambda: pick(0, 0, 0, 0, 0x42, 0x7B))
    pair(D.O_EV_AMT, 2, lambda: pick(0, 0, 0, 5, -5, 40, -40, 200, -200, 10000, -10000, -3000))
    pair(D.O_EV_X2, 2, lambda: rng.randrange(-5, 300))
    pair(D.O_EV_X1, 2, lambda: rng.randrange(-5, 300))
    for r in D.O_REL:
        pair(r, 2, lambda: pick(0, 0, -5, -30, -120, -200, 50, 119, 500, -400, rng.randrange(-250, 250)))
    pair(D.O_V6CF, 1, lambda: pick(0, 0, 1, 3, 9))
    pair(D.O_REP, 1, lambda: pick(0, 0, 10, -10, 40, -60, 100, rng.randrange(256)))
    pair(D.O_V6DF, 1, lambda: pick(0, 0, 3, 7, 8))
    pair(D.O_V6E7, 1, lambda: pick(0, 0, 1))
    pair(D.O_V6EF, 2, lambda: pick(0, 0, 5, 50, 300, -40, 20000))
    pair(D.O_V6FF, 2, lambda: pick(0, 0, 5, 50, 300, -40, 20000))
    pair(D.O_V70F, 1, lambda: pick(0, 3, 10))
    pair(D.O_V717, 1, lambda: pick(0, 3, 9, 10, 20, 60, 100, 200, 249, 250, 255))
    pair(D.O_REFUSALS, 1, lambda: pick(0, 0, 1, 2, 3, 4, 250, 255))
    pair(D.O_V727, 1, lambda: pick(0, 0, 0, 1))
    pair(D.O_BOND, 1, lambda: pick(0, 0, 0, 1, 2, 30, 50, 100, 127, 200))
    pair(D.O_V737, 2, lambda: pick(0, 0, 0, 0, 5, -5, 300))
    pair(D.O_V747, 1, lambda: pick(0, 0, 1, 7, 8))
    pair(D.O_PREV_TREATY, 1, lambda: pick(0, 0, 1, 2, 3, 4, 5, 6))
    pair(D.O_V7E4, 1, lambda: pick(0xFF, 0xFF, 0, 1, 2, 3, 4, 5))
    put(t, p, D.O_V7EC, 2, 0, pick(0, 0, 0, 1, 3, 10, 40, 150, -2))
    pair(D.O_V7EE, 1, lambda: pick(0, 0, 10, -10, -40, 60, rng.randrange(256)))
    pair(D.O_V7F6, 1, lambda: pick(0xFF, 0xFF, 0, 1, 2, 3, p))
    pair(D.O_V7FE, 1, lambda: pick(0, 1, 2, 3))
    pair(D.O_V806, 1, lambda: pick(0, 0, 0, 1, 5))
    pair(D.O_V80E, 1, lambda: pick(0, 0, 0, 1, 5))
    put(t, p, D.O_V816, 1, 0, pick(0, 0, 1, 7, 40))
    pair(D.O_V817, 2, lambda: pick(0, 0, 1, 5, 40, 200, 3000, 32767, -1))
    pair(D.O_V88F, 1, lambda: pick(0, 3, 9, 10, 11, 40, 200, 249, 250, 255))
    pair(D.O_PENDING, 1, lambda: pick(0xFF, 0xFF, 0xFF, 0, 1, 2, 3))
    put(t, p, D.O_PICK_B2, 1, 0, pick(0, 0, 0, 0, 1))
    put(t, p, D.O_PICK_CHARM, 1, 0, pick(0, 0, 0, 0, 1))
    put(t, p, D.O_PICK_B8, 1, 0, pick(0, 0, 0, 1))
    put(t, p, AI.O_MOOD, 1, 0, pick(0, 0, 0, 1, 2))
    put(t, p, AI.O_PLAN, 2, 0, pick(-1, -1, -1, 0, 3, 5))
    put(t, p, AI.O_FLUX_FLAG, 1, 0, pick(0, 1, 1))
    put(t, p, AI.O_MIL, 2, 0, pick(-1, 0, 2, 8, 30, 90, 500))
    pair(AI.O_WAR_CAUSE, 1, lambda: pick(0, 0, 1, 2))
    put(t, p, AI.O_PLAN_BYTE9, 1, 0, pick(0, 0x30))
    put(t, p, AI.O_WAR_PLAN_BYTE, 1, 0, pick(0xFF, 0xFF, 0, 1, 2, 3))
    pair(AI.O_OFFER_WORD, 2, lambda: pick(0, 100, 1000))
    pair(AI.O_OFFER_BYTE, 1, lambda: pick(0, 0, 5, 40))
    pair(AI.O_V837, 2, lambda: pick(-1, -1, -1, 0, 2, 4))
    pair(T.O_MEMORY_COUNT, 2, lambda: pick(0, 0, 1, 3, -2))
    pair(AI.O_V857, 4, lambda: pick(0, 0, 50, 199, 200, 500, 5000))
    pair(T.O_ASK_REASON, 1, lambda: pick(0, 0x43, 0x77))
    pair(T.O_V827, 2, lambda: pick(0, 0, -3, 2, 5, 10))
    pair(T.O_GIFT_PRICE, 4, lambda: pick(0, 100, 5000))
    pair(T.O_GIFT_TECH, 1, lambda: pick(0, 0, 7, 100))
    put(t, p, T.O_COUNCIL_VOTE, 1, 0, pick(0xFF, 0xFF, 0xFF, 0, 1, 2, 3, 4))
    put(t, p, T.O_TECH_GOV, 1, 0, pick(0, 0, 1, 2, 3, 4, 5, 6, 7))
    for k in range(32):                                   # statistics by turn the ask rule reads
        put(t, p, T.O_HIST, 1, k, rng.randrange(256))
    for k in range(0xCC):                                 # known techs
        if rng.random() < 0.25:
            put(t, p, T.O_APP_STATE, 1, k, pick(3, 3, 1))


def rand_world(rng: random.Random, n: int = 0) -> tuple:
    """(table, Dip fields) of one random world."""
    n = n or rng.randint(2, 6)
    t = bytearray(REC * 8)
    humans = {i for i in range(n) if rng.random() < 0.3}
    for p in range(n):
        rand_rec(rng, t, p, n, p in humans)
    # a part of the pairs is made symmetric, as in a played game
    for a in range(n):
        for b in range(a + 1, n):
            if rng.random() < 0.7:
                for off, size in ((D.O_TREATY, 1), (D.O_CONTACT, 1), (D.O_ATT, 1)):
                    put(t, b, off, size, a, t[a * REC + off + size * b])
    g = dict(n=n, difficulty=rng.choice([0, 1, 2, 3, 4, 4]),
             stardate=rng.choice([35000, 35100, 35101, 35149, 35150, 35400, 36000, 40001, 34999, rng.randrange(35000, 60000)]),
             mode=rng.choice([0, 0, 0, 0, 1, 3]), galaxy_size=rng.randrange(5), flux=rng.choice([0, 0, 2, 4, 6, 3]),
             tactical_off=rng.choice([0, 0, 1]), invaders=rng.choice([0, 1]), seed=rng.getrandbits(32))
    return t, g


class World:
    def __init__(self, t: bytearray, g: dict, hk: list, tables: D.Tables) -> None:
        self.t, self.g, self.hk, self.tables = t, g, hk, tables

    def dip(self, t: bytearray | None = None) -> D.Dip:
        g = self.g
        d = D.Dip(bytearray(self.t if t is None else t), g["n"], Moo2Rng(g["seed"]), self.tables, stardate=g["stardate"],
                  difficulty=g["difficulty"], mode=g["mode"], galaxy_size=g["galaxy_size"], flux_state=g["flux"])
        d.research = RT
        d.tech_options = (g["tactical_off"], g["invaders"])
        for k, v in make_hooks(self.hk).items():
            setattr(d, k, v)
        return d


RT = None   # (research tables, AI tables), set by main()
RULES = None


def make_tables() -> D.Tables:
    import dataclasses
    t = DR.load()
    rt, _ai = RT
    return dataclasses.replace(t, tier_rank=(0,) + tuple(rt.field_tier))


def chunks_of(rec: bytes) -> list:
    """Runs of non-zero bytes (gaps of up to 8 zero bytes are kept inside a run)."""
    out, i, n = [], 0, len(rec)
    while i < n:
        if rec[i] == 0:
            i += 1
            continue
        j = i
        last = i
        while j < n and j - last <= 8:
            if rec[j] != 0:
                last = j
            j += 1
        out.append((i, bytes(rec[i:last + 1]).hex()))
        i = last + 1
    return out


def write_header(lines: list, ns: str) -> None:
    lines += ["// Generated by original/tools/diplomacy_unit_cases.py from the models: synthetic diplomacy cases (invented",
              "// values, no game data). Do not edit by hand.", "#pragma once", '#include "diplomacy_cases_types.hpp"', "",
              f"namespace openmoo2::sim::dip_cases {{", ""]


def emit_cases(path: Path, fn: str, ops_by_case: list, recs_of: callable, extra_of: callable, comment: str) -> int:
    """ops_by_case: [(name, World, [(code, args, result tuple)])]"""
    lines = []
    write_header(lines, fn)
    lines += [f"// {comment}", f"inline const std::vector<Case>& {fn}() {{", "    static const std::vector<Case> cases = {"]
    total = 0
    for name, w, ops in ops_by_case:
        g = w.g
        lines.append(f'        {{"{name}", {g["difficulty"]}, {g["stardate"]}LL, {g["mode"]}, {g["galaxy_size"]}, {g["flux"]}, '
                     f'{g["tactical_off"]}, {g["invaders"]}, {g["n"]}, {g["seed"]}U,')
        lines.append("         {" + ", ".join(map(str, w.hk)) + "},")
        recs = [w.t[i * REC:(i + 1) * REC] for i in range(8)]
        lines.append("         {" + ", ".join("{" + ", ".join(f'{{{off}, "{h}"}}' for off, h in chunks_of(r)) + "}"
                                              for r in recs) + "},")
        lines.append("         " + extra_of(w))
        lines.append("         {")
        for code, args, err, out, rstate, diffs, effects, extra in ops:
            lines.append(f"          {{{code}, {{{', '.join(map(str, args))}}}, {'true' if err else 'false'}, "
                         f"{{{', '.join(map(str, out))}}}, {rstate}U, "
                         "{" + ", ".join(f"{{{i},{off},{v}}}" for i, off, v in diffs) + "}, "
                         "{" + ", ".join("{" + ", ".join(map(str, e)) + "}" for e in effects) + "}},")
            total += 1
        lines.append("         }},")
    lines += ["    };", "    return cases;", "}", "", "}  // namespace openmoo2::sim::dip_cases", ""]
    path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    return total


def run_op(w: World, call, check_table=True):
    """Runs `call(d)` on a fresh copy of the world. Returns None when the model raises something that is not modelled,
    else (error, out list, rng state, diffs, effects)."""
    d = w.dip()
    err, out = False, []
    try:
        r = call(d)
        out = flatten(r)
    except RuntimeError:
        err = True
    except (ValueError, IndexError, ZeroDivisionError, KeyError, TypeError):
        return None
    diffs = []
    if not err:
        diffs = [(i, off - 0, d.t[i * REC + off]) for i in range(8) for off in range(REC) if d.t[i * REC + off] != w.t[i * REC + off]]
    effects = [(0, e[1], e[2]) for e in d.effects if e[0] == "queue_offer"]
    return err, out, d.rng.state, diffs, effects, d


def flatten(r) -> list:
    if r is None:
        return []
    if isinstance(r, bool):
        return [int(r)]
    if isinstance(r, int):
        return [r]
    out = []
    for x in r:
        out += flatten(x)
    return out


# --- part 1: core -----------------------------------------------------------------------------------------------------------
CORE = ["temper", "war_partners", "contacts_plus_one", "strength_ratio", "score_ratio", "upkeep_ratio", "power_trend",
        "pop_gap", "trade_gap", "trade_volume_ratio", "worst_relation", "can_change_treaty", "clamp_rel_all",
        "refusal_penalty", "clear_unmet", "relation_event", "end_research", "end_trade", "end_tribute", "break_treaty",
        "declare_war", "make_peace", "set_tribute", "set_treaty", "pending_actions", "pressure_on_humans",
        "relax_relations", "turn_begin", "turn_start", "attitude_drift", "answer_class", "init_pair_state"]
CORE_CODE = {n: i for i, n in enumerate(CORE)}


def core_call(name: str, a: list):
    f = {
        "temper": lambda d: D.temper(d, a[0], a[1]), "war_partners": lambda d: D.war_partners(d, a[0], a[1]),
        "contacts_plus_one": lambda d: D.contacts_plus_one(d, a[0]), "strength_ratio": lambda d: D.strength_ratio(d, a[0], a[1]),
        "score_ratio": lambda d: D.score_ratio(d, a[0], a[1]), "upkeep_ratio": lambda d: D.upkeep_ratio(d, a[0], a[1]),
        "power_trend": lambda d: D.power_trend(d, a[0], a[1]), "pop_gap": lambda d: D.pop_gap(d, a[0], a[1]),
        "trade_gap": lambda d: D.trade_gap(d, a[0], a[1]), "trade_volume_ratio": lambda d: D.trade_volume_ratio(d, a[0], a[1]),
        "worst_relation": lambda d: D.worst_relation(d, a[0], a[1]),
        "can_change_treaty": lambda d: D.can_change_treaty(d, a[0], a[1], a[2]), "clamp_rel_all": lambda d: D.clamp_rel_all(d),
        "refusal_penalty": lambda d: D.refusal_penalty(d, a[0], a[1]), "clear_unmet": lambda d: D.clear_unmet(d),
        "relation_event": lambda d: D.relation_event(d, a[0], a[1], a[2], a[3], a[4], a[5]),
        "end_research": lambda d: D.end_research(d, a[0], a[1]), "end_trade": lambda d: D.end_trade(d, a[0], a[1]),
        "end_tribute": lambda d: D.end_tribute(d, a[0], a[1]), "break_treaty": lambda d: D.break_treaty(d, a[0], a[1]),
        "declare_war": lambda d: D.declare_war(d, a[0], a[1]), "make_peace": lambda d: D.make_peace(d, a[0], a[1]),
        "set_tribute": lambda d: D.set_tribute(d, a[0], a[1], a[2]), "set_treaty": lambda d: D.set_treaty(d, a[0], a[1], a[2]),
        "pending_actions": lambda d: D.pending_actions(d), "pressure_on_humans": lambda d: D.pressure_on_humans(d),
        "relax_relations": lambda d: D.relax_relations(d), "turn_begin": lambda d: D.turn_begin(d),
        "turn_start": lambda d: D.turn_start(d), "attitude_drift": lambda d: D.attitude_drift(d),
        "answer_class": lambda d: D.answer_class(d, a[0], a[1], a[2], a[3]),
        "init_pair_state": lambda d: D.init_pair_state(d)}[name]
    return f


def core_ops(rng: random.Random, w: World) -> list:
    n = w.g["n"]
    ops = []

    def pr():
        a = rng.randrange(n)
        b = rng.choice([x for x in range(n) if x != a])
        return a, b
    for name in CORE:
        reps = 1 if name in ("clamp_rel_all", "clear_unmet", "pending_actions", "pressure_on_humans", "relax_relations",
                             "turn_begin", "turn_start", "attitude_drift", "init_pair_state", "contacts_plus_one") else 3
        for _ in range(reps):
            a, b = pr()
            if name == "contacts_plus_one":
                args = [a]
            elif name == "can_change_treaty":
                args = [a, b, rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, -1, 65537])]
            elif name == "relation_event":
                args = [rng.choice([1, 5, 12, 40, 300, -3, -20, -150, -10000, 0, 32767, -32768, 70000]),
                        a if rng.random() < 0.9 else rng.choice([8, 9, n, -1]), b if rng.random() < 0.9 else rng.choice([8, n, n + 1]),
                        rng.choice([0, 1, 5, 8, 9, 10, 12, 15, 19]), rng.randrange(-3, 400), rng.randrange(-3, 400)]
            elif name == "set_tribute":
                args = [a, b, rng.choice([0, 1, 2, -1])]
            elif name == "set_treaty":
                args = [a, b, rng.choice([1, 2])]
            elif name == "answer_class":
                args = [a, b, rng.choice([0x4B, 0x28, 0x3C, -100, 300, 0x7D, rng.randrange(-200, 400)]), rng.randrange(4)]
            elif name in ("clamp_rel_all", "clear_unmet", "pending_actions", "pressure_on_humans", "relax_relations",
                          "turn_begin", "turn_start", "attitude_drift", "init_pair_state"):
                args = []
            elif name in ("end_research", "end_trade", "end_tribute", "break_treaty", "declare_war", "make_peace"):
                args = [a, b] if rng.random() < 0.95 else [a, rng.choice([n, 7])]
            else:
                args = [a, b]
            ops.append((name, args))
    return ops


def build_core(count: int, base_seed: int) -> list:
    out = []
    for idx in range(count):
        rng = random.Random(base_seed + idx)
        t, g = rand_world(rng)
        w = World(t, g, rand_hooks(rng), TABLES)
        ops = []
        for name, args in core_ops(rng, w):
            res = run_op(w, core_call(name, args))
            if res is None:
                continue
            err, o, rstate, diffs, effects, _d = res
            ops.append((CORE_CODE[name], args, err, o, rstate, diffs, effects, None))
        out.append((f"c{idx}", w, ops))
    return out


TABLES = None


def extra_none(w: World) -> str:
    return "{}, {},"


def main(argv=None) -> int:
    global RT, TABLES
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--part", default="all", choices=["core", "ai", "talk", "espionage", "all"])
    ap.add_argument("--random", type=int, default=60, help="number of random worlds per part")
    ap.add_argument("--outdir", type=Path, default=OUT_DIR)
    a = ap.parse_args(argv)
    RT = RR.load()
    TABLES = make_tables()
    parts = ["core", "ai", "talk", "espionage"] if a.part == "all" else [a.part]
    for part in parts:
        if part == "core":
            cases = build_core(min(a.random, 24), 41000)
            n = emit_cases(a.outdir / "diplomacy_core_cases.inc", "core_cases", cases, None, extra_none,
                           "Operation codes: " + ", ".join(f"{i} {n}" for i, n in enumerate(CORE)) + ".")
            print(f"core: {len(cases)} worlds, {n} operations")
    return 0


if __name__ == "__main__":
    sys.exit(main())
