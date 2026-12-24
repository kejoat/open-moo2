#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes battle cases for the C++ tactical battle (issue #187, docs/tools/tactical-state.md): the start state of a
captured battle (`tactical_capture.py` dump) in the text form of `openmoo2::sim::parse_tactical_state`, the result,
the rounds and the end state of the same battle played by the original's own code (`oracle/tactical_ref.py`).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\tactical_cases.py DUMPDIR OUTDIR
        [--variants N --seed S] [--mutate] [--rounds R] [--super-fast] [--setup CASE ...]

`--variants N` also writes N variants (the ships moved to random cells and facings with seeds S*1000 .. S*1000+N-1, as
`oracle/tactical_check.py --battle --variants N --seed S`); `--mutate` gives them specials, marines, damage and traits.
`--super-fast` plays in the mode of the original's key Z (word 0x1918E0), whose rules differ (tactical-ai.md 10); `--setup`
plays the battles set up in cases of oracle/tactical_setup_ref.py in the memory of DUMPDIR instead of its own.
A case file is the start state, `expect result R`, `expect rounds N`, a line `=== end` and the end state. The cases
hold the player's game data (records, the effect picture sizes of the installed game): keep them under local/, never
commit them. Set MOO2_REPO_ROOT in a worktree so the installed game is found.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
sys.path.insert(0, str(HERE.parent))

DD = 0x21E000          # Ghidra data VA -> linear address of the dump

# scalar values: name -> (Ghidra VA, size in bytes, signed); the names are those of openmoo2::sim::tactical_values()
VALUES = {
    'count': (0x1918C0, 2, True), 'colony': (0x191878, 2, True), 'attacker': (0x1918AC, 2, True),
    'defender': (0x19188E, 2, True), 'nebula': (0x1918CA, 2, True), 'num_stars': (0x19199A, 2, True),
    'ship_damage_mode': (0x191CB4, 1, False), 'ground_level': (0x191CB0, 1, False), 'round': (0x191890, 2, True),
    'current': (0x1918F8, 2, True), 'turn_ptr': (0x1918D8, 2, True), 'fleet_aim': (0x193540, 2, True),
    'view_x': (0x1918F0, 2, True), 'view_y': (0x1918F2, 2, True), 'initiative': (0x175853, 2, False),
    'effects': (0x1918F6, 2, True), 'fast_forward': (0x1918E0, 2, True), 'network': (0x1918CE, 2, True),
    'super_fast': (0x19187E, 2, True), 'grid_ships': (0x191876, 2, True), 'ai_retreat': (0x1918C8, 2, True),
    'n_players': (0x191998, 2, True), 'auto_attacker': (0x18AB10, 2, True), 'auto_defender': (0x18AB12, 2, True),
    'side_auto': (0x191900, 2, True), 'computer_off': (0x1918C6, 2, True), 'impact_test': (0x1918C4, 2, True),
    'move_c2': (0x1918C2, 2, True), 'step_word': (0x1918DA, 2, True), 'saved_cc': (0x1918CC, 2, True),
    'scan': (0x1918D4, 2, True), 'boarding': (0x1918E8, 2, True), 'taken': (0x1918EA, 2, True),
    'fire_word': (0x1918F4, 2, True), 'moving': (0x1918FC, 2, True), 'moved_word': (0x191904, 2, True),
    'refresh': (0x19194C, 2, True), 'order_snap': (0x193578, 2, True), 'fired': (0x19357C, 1, False),
    'stardate': (0x18AFD8, 4, True), 'bio_hit': (0x1918E2, 2, True), 'bio_flag': (0x191B5F, 1, False),
    'bio_count': (0x191B60, 2, True), 'bomb_flag': (0x191B5C, 1, False),
}
RNG = 0x1B1E34
# arrays: name -> (Ghidra VA, element size, count, signed) or a list of word VAs
ARRAYS = {
    'grid': (0x1849A8, 2, 81 * 68, True), 'turn_list': (0x18A96C, 2, 0xD2, True), 'side_mode': (0x191B4B, 1, 15, False),
    'end_flags': (0x191206, 2, 15, True), 'ordnance': (0x191224, 2, 16, True), 'fighter_bomb': (0x191242, 2, 9, True),
    'fighter_beam': (0x191254, 2, 9, True),
    'layer': [0x19188C, 0x19188A, 0x191886, 0x191884, 0x191880, 0x191882],     # screen layer offsets
}
# record tables: name -> (pointer VA, record size, count)
TABLES = {
    'ships': (0x18A864, 0x139, None), 'stacks': (0x18AB14, 0x1A, 300), 'players': (0x18FF98, 0xEA9, 8),
    'leaders': (0x18B0DC, 0x3B, 67), 'campaign_ships': (0x18FF9C, 0x81, 500), 'colonies': (0x18AB18, 0x169, 250),
    'planets': (0x18B0D4, 0x11, 360),
}
# effect pictures by explosion kind (the player's own graphics): archive and entry, see tactical_play.MemBattle
EFFECTS = {0: ('CMBTSFX.LBX', 0x34), 1: ('CMBTSFX.LBX', 0x34), 2: ('CMBTSFX.LBX', 6), 3: ('SPHERSFX.LBX', 0),
           4: ('SPHERSFX.LBX', 1)}


def _int(b: bytes, signed: bool) -> int:
    return int.from_bytes(b, 'little', signed=signed)


def state_text(read, pictures: dict[int, tuple[int, int]] | None = None, keep: dict[str, set[int]] | None = None) -> \
        tuple[str, dict[str, set[int]]]:
    """The text form of the battle state in memory (`read(linear, n)` -> bytes). `keep`: the records written per sparse
    table (the start state decides them, the end state writes the same ones). Returns (text, keep)."""
    out = ['openmoo2-tactical 1']
    for name, (va, size, signed) in VALUES.items():
        out.append(f'value {name} {_int(read(va + DD, size), signed)}')
    out.append(f'value rng {_int(read(RNG + DD, 4), False)}')
    for name, spec in ARRAYS.items():
        if isinstance(spec, list):
            vals = [_int(read(va + DD, 2), True) for va in spec]
        else:
            va, size, n, signed = spec
            raw = read(va + DD, size * n)
            vals = [_int(raw[k * size:(k + 1) * size], signed) for k in range(n)]
        out.append(f'array {name} ' + ' '.join(map(str, vals)))
    count = _int(read(VALUES['count'][0] + DD, 2), True)
    colony = _int(read(VALUES['colony'][0] + DD, 2), True)

    def ptr(va: int) -> int:
        return _int(read(va + DD, 4), False)
    ships = ptr(TABLES['ships'][0])
    if keep is None:
        # campaign ships: those of the battle's ships and of their officers; the battle's colony and its planet
        cs, cols, planets = set(), set(), set()
        leaders = ptr(TABLES['leaders'][0])
        for i in range(count):
            rec = read(ships + i * 0x139, 0x139)
            k = _int(rec[0x1E:0x20], True)
            if k >= 0:
                cs.add(k)
            ld = _int(rec[0xAD:0xAF], True)
            if 0 <= ld < 67:
                place = _int(read(leaders + ld * 0x3B + 0x35, 2), True)
                if 0 <= place < 500:
                    cs.add(place)
        if colony >= 0:
            cols.add(colony)
            planets.add(_int(read(ptr(TABLES['colonies'][0]) + colony * 0x169 + 2, 2), True))
        keep = {'campaign_ships': cs, 'colonies': cols, 'planets': planets}
    for name, (pva, size, n) in TABLES.items():
        n = count if n is None else n
        base = ptr(pva)
        out.append(f'table {name} {size} {n}')
        for i in sorted(keep[name]) if name in keep else range(n):
            rec = read(base + i * size, size)
            if any(rec):
                out.append(f'record {i} {rec.hex()}')
    for kind, (w, f) in sorted((pictures or {}).items()):
        out.append(f'effect {kind} {w} {f}')
    return '\n'.join(out) + '\n', keep


def load_state(o, text: str) -> None:
    """The reverse of `state_text`: writes the battle state of the text into the memory of a captured battle (`o`: an
    oracle with the dump), so that any set-up (monsters, other fleets) can be played there. Records the text leaves out
    are zero in the battle's own tables; in the sparse campaign tables they keep the dump's values."""
    table, size = '', 0
    for line in text.splitlines():
        w = line.split()
        if not w:
            continue
        if w[0] == 'value':
            va, n, _ = (RNG, 4, False) if w[1] == 'rng' else VALUES[w[1]]
            o.write(va + DD, (int(w[2]) & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
        elif w[0] == 'array':
            spec, vals = ARRAYS[w[1]], [int(v) for v in w[2:]]
            places = [(va, 2) for va in spec] if isinstance(spec, list) else \
                [(spec[0] + k * spec[1], spec[1]) for k in range(len(vals))]
            for (va, n), v in zip(places, vals):
                o.write(va + DD, (v & ((1 << 8 * n) - 1)).to_bytes(n, 'little'))
        elif w[0] == 'table':
            table, size = w[1], int(w[2])
            if table not in ('campaign_ships', 'colonies', 'planets'):
                o.write(o.r32(TABLES[table][0] + DD), bytes(size * int(w[3])))
        elif w[0] == 'record':
            o.write(o.r32(TABLES[table][0] + DD) + int(w[1]) * size, bytes.fromhex(w[2]))


def write_case(dump: Path, out: Path, rounds: int, seed: int | None, mutate: bool, super_fast: bool = False,
               setup: Path | None = None) -> str:
    """One battle case: the captured start state and what the model does with it."""
    import tactical_data
    from oracle.tactical_check import vary
    from oracle.tactical_ref import TacticalRef
    ref = TacticalRef(dump)
    if setup is not None:
        load_state(ref.o, setup.read_text(encoding='utf-8').split('=== setup\n')[1].split('=== end\n')[0])
    if seed is not None:
        vary(ref, random.Random(seed), mutate)
    ref.s16(VALUES['fast_forward'][0], int(super_fast))
    read = ref.o.read
    pictures = {k: tactical_data.effect_picture(*v) for k, v in EFFECTS.items()}
    start, keep = state_text(read, pictures)
    try:
        result, n = ref.play(rounds)
    except RuntimeError as e:            # a mutated state the original itself does not finish (endless loop)
        return f'skipped (the original did not finish: {str(e).splitlines()[0]})'
    end, _ = state_text(read, None, keep)
    out.write_text(start + f'expect result {result}\nexpect rounds {n}\n=== end\n' + end, encoding='utf-8', newline='\n')
    return f'result {result} after {n} rounds, random state {struct.unpack("<I", read(RNG + DD, 4))[0]:08x}'


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--variants', type=int, default=0)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--mutate', action='store_true')
    ap.add_argument('--rounds', type=int, default=100)
    ap.add_argument('--super-fast', action='store_true', help="the mode of the original's key Z")
    ap.add_argument('--setup', type=Path, nargs='+', default=[], help='play the set-ups of these *.case files')
    ap.add_argument('--no-base', action='store_true', help='only the variants, not the captured battle itself')
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    fast = 'z' if a.super_fast else ''
    if a.setup:
        for case in a.setup:
            if '=== setup' in case.read_text(encoding='utf-8'):      # else decided without the screen
                path = a.out / f'{case.stem}{"-z" if fast else ""}.case'
                print(f'{path.name}: {write_case(a.dump, path, a.rounds, None, False, a.super_fast, case)}', flush=True)
        return 0
    jobs = [] if a.no_base else [(None, a.out / f'{a.dump.name}{"-z" if fast else ""}.case')]
    tag = fast + ('m' if a.mutate else 'v')
    jobs += [(a.seed * 1000 + v, a.out / f'{a.dump.name}-{tag}{a.seed * 1000 + v}.case') for v in range(a.variants)]
    for seed, path in jobs:
        print(f'{path.name}: {write_case(a.dump, path, a.rounds, seed, a.mutate, a.super_fast)}', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
