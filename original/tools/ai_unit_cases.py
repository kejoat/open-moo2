# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/ai_cases.inc: synthetic AI planner cases for the C++ unit tests (issue #140).

    py -3 -I original/tools/ai_unit_cases.py [--out tests/sim/ai_cases.inc] [--random N]

Every case is a set of byte writes into the tables of an otherwise empty game (invented values, no game data; the
economy cases' random worlds plus AI specifics: stars with orbits and coordinates, treaties, ranges, techs, ships,
queues) plus the results of the models (ai_buildings.py, ai_data.py, ai_needs.py, ai_colonies.py; verified against the
original by the routine oracle) for these stages, each run on a fresh copy of the world:

    can       can_build of every live colony for a list of queue items
    score     building_score of every live colony and building id 0..48 (data pass tables injected)
    weights   the 51 weights of the colony draw (injected tables)
    choose    the draw for every live colony, highest first (changed bytes + generator state)
    data      the data pass (all its tables and the star table bytes it changes)
    needs     the empire needs table (strengths injected) and the generator state
    sort      the library sort with each of the five pop comparators on every colony's pops
    before    war level, new-tech queues, freighter top-up and buying of every AI empire (changed bytes, generator)
    jobs      collect + before + the job steps of every AI empire, highest first, without building choices
    plan      the same with the real data pass and the colony building choice hook

The C++ test applies the writes, runs the port and must reproduce every list, byte and the generator state.
"""
from __future__ import annotations

import argparse
import copy
import random
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_colonies as AC  # noqa: E402
import ai_data as AD  # noqa: E402
import ai_needs as AN  # noqa: E402
import economy as E  # noqa: E402
import economy_unit_cases as EU  # noqa: E402
from economy_unit_cases import T_COL, T_PLANET, T_PLAYER, T_SHIP, T_STAR  # noqa: E402

STAGES = ("can", "score", "weights", "choose", "data", "needs", "sort", "before", "jobs", "plan")
ITEMS = list(range(1, 49)) + [0, 49, 100, -1, -2, -3, -4, -5, -6, -7, -15, -37, -38, -50, -51, -52, -55, -100, -101,
                              -103, -20, -16, 0x7FFF]
TRIGGER = (0xFFDA, 0xFFFD, 0xFFFE, 0xFFFF)
STAR_COUNT = 8


def extend(case: EU.Case, rnd: random.Random) -> int:
    """Adds the AI specifics to one of the economy builder's random worlds; returns the number of stars used."""
    g, w = case.g, case.w
    npl, ncol = g.num_players, g.num_colonies
    g.num_ships = rnd.randint(0, 24)
    g.num_stars = STAR_COUNT
    # players
    for p in range(npl):
        if rnd.random() < 0.8:
            w(T_PLAYER, p, 0x28, 1, rnd.choice([100, 0, 1, 2, 3, 4, 5, 6]) if p else 100)
        w(T_PLAYER, p, 0x24, 1, 1 if rnd.random() < 0.12 else 0)
        w(T_PLAYER, p, 0x324, 2, rnd.choice([0, 1, 2, 3, 4, 5, 7, 9]))
        w(T_PLAYER, p, 0x59D, 1, rnd.choice([0, 0, 1]))
        w(T_PLAYER, p, 0x5A0, 1, rnd.choice([0, 1, 1]))
        w(T_PLAYER, p, 0x323, 1, rnd.choice([0, 0, 1]))
        w(T_PLAYER, p, 0x32, 4, rnd.choice([-50, 0, 49, 100, 1499, 1500, 2000, 3000, 20000, rnd.randint(0, 6000)]))
        w(T_PLAYER, p, 0x8A8, 1, rnd.choice([0, 0, 1, 0xFF, 25]))
        w(T_PLAYER, p, 0x3A, 2, rnd.randint(0, 12))
        w(T_PLAYER, p, 0x3C, 2, rnd.randint(0, 12))
        w(T_PLAYER, p, 0x36, 2, rnd.choice([0, 0, 3, 8]))
        for k in range(npl):
            w(T_PLAYER, p, 0x584 + k, 1, rnd.choice([0, 1]))
            w(T_PLAYER, p, 0x627 + k, 1, rnd.choice([0, 1, 2, 3, 4, 5, 6, 4, 0]))
            w(T_PLAYER, p, 0xE57 + k, 1, rnd.choice([0, 0, 1, 2, 5, 0x41, 63]))
        for t in range(0x111):                    # technologies (state 3 = known), also the ones outside the table
            if rnd.random() < 0.35:
                w(T_PLAYER, p, 0x117 + t, 1, 3)
        for off in (0x1D1, 0x14E, 0x140, 0x1D4, 0x184, 0x15C, 0x11D, 0x11E, 0x11F, 0x12D, 0x17E, 0x125):
            w(T_PLAYER, p, off, 1, rnd.choice([0, 3, 3]))
        for slot in range(11):                    # ship design slots: hull class at +0x10, kind at +0x11
            o = 0x326 + 0x63 * slot
            w(T_PLAYER, p, o + 0x10, 1, rnd.randint(0, 8))
            w(T_PLAYER, p, o + 0x11, 1, rnd.choice([0, 0, 1, 2, 3, 4]))
    start0 = case.initial_game()
    ai_players = [p for p in range(npl) if start0.players.u8(p, 0x28) != 100]
    for c in range(ncol):                         # most colonies belong to an AI empire
        if ai_players and rnd.random() < 0.7:
            w(T_COL, c, 0, 1, rnd.choice(ai_players))
    # stars: coordinates, lanes, wormholes, masks
    coords = [(rnd.randint(0, 200), rnd.randint(0, 200)) for _ in range(STAR_COUNT)]
    for s in range(STAR_COUNT):
        w(T_STAR, s, 0xF, 2, coords[s][0])
        w(T_STAR, s, 0x11, 2, coords[s][1])
        for k in range(9):
            w(T_STAR, s, 0x1F + k, 1, rnd.choice([0, 0, 0, 0xFF, rnd.randrange(256)]) if rnd.random() < 0.4 else 0)
        w(T_STAR, s, 0x29, 1, rnd.choice([0xFF, 0xFF, rnd.randrange(STAR_COUNT)]))
        w(T_STAR, s, 0x2A, 1, rnd.choice([0, 0, 0, 1, 2, 4, 3]))
        w(T_STAR, s, 0x38, 1, rnd.choice([0, 0xFF, rnd.randrange(1 << npl)]))
        w(T_STAR, s, 0x39, 1, rnd.choice([0, 1, 2, rnd.randrange(1 << npl)]))
        w(T_STAR, s, 0x34, 1, rnd.choice([0, 0, 5, 0xFF]))
        for p in range(8):
            w(T_STAR, s, 0x67 + p, 1, rnd.choice([0xFF, 0xFF, 0xFF, 8 + rnd.randrange(npl), 9, 3]))
    # planets: kind and flags, then the orbit lists of the stars from the planets' stars
    nplanets = ncol + 3
    for pid in range(nplanets):
        w(T_PLANET, pid, 4, 1, rnd.choice([0, 1, 2, 3, 3]))
        w(T_PLANET, pid, 0x10, 1, rnd.choice([0, 0, 2, 1]))
        if rnd.random() < 0.5:
            w(T_PLANET, pid, 2, 1, rnd.randrange(STAR_COUNT))
    start = case.initial_game()
    orbit = {s: [] for s in range(STAR_COUNT)}
    for pid in range(nplanets):
        st = start.planets.u8(pid, 2)
        if len(orbit[st]) < 5:
            orbit[st].append(pid)
    for s in range(STAR_COUNT):
        for k in range(5):
            w(T_STAR, s, 0x4A + 2 * k, 2, orbit[s][k] if k < len(orbit[s]) else 0xFFFF)
    # colonies: the rest of the queue, repeat markers, ship codes
    for c in range(ncol):
        for k in range(2, 7):
            if rnd.random() < 0.5:
                w(T_COL, c, 0x115 + 2 * k, 2, rnd.choice([0xFFFF, 0xFFFF, 0xFFF6, rnd.randint(1, 48), 0xFFFD, 0xFFFE]))
        if rnd.random() < 0.5:
            w(T_COL, c, 0x115, 2, rnd.choice([0xFFDA, 0xFFDA, 0xFFFD, 0xFFFE, 0xFFFF, 0xFFDB, rnd.randint(1, 48),
                                              0x10000 - 50 - rnd.randint(0, 3), 0x10000 - 100 - rnd.randint(0, 3),
                                              0x10000 - 4, 0x10000 - 6, 0xFFF1]))
        w(T_COL, c, 0x125, 2, rnd.choice([0, 20, 90, 150, 400, 900, 3000]))
    # ships
    for sh in range(g.num_ships):
        owner = rnd.choice([0xFF] + list(range(npl)) * 3)
        w(T_SHIP, sh, 0x63, 1, owner)
        mode = rnd.choice([0, 0, 1, 1, 2, 3, 4, 5, 6]) if owner != 0xFF else 5   # a free slot is mode 5
        w(T_SHIP, sh, 0x64, 1, mode)
        if mode == 0:
            w(T_SHIP, sh, 0x65, 2, rnd.randrange(STAR_COUNT))
        elif mode == 1:
            w(T_SHIP, sh, 0x65, 2, 500 + rnd.randrange(STAR_COUNT))
            w(T_SHIP, sh, 0x6D, 1, rnd.choice([0, 1, 3, 8, 9, 10, 14]))
        else:
            s = rnd.randrange(STAR_COUNT + 1)
            x, y = coords[s] if s < STAR_COUNT and rnd.random() < 0.8 else (rnd.randint(0, 200), rnd.randint(0, 200))
            w(T_SHIP, sh, 0x67, 2, x)
            w(T_SHIP, sh, 0x69, 2, y)
        w(T_SHIP, sh, 0x10, 1, rnd.randint(0, 8))
        w(T_SHIP, sh, 0x11, 1, rnd.choice([0, 0, 0, 1, 2, 3]))
        w(T_SHIP, sh, 0x5E, 2, rnd.choice([0, 40, 120, 600, 2500]))
    return STAR_COUNT


def inject_data(rnd: random.Random, g: "E.Game") -> AD.AiDataTables:
    """Random tables of the data pass (the building choice reads them as input)."""
    a = AD.AiDataTables()
    for c in range(g.num_colonies):
        rec = [rnd.choice([0, 1, 2, 3]), rnd.choice([0, 3, 8, 12, 25, 40]), rnd.choice([0, 1]), 0, rnd.choice([0, 0, 1]),
               rnd.choice([0, 0, 1]), rnd.choice([0, 1, 2])]
        a.colony_info[c * 7:c * 7 + 7] = bytes(rec)
    for s in range(g.num_stars):
        base = s * AD.STAR_INFO_STRIDE
        a.star_info[base] = rnd.randint(0, 5)
        for p in range(8):
            for k in range(6):
                a.star_info[base + 1 + p * 6 + k] = rnd.choice([0, 0, 1, 2, 3, 5])
    a.fill_views(g.num_colonies, g.num_stars, g.num_players)
    return a


def live(g: "E.Game") -> list:
    return [c for c in range(g.num_colonies) if g.colonies.i8(c, 0) >= 0]


def changed(base: "E.Game", g: "E.Game", tables=("colonies", "players", "stars", "ships")) -> list:
    """The bytes that differ between two states, per table."""
    ids = {"colonies": T_COL, "planets": T_PLANET, "stars": T_STAR, "players": T_PLAYER, "ships": T_SHIP}
    out = []
    for name in tables:
        a, b = getattr(base, name), getattr(g, name)
        for i in range(a.count):
            ra, rb = a.record(i), b.record(i)
            if ra != rb:
                out += [(ids[name], i, o, rb[o]) for o in range(a.size) if ra[o] != rb[o]]
    return out


def hexof(*parts) -> str:
    """All parts joined as one hex string."""
    return b"".join(bytes(p) for p in parts).hex()


def run_stages(case: EU.Case, rnd: random.Random) -> dict:
    """Each stage: (diffs, rng state, list of ints, hex)."""
    out: dict = {}
    base = case.initial_game()
    npl, ncol, ns = base.num_players, base.num_colonies, base.num_stars

    def fresh(calc: bool = True) -> "E.Game":
        """A copy of the invented start world, by default with the colonies calculated."""
        g = case.initial_game()
        if calc:
            E.all_colony_calculations(g)
        g.rng.seed(case.seed)
        return g

    inj_rnd = random.Random(rnd.getrandbits(32))
    injected = inject_data(inj_rnd, base)
    inj_hex = hexof(injected.colony_info[:ncol * 7], injected.star_info[:ns * AD.STAR_INFO_STRIDE])
    out["inject"] = ([], 0, [], inj_hex)

    g = fresh()
    can = lambda c, b: B.can_build(g, c, b)  # noqa: E731
    out["can"] = ([], 0, [can(c, it) for c in live(g) for it in ITEMS], "")
    out["score"] = ([], 0, [B.building_score(g, injected, c, b, lambda cc: B.colony_is_conquered(g, cc)) for c in live(g) for b in range(49)], "")
    out["weights"] = ([], 0, [x for c in live(g) for x in B.choice_weights(g, injected, c, can)], "")
    g = fresh()
    for c in range(ncol - 1, -1, -1):
        if g.colonies.i8(c, 0) >= 0:
            B.choose_colony_building(g, injected, c, lambda cc, b: B.can_build(g, cc, b))
    out["choose"] = (changed(base, g), g.rng.state, [], "")

    g = fresh(False)
    data = AD.compute(g)
    # the data pass is also what the needs and the planner read
    out["data"] = (changed(base, g, ("stars",)), g.rng.state, [],
                   hexof(data.colony_info[:ncol * 7], data.star_info[:ns * AD.STAR_INFO_STRIDE],
                         data.player_info[:npl * AD.INFO_STRIDE], data.enroute_ships[:ns * 80],
                         data.enroute_human[:ns * 10], data.star_range[:ns], data.star_range_ext[:ns]))

    g = fresh(False)
    data = AD.compute(g)
    nships = g.num_ships
    strengths = bytearray()
    for _ in range(nships * 8):
        strengths += rnd.choice([0, 1, 7, 100, 900, 4000, 0xFFFF, rnd.randrange(65536)]).to_bytes(2, "little")
    nm = AN.compute_empire_needs(g, AN.AiInfo(data.player_info), bytes(strengths))
    out["needs"] = ([], g.rng.state, [], hexof(nm.m))
    out["strengths"] = ([], 0, [], bytes(strengths).hex())

    # the library sort with the five comparators
    sort_lists: list = []
    g = fresh()
    for c in range(ncol):
        if g.colonies.i8(c, 0) < 0:
            continue
        n = g.colonies.u8(c, 0x0A)
        owner = g.colonies.i8(c, 0)
        ai = AC.Ai(g, owner)
        e = AC.Entry(c)
        e.poll = rnd.choice([0, 3, 9])
        ai.sort_colony, ai.sort_entry = c, e
        for which, cmp in enumerate((ai.cmp_fixed, ai.cmp_fi, ai.cmp_ri, ai.cmp_fri, ai.cmp_fir)):
            start = rnd.choice([0, 0, 1, 2]) if n > 2 else 0
            sub = n - start
            before = [ai.word(c, start + k) for k in range(sub)]
            ai.sort_pops(c, start, sub, cmp)
            res = [ai.word(c, start + k) for k in range(sub)]
            for k, v in enumerate(before):
                ai.set_word(c, start + k, v)
            sort_lists += [c, which, start, e.poll, sub] + res
    out["sort"] = ([], 0, sort_lists, "")

    for stage in ("before", "jobs", "plan"):
        g = fresh()
        pr = random.Random(rnd.getrandbits(32))
        if stage == "plan":
            data = AD.compute(g)
        # inputs for the C++ side: per empire the freighter hint (0 none, 1 true, 2 false), then per colony the
        # priority flag (the "before" and "jobs" stages; the "plan" stage takes them from its own data pass)
        hints = [pr.choice([0, 0, 1, 2]) for _ in range(g.num_players)]
        prio = [pr.choice([0, 0, 1]) for _ in range(g.num_colonies)]
        for p in range(g.num_players - 1, -1, -1):
            if not g.is_ai(p):
                continue
            ai = AC.Ai(g, p)
            ai.freighter_hint = (None, True, False)[hints[p]]
            if stage == "plan":
                ai.priority = {c: data.colony_info[c * 7 + 5] for c in range(g.num_colonies)}
            else:
                ai.priority = {c: prio[c] for c in range(g.num_colonies)}
            ai.collect()
            ai.before_jobs()
            if stage == "before":
                continue
            if stage == "plan":
                def colony_step(a, entry, _g=g, _d=data):
                    c = entry.c
                    if _g.colonies.u8(c, 6) == 0 and _g.colonies.u8(c, 0x0A) != 0 and _g.colonies.u16(c, 0x115) in TRIGGER:
                        B.choose_colony_building(_g, _d, c, lambda cc, b: B.can_build(_g, cc, b))
                ai.jobs(building_hooks=(lambda a: None, colony_step))
            else:
                ai.jobs()
        out[stage] = (changed(base, g), g.rng.state, hints + prio, "")
    return out


_RECALLS = [0]
_ORIG_RECALC = AC.Ai.recalc


def _guarded_recalc(self, c: int) -> None:
    """Skips a case whose model loop does not end."""
    _RECALLS[0] += 1
    if _RECALLS[0] > 4000:
        raise RuntimeError("the model's blockaded job loop does not end for these invented values")
    _ORIG_RECALC(self, c)


AC.Ai.recalc = _guarded_recalc


def build_case(idx: int) -> tuple:
    """A world whose stages all run in the model (a model error from invented values means: try the next seed)."""
    for attempt in range(40):
        seed = idx + 1000 * attempt
        case = EU.build_random(seed)
        rnd = random.Random(8000 + seed)
        extend(case, rnd)
        _RECALLS[0] = 0
        try:
            res = run_stages(case, rnd)
        except (IndexError, ValueError, ZeroDivisionError, KeyError, OverflowError, RuntimeError) as exc:
            print(f"case {idx}: seed {seed} rejected ({type(exc).__name__}: {exc})", file=sys.stderr)
            continue
        return case, res, random.Random(9000 + seed)
    raise RuntimeError(f"no usable world for case {idx}")


def const_array(lines: list[str], ctype: str, name: str, items: list[str]) -> str:
    """Adds a constant array and returns the initialiser that refers to it. Constant data instead of nested
    std::vector initialisers: those made MSVC use more than 5 GB of memory for every file that includes the cases."""
    if not items:
        return "{}"
    lines.append(f"inline constexpr {ctype} {name}[] = {{" + ", ".join(items) + "};")
    return name


def emit(cases: list, path: Path) -> None:
    """Writes the cases as a C++ header."""
    lines = ["// Generated by original/tools/ai_unit_cases.py from the models (original/tools/ai_*.py): synthetic AI planner",
             "// cases (invented values, no game data). Do not edit by hand.",
             "#pragma once", "#include <cstdint>", "#include <span>", "",
             "namespace openmoo2::sim::ai_cases {", "",
             "struct Write { std::uint8_t table; std::uint16_t rec; std::uint16_t off; std::uint8_t size; "
             "std::uint32_t value; };",
             "struct Diff { std::uint8_t table; std::uint16_t rec; std::uint16_t off; std::uint8_t value; };",
             "struct Stage { std::span<const Diff> diffs; std::uint32_t rng; std::span<const std::int32_t> list; const char* hex; };",
             "struct Case {", "    const char* name; int players; int colonies; int ships; int stars; int difficulty;",
             "    std::uint32_t seed; std::span<const Write> writes;",
             "    Stage inject, strengths, " + ", ".join(STAGES) + ";", "};", "",
             "// Table ids: 0 colonies, 1 planets, 2 stars, 3 leaders, 4 players, 5 events, 6 ships."]
    table = []
    for i, (case, res) in enumerate(cases):
        g = case.g
        writes = const_array(lines, "Write", f"kWrites{i}", [f"{{{t},{r},{o},{s},{v}U}}" for t, r, o, s, v in case.writes])
        stages = []
        for name in ("inject", "strengths") + STAGES:
            diffs, rng, lst, hx = res[name]
            d = const_array(lines, "Diff", f"kDiffs{i}_{name}", [f"{{{t},{r},{o},{v}}}" for t, r, o, v in diffs])
            n = const_array(lines, "std::int32_t", f"kList{i}_{name}", [str(x) for x in lst])
            stages.append(f'     {{{d}, {rng}U, {n}, "{hx}"}}')
        table.append(f'    {{"{case.name}", {g.num_players}, {g.num_colonies}, {g.num_ships}, {g.num_stars}, '
                     f"{g.difficulty}, {case.seed}U, {writes},\n" + ",\n".join(stages) + "},")
    lines += ["", "inline constexpr Case kCases[] = {", *table, "};", "",
              "inline std::span<const Case> all() {", "    return kCases;", "}", "",
              "}  // namespace openmoo2::sim::ai_cases", ""]
    path.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/ai_cases.inc")
    ap.add_argument("--random", type=int, default=16, help="number of random worlds")
    a = ap.parse_args()
    cases = []
    for i in range(a.random):
        case, res, _ = build_case(i)
        case.name = f"ai{i}"
        cases.append((case, res))
    emit(cases, a.out)
    print(f"{len(cases)} cases -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
