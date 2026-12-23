#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/tactical_cases.inc: generated cases of the tactical battle for the C++ unit tests (issue #187).

    py -3 -I original/tools/tactical_unit_cases.py [--out tests/sim/tactical_cases.inc] [--seed 1] [-n 6]

Pure helpers (angle, facing, arcs, the 100-roll damage average, the flight line, the turn direction) get random
arguments; the computer player's estimates get small invented battles (random ships with beam, torpedo and special
weapons; the played stack battles also with missiles and fighters; no game data) on the memory layout of the model (`tactical_model.py`, verified against the original routine by
routine), whose rule numbers come from data/rules/classic-1.31/combat.rules like the C++ code's. Each battle is written
in the text form of the C++ state (`parse_tactical_state`) with the model's answers: ranges, bearings, move costs, hit
points, expected slot damage, target values, roles, side modes, retreat checks and the legal-move grid.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import combat_rules  # noqa: E402
import tactical_model as TM  # noqa: E402

DD = TM.DATA_DELTA
REC_BASE, STACK_BASE, PLAYER_BASE = 0x500000, 0x510000, 0x520000


def image(tables: dict) -> TM.Mem:
    """A zero memory image with the rule tables at their addresses (the numbers of the rule file)."""
    m = TM.Mem(bytearray(0x600000))
    for w, (kind, reload, flags, dmin, dmax) in enumerate(tables['combat.weapons']):
        b = TM.Tactical.W_BASE + w * 0x1C + DD
        m.w8(b + 12, kind)
        m.w8(b + 13, reload)
        m.w16(b + 18, flags)
        m.w16(b + 20, dmin)
        m.w16(b + 22, dmax)
    for t, v in enumerate(tables['combat.shield_level'][0]):
        m.w16(0x1776C1 + t * 0x3B + DD, v)
    words = tables['combat.range_to_hit'][0] + tables['combat.range_damage'][0] + tables['combat.range_tail'][0]
    for k, v in enumerate(words):
        m.w16(0x175855 + 2 * k + DD, v)
    for a, v in enumerate(tables['combat.armour_bonus'][0]):
        m.w16(0x177642 + a * 0xF + DD, v)
    for k, v in enumerate(tables['combat.hit_radius'][0]):
        m.w16(0x175881 + 2 * k + DD, v)
    for h, (structure, blast) in enumerate(tables['combat.hull_tactical']):
        m.w16(0x178024 + h * 0x24 + DD, structure)
        m.w16(0x17802A + h * 0x24 + DD, blast)
    for kind, row in enumerate(tables['combat.explosion_front']):
        for f, v in enumerate(row):
            m.w16(0xAB756 + 0x6000 + 2 * (25 * kind + f) + DD, v & 0xFFFF)
    for k in range(16):
        m.p16(0x191224 + 2 * k, 100)
    m.w32(TM.G_COMBAT + DD, REC_BASE)
    m.w32(TM.G_STACKS + DD, STACK_BASE)
    m.w32(0x18FF98 + DD, PLAYER_BASE)
    for k in range(TM.GRID_W * TM.GRID_H):
        m.w16(TM.G_GRID + DD + 2 * k, 0xFFFF)
    return m


def weapons_of(tables: dict, kinds: tuple) -> list[int]:
    """Weapon numbers of the given kinds."""
    return [w for w, row in enumerate(tables['combat.weapons']) if w > 0 and row[0] in kinds and w != 0x21]


def make_battle(rnd: random.Random, tables: dict, near: bool = False, stacks: bool = False) -> \
        tuple[TM.Tactical, list[int]]:
    """An invented battle; with `stacks` the ships also carry missiles and fighters (with ammunition) and the sides
    get bomb and beam weapons for their fighters."""
    m = image(tables)
    n = rnd.randrange(3, 6)
    beams, others = weapons_of(tables, (0,)), weapons_of(tables, (1, 2, 4, 5) if stacks else (2, 5))
    if stacks:
        bombs = weapons_of(tables, (3,))
        for p in range(9):
            m.p16(0x191242 + 2 * p, rnd.choice(bombs))
            m.p16(0x191254 + 2 * p, rnd.choice(beams))
    m.p16(TM.G_COUNT, n)
    m.p16(TM.G_COLONY, -1)
    m.p16(TM.G_ATTACKER, 0)
    m.p16(TM.G_DEFENDER, 1)
    m.p16(TM.G_ROUND, rnd.randrange(1, 4))
    m.p16(TM.G_CUR, 1)
    m.p16(0x1918C8, 1)
    m.p16(0x191876, 1)
    for s in range(2):
        m.p8(0x191B4B + s, rnd.choice((0, 1, 2, 3)))
    r0 = m.rec(0)
    m.w8(r0 + 0x24, 5)
    for k in (0x4A, 0x137, 0x42):
        m.w8(r0 + k, 0xFF)
    cells = []
    for i in range(1, n):
        r = m.rec(i)
        while True:
            x, y = (rnd.randrange(20, 50), rnd.randrange(20, 40)) if near else (rnd.randrange(2, 75), rnd.randrange(2, 62))
            if all(abs(x - a) > 3 or abs(y - b) > 3 for a, b in cells):
                break
        cells.append((x, y))
        m.w8(r + 0x20, (i + 1) % 2)
        m.w8(r + 0x21, x)
        m.w8(r + 0x22, y)
        m.w8(r + 0x23, rnd.randrange(16))
        m.w8(r + 0x25, rnd.randrange(6))
        m.w8(r + 0x26, rnd.randrange(6))
        m.w16(r + 0x27, rnd.randrange(0, 30))
        for f in range(4):
            m.w16(r + 0x29 + 2 * f, rnd.randrange(0, 30))
        m.w8(r + 0x31, rnd.randrange(2))
        m.w16(r + 0x34, rnd.randrange(0, 120))
        m.w16(r + 0x36, rnd.randrange(0, 120))
        m.w16(r + 0x38, rnd.randrange(0, 120))
        m.w16(r + 0x3B, rnd.randrange(0, 10))
        m.w16(r + 0x3D, rnd.randrange(0, 14))
        m.w8(r + 0x40, rnd.choice((0, 0, 1, 2)))
        for k in (0x4A, 0x137, 0x42):
            m.w8(r + k, 0xFF)
        for sp in (7, 13, 15, 17, 18, 20, 25):
            if rnd.random() < 0.2:
                m.w8(r + 0x4C + (sp >> 3), m.u8(r + 0x4C + (sp >> 3)) | 1 << (sp & 7))
        for k in range(8):
            if rnd.random() < (0.8 if k < 2 else 0.25):
                s = r + 0x52 + 11 * k
                w = rnd.choice(beams) if rnd.random() < 0.75 else rnd.choice(others)
                cnt = rnd.randrange(1, 5)
                m.w16(s, w)
                m.w8(s + 2, cnt)
                m.w8(s + 3, rnd.randrange(1, 16))
                m.w16(s + 4, rnd.choice((0, 0, 2, 4, 0x20, 0x40)))
                m.w16(s + 6, rnd.randrange(1, 4) if TM.Tactical(m).w_kind(w) in (1, 4) else 0)
                m.w8(s + 8, rnd.choice((1, 1, 1, 0xFF)))
                m.w8(s + 9, cnt)
        m.w16(r + 0xAA, rnd.randrange(10, 400))
        m.w16(r + 0xC0, rnd.randrange(0, 50))
        m.w16(r + 0xC2, rnd.randrange(0, 200))
        for off in (0x100, 0x102, 0x134):
            m.w16(r + off, rnd.randrange(0, 60))
        for k in range(8):
            m.w16(r + 0x104 + 2 * k, rnd.randrange(0, 20))
    return TM.Tactical(m), cells


def state_text(t: TM.Tactical) -> str:
    """A battle state as the text the C++ test parses."""
    m = t.m
    n = m.count()
    out = ['openmoo2-tactical 1']
    for name, va in (('count', TM.G_COUNT), ('colony', TM.G_COLONY), ('attacker', TM.G_ATTACKER),
                     ('defender', TM.G_DEFENDER), ('round', TM.G_ROUND), ('current', TM.G_CUR),
                     ('ai_retreat', 0x1918C8), ('grid_ships', 0x191876)):
        out.append(f'value {name} {m.g16(va)}')
    out.append('array side_mode ' + ' '.join(str(m.g8(0x191B4B + s)) for s in range(15)))
    out.append(f'table ships {TM.REC} {n}')
    for i in range(n):
        out.append(f'record {i} {bytes(m.b[m.rec(i):m.rec(i) + TM.REC]).hex()}')
    return '\n'.join(out) + '\n'


def battle_ops(t: TM.Tactical, rnd: random.Random) -> list[str]:
    """The model's answers on one battle, in an order that keeps the state the same for both sides."""
    m = t.m
    n = m.count()
    ops = []
    for i in range(1, n):
        ops.append(f'offsets {i} = {t.center_offsets(i)[0]}')
        ops.append(f'total_hits {i} = {TM.s32(t.total_hits(i))}')
        for _ in range(3):
            x, y = rnd.randrange(81), rnd.randrange(68)
            ops.append(f'move_cost {i} {x} {y} = {t.move_cost(i, x, y)}')
    for a in range(1, n):
        for b in range(1, n):
            if a == b:
                continue
            ops.append(f'range {a} {b} = {t.range_to_ship(a, b)}')
            ops.append(f'bearing {a} {b} = {t.bearing(a, b)}')
            for k in range(8):
                if m.i16(t.slot(a, k)) != 0:
                    for r in (0, 1, 5, 12):
                        ops.append(f'esd {a} {k} {b} {r} = {t.expected_slot_damage(a, k, b, 0, r)}')
            if m.u8(m.rec(a) + 0x20) != m.u8(m.rec(b) + 0x20):
                ops.append(f'tv {a} {b} 0 = {t.target_value(a, b, 0)}')
                ops.append(f'tv {a} {b} 1 = {t.target_value(a, b, 1)}')
                ops.append(f'role {a} {b} = {t.role(a, b)}')
    for s in (0, 1):
        ops.append(f'retreat {s} = {t.retreat_check(s)}')
        ops.append(f'side_mode {s} = {t.side_mode(s)}')
    t.fill_grid(m.g16(TM.G_CUR))
    total = 0
    for x in range(TM.GRID_W):
        for y in range(TM.GRID_H):
            total = (total + (x * TM.GRID_H + y + 1) * (m.grid(x, y) & 0xFFFF)) & 0xFFFFFFFF
    ops.append(f'grid_sum {m.g16(TM.G_CUR)} = {total}')
    return ops


# invented sizes of the explosion pictures (width, frame count) by kind: the real ones are the player's data
PICTURES = {0: (40, 8), 1: (40, 8), 2: (60, 10), 3: (150, 12), 4: (180, 20)}


def play_case(rnd: random.Random, tables: dict, stacks: bool = False) -> tuple[str, list[str]] | None:
    """A whole battle played by the model (both sides AUTO, effects on) on an invented state: the result, the rounds,
    the random state and the ship records at the end (with `stacks` also the stack records)."""
    import tactical_cases
    import tactical_play
    tactical_play.MemBattle.effect_picture = lambda self, kind: PICTURES[kind]
    t, _cells = make_battle(rnd, tables, near=True, stacks=stacks)
    m = t.m
    n = m.count()
    m.p16(0x1918F6, 1)
    m.w32(TM.G_RNG + DD, rnd.randrange(1 << 32))
    m.p16(0x191998, 2)
    m.p16(TM.G_ROUND, 1)
    for i in range(1, n):
        r = m.rec(i)
        m.w8(r + 0x31, 1)
        m.w8(r + 0x3A, rnd.randrange(4, 11))
        m.w16(r + 0xCA, 20)
        m.w16(r + 0x100, rnd.choice((20, 20, 16, 10)))
        m.w16(r + 0x1E, 0xFFFF)
        m.w16(r + 0xAD, 0xFFFF)
        m.w8(r + 0xAF, rnd.randrange(0, 6))
        m.w8(r + 0x138, m.u8(r + 0x20))
        m.w8(r + 0x40, 0)
        for k in range(8):
            s = r + 0x52 + 11 * k
            if m.i16(s) in (0xD, 0x24):
                m.w16(s, 0)
        if stacks and m.i16(r + 0xC0) >= m.i16(r + 0xAA):
            m.w16(r + 0xC0, 0)            # no ship that is dead from the start (the fire loop would never end)
    read = lambda lin, k: bytes(m.b[lin:lin + k])   # noqa: E731
    text, _keep = tactical_cases.state_text(read, PICTURES)
    lines = [ln for ln in text.splitlines() if not (ln.startswith('array grid ') and set(ln.split()[2:]) <= {'-1'})]
    import combat
    try:
        result, rounds = t.play(40)
    except (NotImplementedError, combat.ModelFault):    # a path not modelled, or invented values the original faults on
        return None
    ships = ''.join(bytes(m.b[m.rec(i):m.rec(i) + TM.REC]).hex() for i in range(n))
    if not stacks:
        return '\n'.join(lines) + '\n', [f'play 40 = {result} {rounds} {m.g32(TM.G_RNG)} {ships}']
    st = bytes(m.b[m.stack(0):m.stack(0) + 300 * 0x1A])
    if not any(st):
        return None                       # nothing was launched: not a stack case
    stack_sum = sum((k + 1) * b for k, b in enumerate(st)) & 0xFFFFFFFF
    return '\n'.join(lines) + '\n', [f'play_stacks 40 = {result} {rounds} {m.g32(TM.G_RNG)} {ships} {stack_sum}']


def pure_ops(rnd: random.Random) -> list[str]:
    """Operations that need no battle."""
    T = TM.Tactical
    import tactical_play as P
    ops = []
    for dx, dy in [(0, 0), (5, 0), (-5, 0), (0, 5), (0, -5), (3, 3), (-3, -3), (3, -3), (-3, 3)] + \
            [(rnd.randrange(-1700, 1700), rnd.randrange(-1400, 1400)) for _ in range(40)]:
        ops.append(f'angle {dx} {dy} = {T.angle(dx, dy)}')
    for _ in range(30):
        x1, y1, x2, y2 = (rnd.randrange(81), rnd.randrange(68), rnd.randrange(81), rnd.randrange(68))
        ops.append(f'facing16 {x1} {y1} {x2} {y2} = {TM.Tactical(TM.Mem(b'')).facing16(x1, y1, x2, y2)}')
    for b in list(range(0, 360, 15)) + [60, 120, 240, 300, 359]:
        ops.append(f'arc {b} = {T.arc_of_bearing(b)}')
    for _ in range(30):
        dmin = rnd.randrange(0, 30)
        dmax = dmin + rnd.randrange(0, 40)
        args = (dmin, dmax, rnd.randrange(-60, 96), rnd.randrange(-80, 80), rnd.randrange(0, 12))
        ops.append('expected ' + ' '.join(map(str, args)) + f' = {T.actual_expected_damage(*args)}')
    for _ in range(25):
        sx, sy, ex, ey = (rnd.randrange(0, 1600) for _ in range(4))
        frac = rnd.random()
        cx, cy = sx + int((ex - sx) * frac), sy + int((ey - sy) * frac)
        step = rnd.choice((2, 6, 12, 0))
        args = (cx, cy, sx, sy, ex, ey, step)
        r = P.MemBattle.interpolate(*args)
        ops.append('interpolate ' + ' '.join(map(str, args)) + f' = {r[0]} {r[1]}')
    for _ in range(20):
        f, g = rnd.randrange(16), rnd.randrange(16)
        ops.append(f'turn_direction {f} {g} = {P.MemBattle.turn_direction(f, g)}')
    return ops


def render(pure: list[str], battles: list[tuple[str, list[str]]]) -> str:
    """The text of tactical_cases.inc."""
    out = ['// Generated by original/tools/tactical_unit_cases.py from the model (original/tools/tactical_model.py,',
           '// tactical_play.py): invented values, no game data. Do not edit by hand.',
           '#pragma once', '', 'namespace openmoo2::sim::tactical_cases {', '',
           '// one "name args = result" per line', 'inline constexpr const char* kPure =']
    out += [f'    "{op}\\n"' for op in pure]
    out[-1] += ';'
    out += ['', 'struct Battle {', '    const char* state;  // parse_tactical_state', '    const char* ops;', '};', '',
            'inline constexpr Battle kBattles[] = {']
    for state, ops in battles:
        out.append('    {R"(' + state + ')",')
        out += [f'     "{op}\\n"' for op in ops]
        out[-1] += '},'
    out += ['};', '', '}  // namespace openmoo2::sim::tactical_cases', '']
    return '\n'.join(out)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('--out', default=str(HERE.parents[1] / 'tests' / 'sim' / 'tactical_cases.inc'))
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('-n', type=int, default=6, help='number of invented battles')
    ap.add_argument('--plays', type=int, default=4, help='number of invented battles played to the end')
    ap.add_argument('--stack-plays', type=int, default=4, help='number of played invented battles with stacks')
    a = ap.parse_args()
    rnd = random.Random(a.seed)
    tables = combat_rules.parse_tables(combat_rules.DEFAULT)
    pure = pure_ops(rnd)
    battles = []
    while len(battles) < a.n:
        t, _cells = make_battle(rnd, tables)
        state = state_text(t)
        try:
            ops = battle_ops(t, rnd)
        except NotImplementedError:
            continue
        battles.append((state, ops))
    plays = 0
    while plays < a.plays:
        case = play_case(rnd, tables)
        if case is not None:
            battles.append(case)
            plays += 1
    plays = 0
    while plays < a.stack_plays:
        case = play_case(rnd, tables, stacks=True)
        if case is not None:
            battles.append(case)
            plays += 1
    Path(a.out).write_text(render(pure, battles), encoding='utf-8', newline='\n')
    print('wrote', a.out, sum(len(o) for _s, o in battles) + len(pure), 'cases')
    return 0


if __name__ == '__main__':
    sys.exit(main())
