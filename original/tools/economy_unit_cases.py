# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/economy_cases.inc: synthetic economy cases for the C++ unit tests (issue #96).

    py -3 -I original/tools/economy_unit_cases.py [--out tests/sim/economy_cases.inc]

Every case is a set of byte writes into the tables of an otherwise empty game (invented values, no game data) plus the
results of the model (economy.py, verified against the original) for six stages: the colony step alone, the
colony step + food shipping + growth, the whole colony pass, the turn application without and with production and the turn (pass, apply,
pass) with the generator seed of the case. The results
are the bytes of the colony and player tables that differ from the start, the generator state and the effect list. The
C++ test applies the writes, runs its own port and must reproduce them exactly.
"""
from __future__ import annotations

import argparse
import copy
import random
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402

T_COL, T_PLANET, T_STAR, T_LEADER, T_PLAYER, T_EVENT, T_SHIP = range(7)
TABLE_NAMES = ("colonies", "planets", "stars", "leaders", "players", "events", "ships")
EFFECT_KINDS = {"pop removed": 0, "integrated": 1, "starvation": 2, "pop replaced": 3, "no room": 4,
                "remove_building": 5, "destroy_colony": 6, "add_building": 7, "fix_queue": 8, "autobuild": 9,
                "check_can_build": 10, "delete_obsolete_planets": 11, "ship_completion": 12, "delete_from_queue": 13}
QUEUE_CODES = [0xFFFF, 0xFFFE, 0xFFFD, 0xFFF1, 0xFFF9, 0xFFFA, 0xFFFB, 0xFFFC, 0xFFDB, 0xFFF0, 0xFFF5, 0xFFF6, 0xFFF2]


class Case:
    """A game plus the list of writes that made it (the C++ test replays the list)."""

    def __init__(self, name: str, players: int, colonies: int, ships: int, difficulty: int, seed: int,
                 spy_added: bool) -> None:
        """One invented economy world with its tables."""
        def tab(i, size, count):
            return E.Table(bytearray(size * count), size, count)

        self.name, self.seed, self.spy_added = name, seed, spy_added
        self.g = E.Game(tab(0, E.COLONY_SIZE, E.COLONY_SLOTS), tab(0, E.PLANET_SIZE, E.PLANET_SLOTS),
                        tab(0, E.STAR_SIZE, E.STAR_SLOTS), tab(0, E.LEADER_SIZE, E.LEADER_SLOTS),
                        tab(0, E.PLAYER_SIZE, E.PLAYER_SLOTS), tab(0, E.EVENT_SIZE, E.EVENT_SLOTS),
                        tab(0, E.SHIP_SIZE, E.SHIP_SLOTS), colonies, players, ships, difficulty)
        self.tables = (self.g.colonies, self.g.planets, self.g.stars, self.g.leaders, self.g.players, self.g.events,
                       self.g.ships)
        # base state, mirrored by the C++ fixture: free colonies, no star leaders, no employed leaders, free ships
        for c in range(E.COLONY_SLOTS):
            self.g.colonies.w8(c, 0, 0xFF)
        for s in range(E.STAR_SLOTS):
            for k in range(8):
                self.g.stars.w8(s, 0x42 + k, 0xFF)
        for ld in range(E.LEADER_SLOTS):
            self.g.leaders.w8(ld, 0x3A, 0xFF)
        for sh in range(E.SHIP_SLOTS):
            self.g.ships.w8(sh, 0x63, 0xFF)
            self.g.ships.w8(sh, 0x64, 5)
        self.start = [bytes(t.data) for t in self.tables]
        self.writes: list[tuple[int, int, int, int, int]] = []

    def w(self, table: int, rec: int, off: int, size: int, val: int) -> None:
        """Writes a field into a table of the world."""
        val &= (1 << (8 * size)) - 1
        t = self.tables[table]
        o = t.off(rec, off)
        t.data[o:o + size] = val.to_bytes(size, "little")
        self.writes.append((table, rec, off, size, val))

    def initial_game(self) -> "E.Game":
        """The world as a fresh game object."""
        g = copy.deepcopy(self.g)
        for t, raw in zip((g.colonies, g.planets, g.stars, g.leaders, g.players, g.events, g.ships), self.start):
            t.data[:] = raw
        # replay the writes onto the base state
        tabs = (g.colonies, g.planets, g.stars, g.leaders, g.players, g.events, g.ships)
        for table, rec, off, size, val in self.writes:
            o = tabs[table].off(rec, off)
            tabs[table].data[o:o + size] = val.to_bytes(size, "little")
        return g


def pop_word(race, origin, job, working=True, flagged=False) -> int:
    """The packed record of one colonist."""
    return race | (origin << 4) | (job << 7) | (0x200 if working else 0) | (0x400 if flagged else 0)


def build_random(idx: int) -> Case:
    """A random world."""
    rnd = random.Random(7000 + idx)
    npl = rnd.randint(2, 4)
    ncol = rnd.randint(3, 8)
    nships = rnd.randint(0, 10)
    case = Case(f"random{idx}", npl, ncol, nships, rnd.randint(0, 4), rnd.getrandbits(32), bool(rnd.getrandbits(1)))
    w = case.w
    nstars = 4
    # players
    for p in range(npl):
        w(T_PLAYER, p, 0x28, 1, 100 if (p == 0 or rnd.random() < 0.4) else 0)
        w(T_PLAYER, p, 0x31, 1, rnd.choice([0, 5, 10, 25, 40]))
        w(T_PLAYER, p, 0x29, 2, rnd.choice([0xFFFF, 0, 1, 2]))
        w(T_PLAYER, p, 0x36, 2, rnd.randint(0, 25))
        w(T_PLAYER, p, 0x40, 2, rnd.choice([0, 0, 1, 2]))
        w(T_PLAYER, p, 0x32, 4, rnd.randint(0, 5000))
        w(T_PLAYER, p, 0x89F, 1, rnd.randint(0, 7))
        for off in (0x8A0, 0x8A1, 0x8A2, 0x8A3, 0x8A4):
            w(T_PLAYER, p, off, 1, rnd.choice([0, 0, 0xFF, 1, 2, 0xE7 if off == 0x8A0 else 0, 25 if off == 0x8A0 else 0]))
        for off in (0x8A9, 0x8AA, 0x8AB, 0x8AC, 0x8B0, 0x8B1, 0x8B6, 0x8B7, 0x8BD, 0x8B2, 0x8B3):
            w(T_PLAYER, p, off, 1, 1 if rnd.random() < 0.25 else 0)
        for tech in (0x1D, 0x54, 0x6C, 0x71, 0x4B, 0x93, 0xC3, 0x5B, 0xB0, 0xB4, 0x03, 0xC1, 0x6B):
            if rnd.random() < 0.3:
                w(T_PLAYER, p, 0x117 + tech, 1, 3)
        for k in range(1, 0x54):
            if rnd.random() < 0.2:
                w(T_PLAYER, p, 0xC3 + k, 1, 3)
        for r in range(npl):
            if rnd.random() < 0.3:
                w(T_PLAYER, p, 0x63F + 2 * r, 2, rnd.randint(0, 20))
            if rnd.random() < 0.3:
                w(T_PLAYER, p, 0x62F + r, 1, 1)
                w(T_PLAYER, p, 0x5A4 + 2 * r, 2, rnd.randint(-5, 30))
            if rnd.random() < 0.3:
                w(T_PLAYER, p, 0x637 + r, 1, 1)
                w(T_PLAYER, p, 0x5C6 + 2 * r, 2, rnd.randint(-5, 30))
            w(T_PLAYER, p, 0xE57 + r, 1, rnd.randint(0, 5))
        for k in range(rnd.randint(0, 2)):
            w(T_PLAYER, p, 0x40, 2, k + 1)
            w(T_PLAYER, p, 0x3E + 4 * (k + 1), 4, rnd.randint(0, nstars * 3 + 1) << 8)
    # leaders
    leader_of_star = {}
    for ld in range(E.LEADER_SLOTS):
        if rnd.random() < 0.35:
            emp = rnd.randrange(npl)
            w(T_LEADER, ld, 0x3A, 1, emp)
            w(T_LEADER, ld, 0x39, 1, rnd.choice([0, 1, 1, 2, 3]))
            w(T_LEADER, ld, 0x24, 2, rnd.choice([0, 80, 200, 400, 700, 1200]))
            w(T_LEADER, ld, 0x27, 1, rnd.getrandbits(8))
            w(T_LEADER, ld, 0x2A, 1, rnd.getrandbits(8))
            w(T_LEADER, ld, 0x2B, 1, rnd.getrandbits(8))
            w(T_LEADER, ld, 0x26, 4, rnd.choice([0, 0x40, 0x80, 0x100, 0x200, 0x41, 0x1C0]))
            w(T_LEADER, ld, 0x32, 2, rnd.randint(0, 3000))
            w(T_LEADER, ld, 0x37, 1, 1 if rnd.random() < 0.15 else 0)
            w(T_LEADER, ld, 0x23, 1, rnd.choice([0, 1]))
            w(T_LEADER, ld, 0x35, 2, rnd.randrange(nstars))
    # stars and planets
    for s in range(nstars):
        w(T_STAR, s, 0x2A, 1, rnd.choice([0, 0, 0, 1, 2, 4, 3]))
        w(T_STAR, s, 0x33, 1, 0)
    # one planet per colony, plus spare planets
    nplanets = ncol + 3
    for pl_ in range(nplanets):
        w(T_PLANET, pl_, 0, 2, 0xFFFF)
        w(T_PLANET, pl_, 2, 1, rnd.randrange(nstars))
        w(T_PLANET, pl_, 5, 1, rnd.randint(0, 4))
        w(T_PLANET, pl_, 6, 1, rnd.randint(0, 2))
        w(T_PLANET, pl_, 8, 1, rnd.randint(0, 9))
        w(T_PLANET, pl_, 0x0A, 1, rnd.randint(0, 4))
        w(T_PLANET, pl_, 0x0B, 1, rnd.randint(0, 3))
        w(T_PLANET, pl_, 0x0C, 1, rnd.randint(0, 2))
        w(T_PLANET, pl_, 0x0F, 1, rnd.choice([0, 0, 4, 5, 10, 11]))
    # colonies
    for c in range(ncol):
        own = rnd.randrange(npl)
        star = None
        w(T_COL, c, 0, 1, own)
        w(T_COL, c, 2, 2, c)
        w(T_PLANET, c, 0, 2, c)
        w(T_COL, c, 6, 1, 1 if rnd.random() < 0.08 else 0)
        n = rnd.choice([0, 1, 2, 3, 4, 5, 6, 8, 10, 14])
        w(T_COL, c, 0x0A, 1, n)
        races = [own] * 5 + [r for r in range(npl) if r != own] + [8, 9]
        for k in range(n):
            race = rnd.choice(races)
            origin = rnd.choice([own, race if race < 8 else own, rnd.randrange(npl)])
            w(T_COL, c, 0x0C + 4 * k, 4, pop_word(race, origin, rnd.randint(0, 2), rnd.random() < 0.9,
                                                  rnd.random() < 0.2))
        for b in range(49):
            if rnd.random() < 0.16 or (b == 9 and rnd.random() < 0.6):
                w(T_COL, c, 0x136 + b, 1, 1)
        for off in range(0xB4, 0xC8, 2):
            if rnd.random() < 0.4:
                w(T_COL, c, off, 2, rnd.randint(-900, 900))
        w(T_COL, c, 0xDC, 1, rnd.choice([0, 3, 0xFF]))
        w(T_COL, c, 0x12F, 1, rnd.choice([0, 3, 3, 4]))
        w(T_COL, c, 0x12E, 1, rnd.randint(0, 255))
        w(T_COL, c, 0x130, 2, rnd.randint(0, 6))
        w(T_COL, c, 0x132, 2, rnd.randint(0, 6))
        w(T_COL, c, 0x134, 1, rnd.randint(0, 4))
        w(T_COL, c, 0x135, 1, rnd.randint(0, 4))
        q = rnd.choice(QUEUE_CODES + [rnd.randint(1, 48) for _ in range(8)])
        w(T_COL, c, 0x115, 2, q)
        w(T_COL, c, 0x117, 2, rnd.choice([0xFFFF, 0xFFFF, 0xFFF6, 5]))
        w(T_COL, c, 0x125, 2, rnd.choice([0, 20, 90, 150, 400, 900]))
        w(T_COL, c, 0x12C, 2, rnd.choice([0, 0, 30]))
        w(T_COL, c, 0x129, 1, rnd.choice([0, 1]))
        if rnd.random() < 0.3:
            st = rnd.randrange(nstars)
            w(T_PLANET, c, 2, 1, st)
            lid = rnd.randrange(E.LEADER_SLOTS)
            w(T_LEADER, lid, 0x3A, 1, own)
            w(T_LEADER, lid, 0x37, 1, 0)
            w(T_STAR, st, 0x42 + own, 1, lid)
        leader_of_star[c] = star
    # events: records 16, 17 target a colony, 24, 25 a star
    for rec, tgt in ((16, ncol), (17, ncol), (24, nstars), (25, nstars)):
        if rnd.random() < 0.5:
            w(T_EVENT, rec, 1, 1, rnd.choice([0, 2, 4, 6, 1]))
            w(T_EVENT, rec, 3, 2, rnd.randrange(tgt))
    # ships
    for s in range(nships):
        w(T_SHIP, s, 0x63, 1, rnd.choice([0xFF] + list(range(npl)) * 2))
        w(T_SHIP, s, 0x64, 1, rnd.randint(0, 6))
        w(T_SHIP, s, 0x10, 1, rnd.randint(0, 5))
        w(T_SHIP, s, 0x11, 1, rnd.choice([0, 0, 1]))
        w(T_SHIP, s, 0x1A, 1, rnd.choice([0, 0x10, 0x10, 0]))
        w(T_SHIP, s, 0x80, 1, rnd.choice([0, 0, 1]))
    return case


def build_basic() -> Case:
    """A readable hand-made case: one human empire, one colony with every job, a few buildings."""
    case = Case("basic", 2, 1, 0, 2, 0x1234, False)
    w = case.w
    w(T_PLAYER, 0, 0x28, 1, 100)
    w(T_PLAYER, 0, 0x89F, 1, 2)
    w(T_PLAYER, 0, 0x31, 1, 10)
    w(T_PLAYER, 0, 0x29, 2, 0)
    w(T_PLANET, 0, 0, 2, 0)
    w(T_PLANET, 0, 2, 1, 0)
    w(T_PLANET, 0, 5, 1, 2)
    w(T_PLANET, 0, 6, 1, 1)
    w(T_PLANET, 0, 8, 1, 7)
    w(T_PLANET, 0, 0x0A, 1, 2)
    w(T_PLANET, 0, 0x0B, 1, 3)
    w(T_COL, 0, 0, 1, 0)
    w(T_COL, 0, 2, 2, 0)
    w(T_COL, 0, 0x0A, 1, 5)
    for k, job in enumerate((0, 0, 1, 1, 2)):
        w(T_COL, 0, 0x0C + 4 * k, 4, pop_word(0, 0, job))
    for b in (9, 4, 7):
        w(T_COL, 0, 0x136 + b, 1, 1)
    w(T_COL, 0, 0x115, 2, 0xFFFE)
    return case


def results(case: Case) -> dict:
    """Run the model for the four stages; each result is the changed bytes of the colony and player tables."""
    out = {}

    def changed(g: "E.Game") -> list[tuple[int, int, int, int]]:
        """The bytes the run changed."""
        d = []
        for ti, (tab, start) in enumerate(((g.colonies, case.start[0]), (g.players, case.start[4]))):
            t = (T_COL, T_PLAYER)[ti]
            base = case.initial_game()
            ref = (base.colonies, base.players)[ti]
            for i in range(tab.count):
                a, b = ref.record(i), tab.record(i)
                if a != b:
                    d += [(t, i, o, b[o]) for o in range(tab.size) if a[o] != b[o]]
        return d

    g = case.initial_game()
    for c in E.live_colonies(g):
        E.colony_pass(g, c)
    out["colony"] = (changed(g), None, [])
    g = case.initial_game()
    E.all_colony_calculations(g)
    out["pass"] = (changed(g), None, [])
    g = case.initial_game()
    for c in E.live_colonies(g):
        E.colony_pass(g, c)
    for p in range(g.num_players):
        E.food_shipping(g, p)
    for c in E.live_colonies(g):
        E.population_growth(g, c)
        E.specialty(g, c)
    out["growth"] = (changed(g), None, [])
    g = case.initial_game()
    E.all_colony_calculations(g)
    g.rng.seed(case.seed)
    for c in range(g.num_colonies):
        if g.colonies.i8(c, 0) != -1 and g.colonies.u8(c, 6) == 0:
            E.apply_colony_changes(g, c, False, case.spy_added)
    out["apply_np"] = (changed(g), g.rng.state, [effect(e) for e in g.effects])
    g = case.initial_game()
    E.all_colony_calculations(g)
    g.rng.seed(case.seed)
    for c in range(g.num_colonies):
        if g.colonies.i8(c, 0) != -1 and g.colonies.u8(c, 6) == 0:
            E.apply_colony_changes(g, c, True, case.spy_added)
    out["apply"] = (changed(g), g.rng.state, [effect(e) for e in g.effects])
    E.all_colony_calculations(g)
    out["turn"] = (changed(g), g.rng.state, [effect(e) for e in g.effects])
    return out


def effect(e: tuple) -> tuple[int, int, int]:
    """One effect as numbers."""
    kind = EFFECT_KINDS[e[2] if e[0] == "message" else e[0]]
    return kind, e[1], e[2] if len(e) > 2 and e[0] != "message" else 0


def const_array(lines: list[str], ctype: str, name: str, items: list[str]) -> str:
    """Adds a constant array and returns the initialiser that refers to it. Constant data instead of nested
    std::vector initialisers: those made MSVC use more than 5 GB of memory for every file that includes the cases."""
    if not items:
        return "{}"
    lines.append(f"inline constexpr {ctype} {name}[] = {{" + ", ".join(items) + "};")
    return name


def emit(cases: list[Case], path: Path) -> None:
    """Writes the cases as a C++ header."""
    lines = ["// Generated by original/tools/economy_unit_cases.py from the model (original/tools/economy.py): synthetic",
             "// economy cases (invented values, no game data). Do not edit by hand.",
             "#pragma once", "#include <cstdint>", "#include <span>", "",
             "namespace openmoo2::sim::economy_cases {", "",
             "struct Write { std::uint8_t table; std::uint16_t rec; std::uint16_t off; std::uint8_t size; "
             "std::uint32_t value; };",
             "struct Diff { std::uint8_t table; std::uint16_t rec; std::uint16_t off; std::uint8_t value; };",
             "struct EffectRec { std::uint8_t kind; std::int32_t colony; std::int32_t value; };",
             "struct Stage { std::span<const Diff> diffs; std::uint32_t rng; std::span<const EffectRec> effects; };",
             "struct Case {", "    const char* name; int players; int colonies; int ships; int difficulty;",
             "    std::uint32_t seed; bool spy_added; std::span<const Write> writes; Stage colony, growth, pass, apply_np, apply, turn;", "};", "",
             "// Table ids: 0 colonies, 1 planets, 2 stars, 3 leaders, 4 players, 5 events, 6 ships."]
    table = []
    for i, case in enumerate(cases):
        res = results(case)
        writes = const_array(lines, "Write", f"kWrites{i}", [f"{{{t},{r},{o},{s},{v}U}}" for t, r, o, s, v in case.writes])
        stages = []
        for stage in ("colony", "growth", "pass", "apply_np", "apply", "turn"):
            diffs, rng, effects = res[stage]
            d = const_array(lines, "Diff", f"kDiffs{i}_{stage}", [f"{{{t},{r},{o},{v}}}" for t, r, o, v in diffs])
            e = const_array(lines, "EffectRec", f"kEffects{i}_{stage}", [f"{{{k},{c},{v}}}" for k, c, v in effects])
            stages.append(f"     {{{d}, {rng if rng is not None else 0}U, {e}}}")
        table.append(f'    {{"{case.name}", {case.g.num_players}, {case.g.num_colonies}, {case.g.num_ships}, '
                     f'{case.g.difficulty}, {case.seed}U, {"true" if case.spy_added else "false"}, {writes},\n'
                     + ",\n".join(stages) + "},")
    lines += ["", "inline constexpr Case kCases[] = {", *table, "};", "",
              "inline std::span<const Case> all() {", "    return kCases;", "}", "",
              "}  // namespace openmoo2::sim::economy_cases", ""]
    path.write_text("\n".join(lines), encoding="utf-8", newline="\n")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "tests/sim/economy_cases.inc")
    ap.add_argument("--random", type=int, default=14, help="number of random cases")
    a = ap.parse_args()
    cases = [build_basic()] + [build_random(i) for i in range(a.random)]
    emit(cases, a.out)
    print(f"{len(cases)} cases -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
