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
        # the combat model (combat.py) bound to the image (tactical_play.MemBattle)
        'speed': (0x4528F, 1, 0, ret16, lambda t, a, s: t.cb.current_speed(TM.s16(a[0]))),
        'attack_bonus': (0x366DD, 2, 0, ret16, lambda t, a, s: t.cb.attack_bonus(TM.s16(a[0]))),
        'defence_bonus': (0x35D0D, 2, 0, ret16, lambda t, a, s: t.cb.defence_bonus(TM.s16(a[0]), TM.s16(a[1]))),
        'is_dead': (0x3897A, 1, 0, ret16, lambda t, a, s: t.cb.is_dead(TM.s16(a[0]))),
        'turn_start': (0x42B70, 1, 0, None, lambda t, a, s: t.cb.turn_start(TM.s16(a[0]))),
        'max_defence_range': (0x37173, 1, 0, ret16, lambda t, a, s: t.cb.max_defence_range(TM.s16(a[0]))),
        'overwatch': (0x36ED1, 4, 1, None, lambda t, a, s: t.cb.overwatch(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]), TM.s16(s[0]))),
        'fire_ship': (0x38B5E, 4, 3, None, lambda t, a, s: t.cb.fire_ship(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]), TM.s16(s[0]), TM.s16(s[1]), TM.s16(s[2]))),
        'beam_fire': (0x394F7, 4, 4, ret16, lambda t, a, s: _beam_fire(t, a, s)),
        'ship_damage': (0x39985, 4, 5, ret16, lambda t, a, s: _ship_damage(t, a, s)),
        'web_turn': (0x4A5CE, 1, 0, None, lambda t, a, s: t.cb.web_turn(TM.s16(a[0]))),
        'vortex_turn': (0x4A4E4, 1, 0, None, lambda t, a, s: t.cb.vortex_turn(TM.s16(a[0]))),
        'recharge': (0x4A790, 0, 0, None, lambda t, a, s: t.cb.recharge_shields()),
        'destroy_ship': (0x39E15, 4, 0, None, lambda t, a, s: t.destroy_ship(a[0], a[1], a[2], a[3])),
        'sphere': (0xADE18, 4, 1, None, lambda t, a, s: t.cb.sphere_fx(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]), TM.s16(s[0]))),
        'retarget_at': (0x3891E, 1, 0, None, lambda t, a, s: t.retarget_missiles_at(TM.s16(a[0]))),
        'snap_view': (0x49D09, 2, 0, None, lambda t, a, s: t.cb.snap_view(a[0], a[1])),
        'move_ship': (0x3EE0F, 3, 0, ret16, lambda t, a, s: t.cb.move_ship(a[0], a[1], a[2])),
        'turn_to_face': (0x3FA61, 3, 0, None, lambda t, a, s: t.cb.turn_to_face(a[0], a[1], a[2])),
        'rotate': (0x3F628, 4, 0, None, lambda t, a, s: t.cb.rotate(a[0], a[1], TM.s16(a[2]), TM.s16(a[3]))),
        'out_of_ammo': (0x294DF, 1, 0, ret16, lambda t, a, s: t.cb.out_of_ammo(a[0])),
        'stasis_count': (0x2864A, 1, 0, ret16, lambda t, a, s: t.cb.stasis_count(a[0])),
        'pre_specials': (0x3B332, 3, 0, None, lambda t, a, s: t.cb.pre_weapon_specials_real(a[0], a[1], a[2])),
        'board_kind': (0x2C129, 2, 0, ret16, lambda t, a, s: t.cb.board_kind(a[0], a[1])),
        'on_screen': (0x339A7, 1, 0, ret16, lambda t, a, s: t.cb.completely_on_screen(a[0])),
        'self_destruct': (0x28168, 1, 0, lambda v: v & 0xFF, lambda t, a, s: t.cb.self_destruct(a[0])),
        'ai_board': (0x2BF73, 3, 0, None, lambda t, a, s: t.cb.ai_board(a[0], a[1], a[2])),
        'take_ship': (0x38312, 4, 0, None, lambda t, a, s: t.cb.take_ship_real(a[0], a[1], a[2], a[3])),
        'engineer_bonus': (0x35E0C, 1, 0, ret16, lambda t, a, s: t.cb.engineer_bonus(a[0])),
        'repair_all': (0x4CFE7, 0, 0, None, lambda t, a, s: t.cb.repair_all()),
        'repair_ship': (0x35821, 2, 0, None, lambda t, a, s: t.cb.repair_ship(TM.s16(a[0]), TM.s16(a[1]))),
        'retreat': (0x45964, 1, 0, None, lambda t, a, s: t.cb.retreat_ship_real(a[0])),
        'move_stacks': (0x44EA4, 1, 0, None, lambda t, a, s: t.cb.move_stacks(a[0])),
        'partly_on_screen': (0x33B19, 1, 0, ret16, lambda t, a, s: t.cb.partly_on_screen(a[0])),
        # missile, torpedo and fighter stacks (docs/re/tactical-ai.md 14)
        'launch': (0x3C892, 4, 0, None, lambda t, a, s: t.cb.launch_missile(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]))),
        'launch_fx': (0xAF37E, 4, 0, None, lambda t, a, s: t.cb.launch_fx_real(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]))),
        'move_missile': (0x3CEB7, 4, 0, lambda v: v & 0xFF, lambda t, a, s: t.cb.move_missile(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]))),
        'resolve': (0x3D2DF, 3, 0, None, lambda t, a, s: t.cb.resolve_missile(TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]))),
        'kill_stack': (0x3BC80, 1, 0, None, lambda t, a, s: t.cb.kill_missile_real(TM.s16(a[0]))),
        'retarget': (0x3DDD8, 1, 0, None, lambda t, a, s: t.cb.retarget_real(TM.s16(a[0]))),
        'target_alive': (0x3D299, 1, 0, ret16, lambda t, a, s: t.cb.target_alive_real(TM.s16(a[0]))),
        'will_damage': (0x2AED2, 2, 0, ret16, lambda t, a, s: t.will_damage(a[0], a[1])),
        'stack_value': (0x29F1B, 3, 0, ret32, lambda t, a, s: t.stack_target_value(a[0], a[1], a[2])),
        'avg_kills': (0x2B7CC, 4, 2, ret16, lambda t, a, s: _avg_kills(t, a, s)),
        'stack_defence': (0x3DFE0, 2, 0, ret16, lambda t, a, s: t.missile_dcv(a[0], a[1])),
        'boarding': (0x37DA8, 4, 1, None, lambda t, a, s: t.cb.resolve_capture(
            TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), TM.s16(a[3]), TM.s16(s[0]))),
        'impact_test': (0x3EAA5, 4, 0, ret16, lambda t, a, s: _impact(t, a)),
        'legal_square': (0x3EA09, 4, 1, ret16, lambda t, a, s: t.cb.legal_square(a[0], a[1], a[2], a[3], s[0])),
    }


def _impact(t: TM.Tactical, a: list[int]) -> int:
    """Adapters: call a model routine with the original's registers and pointers."""
    m = t.m
    r, x, y, f = t.cb.impact_test(a[0], m.i16(a[1]), m.i16(a[2]), m.i16(a[3]))
    m.w16(a[1], x)
    m.w16(a[2], y)
    m.w16(a[3], f)
    return r


def _avg_kills(t: TM.Tactical, a: list[int], s: list[int]) -> int:
    """Adapters for routines that return through pointers."""
    left = [t.m.i16(s[0])]
    v = t.avg_kills(a[0], a[1], a[2], a[3], left, TM.s16(s[1]))
    t.m.w16(s[0], left[0])
    return v


def _beam_fire(t: TM.Tactical, a: list[int], s: list[int]) -> int:
    fl, total, shield, refl = t.cb.beam_fire(TM.s16(a[0]), TM.s16(a[1]), TM.s16(a[2]), a[3] & 0xFFFF, TM.s16(s[0]))
    t.m.w16(s[1], total)
    t.m.w16(s[2], shield)
    t.m.w16(s[3], refl)
    return fl


def _ship_damage(t: TM.Tactical, a: list[int], s: list[int]) -> int:
    res, dmg, absorbed = t.cb.ship_damage(TM.s16(a[0]), TM.s16(t.m.i16(a[1])), TM.s16(a[3]), s[0] & 0xFFFF,
                                          s[1] & 0xFFFF, TM.s16(s[2]), TM.s16(s[3]), TM.s16(s[4]))
    t.m.w16(a[1], dmg)
    t.m.w16(a[2], absorbed)
    return res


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
    """The memory regions a routine may change."""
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


# animation, sound and timer state of the screen (the explosion animation, the frame tick 0x19187a, the frame timer);
# the model does not draw, nothing in the rules reads them (Ghidra VAs)
SCREEN_ONLY = ((0x17A48E, 2), (0x180FC0, 0x30), (0x1955D0, 0x1CC), (0x19187A, 2), (0x1B42A8, 4), (0x17C5D8, 1),
               (0x1977C0, 0x10), (0x1A56C8, 0x10), (0x1B3900, 8), (0x1B3A6B, 1),
               (0x1B4294, 8), (0x1A4F20, 0x50),   # + the clip rectangle of the drawing routines, the argument table of the text formatter
               (0x17A438, 0x3C), (0x1B3598, 0x40), (0x1B3A4C, 8), (0x1B489C, 0x40),   # fighter attack animation (0x3e1a4),
               )   # particle effect state (0x13bec4); 0x1955d0: the damage-number queue (35 x 13 bytes, 0xa91ad)


def _screen_only(lin: int) -> bool:
    """Whether an address only holds screen state."""
    return any(va + DD <= lin < va + DD + n for va, n in SCREEN_ONLY)


def differs(a: bytes, b: bytes, base: int = -1) -> list[int]:
    """Offsets where two memory blocks differ, ignoring dwords that hold emulated stack addresses in both and (with the
    block's linear address `base`) the screen-only state above."""
    if a == b:
        return []
    return [k for k in range(len(a)) if a[k] != b[k] and not (_stack_word(a, k) and _stack_word(b, k))
            and not (base >= 0 and _screen_only(base + k))]


def snap(uc, regs) -> list[bytes]:
    """Copies of those regions."""
    return [bytes(uc.mem_read(a, n)) for a, n in regs] + [bytes(uc.mem_read(STACK_BASE, STACK_SIZE))]


class Checker:
    """Hooks the routines while the original plays and compares each call with the model."""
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
        """The hook of one routine: records its arguments and memory."""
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
        """Runs the model on the recorded call and compares."""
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
            diff += [a + k for k in differs(bytes(m.b[a:a + n]), blk, a)][:4000]
        esp_off = esp - STACK_BASE
        if m.hi[esp_off:] != after[-1][esp_off:]:
            diff += [STACK_BASE + k for k in range(esp_off, STACK_SIZE) if m.hi[k] != after[-1][k]][:8]
        if diff:
            vals = {}
            for (a, n), blk in zip(regs, after):
                for d in diff[:4]:
                    if a <= d < a + n:
                        vals[d] = (blk[d - a], m.b[d])
            bad.append(f'(original, model) {[(hex(k), v) for k, v in vals.items()]}')
            bad.append('memory differs at ' + ', '.join(f'{a:#x}' for a in diff[:int(__import__('os').environ.get('TC_SHOW', '8'))]))
        if bad:
            c[1] += 1
            if self.shown < 12:
                self.shown += 1
                print(f'MISMATCH {name} args {[hex(x) for x in args]} stack {[hex(x) for x in stk]}: ' + '; '.join(bad))


def vary(ref: TacticalRef, rnd: random.Random, mutate: bool = False) -> None:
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
    if mutate:
        _mutate(ref, rnd)


# specials that the mutated variants hand out: repairs (3), transporter (35), boarding defence (7), the destroying
# special (24), security (29), and the player trait bytes of repairs (+0x8b0) and boarding (+0x8b8)
MUTATE_SPECIALS = (3, 0x23, 7, 0x18, 0x1D)


def _mutate(ref: TacticalRef, rnd: random.Random) -> None:
    """Changes the dump's ships and players so that the rarer routines run: random specials of MUTATE_SPECIALS,
    marines, a crew level, half of the ships without speed (immobile, boarding targets), the ships moved close
    together, and the repair and boarding trait bytes of the two players."""
    o = ref.o
    for p in (ref.g16(0x1918AC), ref.g16(0x19188E)):
        if 0 <= p < 8:
            pl = o.r32(0x18FF98 + DD) + p * 0xEA9
            o.w8(pl + 0x8B0, rnd.randrange(2))
            o.w8(pl + 0x8B8, rnd.randrange(2))
    base_x, base_y = rnd.randrange(10, 60), rnd.randrange(10, 50)
    for i in range(1, ref.g16(0x1918C0)):
        rec = o.r32(TM.G_COMBAT + DD) + i * TM.REC
        if o.r8(rec + 0x24):
            continue
        for sp in MUTATE_SPECIALS:
            if rnd.random() < 0.4:
                o.w8(rec + 0x4C + (sp >> 3), o.r8(rec + 0x4C + (sp >> 3)) | 1 << (sp & 7))
        o.w8(rec + 0xAF, rnd.randrange(0, 40))
        o.w8(rec + 0xAC, rnd.randrange(5))
        o.w8(rec + 0x21, base_x + 4 * i + rnd.randrange(3))
        o.w8(rec + 0x22, base_y + rnd.randrange(6))
        if rnd.random() < 0.5:
            o.w8(rec + 0x3A, 0)
        if rnd.random() < 0.5:
            o.w16(rec + 0xC0, rnd.randrange(0, 60))
            for k in range(8):
                o.w16(rec + 0x104 + 2 * k, o.r16(rec + 0x104 + 2 * k) * rnd.randrange(2))
def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('dump', type=Path)
    ap.add_argument('--only', default='')
    ap.add_argument('--rounds', type=int, default=100)
    ap.add_argument('--max-calls', type=int, default=400)
    ap.add_argument('--variants', type=int, default=0)
    ap.add_argument('--seed', type=int, default=1)
    ap.add_argument('--battle', action='store_true', help='play whole battles with the model and compare the ends')
    ap.add_argument('--mutate', action='store_true', help='variants also get specials, marines, damage and traits')
    a = ap.parse_args()
    if a.battle:
        bad = model_battle(a.dump, a.rounds)
        for v in range(a.variants):
            bad |= model_battle(a.dump, a.rounds, a.seed * 1000 + v, a.mutate)
        return bad
    names = [n for n in a.only.split(',') if n]
    rnd = random.Random(a.seed)
    totals: dict[str, list[int]] = {}
    for v in range(1 + a.variants):
        ck = Checker(a.dump, names, a.max_calls)
        if v:
            vary(ck.ref, rnd, a.mutate)
        try:
            result, rounds = ck.ref.play(a.rounds)
        except RuntimeError as e:        # a mutated state the original itself does not finish (endless loop)
            print(f'battle {v}: skipped, the original did not finish: {str(e).splitlines()[0]}')
            continue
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



def model_battle(dump: Path, rounds: int, vary_seed: int | None = None, mutate: bool = False) -> int:
    """Plays a whole battle with the model (the routines not in the model run as original code on its memory) and
    compares the random state and every record byte at the end with the reference executor's battle."""
    ref = TacticalRef(dump)
    rnd = random.Random(vary_seed) if vary_seed is not None else None
    if rnd:
        vary(ref, rnd, mutate)
    image = bytearray(ref.o.read(0, MEM))
    try:
        res_ref = ref.play(rounds)
    except RuntimeError as e:          # a mutated state the original itself does not finish (endless loop)
        print(f'variant {vary_seed}: skipped, the original did not finish: {str(e).splitlines()[0]}')
        return 0
    end_ref = snap(ref.o.uc, regions(ref.o.uc))
    ck = Checker.__new__(Checker)
    ck.dump, ck.b = dump, None
    m = TM.Mem(image)
    t = TM.Tactical(m)
    t.orig = ck._hybrid(m, full=True)
    res = t.play(rounds)
    end_model = [bytes(m.b[a:a + n]) for a, n in regions(ref.o.uc)]
    diffs = [a + k for x, y, (a, _n) in zip(end_model, end_ref, regions(ref.o.uc)) for k in differs(x, y, a)]
    same = not diffs
    if diffs:
        print('  memory differs at', ', '.join(f'{d:#x}' for d in diffs[:8]))
    if t.orig_calls:
        print('  original code run by the model: ' + ', '.join(f'{va:#x} x{n}' for va, n in sorted(t.orig_calls.items())))
    print(f'reference: result {res_ref[0]} after {res_ref[1]} rounds, state {ref.rng():08x}; '
          f'model: result {res[0]} after {res[1]} rounds, state {m.g32(TM.G_RNG):08x}; '
          f'memory {"equal" if same else "differs"}')
    return 0 if same and res == res_ref else 1


if __name__ == '__main__':
    sys.exit(main())
