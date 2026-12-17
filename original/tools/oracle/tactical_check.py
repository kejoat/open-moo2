# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Per-routine oracle check of the tactical model (issue #187): every call of an original routine during a battle played
by the reference executor (`tactical_ref.py`) is repeated by the model (`tactical_model.py`) on a copy of the memory
taken at the call, and the result and the whole memory afterwards are compared.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\tactical_check.py DUMPDIR [--only NAME,...]
        [--rounds N] [--max-calls K] [--variants V --seed S]

`--variants V` plays V more battles from the same dump with changed start positions and facings (random, seeded) so the
routines see other states. Exit 1 on any mismatch (the first ones are printed with the differing addresses), 0 when every
compared call matched. The dumps and the states stay under local/ (the player's game).
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
import tactical_model as TM  # noqa: E402
from oracle.emu import STACK_BASE, STACK_SIZE  # noqa: E402
from oracle.tactical_ref import DC, DD, TacticalRef  # noqa: E402
from unicorn import UC_HOOK_CODE  # noqa: E402
from unicorn import x86_const as X  # noqa: E402

MEM = 16 << 20
DATA_LO, DATA_HI = 0x160000, 0x1B8000          # Ghidra VAs of the data object part the routines write
# heap tables behind pointers: (pointer global, bytes)
HEAP = ((0x18A864, 0x100C2), (0x18AB14, 300 * 0x1A), (0x18FF98, 8 * 0xEA9), (0x18AB18, 250 * 0x169),
        (0x18FF9C, 500 * 0x81), (0x18B0DC, 67 * 0x3B))
REGS = ('EAX', 'EDX', 'EBX', 'ECX')


def ret16(v: int) -> int:
    return TM.s16(v)


def ret32(v: int) -> int:
    return TM.s32(v)


# name: (routine VA, number of register args, number of stack args, result conversion or None, model call)
def _checks():
    T = TM.Tactical
    return {
        'angle': (0x1384B9, 2, 0, ret16, lambda t, a, s: T.angle(a[0], a[1])),
        'center_offsets': (0x49ED1, 3, 0, None, lambda t, a, s: _offsets(t, a)),
        'has_special': (0x4B0D3, 2, 0, ret16, lambda t, a, s: t.has_special(a[0], a[1])),
        'in_stasis': (0x3E563, 1, 0, lambda v: v & 0xFF, lambda t, a, s: t.in_stasis(a[0])),
        'functional': (0x42A27, 1, 0, ret16, lambda t, a, s: t.functional(a[0])),
        'internal_space': (0x36B64, 1, 0, ret16, lambda t, a, s: t.internal_space(a[0])),
        'shield_strength': (0x494A8, 1, 0, ret16, lambda t, a, s: t.shield_strength(a[0])),
        'colony_defences': (0x3A142, 0, 0, ret16, lambda t, a, s: t.colony_defences()),
        'best_armour': (0x5685F, 1, 0, ret16, lambda t, a, s: t.best_armour(a[0])),
        'total_hits': (0x2BB06, 1, 0, ret16, lambda t, a, s: t.total_hits(a[0])),
        'winner': (0x4545B, 0, 0, ret16, lambda t, a, s: t.winner()),
        'bearing': (0x32A20, 2, 0, ret16, lambda t, a, s: t.bearing(a[0], a[1])),
        'arc_of_bearing': (0x32AD1, 1, 0, lambda v: v & 0xFF, lambda t, a, s: t.arc_of_bearing(a[0])),
        'facing16': (0x3F5F1, 4, 0, ret16, lambda t, a, s: t.facing16(a[0], a[1], a[2], a[3])),
        'grid_distance': (0x134637, 4, 0, ret16, lambda t, a, s: t.grid_distance(a[0], a[1], a[2], a[3])),
        'range_to_ship': (0x2885A, 2, 0, ret16, lambda t, a, s: t.range_to_ship(a[0], a[1])),
        'range_to_xy': (0x286E8, 3, 0, ret16, lambda t, a, s: t.range_to_xy(a[0], a[1], a[2])),
        'range_to_stack': (0x28836, 2, 0, ret16, lambda t, a, s: t.range_to_stack(a[0], a[1])),
        'move_cost': (0x3F95F, 3, 0, ret16, lambda t, a, s: t.move_cost(a[0], a[1], a[2])),
        'weapon_is_on': (0x4584C, 2, 0, lambda v: v & 0xFF, lambda t, a, s: t.weapon_is_on(a[0], a[1])),
        'weapon_in_range': (0x39F1D, 4, 1, ret16, lambda t, a, s: t.weapon_in_range(a[0], a[1], a[2], a[3], s[0])),
        'target_legal': (0x389E8, 4, 0, ret16, lambda t, a, s: t.target_legal(a[0], a[1], a[2], a[3])),
        'range_to_hit': (0x39406, 2, 0, ret16, lambda t, a, s: t.range_to_hit(a[0], a[1])),
        'beam_modifiers': (0x39434, 4, 2, None, lambda t, a, s: _beam_mods(t, a, s)),
        'facing_shield': (0x39DE0, 1, 0, ret16, lambda t, a, s: t.facing_shield(a[0])),
        'bearing_xy': (0x329A4, 3, 0, ret16, lambda t, a, s: t.bearing_xy(a[0], a[1], a[2])),
        'best_ship_shield': (0x5679E, 1, 0, ret16, lambda t, a, s: t.best_ship_shield(a[0])),
        'actual_expected': (0xEC0DE, 4, 1, ret32, lambda t, a, s: t.actual_expected_damage(
            TM.s32(a[0]), TM.s32(a[1]), TM.s32(a[2]), TM.s32(a[3]), TM.s32(s[0]))),
        'expected_beam': (0x290DA, 4, 2, ret32, lambda t, a, s: t.expected_beam_damage(
            TM.s16(a[0]), a[1], a[2], a[3], s[0], s[1])),
        'expected_stack': (0x28EAE, 4, 1, ret16, lambda t, a, s: t.expected_stack_damage(a[0], a[1], a[2], a[3], s[0])),
        'expected_slot': (0x289C4, 4, 1, ret32, lambda t, a, s: t.expected_slot_damage(a[0], a[1], a[2], a[3], s[0])),
        'being_captured': (0x388CE, 1, 0, ret16, lambda t, a, s: t.being_captured(a[0])),
        'overkill': (0x293D8, 1, 0, ret16, lambda t, a, s: t.overkill(a[0])),
        'target_value': (0x2A239, 3, 0, ret32, lambda t, a, s: t.target_value(a[0], a[1], a[2])),
        'pick_ship_target': (0x2A46A, 1, 0, ret16, lambda t, a, s: t.pick_ship_target(a[0])),
        'choose_target': (0x2A4E8, 1, 0, ret16, lambda t, a, s: t.choose_target(a[0])),
        'dissipator': (0x42A61, 1, 0, ret16, lambda t, a, s: t.dissipator_present(a[0])),
        'beam_strength': (0x2BA5E, 1, 0, ret16, lambda t, a, s: t.beam_strength(a[0])),
        'long_beam_strength': (0x2BE25, 1, 0, ret16, lambda t, a, s: t.long_beam_strength(a[0])),
        'stack_strength': (0x2B1FD, 2, 0, ret16, lambda t, a, s: _out16(t, a[1], t.stack_strength(a[0]))),
        'retreat_check': (0x2BBA1, 1, 0, ret16, lambda t, a, s: t.retreat_check(a[0])),
        'side_mode': (0x2C43A, 1, 0, lambda v: v & 0xFF, lambda t, a, s: t.side_mode(a[0])),
        'role': (0x2A545, 2, 0, ret16, lambda t, a, s: t.role(a[0], a[1])),
        'ship_fire_target': (0x2ACF9, 3, 0, ret16, lambda t, a, s: _out32(t, a[2], t.ship_fire_target(a[0], a[1]))),
        'stack_fire_target': (0x2AFA9, 2, 0, ret16, lambda t, a, s: _out32(t, a[1], t.stack_fire_target(a[0]))),
        'fire_target': (0x2B09E, 2, 0, ret16, lambda t, a, s: t.fire_target(a[0], a[1])),
        'fill_grid': (0x46CC8, 1, 0, None, lambda t, a, s: t.fill_grid(a[0])),
        'legal_moves': (0x4752F, 3, 0, None, lambda t, a, s: t.legal_moves(a[0], a[1], a[2])),
        'ai_move': (0x2A9A5, 2, 0, ret16, lambda t, a, s: t.ai_move(a[0], a[1])),
        'ai_ship_turn': (0x29837, 0, 0, None, lambda t, a, s: t.ai_ship_turn()),
        'next_ship': (0x455A4, 0, 0, ret16, lambda t, a, s: t.next_ship()),
        'side_turn': (0x42F7F, 2, 0, None, lambda t, a, s: t.side_turn(a[0], a[1])),
    }


def _beam_mods(t: TM.Tactical, a: list[int], s: list[int]) -> None:
    hit, pct = t.beam_modifiers(TM.s16(a[0]), a[1], a[2] & 0xFFFF, TM.s16(a[3]))
    t.m.w16(s[0], hit)
    t.m.w16(s[1], pct)


def _out16(t: TM.Tactical, ptr: int, rv: tuple[int, int]) -> int:
    t.m.w16(ptr, rv[1])
    return rv[0]


def _out32(t: TM.Tactical, ptr: int, rv: tuple[int, int]) -> int:
    t.m.w32(ptr, rv[1])
    return rv[0]


def _offsets(t: TM.Tactical, a: list[int]) -> None:
    x, y = t.center_offsets(TM.s16(a[0]))
    t.m.w16(a[1], x)
    t.m.w16(a[2], y)


def regions(uc) -> list[tuple[int, int]]:
    out = [(DATA_LO + DD, DATA_HI - DATA_LO)]
    for ptr, n in HEAP:
        a = int.from_bytes(uc.mem_read(ptr + DD, 4), 'little')
        if 0 < a < MEM - n:
            out.append((a, n))
    return out


def _stack_word(blk: bytes, k: int) -> bool:
    """The aligned dword at offset k holds an address of the emulated stack (a saved stack pointer of the screen code:
    its value depends on the call depth of the emulation, not on the game)."""
    k &= ~3
    return k + 4 <= len(blk) and STACK_BASE <= int.from_bytes(blk[k:k + 4], 'little') < STACK_BASE + STACK_SIZE


def differs(a: bytes, b: bytes) -> list[int]:
    """Offsets where two memory blocks differ, ignoring dwords that hold emulated stack addresses in both."""
    if a == b:
        return []
    return [k for k in range(len(a)) if a[k] != b[k] and not (_stack_word(a, k) and _stack_word(b, k))]


def snap(uc, regs) -> list[bytes]:
    return [bytes(uc.mem_read(a, n)) for a, n in regs] + [bytes(uc.mem_read(STACK_BASE, STACK_SIZE))]


class Checker:
    def __init__(self, dump: Path, names: list[str], max_calls: int) -> None:
        self.ref = TacticalRef(dump)
        self.base = bytearray((dump / 'mem.bin').read_bytes())
        self.dump, self.b = dump, None
        self.checks = {n: c for n, c in _checks().items() if not names or n in names}
        self.max_calls = max_calls
        self.counts = {n: [0, 0] for n in self.checks}       # calls compared, mismatches
        self.shown = 0
        self.pending: dict[int, list] = {}
        o = self.ref.o
        for name, (va, *_rest) in self.checks.items():
            if name == 'side_turn':
                self._wrap_side_turn()
                continue
            o.uc.hook_add(UC_HOOK_CODE, self._entry(name), None, va + DC, va + DC)

    def _wrap_side_turn(self) -> None:
        """The round loop calls the side turn from Python (the emulation starts at its entry, so no entry hook):
        compare around that call instead."""
        ref, orig_turn = self.ref, self.ref.side_turn
        _va, _n, _s, conv, model = self.checks['side_turn']

        def wrapped(side: int, phase: int) -> None:
            uc = ref.o.uc
            regs = regions(uc)
            before = snap(uc, regs)
            orig_turn(side, phase)
            after = snap(uc, regs)
            from oracle.emu import STACK_SIZE as SS
            self._compare('side_turn', regs, before, after, [side, phase], [], 0, conv, model, STACK_BASE + SS - 4)
        ref.side_turn = wrapped

    def _entry(self, name: str):
        va, nreg, nstk, conv, model = self.checks[name]
        o = self.ref.o

        def hook(uc, _a, _s, _u):
            if self.counts[name][0] >= self.max_calls:
                return
            esp = uc.reg_read(X.UC_X86_REG_ESP)
            ret = o.r32(esp)
            args = [uc.reg_read(getattr(X, f'UC_X86_REG_{r}')) for r in REGS[:nreg]]
            stk = [o.r32(esp + 4 * (k + 1)) for k in range(nstk)]
            regs = regions(uc)
            before = snap(uc, regs)
            key = (ret, esp)

            def on_ret(uc2, _a2, _s2, _u2):
                if not esp + 4 <= uc2.reg_read(X.UC_X86_REG_ESP) <= esp + 4 + 4 * nstk:   # callee pops its stack args
                    return
                uc2.hook_del(self.pending.pop(key)[0])
                eax = uc2.reg_read(X.UC_X86_REG_EAX)
                after = snap(uc2, regs)
                self._compare(name, regs, before, after, args, stk, eax, conv, model, esp)
            if key not in self.pending:
                self.pending[key] = [uc.hook_add(UC_HOOK_CODE, on_ret, None, ret, ret)]
        return hook

    def _hybrid(self, m: TM.Mem, full: bool = False):
        """Runs an original routine that is not in the model yet on the model's memory (a second emulator); `full`
        copies the whole memory both ways (needed when the routine uses heap blocks outside the compared regions)."""
        def run(va, eax, edx, ebx, ecx, stack):
            if self.b is None:
                self.b = TacticalRef(self.dump)
            o = self.b.o
            if full:
                o.write(0, bytes(m.b))
                eax = self.b.call(va, eax=eax, edx=edx, ebx=ebx, ecx=ecx, stack=tuple(stack))
                m.b[:] = o.read(0, MEM)
                return eax
            regs = [(DATA_LO + DD, DATA_HI - DATA_LO)]
            for ptr, n in HEAP:
                a = int.from_bytes(m.b[ptr + DD:ptr + DD + 4], 'little')
                if 0 < a < MEM - n:
                    regs.append((a, n))
            for a, n in regs:
                o.write(a, bytes(m.b[a:a + n]))
            eax = self.b.call(va, eax=eax, edx=edx, ebx=ebx, ecx=ecx, stack=tuple(stack))
            for a, n in regs:
                m.b[a:a + n] = o.read(a, n)
            return eax
        return run

    def _compare(self, name, regs, before, after, args, stk, eax, conv, model, esp) -> None:
        for (a, n), blk in zip(regs, before):
            self.base[a:a + n] = blk
        m = TM.Mem(self.base, STACK_BASE, before[-1])
        m.b = self.base                      # shared, no copy: every region the routines write is restored above
        t = TM.Tactical(m)
        t.orig = self._hybrid(m)
        got = model(t, args, stk)
        c = self.counts[name]
        c[0] += 1
        bad = []
        if conv is not None and got is not None and conv(got) != conv(eax):
            bad.append(f'result {conv(got)} != original {conv(eax)}')
        diff = []
        for (a, n), blk in zip(regs, after):
            diff += [a + k for k in differs(bytes(m.b[a:a + n]), blk)][:8]
        esp_off = esp - STACK_BASE
        if m.hi[esp_off:] != after[-1][esp_off:]:
            diff += [STACK_BASE + k for k in range(esp_off, STACK_SIZE) if m.hi[k] != after[-1][k]][:8]
        if diff:
            bad.append('memory differs at ' + ', '.join(f'{a:#x}' for a in diff[:8]))
        if bad:
            c[1] += 1
            if self.shown < 12:
                self.shown += 1
                print(f'MISMATCH {name} args {[hex(x) for x in args]} stack {[hex(x) for x in stk]}: ' + '; '.join(bad))


def vary(ref: TacticalRef, rnd: random.Random) -> None:
    """Moves the ships of the dump to random free cells and facings (same sides, designs and state)."""
    o = ref.o
    taken = set()
    for i in range(1, ref.g16(0x1918C0)):
        rec = o.r32(TM.G_COMBAT + DD) + i * TM.REC
        if o.r8(rec + 0x24):
            continue
        while True:
            x, y = rnd.randrange(0, 75), rnd.randrange(0, 62)
            if not any(abs(x - a) < 4 and abs(y - b) < 4 for a, b in taken):
                break
        taken.add((x, y))
        o.w8(rec + 0x21, x)
        o.w8(rec + 0x22, y)
        o.w8(rec + 0x23, rnd.randrange(16))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('--only', default='')
    ap.add_argument('--rounds', type=int, default=100)
    ap.add_argument('--max-calls', type=int, default=400)
    ap.add_argument('--variants', type=int, default=0)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--battle', action='store_true', help='play whole battles with the model and compare the ends')
    a = ap.parse_args()
    if a.battle:
        bad = model_battle(a.dump, a.rounds)
        for v in range(a.variants):
            bad |= model_battle(a.dump, a.rounds, a.seed * 1000 + v)
        return bad
    names = [n for n in a.only.split(',') if n]
    rnd = random.Random(a.seed)
    totals: dict[str, list[int]] = {}
    for v in range(1 + a.variants):
        ck = Checker(a.dump, names, a.max_calls)
        if v:
            vary(ck.ref, rnd)
        result, rounds = ck.ref.play(a.rounds)
        for n, (k, bad) in ck.counts.items():
            t = totals.setdefault(n, [0, 0])
            t[0] += k
            t[1] += bad
        print(f'battle {v}: result {result} after {rounds} rounds')
    ok = True
    for n, (k, bad) in totals.items():
        print(f'{n:28s} {k:6d} calls, {bad} mismatches')
        ok &= bad == 0 and k > 0
    return 0 if ok else 1



def model_battle(dump: Path, rounds: int, vary_seed: int | None = None) -> int:
    """Plays a whole battle with the model (the routines not in the model run as original code on its memory) and
    compares the random state and every record byte at the end with the reference executor's battle."""
    ref = TacticalRef(dump)
    rnd = random.Random(vary_seed) if vary_seed is not None else None
    if rnd:
        vary(ref, rnd)
    image = bytearray(ref.o.read(0, MEM))
    res_ref = ref.play(rounds)
    end_ref = snap(ref.o.uc, regions(ref.o.uc))
    ck = Checker.__new__(Checker)
    ck.dump, ck.b = dump, None
    m = TM.Mem(image)
    t = TM.Tactical(m)
    t.orig = ck._hybrid(m, full=True)
    res = t.play(rounds)
    end_model = [bytes(m.b[a:a + n]) for a, n in regions(ref.o.uc)]
    same = not any(differs(x, y) for x, y in zip(end_model, end_ref))
    print(f'reference: result {res_ref[0]} after {res_ref[1]} rounds, state {ref.rng():08x}; '
          f'model: result {res[0]} after {res[1]} rounds, state {m.g32(TM.G_RNG):08x}; '
          f'memory {"equal" if same else "differs"}')
    return 0 if same and res == res_ref else 1


if __name__ == '__main__':
    sys.exit(main())
