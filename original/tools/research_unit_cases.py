# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/research_cases.inc: synthetic research cases for the C++ unit tests (issue #121).

    py -3 -I original/tools/research_unit_cases.py [--out tests/sim/research_cases.inc] [--random N]

Every case is a small world (1..5 player records with invented values, no game data), the game options and a generator
seed, plus a list of operations, each with the result of the model (research.py, verified against the original by the
routine oracle) on a fresh copy of the world: the return value, a list, the generator state afterwards, the record bytes
that changed and the effects. The numbers come from data/rules/classic-1.31/research.rules, the same file the C++ port
reads. An operation where the model raises RuntimeError (the original would not terminate) is written with the error
flag; a ValueError (a table read outside its bounds, not modelled) is left out. The C++ test replays every operation and
must reproduce the results exactly.
"""
from __future__ import annotations

import argparse
import copy
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import research as R  # noqa: E402
import research_rules as RR  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

# bytes of the player record the research code reads or writes (the rest of the 0xEA9 bytes stays 0)
SPANS = ((0x28, 1), (0x30, 1), (0xAC, 2), (0xC4, 0x1EF - 0xC4), (0x205, 2), (0x21C, 8), (0x224, 4), (0x321, 3),
         (0x59D, 1), (0x89F, 0x8BC - 0x89F))
OP = {name: i for i, name in enumerate((
    "cost", "chance", "turns", "known_cost", "may_get",
    "advance_chain", "reveal_app", "gain_app", "complete_field", "check_breakthrough",
    "selectable", "hyper_app", "rival_tiers", "tech_value", "choose", "select", "human_choices", "own_best_tier"))}
EFFECT = {"recalc_design_lists": 0, "all_colonies_update": 1, "recalc_colonies": 2, "extra_recalc": 3}
ENABLED = {"cost", "chance", "turns", "known_cost", "may_get", "advance_chain", "reveal_app", "gain_app",
           "complete_field", "check_breakthrough", "selectable", "hyper_app", "rival_tiers", "tech_value", "choose",
           "select", "human_choices", "own_best_tier"}   # operations the generator writes (the port grows step by step)


def rand_rec(rng: random.Random, t: R.Tables, ai_bytes: bool) -> bytearray:
    """One random player record: states, target, points and (for the AI) the personality bytes."""
    rec = bytearray(R.REC_SIZE)
    for f in range(83):
        rec[R.OFF_FIELD_STATE + f] = rng.choice([0, 1, 1, 2, 3, 3])
    for f in range(R.FIRST_HYPER_FIELD, 0x53):
        rec[R.OFF_HYPER + f] = rng.choice([0, 0, 1, 2, 5, 255])
    rec[R.OFF_FIELD_STATE + 0x4A] = 1
    for a in range(212):
        rec[R.OFF_APP_STATE + a] = rng.choice([0, 0, 1, 1, 3]) if t.app_field[a] != -1 else 0
    rec[R.OFF_FREE_RESEARCH] = rng.choice([0, 0, 1])
    rec[R.OFF_RANDOM_RESEARCH] = rng.choice([0, 0, 1])
    rec[R.OFF_GOVERNMENT] = rng.randrange(8)
    rec[R.OFF_GAIN_FLAG] = rng.choice([0, 1])
    rec[R.OFF_PENDING] = rng.choice([0, 1])
    f = rng.choice([x for x in range(1, 0x53) if x != 0x4A] if rng.random() < 0.3 else range(1, 0x4B))
    rec[R.OFF_TARGET] = f
    apps = [a for a in t.apps[f] if a] if f < 0x4B else []
    rec[R.OFF_TARGET_APP] = (rng.choice(apps) if apps and rng.random() < 0.9
                             else rng.choice([x for x in range(212) if t.app_field[x] != -1]))
    c = R.field_cost(rec, t, f)
    rp = rng.choice([0, 1, 5, 20, 100, 1000, 40000, -3, -500, rng.randrange(-30000, 30000)])
    rec[R.OFF_RESEARCH:R.OFF_RESEARCH + 2] = (rp & 0xFFFF).to_bytes(2, "little")
    acc = rng.choice([0, c // 3, c, c + 1, c * 2, c * 3 // 2, rng.randrange(0, 4 * c + 10), rng.randrange(-100, 10 ** 6),
                      0x7FFFFFFF - 5, 0x1000000])
    R.put32(rec, R.OFF_ACC, acc)
    if ai_bytes:
        if rng.random() < 0.6:
            for sf in sorted(R.SPECIAL_FIELDS):
                rec[R.OFF_FIELD_STATE + sf] = 3
        for f in range(1, 0x4B):
            if rng.random() < 0.25:
                rec[R.OFF_FIELD_STATE + f] = 2
        for a in range(212):
            if t.app_field[a] != -1 and rng.random() < 0.3:
                rec[R.OFF_APP_STATE + a] = 1
        if rng.random() < 0.06:                       # nothing selectable: the repeatable-field fallback
            for a in range(212):
                if rec[R.OFF_APP_STATE + a] == 1:
                    rec[R.OFF_APP_STATE + a] = 0
        rec[R.OFF_PERSONALITY] = rng.choice([0, 1, 2, 3, 4, 5, 6, 100, rng.randrange(256)])
        rec[R.OFF_GOAL_A] = rng.choice([0, 1, 2, 3, 4, rng.randrange(256)])
        rec[R.OFF_GOAL_B] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, rng.randrange(256)])
        for off in range(0x8A0, 0x8BC):
            rec[off] = rng.choice([0, 0, 1, 0xFF, rng.randrange(256)])
        rec[R.OFF_GOVERNMENT] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 0x80, 0xFF, rng.randrange(256)])
    return rec


class World:
    """One research case: player records, options and seed."""
    def __init__(self, recs: list, opts: R.Options, seed: int) -> None:
        self.recs, self.opts, self.seed = recs, opts, seed


def run_op(world: World, p: int, code: str, x: int, y: int, t: R.Tables, ai: R.AiTables):
    """Runs one operation of the model on a copy of the world. Returns (error, result, list, rng, diffs, effects)."""
    recs = [bytearray(r) for r in world.recs]
    rec, o, rng, fx = recs[p], world.opts, Moo2Rng(world.seed), R.Effects()
    result, lst, err = 0, [], False
    try:
        if code == "cost":
            result = R.field_cost(rec, t, x)
        elif code == "chance":
            result = R.breakthrough_chance(x, y)
        elif code == "turns":
            r = R.turns_until(rec, t, limit=x)
            err, result = r is None, (r if r is not None else 0)
        elif code == "known_cost":
            result = R.known_cost(rec, t)
        elif code == "may_get":
            result = int(R.may_get(rec, t, o, x))
        elif code == "advance_chain":
            R.advance_chain(rec, t, x, y)
        elif code == "reveal_app":
            R.reveal_app(rec, t, o, rng, x)
        elif code == "gain_app":
            R.gain_app(rec, t, o, rng, x, fx)
        elif code == "complete_field":
            R.complete_field(rec, t, o, rng, x, y, fx)
        elif code == "check_breakthrough":
            result = int(R.check_breakthrough(rec, t, o, rng, fx))
        elif code == "selectable":
            lst = R.selectable_apps(rec, t, o)
        elif code == "hyper_app":
            result = R.hyper_app(rng)
        elif code == "rival_tiers":
            lst = list(R.rival_tiers(recs, p, t))
        elif code == "own_best_tier":
            result = R.own_best_tier(rec, t, x)
        elif code == "tech_value":
            result = R.tech_value(recs, p, x, t, ai, o)
        elif code == "choose":
            result = R.ai_choose_target_app(recs, p, t, ai, o, rng)
        elif code == "select":
            result = int(R.ai_select_target(recs, p, t, ai, o, rng))
        elif code == "human_choices":
            for col, f, apps in R.human_choices(rec, t):
                lst += [col, f, len(apps)] + list(apps)
    except RuntimeError:
        err = True
    except (ValueError, IndexError):
        return None
    diffs = []
    if not err:
        for i, (a, b) in enumerate(zip(world.recs, recs)):
            diffs += [(i, off, b[off]) for off in range(R.REC_SIZE) if a[off] != b[off]]
    effects = [(EFFECT[e[0]], p, e[1] if len(e) > 1 else 0) for e in fx.log]
    return err, result, lst, rng.state, diffs, effects


def pick_ops(rng: random.Random, world: World, p: int, t: R.Tables) -> list:
    """Operations (code, x, y) for one world."""
    rec = world.recs[p]
    ops = []
    valid_apps = [a for a in range(212) if t.app_field[a] != -1]
    fields = [x for x in range(1, 0x53) if x != 0x4A]

    def add(code, x=0, y=0):
        if code in ENABLED:
            ops.append((code, x, y))

    for _ in range(3):
        add("cost", rng.choice([rec[R.OFF_TARGET], rng.randrange(-5, 83)]))
    for _ in range(3):
        acc = rng.choice([rng.randrange(-5, 10 ** 6), rng.getrandbits(32), 0x7FFFFFFF, 0x80000000, rng.randrange(0, 40000)])
        cost = rng.choice([rng.randrange(-5, 20000), 0, 1, 50, 15000, rng.getrandbits(32)])
        add("chance", acc, cost)
        if cost > 0:
            add("chance", cost + rng.choice([0, 1, 5, cost // 2, cost, 3 * cost]), cost)
    add("turns", 200_000)
    add("known_cost")
    for _ in range(4):
        add("may_get", rng.choice(valid_apps + [0, 0x20, 0x2A, 0x34, 0x41, 0x4D, 0x5C, 0xCC]))
    for _ in range(3):
        add("advance_chain", rng.choice(fields), rng.choice([0, 1]))
    for _ in range(3):
        f = rng.randrange(1, 0x4B)
        if rng.random() < 0.7:               # a field without a selectable app: the hidden-app pick
            for a in t.apps[f]:
                if a and rec[R.OFF_APP_STATE + a] == 1:
                    rec[R.OFF_APP_STATE + a] = rng.choice([0, 0, 3])
        add("reveal_app", f)
    for _ in range(3):
        a = rng.choice(valid_apps)
        tgt = rec[R.OFF_TARGET]
        if rng.random() < 0.4 and tgt < 0x4B and t.app_field[rec[R.OFF_TARGET_APP]] != -1:
            a = rec[R.OFF_TARGET_APP]          # gaining the target app: the retarget / completion branch
            rec[R.OFF_FIELD_STATE + tgt] = 2
        add("gain_app", a)
    for _ in range(3):
        add("complete_field", rng.choice(fields + sorted(R.SPECIAL_FIELDS)), rng.choice([0, 1]))
    add("check_breakthrough")
    add("selectable")
    add("hyper_app")
    add("rival_tiers")
    add("own_best_tier", rng.randrange(42))
    for _ in range(2):
        add("tech_value", rng.choice([x for x in valid_apps if x > 0]))
    add("choose")
    add("select")
    add("human_choices")
    return ops


def build_world(idx: int, t: R.Tables) -> tuple:
    """A random world."""
    rng = random.Random(9100 + idx)
    n = rng.randint(1, 5)
    recs = [rand_rec(rng, t, True) for _ in range(n)]
    opts = R.Options(tactical_combat_off=rng.choice([0, 0, 1]), invader_attacks=rng.choice([0, 1]),
                     civilization_level=rng.choice([0, 1, 2]), difficulty=rng.choice([0, 1, 2, 3, 4, 4]),
                     stardate_x10=rng.choice([35000, 35100, 35149, 35150, 34999, 36000, rng.randrange(65536)]))
    world = World(recs, opts, rng.getrandbits(32))
    p = rng.randrange(n)
    return world, p, rng


def chunks(rec) -> list:
    """The non-zero parts of a record as (offset, hex)."""
    return [(off, bytes(rec[off:off + n]).hex()) for off, n in SPANS if any(rec[off:off + n])]


def const_array(lines: list[str], ctype: str, name: str, items: list[str]) -> str:
    """Adds a constant array and returns the initialiser that refers to it. Constant data instead of nested
    std::vector initialisers: those made MSVC use more than 5 GB of memory for every file that includes the cases."""
    if not items:
        return "{}"
    lines.append(f"inline constexpr {ctype} {name}[] = {{" + ", ".join(items) + "};")
    return name


def emit(count: int, path: Path) -> int:
    """Writes the case file."""
    t, ai = RR.load()
    lines = ["// Generated by original/tools/research_unit_cases.py from the model (original/tools/research.py): synthetic",
             "// research cases (invented values, no game data). Do not edit by hand.",
             "#pragma once", "#include <cstdint>", "#include <span>", "",
             "namespace openmoo2::sim::research_cases {", "",
             "struct Chunk { std::uint16_t off; const char* hex; };",
             "struct Diff { std::uint8_t player; std::uint16_t off; std::uint8_t value; };",
             "struct Eff { std::uint8_t kind; std::uint8_t player; std::int32_t value; };",
             "struct Op {", "    std::uint8_t code; std::int32_t player; std::int64_t x; std::int64_t y; bool error;",
             "    std::int64_t result; std::uint32_t rng; std::span<const std::int32_t> list; std::span<const Diff> diffs;",
             "    std::span<const Eff> effects;", "};",
             "struct Case {", "    const char* name; int tactical_off; int invaders; int civ; int difficulty;",
             "    std::int64_t stardate; std::uint32_t seed; std::span<const std::span<const Chunk>> records;",
             "    std::span<const Op> ops;", "};", "",
             "// Operation codes: " + ", ".join(f"{i} {n}" for n, i in OP.items()) + "."]
    total_ops = 0
    table = []
    for idx in range(count):
        world, p, rng = build_world(idx, t)
        ops = pick_ops(rng, world, p, t)
        o = world.opts
        recs = [const_array(lines, "Chunk", f"kChunks{idx}_{i}", [f'{{{off}, "{h}"}}' for off, h in chunks(r)])
                for i, r in enumerate(world.recs)]
        records = const_array(lines, "std::span<const Chunk>", f"kRecords{idx}", recs)
        rows = []
        for code, x, y in ops:
            res = run_op(world, p, code, x, y, t, ai)
            if res is None:
                continue
            err, result, lst, rstate, diffs, effects = res
            key = f"{idx}_{len(rows)}"
            ls = const_array(lines, "std::int32_t", f"kList{key}", [str(v) for v in lst])
            d = const_array(lines, "Diff", f"kDiffs{key}", [f"{{{i},{off},{v}}}" for i, off, v in diffs])
            e = const_array(lines, "Eff", f"kEffects{key}", [f"{{{k},{pl},{v}}}" for k, pl, v in effects])
            rows.append(f"    {{{OP[code]}, {p}, {x}LL, {y}LL, {'true' if err else 'false'}, {result}LL, {rstate}U, "
                        f"{ls}, {d}, {e}}},")
            total_ops += 1
        lines += [f"inline constexpr Op kOps{idx}[] = {{", *rows, "};"]
        table.append(f'    {{"w{idx}", {o.tactical_combat_off}, {o.invader_attacks}, {o.civilization_level}, '
                     f"{o.difficulty}, {o.stardate_x10}LL, {world.seed}U, {records}, kOps{idx}}},")
    lines += ["", "inline constexpr Case kCases[] = {", *table, "};", "",
              "inline std::span<const Case> all() {", "    return kCases;", "}", "",
              "}  // namespace openmoo2::sim::research_cases", ""]
    path.write_text("\n".join(lines), encoding="utf-8", newline="\n")
    return total_ops


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/research_cases.inc")
    ap.add_argument("--random", type=int, default=80, help="number of random worlds")
    a = ap.parse_args()
    n = emit(a.random, a.out)
    print(f"{a.random} worlds, {n} operations -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
