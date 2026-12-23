#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes battle cases with a human side for the C++ tactical battle (issue #187, docs/re/tactical-ai.md section 15):
the original's own code plays a captured battle in Unicorn and gets the orders of the human ships through its input
poll, as if a player had clicked.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\tactical_order_cases.py DUMPDIR OUTDIR
        [--variants N --seed S] [--mutate] [--human attacker|defender] [--rounds R] [--stop K] [--initiative]
        [--setup CASE ...]

At every poll of the human ship turn (0x43c10) the script picks a random order, writes what the click leaves in memory
(the map cell under the mouse, the mode words of the toggle buttons), returns the click field's id and logs the order
in the text form of `openmoo2::sim::parse_tactical_order` with a check line of the state before it. Boxes: a confirm
box is answered with yes, the boarding dialog with the order's kind and number. Orders the game refuses with a message
are logged as `refused`. A case file (`*.ocase`) is the start state, `expect result R`, `expect rounds N`, the lines
`order RNG SHIPS STACKS GRID CURRENT POINTER ok|refused TEXT` (FNV-1a sums), `=== end` and the end state. `--stop K`
ends the case before order K with the state of that moment (to find a difference). `--setup` plays the battles set up in
cases of oracle/tactical_setup_ref.py (e.g. against monsters) in the memory of DUMPDIR instead of its own battle;
`--initiative` turns the ship initiative option on. The cases hold the player's game
data: keep them under local/, never commit them. Set MOO2_REPO_ROOT in a worktree.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

import tactical_cases as TC  # noqa: E402
from oracle.tactical_ref import DC, DD, REC, TacticalRef  # noqa: E402

PLAYERS, PLAYER_REC, CONTROL, HUMAN = 0x18FF98, 0xEA9, 0x28, 0x64
VIEWER = 0x19199C
POLL, POLL_RETURN = 0x1171AB, 0x43C15
MESSAGE_BOXES, CONFIRM_BOX = (0x77423, 0x77433), 0x77658
BOARD_POPUP, ANSWER_RAID, ANSWER_CAPTURE = 0x34FC3, 1, 2
# field ids (words) of the human ship turn
F_STACKS, F_SLOTS, F_MAP, F_DONE, F_WAIT = 0x187510, 0x187500, 0x1918BA, 0x19189A, 0x1918A0
F_RETREAT, F_BOARD, F_SCAN, F_AUTO, F_END = 0x191896, 0x1918EC, 0x1918E6, 0x191898, 0x193574
F_IMPACT, F_DESTRUCT = 0x1918B0, 0x1918AE
MAP_X, MAP_Y, VIEW_X, VIEW_Y = 0x1918AA, 0x19189E, 0x1918F0, 0x1918F2
W_SCAN, W_BOARD, W_PANEL, W_FIRE, W_FAST = 0x1918D4, 0x1918E8, 0x191876, 0x1918F4, 0x1918E0
W_INITIATIVE = 0x175853
LEGAL, GRID_W, GRID_H = 2000, 81, 68
# drawing that only runs with a human side
NOOP = {0x124D7A: 'page save', 0x128EDE: 'palette fade step', 0x124E36: 'page restore',
        0x12DFB2: 'picture mirrored', 0x34C42: 'options panel slides',
        0x33C05: 'scan box', 0x12C2C6: 'frame timer wait', 0x1319E4: 'box position', 0x117174: 'input delay'}
DISSOLVE, RNG_STATE = 0x12E550, 0x1B1E34                      # the teleport picture; the state of the random stream


class Stop(Exception):
    """The case stops before the given order."""
    pass


MONSTER_CONTROL, MONSTER_CONTROL_END = 0x29790, 0x29837


def fnv(data: bytes) -> int:
    """FNV-1a hash (32 bit) of the battle state."""
    h = 0x811C9DC5
    for b in data:
        h = (h ^ b) * 0x01000193 & 0xFFFFFFFF
    return h


class HumanRef(TacticalRef):
    """The reference executor with a human side whose input poll is scripted."""
    max_insn = 2_000_000_000         # the panels and fields are set up again after every order

    def __init__(self, dump: Path, rnd: random.Random, stop: int | None = None) -> None:
        """A captured battle in the emulator with the human side's orders chosen at random."""
        super().__init__(dump)
        o = self.o
        self.rnd, self.stop = rnd, stop
        self.lines: list[str] = []
        self.popup = (0, 0)
        self.shown = False
        self.given = 0        # orders since the last done or wait
        for va in NOOP:
            o.replace(va + DC, lambda o, r: 0, 8 if va == 0x128EDE else 0)
        o.replace(DISSOLVE + DC, self._dissolve)
        o.unreplace(0x2C601 + DC)                             # fills the move grid again: part of the order's result
        o.replace(POLL + DC, self._poll)
        for va in MESSAGE_BOXES:
            o.replace(va + DC, self._message)
        o.replace(CONFIRM_BOX + DC, lambda o, r: 1)
        o.replace(BOARD_POPUP + DC, self._board)
        o.replace(0x124039 + DC, lambda o, r: 0)              # mouse picture: the plain pointer
        o.replace(0x123ABA + DC, lambda o, r: 320)            # mouse position: no scrolling
        o.replace(0x123AE7 + DC, lambda o, r: 200)

    def _dissolve(self, o, r) -> int:
        """The partly dissolved picture starts its pattern with rnd(1000) (0x147ABC); its value does not matter here."""
        if 0 < struct.unpack('<h', struct.pack('<H', r['ebx'] & 0xFFFF))[0] < 100:
            q = 0xFFFFFFFF // 1000
            state = 0xFFFFFFFF
            while state >= q * 1000:
                state = (o.r32(RNG_STATE + DD) * 0x41C64E6D + 0x3039) & 0xFFFFFFFF
                o.w32(RNG_STATE + DD, state)
        return 0

    def human(self, side: str) -> None:
        """The player of `side` sits at the screen, the other side is a computer player."""
        att, dfd = self.g16(0x1918AC), self.g16(0x19188E)
        me, other = (att, dfd) if side == 'attacker' else (dfd, att)
        if not 0 <= me < 8:
            raise ValueError(f'the {side} (player {me}) cannot be a human side')
        base = self.o.r32(PLAYERS + DD)
        for p in (me, other):
            if 0 <= p < 8:
                self.o.w8(base + p * PLAYER_REC + CONTROL, HUMAN if p == me else 1)
        self.s16(VIEWER, me)

    def _message(self, o, r) -> int:
        # the message of a ship the monsters of side 11 take over is no answer to an order
        if not MONSTER_CONTROL <= o.r32(r['esp']) - DC < MONSTER_CONTROL_END:
            self.shown = True
        return 0

    def _board(self, o, r) -> int:
        o.w16(r['ecx'], self.popup[1])
        if self.g16(W_FAST) == 0:                             # the dialog ends with a full redraw
            self.s16(W_FIRE, 0x29A)
        return self.popup[0]

    def _defences(self) -> bool:
        """Whether a defence of the colony still stands: the click on the planet does nothing without one (0x45507)."""
        colony = struct.unpack('<h', self.o.read(0x191878 + DD, 2))[0]
        rec = self.o.r32(0x18AB18 + DD) + colony * 0x169
        return colony != -1 and any(self.o.read(rec + k, 1)[0] for k in (0x150, 0x151, 0x160, 0x165))

    # --- the scripted player ------------------------------------------------------------------------------------
    def _poll(self, o, r) -> int:
        if o.r32(r['esp']) - DC != POLL_RETURN:
            return 0
        if self.shown and self.lines:
            self.lines[-1] = self.lines[-1].replace(' ok ', ' refused ')
        self.shown = False
        if self.stop is not None and len(self.lines) == self.stop:
            o.uc.emu_stop()
            raise Stop
        for _ in range(60):
            got = self._choose()
            if got is not None:
                break
        else:
            got = ('done', self.g16(F_DONE))
        text, field = got
        self.given = 0 if text in ('done', 'wait', 'retreat', 'self-destruct') else self.given + 1
        self.lines.append(f'order {self.check} ok {text}')
        return field & 0xFFFF

    def _choose(self) -> tuple[str, int] | None:
        """Picks a random valid order for the human ship."""
        rnd, o = self.rnd, self.o
        cur, n = self.g16(0x1918F8), self.g16(0x1918C0)
        ships = [self.record(i) for i in range(n)]
        me = ships[cur]
        base = o.r32(0x18AB14 + DD)
        self.check = (f'{self.rng():08x} {fnv(b"".join(ships)):08x} {fnv(o.read(base, 300 * 0x1A)):08x} '
                      f'{fnv(o.read(0x1849A8 + DD, 2 * GRID_W * GRID_H)):08x} {cur} {self.g16(0x1918D8)}')
        grid = struct.unpack(f'<{GRID_W * GRID_H}h', o.read(0x1849A8 + DD, 2 * GRID_W * GRID_H))
        alive = [i for i in range(n) if ships[i][0x24] == 0 and i in grid]
        enemies = [i for i in alive if ships[i][0x20] != me[0x20]]
        mode = self.g16(W_SCAN) + self.g16(W_BOARD)

        def click(x: int, y: int, sign: int = 1) -> int:
            self.s16(MAP_X, 2 * (x - self.g16(VIEW_X)))
            self.s16(MAP_Y, 2 * (y - self.g16(VIEW_Y)))
            return sign * self.g16(F_MAP)

        def click_ship(i: int) -> int:
            k = rnd.choice([k for k, v in enumerate(grid) if v == i])
            return click(k // GRID_H, k % GRID_H)

        def button(name: str, va: int) -> tuple[str, int] | None:
            return (name, self.g16(va)) if self.g16(va) > 0 else None

        if mode:
            if self.g16(W_BOARD) and alive and rnd.random() < 0.8:
                near = sorted(enemies, key=lambda i: max(abs(ships[i][0x21] - me[0x21]), abs(ships[i][0x22] - me[0x22])))
                t = near[0] if near and rnd.random() < 0.8 else rnd.choice(alive)
                count = rnd.randint(0, (me[0xAF] + 1) // 2)
                raid = rnd.random() < 0.5
                self.popup = (ANSWER_RAID if raid else ANSWER_CAPTURE, count)
                return f'{"raid" if raid else "capture"} {t} {count}', click_ship(t)
            va, word, name = (F_SCAN, W_SCAN, 'scan-mode') if self.g16(W_SCAN) else (F_BOARD, W_BOARD, 'board-mode')
            self.s16(word, 0)                                 # the toggle button flips its word itself
            return name, self.g16(va)
        kind = rnd.choices(('fire', 'move', 'turn', 'weapon', 'wait', 'done', 'retreat', 'select', 'scan', 'board',
                            'stack', 'impact', 'destruct', 'end', 'auto'),
                           (30, 28, 8, 10, 4, 6 + 6 * self.given, 1, 5, 1, 8, 12, 20, .3, .3, .2))[0]
        if kind == 'fire' and enemies:
            t = rnd.choice(enemies)
            asleep = ships[t][0x4A] != 0xFF
            return (f'release {t}' if asleep else f'fire {t}'), click_ship(t)
        if kind == 'move':
            cells = [k for k, v in enumerate(grid) if v == LEGAL]
            if cells:
                if enemies and rnd.random() < 0.6:            # mostly towards an enemy
                    e = ships[rnd.choice(enemies)]
                    cells.sort(key=lambda k: max(abs(k // GRID_H - e[0x21]), abs(k % GRID_H - e[0x22])))
                    cells = cells[:8]
                k = rnd.choice(cells)
                return f'move {k // GRID_H} {k % GRID_H}', click(k // GRID_H, k % GRID_H)
        if kind == 'turn':
            x, y = rnd.randrange(GRID_W), rnd.randrange(GRID_H)
            return f'turn {x} {y}', click(x, y, -1)
        if kind == 'weapon':
            k = rnd.randrange(8)
            return button(f'weapon {k}', F_SLOTS + 2 * k)
        if kind == 'select' and self.g16(W_INITIATIVE) == 0:  # with the initiative option the click does nothing
            own = [i for i in alive if ships[i][0x20] == me[0x20] and i != cur]
            entries = struct.unpack(f'<{n}h', o.read(0x18A96C + DD, 2 * n))
            own = [i for i in own if (i in entries or -1 in entries) and (i != 0 or self._defences())]
            if own:
                t = rnd.choice(own)
                return f'select {t}', click_ship(t)
        if kind == 'stack':
            live = [k for k in range(300) if self.g16(F_STACKS + 2 * k) > 0 and
                    struct.unpack('<h', o.read(base + k * 0x1A, 2))[0] > 0]
            live = [k for k in live if self._stack_owner(base, k) != me[0x20]]
            if live:
                k = rnd.choice(live)
                return f'fire-stack {k}', self.g16(F_STACKS + 2 * k)
        if kind in ('scan', 'board'):
            va, word = (F_SCAN, W_SCAN) if kind == 'scan' else (F_BOARD, W_BOARD)
            if self.g16(va) > 0:
                self.s16(word, 1)
                return f'{kind}-mode', self.g16(va)
        if kind == 'destruct' and cur != 0:
            self.s16(F_DESTRUCT, 9999)                        # its button exists only while the options panel is open
            self.s16(W_PANEL, 0)
            return 'self-destruct', 9999
        simple = {'wait': F_WAIT, 'done': F_DONE, 'retreat': F_RETREAT, 'impact': F_IMPACT, 'end': F_END, 'auto': F_AUTO}
        if kind in simple:
            if kind == 'retreat' and me[0x4B]:
                return None
            return button({'impact': 'ignore-impact', 'end': 'end-turn'}.get(kind, kind), simple[kind])
        return None

    def _stack_owner(self, base: int, k: int) -> int:
        return struct.unpack('<h', self.o.read(base + k * 0x1A + 2, 2))[0]


def equip(ref: HumanRef, rnd: random.Random) -> None:
    """Hands out the devices of the human orders (special ids of section 15) with working slots."""
    o = ref.o
    for i in range(1, ref.g16(0x1918C0)):
        rec = o.r32(0x18A864 + DD) + i * REC
        for sp in (0x21, 0x16, 0x23):
            if rnd.random() < 0.3:
                o.w8(rec + 0x4C + (sp >> 3), o.r8(rec + 0x4C + (sp >> 3)) | 1 << (sp & 7))
        for k in range(8):
            o.w8(rec + 0xB8 + k, 1)


def write_case(dump: Path, out: Path, a: argparse.Namespace, seed: int | None, setup: Path | None = None) -> str:
    """Plays one battle and writes its case file."""
    import tactical_data
    from oracle.tactical_check import vary
    rnd = random.Random(seed if seed is not None else 0)
    ref = HumanRef(dump, rnd, a.stop)
    side = a.human
    if setup is not None:
        TC.load_state(ref.o, setup.read_text(encoding='utf-8').split('=== setup\n')[1].split('=== end\n')[0])
        if not 0 <= ref.g16(0x1918AC if side == 'attacker' else 0x19188E) < 8:   # the monsters have no player
            side = 'defender' if side == 'attacker' else 'attacker'
    if a.initiative:
        ref.s16(W_INITIATIVE, 1)
    if seed is not None:
        if setup is None:
            vary(ref, rnd, a.mutate)
        if a.mutate:
            equip(ref, rnd)
    ref.human(side)
    ref.s16(0x18AB10, 0)
    ref.s16(0x18AB12, 0)
    read = ref.o.read
    pictures = {k: tactical_data.effect_picture(*v) for k, v in TC.EFFECTS.items()}
    start, keep = TC.state_text(read, pictures)
    result = rounds = -1
    try:
        result, rounds = ref.play(a.rounds, auto=0)
    except Stop:
        pass
    except RuntimeError as e:
        if a.stop is None or len(ref.lines) != a.stop:
            return f'skipped (the original did not finish: {str(e)}) after {len(ref.lines)} orders'
    end, _ = TC.state_text(read, None, keep)
    out.write_text(start + f'expect result {result}\nexpect rounds {rounds}\n' + '\n'.join(ref.lines) + '\n=== end\n' +
                   end, encoding='utf-8', newline='\n')
    kinds: dict[str, int] = {}
    for line in ref.lines:
        w = line.split()
        key = w[8] + ('!' if w[7] == 'refused' else '')
        kinds[key] = kinds.get(key, 0) + 1
    return f'result {result} after {rounds} rounds, {len(ref.lines)} orders: ' + \
        ', '.join(f'{k} {v}' for k, v in sorted(kinds.items()))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('out', type=Path)
    ap.add_argument('--variants', type=int, default=0, help='the ships moved to random cells, N times')
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--mutate', action='store_true', help='also random devices, marines, damage and crews')
    ap.add_argument('--human', choices=('attacker', 'defender'), default='attacker')
    ap.add_argument('--rounds', type=int, default=8)
    ap.add_argument('--initiative', action='store_true', help='with the ship initiative option')
    ap.add_argument('--setup', type=Path, nargs='+', default=[], help='play the set-ups of these *.case files')
    ap.add_argument('--stop', type=int, help='end before this order (0 = the first) with the state of that moment')
    a = ap.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    tag = ('m' if a.mutate else 'v') + a.human[0]
    tag = ('i' if a.initiative else '') + tag
    if a.setup:
        for case in a.setup:
            if '=== setup' not in case.read_text(encoding='utf-8'):
                continue                                      # decided without the screen
            for v in range(max(1, a.variants)):
                seed = a.seed * 1000 + v
                path = a.out / f'{case.parent.name}-{case.stem}-{tag}{seed}.ocase'
                print(f'{path.name}: {write_case(a.dump, path, a, seed, case)}', flush=True)
        return 0
    jobs: list[tuple[int | None, Path]] = [(None, a.out / f'{a.dump.name}-{a.human[0]}.ocase')] if a.variants == 0 else []
    jobs += [(a.seed * 1000 + v, a.out / f'{a.dump.name}-{tag}{a.seed * 1000 + v}.ocase') for v in range(a.variants)]
    for seed, path in jobs:
        print(f'{path.name}: {write_case(a.dump, path, a, seed)}', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
