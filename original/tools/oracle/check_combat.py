# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Oracle checks of the combat model (original/tools/combat.py, issue #71) against the original 1.31 routines.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_combat.py [--exe PATH] [-n 3000]
        [--seed 1] [--only NAME[,NAME...]] [-v]

Every check builds a random combat state (ship records with random bytes in the fields no routine reads, valid
ranges in the fields that index tables), writes it into the emulator, calls the original routine, runs the model on
its own copy of the same state and compares the return values, every byte of the ship / missile / player blocks and
the random number state. Routines outside the model (grid geometry, planet damage, missile damage) are replaced in
both by the same small stand-in (`Oracle.replace`), so a check isolates exactly one routine family.
Exit code 0 only if every case of every check matches. Results: docs/re/combat.md.
"""
from __future__ import annotations

import argparse
import logging
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import combat as C  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

log = logging.getLogger("check_combat")

# 1.31 addresses (code = labels.csv; data = pointers/globals the routines read)
P_SHIPS, P_MISSILES, P_PLAYERS, P_LEADERS = 0x18A864, 0x18AB14, 0x18FF98, 0x18B0DC
G_COUNT, G_NEBULA, G_ORDNANCE, G_RNG = 0x1918C0, 0x1918CA, 0x191224, 0x1B1E34
G_ATTACKER, G_DEFENDER, G_COLONY_SLOT = 0x1918AC, 0x19188E, 0x191878
G_TURN, G_ATT_COUNT, G_DEF_COUNT, G_COLONY_FLAGS = 0x191890, 0x1918A2, 0x1918BE, 0x191EF6
T_ARMOUR, T_HULLS = 0x177638, 0x17801E
P_QSHIPS = 0x18A844
F_Q_TARGET, F_Q_STRONGEST, F_Q_DAMAGE = 0x41E88, 0x41F20, 0x40C2A
F_Q_BEAMS, F_Q_MISSILES, F_Q_SPECIALS, F_Q_BOMBS = 0x4221F, 0x41F80, 0x4215C, 0x420C0
T_WEAPONS, T_SHIELDS, T_COMPUTERS = 0x177803, 0x1776A1, 0x177DEC
T_RANGE_HIT, T_RANGE_DMG, T_CREW = 0x175855, 0x175867, 0x17516E
T_COMPONENTS, P_SHIPTAB, P_COLONIES = 0x176F0C, 0x18FF9C, 0x18AB18
N_SHIPS, N_MISSILES, N_PLAYERS, N_LEADERS = 12, 8, 8, 67
Q_FRONT = 0x40                      # zero bytes before the auto-resolve table: the original may hit its record -1

F_DISTANCE = 0x134637
F_RANGE_TO_HIT, F_BEAM_MODS, F_BEAM_FIRE, F_FACING = 0x39406, 0x39434, 0x394F7, 0x39DE0
F_SHIP_DAMAGE, F_SHIELD_MAX, F_SPEED = 0x39985, 0x494A8, 0x4528F
F_ATTACK, F_DEFENCE, F_SET_ALL, F_INITIATIVE = 0x366DD, 0x35D0D, 0x42DE8, 0x42E66
F_MISSILE_SPEED, F_MISSILE_DCV, F_FIGHTER_ATTACK, F_MISSILE_HITS = 0x3CD21, 0x3DFE0, 0x3DF8D, 0x3E095
F_MISSILE_HIT, F_RESOLVE_MISSILE = 0x3A0B9, 0x3D2DF
F_TARGET_ALIVE, F_FINAL_FIRE, F_BEARING_XY, F_KILL_MISSILE = 0x3D299, 0x36C9C, 0x329A4, 0x3BC80
F_DESTROY_SHIP = 0x39E15
F_CAPTURE, F_RAID = 0x37DA8, 0x37308
F_WEAPON_ON, F_IN_RANGE, F_LEGAL, F_CAN_MISSILES, F_FIRE_SHIP = 0x4584C, 0x39F1D, 0x389E8, 0x3A7AA, 0x38B5E
F_PRE_SPECIALS, F_FIRE_BEAM, F_FIRE_MISSILE, F_SPECIAL, F_SALVO = 0x3B332, 0x394F7, 0x3C892, 0x3A82F, 0x3A6CA
G_DRAW_EFFECTS = 0x1918F6
G_FIGHTER_BOMB, G_FIGHTER_BEAM = 0x191242, 0x191254
F_FIGHTER_BOMB, F_FIGHTER_BEAM, F_RETARGET_MISSILE = 0x3AC20, 0x3AD57, 0x3DDD8
F_RECHARGE, F_VORTEX_HIT, F_VORTEX_TURN, F_WEB_TURN, F_MISSILE_KILLER = 0x4A790, 0x3B627, 0x4A4E4, 0x4A5CE, 0xABA09
# stand-ins for tech/leader lookups outside combat
F_OFFICER_LEVEL, F_BEST_DRIVE, F_BEST_COMPUTER, F_BEST_ARMOUR = 0x94951, 0x56726, 0x5680D, 0x5685F
# stand-ins (not modelled here)
F_RANGE_TO_SHIP, F_RANGE_TO_MISSILE, F_BEARING = 0x2885A, 0x28836, 0x32A20
F_PLANET_DAMAGE, F_MISSILE_DAMAGE = 0x3A3C3, 0x3A0B9


def rules_from(o: Oracle) -> C.Rules:
    """The numbers the combat code reads from the component tables, taken from the emulator's data object."""
    r = C.Rules()
    for w in range(46):
        b = T_WEAPONS + w * 28
        r.weapons[w] = C.Weapon(kind=o.r8(b + 12), reload=o.r8(b + 13), flags=o.r16(b + 18), dmin=C.s16(o.r16(b + 20)),
                                dmax=C.s16(o.r16(b + 22)))
    r.shield_level = [C.s16(o.r16(T_SHIELDS + t * 59 + 32)) for t in range(6)]
    r.computer_attack = [o.r16(T_COMPUTERS + c * 22 + 20) for c in range(6)]
    r.hull_defence = [C.s16(o.r16(T_HULLS + c * 36 + 24)) for c in range(9)]
    r.hull_hp = [C.s16(o.r16(T_HULLS + c * 36 + 26)) for c in range(9)]
    r.component_kind = [o.r8(T_COMPONENTS + c * 47) for c in range(39)]
    r.component_value = [C.s16(o.r16(T_COMPONENTS + c * 47 + 1)) for c in range(39)]
    for name, off in (("hull_beams", 16), ("hull_missiles", 18), ("hull_specials", 20), ("hull_bombs", 22)):
        setattr(r, name, [C.s16(o.r16(T_HULLS + c * 36 + off)) for c in range(9)])
    return r


class World:
    """One emulator with the combat blocks allocated once; `load` copies a model state in, `diff` compares."""

    def __init__(self, exe: str, n_missiles: int = N_MISSILES) -> None:
        """The emulator with battle records at fixed places."""
        self.o = Oracle.from_exe(exe)
        self.n_missiles = n_missiles
        self.ships = self.o.alloc(N_SHIPS * C.SHIP_REC)
        self.missiles = self.o.alloc(n_missiles * C.MISSILE_REC)
        self.players = self.o.alloc(N_PLAYERS * C.PLAYER_REC)
        self.leaders = self.o.alloc(N_LEADERS * C.LEADER_REC)
        self.q_front = self.o.alloc(Q_FRONT + N_SHIPS * C.QSHIP_REC)
        self.qships = self.q_front + Q_FRONT
        self.shiptab = self.o.alloc(12 * 0x81)
        self.colonies = self.o.alloc(4 * 0x169)
        self.o.w32(P_SHIPTAB, self.shiptab)
        self.o.w32(P_COLONIES, self.colonies)
        self.o.w32(P_QSHIPS, self.qships)
        self.o.w32(P_SHIPS, self.ships)
        self.o.w32(P_MISSILES, self.missiles)
        self.o.w32(P_PLAYERS, self.players)
        self.o.w32(P_LEADERS, self.leaders)
        self.rules = rules_from(self.o)
        self.armour_bonus = [C.s16(self.o.r16(T_ARMOUR + a * 15 + 10)) for a in range(7)]
        # tech and leader lookups (outside combat) answer from simple functions of their argument
        self.o.replace(F_OFFICER_LEVEL, lambda o, r: officer_level(C.s16(r["eax"])))
        self.o.replace(F_BEST_DRIVE, lambda o, r: best_drive(C.s16(r["eax"])))
        self.o.replace(F_BEST_COMPUTER, lambda o, r: best_computer(C.s16(r["eax"])))
        self.o.replace(F_BEST_ARMOUR, lambda o, r: best_armour(C.s16(r["eax"])))

    def load(self, b: C.Battle) -> None:
        """Writes the model's battle into the emulator."""
        o = self.o
        o.write(self.ships, b.buf)
        o.write(self.missiles, b.missile_buf)
        o.write(self.players, b.player_buf)
        o.write(self.leaders, b.leader_buf)
        o.write(self.q_front, bytes(Q_FRONT))
        o.write(self.qships, b.q_buf)
        o.write(self.shiptab, b.ship_tab)
        o.write(self.colonies, b.colony_tab)
        o.w16(G_ATTACKER, b.attacker_player)
        o.w16(G_DEFENDER, b.defender_player)
        o.w16(G_COLONY_SLOT, b.colony_slot)
        o.w16(G_COUNT, b.count)
        o.w16(G_NEBULA, b.nebula)
        for p, v in enumerate(b.ordnance):
            o.w16(G_ORDNANCE + 2 * p, v)
        for addr, (size, v) in b.extra.items():
            (o.w16 if size == 2 else o.w8)(addr, v)
        o.w16(G_TURN, b.turn)
        o.w16(G_ATT_COUNT, b.attacker_count)
        o.w16(G_DEF_COUNT, b.defender_count)
        o.w8(G_COLONY_FLAGS, b.colony_flags)
        o.w32(G_RNG, b.rng.state)
        for k in range(9):
            o.w16(G_FIGHTER_BOMB + 2 * k, b.fighter_bomb_weapon[k])
            o.w16(G_FIGHTER_BEAM + 2 * k, b.fighter_beam_weapon[k])

    def diff(self, b: C.Battle) -> list[str]:
        """Differences between the emulator state and the model state (empty = equal)."""
        out = []
        for name, addr, buf, rec in (("ships", self.ships, b.buf, C.SHIP_REC),
                                     ("missiles", self.missiles, b.missile_buf, C.MISSILE_REC),
                                     ("players", self.players, b.player_buf, C.PLAYER_REC),
                                     ("leaders", self.leaders, b.leader_buf, C.LEADER_REC),
                                     ("auto-resolve", self.qships, b.q_buf, C.QSHIP_REC)):
            got = self.o.read(addr, len(buf))
            if got != bytes(buf):
                k = next(i for i in range(len(buf)) if got[i] != buf[i])
                out.append(f"{name} differ first at record {k // rec} offset {k % rec:#x}: "
                           f"original {got[k]:#04x} model {buf[k]:#04x}")
        got = C.s16(self.o.r16(G_COUNT))
        if got != C.s16(b.count):
            out.append(f"ship count original {got} model {C.s16(b.count)}")
        for addr, (size, want) in b.extra.items():
            got = self.o.r16(addr) if size == 2 else self.o.r8(addr)
            if got != want:
                out.append(f"global {addr:#x} original {got:#x} model {want:#x}")
        for name, addr, want, size in (("round", G_TURN, b.turn, 2), ("attacker count", G_ATT_COUNT, b.attacker_count, 2),
                                       ("defender count", G_DEF_COUNT, b.defender_count, 2),
                                       ("colony flags", G_COLONY_FLAGS, b.colony_flags, 1)):
            got = self.o.r16(addr) if size == 2 else self.o.r8(addr)
            if got != want & (0xFFFF if size == 2 else 0xFF):
                out.append(f"{name} original {got:#x} model {want & 0xFFFF:#x}")
        if self.o.r32(G_RNG) != b.rng.state:
            out.append(f"rng state original {self.o.r32(G_RNG):#x} model {b.rng.state:#x}")
        return out


def officer_level(officer: int) -> int:
    return (officer * 3) % 6


def best_drive(owner: int) -> int:
    return owner % 6 + 1


def best_computer(owner: int) -> int:
    return owner % 6


def best_armour(owner: int) -> int:
    return owner % 6 + 1          # 0 (no armour: 0 hit points) would hang the original's missile hit loop


# --- random states -------------------------------------------------------------------------------------------------
def random_battle(rng: random.Random, rules: C.Rules, *, nebula: int | None = None, w: World | None = None,
                  n_missiles: int = N_MISSILES) -> C.Battle:
    b = C.Battle(N_SHIPS, rules, Moo2Rng(rng.getrandbits(32)), n_missiles=n_missiles, n_players=N_PLAYERS,
                 n_leaders=N_LEADERS)
    b.officer_level, b.best_drive = officer_level, best_drive
    b.best_computer, b.best_armour = best_computer, best_armour
    if w is not None:
        b.armour_bonus = w.armour_bonus
    b.leader_buf[:] = rng.randbytes(len(b.leader_buf))
    b.attacker_player = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14])
    b.defender_player = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14])
    b.colony_slot = rng.choice([-1, -1, rng.randrange(0, 200)])
    b.buf[:] = rng.randbytes(len(b.buf))              # fields no routine reads stay random
    b.missile_buf[:] = rng.randbytes(len(b.missile_buf))
    b.player_buf[:] = rng.randbytes(len(b.player_buf))
    b.nebula = rng.choice([0, 0, 0, 1]) if nebula is None else nebula
    b.ordnance = [rng.choice([100, 100, 120, 150, 175, 200]) for _ in range(16)]
    for i in range(N_SHIPS):
        random_ship(rng, b, i)
    b.q_buf[:] = rng.randbytes(len(b.q_buf))
    for q in b.q:
        q.owner = rng.choice([0, 1, 2, 8, 9])
        q.hull_class = rng.randrange(9)
        q.state = rng.choice([0, 0, 0, 1, 2])
        q.shield = rng.choice([0, 1, 2, 3, 4, 5, 7])
        q.missile_weapon = rng.choice([0, rng.randrange(14, 21)])
        q.beam_weapon = rng.choice([0, rng.randrange(1, 14)])
        q.bomb_weapon = rng.choice([0, rng.randrange(21, 27)])
        q.special_weapon = rng.choice([0, rng.randrange(32, 40)])
        q.missile_defence, q.beam_defence = rng.randrange(-20, 150), rng.randrange(-20, 150)
        q.beam_attack = rng.randrange(-20, 200)
        q.beam_bonus, q.missile_bonus = rng.choice([0, 0, 25, 50, 100, -10]), rng.choice([0, 0, 25, 50, -10])
        q.hit_points = rng.randrange(1, 400)
        q.damage = rng.randrange(0, q.hit_points)
    for m in b.missiles:
        m.weapon = rng.choice([0, 14, 15, 16, 17, 18, 19, 20, 28, 29, 30, 31])
        m.ship = rng.randrange(N_SHIPS)
        m.count = rng.randrange(-2, 40)
    return b


def random_ship(rng: random.Random, b: C.Battle, i: int) -> None:
    """Randomises one ship of a battle."""
    s = b.ships[i]
    s.owner = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14])
    s.hull_class = rng.randrange(9)
    s.shield_type = rng.choice([0, 0, 1, 2, 3, 4, 5])
    for f in range(4):
        s.shield_facing[f] = rng.randrange(0, 60)
    s.shield_max = rng.randrange(0, 60)
    s.shield_hp = rng.choice([0, rng.randrange(1, 30)])
    s.drive = rng.choice([0, 1, 2, 3, 4, 5, 6])
    s.base_speed = rng.randrange(0, 30)
    s.drive_max = rng.randrange(2, 40)
    s.drive_hp = rng.randrange(0, s.drive_max + 1)
    s.structure_max = rng.randrange(1, 300)
    s.structure_damage = rng.randrange(0, s.structure_max)
    s.armour = rng.choice([0, rng.randrange(0, 200)])
    s.armour_type = rng.randrange(7)
    s.computer = rng.randrange(6)
    s.computer_hp = rng.randrange(0, 20)
    for k in range(8):
        s.weapon_id[k] = rng.choice([rng.randrange(46), C.W_FREEZE, C.W_VORTEX, C.W_SLOWING])
        s.weapon_count[k] = rng.randrange(0, 10)
        s.weapon_unit_hp[k] = rng.randrange(1, 10)
        s.weapon_hp[k] = rng.choice([0, rng.randrange(0, 60)])
        s.special_hp[k] = rng.choice([0, rng.randrange(0, 20)])
    for k in range(5):
        s.specials[k] = rng.getrandbits(8)
        s.damaged_specials[k] = rng.getrandbits(8) & rng.getrandbits(8) & rng.getrandbits(8)
    s.marines = rng.choice([0xFF, rng.randrange(0, 40)])
    s.stasis_by = rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(N_SHIPS)])
    s.black_hole_by = rng.choice([0xFF, 0xFF, 0xFF, rng.randrange(N_SHIPS)])
    s.tractor_target = rng.choice([0xFF, rng.randrange(N_SHIPS)])
    s.removed = rng.choice([0, 0, 0, 1])
    s.departed = rng.choice([0, 0, 0, 1])
    s.beam_attack = rng.randrange(-50, 250)
    s.beam_defence = rng.randrange(-50, 250)
    s.absorbed_energy = rng.randrange(0, 100)
    s.retreating = rng.choice([0, 1])
    s.crew_level = rng.randrange(5)
    s.leader = rng.choice([-1, -1, rng.randrange(N_LEADERS)])
    s.cloak_state = rng.randrange(4)
    s.speed = rng.randrange(-2, 20)


# --- stand-ins for routines outside the model (the same in emulator and model) -------------------------------------
class Standins:
    """Grid geometry, planet damage and missile damage replaced by simple functions of fixed test values."""

    def __init__(self, w: World) -> None:
        """Stand-ins for range, bearing and damage that both sides share."""
        self.band = 0
        self.bearing = 0
        o = w.o
        o.replace(F_RANGE_TO_SHIP, lambda o, r: self.band)
        o.replace(F_RANGE_TO_MISSILE, lambda o, r: self.band)
        o.replace(F_BEARING, lambda o, r: self.bearing)
        o.replace(F_MISSILE_DCV, lambda o, r: self.missile_dcv(C.s16(r["eax"]), C.s16(r["edx"])))
        o.replace(F_PLANET_DAMAGE, self._planet_emu)
        o.replace(F_MISSILE_DAMAGE, self._missile_emu)
        self.w = w

    @staticmethod
    def missile_dcv(weapon: int, owner: int) -> int:
        return (weapon * 7 + owner * 13) % 90 - 10

    @staticmethod
    def planet(dmg: int) -> int:
        return dmg - dmg // 4

    def _planet_emu(self, o, r):
        """Stand-ins for the planet position and the missile damage."""
        p = r["eax"]
        o.w16(p, self.planet(C.s16(o.r16(p))))
        return 2

    def _missile_emu(self, o, r):
        m = self.w.missiles + C.s16(r["eax"]) * C.MISSILE_REC
        d = C.s16(o.r16(r["edx"]))
        o.w16(m + 0xF, C.s16(o.r16(m + 0xF)) - d)
        return None

    def attach(self, b: C.Battle) -> None:
        """Puts the stand-ins on the model's battle."""
        b.range_to_ship = lambda a, t: self.band
        b.range_to_missile = lambda a, m: self.band
        b.bearing = lambda t, a: self.bearing
        b.missile_defence = self.missile_dcv
        b.planet_damage = lambda dmg, mods, wflags: (self.planet(dmg), 2)

        def mdmg(m, dmg, mods, wflags):
            b.missiles[m].count = b.missiles[m].count - dmg
            return dmg
        b.missile_damage = mdmg


# --- checks --------------------------------------------------------------------------------------------------------
def check_tables(w: World, n: int, rng: random.Random):
    o = w.o
    got = ([C.s16(o.r16(T_RANGE_HIT + 2 * k)) for k in range(9)], [C.s16(o.r16(T_RANGE_DMG + 2 * k)) for k in range(9)],
           [tuple(C.s16(o.r16(T_CREW + 8 * lv + 2 * c)) for c in range(4)) for lv in range(5)])
    want = (list(C.RANGE_TO_HIT), list(C.RANGE_DAMAGE), list(C.CREW_TABLE))
    return 3, [] if got == want else [("tables", got, want)]


def check_distance(w: World, n: int, rng: random.Random):
    """One check per routine of the combat rules."""
    bad = []
    for _ in range(n):
        x1, y1, x2, y2 = (rng.randrange(-5, 40) for _ in range(4))
        got = C.s16(w.o.call(F_DISTANCE, eax=x1, edx=y1, ebx=x2, ecx=y2).eax)
        want = C.grid_distance(x1, y1, x2, y2)
        if got != want:
            bad.append(((x1, y1, x2, y2), got, want))
    return n, bad


def check_facing(w: World, n: int, rng: random.Random):
    bad = []
    for brg in range(-10, 400):
        got = w.o.call(F_FACING, eax=brg).eax & 0xFFFF
        if got != C.Battle.facing_shield(brg):
            bad.append((brg, got))
    return 410, bad


def _state_case(w: World, rng: random.Random, fn_model, fn_emu, nebula=None, prep=None):
    """Run one random state through model and original; return a mismatch description or None. `prep(b)` may
    adjust the random state before it is loaded."""
    b = random_battle(rng, w.rules, nebula=nebula, w=w, n_missiles=w.n_missiles)
    if prep:
        prep(b)
    w.load(b)
    try:
        got = fn_emu(b)
    except OracleError as e:
        try:
            fn_model(b)
        except C.ModelFault:
            return None                       # both leave the tables: a documented quirk of the original
        return f"original faulted: {e}"
    want = fn_model(b)
    if got != want:
        return f"result original {got} model {want}"
    d = w.diff(b)
    return "; ".join(d) if d else None


def check_range_to_hit(w: World, n: int, rng: random.Random):
    bad = []
    for _ in range(n):
        i, band = rng.randrange(N_SHIPS), rng.randrange(9)
        r = _state_case(w, rng, lambda b: b.range_to_hit(i, band),
                        lambda b: C.s16(w.o.call(F_RANGE_TO_HIT, eax=i, edx=band).eax))
        if r:
            bad.append((i, band, r))
    return n, bad


def check_beam_modifiers(w: World, n: int, rng: random.Random):
    bad = []
    hit_p, pct_p = w.o.alloc(16), None
    pct_p = hit_p + 8
    for _ in range(n):
        i, band, wpn = rng.randrange(N_SHIPS), rng.randrange(9), rng.randrange(46)
        mods = rng.getrandbits(9) & 0x1FE

        def emu(b):
            w.o.call(F_BEAM_MODS, eax=i, edx=band, ebx=mods, ecx=wpn, stack=(hit_p, pct_p))
            return C.s16(w.o.r16(hit_p)), C.s16(w.o.r16(pct_p))
        r = _state_case(w, rng, lambda b: b.beam_modifiers(i, band, mods, wpn), emu)
        if r:
            bad.append((i, band, mods, wpn, r))
    return n, bad


def check_shield_strength(w: World, n: int, rng: random.Random):
    bad = []
    for _ in range(n):
        i = rng.randrange(N_SHIPS)
        r = _state_case(w, rng, lambda b: C.s16(b.shield_strength(i)),
                        lambda b: C.s16(w.o.call(F_SHIELD_MAX, eax=i).eax))
        if r:
            bad.append((i, r))
    return n, bad


def check_speed(w: World, n: int, rng: random.Random):
    bad = []
    for _ in range(n):
        i = rng.randrange(N_SHIPS)
        r = _state_case(w, rng, lambda b: b.current_speed(i), lambda b: C.s16(w.o.call(F_SPEED, eax=i).eax))
        if r:
            bad.append((i, r))
    return n, bad


def check_ship_damage(w: World, n: int, rng: random.Random):
    """0x39985 with the whole internal-damage chain (armour, systems, structure, crew loss); planet slot excluded."""
    bad = []
    dmg_p = w.o.alloc(16)
    ab_p = dmg_p + 8
    for _ in range(n):
        t = rng.randrange(1, N_SHIPS)
        dmg = rng.choice([rng.randrange(1, 20), rng.randrange(1, 200)])
        facing = rng.randrange(4)
        mods = rng.getrandbits(9) & 0x1FE
        wflags = rng.getrandbits(11) & rng.getrandbits(11)
        an, ach, raid = rng.choice([0, 0, 1]), rng.choice([0, 0, 1]), rng.choice([0, 0, 0, 1])

        def emu(b):
            w.o.w16(dmg_p, dmg)
            r = w.o.call(F_SHIP_DAMAGE, eax=t, edx=dmg_p, ebx=ab_p, ecx=facing, stack=(mods, wflags, an, ach, raid))
            return r.eax & 0xFFFF, C.s16(w.o.r16(dmg_p)), C.s16(w.o.r16(ab_p))
        r = _state_case(w, rng, lambda b: b.ship_damage(t, dmg, facing, mods, wflags, an, ach, raid), emu)
        if r:
            bad.append((t, dmg, facing, hex(mods), hex(wflags), an, ach, raid, r))
    return n, bad


def check_beam_fire(w: World, n: int, rng: random.Random):
    """0x394f7: to-hit rolls, variable damage, shots, displacement/reflection, then the real ship damage."""
    bad = []
    si = Standins(w)
    out = w.o.alloc(32)
    for _ in range(n):
        a, t = rng.randrange(1, N_SHIPS), rng.randrange(N_SHIPS)
        at_missile = rng.choice([0, 0, 0, 1])
        if at_missile:
            t = rng.randrange(N_MISSILES)
        wpn = rng.randrange(46)
        mods = rng.getrandbits(9) & 0x1FE
        si.band, si.bearing = rng.randrange(9), rng.randrange(360)

        def model(b):
            si.attach(b)
            return b.beam_fire(a, t, wpn, mods, at_missile)

        def emu(b):
            w.o.write(out, bytes(32))
            r = w.o.call(F_BEAM_FIRE, eax=a, edx=t, ebx=wpn, ecx=mods, stack=(at_missile, out, out + 4, out + 8))
            return (r.eax & 0xFFFF if not at_missile else r.eax & 0xFFFF, C.s16(w.o.r16(out)),
                    C.s16(w.o.r16(out + 4)), C.s16(w.o.r16(out + 8)))
        r = _state_case(w, rng, model, emu)
        if r:
            bad.append((a, t, wpn, hex(mods), at_missile, si.band, si.bearing, r))
    return n, bad


def check_bonuses(w: World, n: int, rng: random.Random):
    """0x366dd beam attack, 0x35d0d beam/missile defence (with the side, specials, leader and racial parts) and
    0x42de8, which sets all three for every ship."""
    bad = []
    for _ in range(n):
        i, flag = rng.randrange(N_SHIPS), rng.choice([0, 1])
        which = rng.randrange(3)
        if which == 0:
            r = _state_case(w, rng, lambda b: b.attack_bonus(i), lambda b: C.s16(w.o.call(F_ATTACK, eax=i).eax))
        elif which == 1:
            r = _state_case(w, rng, lambda b: b.defence_bonus(i, flag),
                            lambda b: C.s16(w.o.call(F_DEFENCE, eax=i, edx=flag).eax))
        else:
            r = _state_case(w, rng, lambda b: b.set_attack_defence_all(), lambda b: w.o.call(F_SET_ALL) and None)
        if r:
            bad.append((which, i, flag, r))
    return n, bad


def check_initiative(w: World, n: int, rng: random.Random):
    bad = []
    for _ in range(n):
        i = rng.choice([-1, rng.randrange(N_SHIPS)])
        r = _state_case(w, rng, lambda b: b.initiative(i), lambda b: C.s16(w.o.call(F_INITIATIVE, eax=i).eax))
        if r:
            bad.append((i, r))
    return n, bad


def check_missiles(w: World, n: int, rng: random.Random):
    """0x3cd21 missile speed, 0x3dfe0 missile defence, 0x3df8d fighter attack, 0x3e095 missile hit points."""
    bad = []
    hit_ids = list(range(14, 21)) + list(range(28, 32)) + [40]
    for _ in range(n):
        which = rng.randrange(4)
        wpn = rng.randrange(46)
        owner = rng.choice([-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 13])
        mods = rng.getrandbits(16) & rng.getrandbits(16)
        if 28 <= wpn <= 31:
            owner = max(owner, 0)               # fighter speed reads the owner's record even for -1
        if which == 0:
            r = _state_case(w, rng, lambda b: C.s32(b.missile_speed(wpn, mods, owner)),
                            lambda b: C.s32(w.o.call(F_MISSILE_SPEED, eax=wpn, edx=mods, ebx=owner).eax))
        elif which == 1:
            r = _state_case(w, rng, lambda b: b.missile_dcv(wpn, owner),
                            lambda b: C.s16(w.o.call(F_MISSILE_DCV, eax=wpn, edx=owner).eax))
        elif which == 2:
            owner = max(owner, 0)           # -1 would read the record before the player array (never passed)
            r = _state_case(w, rng, lambda b: b.fighter_attack(owner),
                            lambda b: C.s16(w.o.call(F_FIGHTER_ATTACK, eax=owner).eax))
        else:
            wpn = rng.choice(hit_ids)
            r = _state_case(w, rng, lambda b: b.missile_hits(wpn, owner, mods),
                            lambda b: C.s32(w.o.call(F_MISSILE_HITS, eax=wpn, edx=owner, ebx=mods).eax))
        if r:
            bad.append((which, wpn, owner, hex(mods), r))
    return n, bad


def check_missile_hit(w: World, n: int, rng: random.Random):
    """0x3a0b9: beam damage against a missile/fighter stack (one unit per shot, partial damage kept)."""
    bad = []
    p = w.o.alloc(8)
    ids = list(range(14, 21)) + list(range(28, 32)) + [40]
    for _ in range(n):
        m, dmg = rng.randrange(N_MISSILES), rng.randrange(-3, 60)
        wpn = rng.choice(ids)

        def prep(b):
            b.missiles[m].weapon = wpn
            b.missiles[m].partial = rng.randrange(0, 20)

        def emu(b):
            w.o.w16(p, dmg)
            w.o.call(F_MISSILE_HIT, eax=m, edx=p)
            return C.s16(w.o.r16(p))
        r = _state_case(w, rng, lambda b: b.missile_hit(m, dmg), emu, prep=prep)
        if r:
            bad.append((m, dmg, wpn, r))
    return n, bad


def check_missile_volley(w: World, n: int, rng: random.Random):
    """0x3d2df for missiles and torpedoes aimed at a ship: field special, warhead split, jamming (scanners, evasion halving),
    displacement and cloak misses, damage per warhead with decay, and the real ship damage of every hit.
    The target's point defence (0x36c9c), target check, bearing and stack removal are stand-ins."""
    bad = []
    bearing = [0]
    si = Standins(w)                         # planet damage stand-in (the planet slot is a valid target)
    w.o.replace(F_TARGET_ALIVE, lambda o, r: 1)
    w.o.replace(F_FINAL_FIRE, lambda o, r: None)
    w.o.replace(F_BEARING_XY, lambda o, r: bearing[0])
    w.o.replace(F_KILL_MISSILE, lambda o, r: o.w8(w.missiles + C.s16(r["eax"]) * C.MISSILE_REC + 0x19, 0))
    w.o.replace(F_DESTROY_SHIP, lambda o, r: o.w8(w.ships + C.s16(r["eax"]) * C.SHIP_REC + 0x24,
                                                  0x10 + C.s16(r["ecx"])))
    w.o.w16(G_DRAW_EFFECTS, 0)
    ids = list(range(14, 21)) + [40]
    for _ in range(n):
        m = rng.randrange(N_MISSILES)
        bearing[0] = rng.randrange(360)

        def prep(b):
            M = b.missiles[m]
            M.weapon = rng.choice(ids)
            M.owner = rng.randrange(10)
            M.target = rng.randrange(N_SHIPS)
            M.ship = rng.choice([x for x in range(N_SHIPS) if x != M.target])
            M.target_is_missile = rng.choice([0, 0, 0, 0, 1])
            M.count = rng.randrange(-1, 10)
            M.mods = rng.getrandbits(16) & rng.getrandbits(16)
            M.flight = rng.randrange(0, 400)
            M.state = rng.choice([1, 1, 1, 0])
            b.ships[M.target].missile_defence = rng.randrange(-20, 200)
            for k in range(8):
                b.player_buf[k * C.PLAYER_REC + 0x1B7] = rng.choice([0, 3])
                b.player_buf[k * C.PLAYER_REC + 0x18B] = rng.choice([0, 3])
                b.player_buf[k * C.PLAYER_REC + 0x1CC] = rng.choice([0, 3])

        def model(b):
            b.bearing_xy = lambda t, x, y: bearing[0]
            b.planet_damage = lambda dmg, mods, wflags: (si.planet(dmg), 2)

            def kill(mm):
                b.missiles[mm].state = 0
            b.kill_missile = kill

            def destroy(t, how):
                b.ships[t].removed = 0x10 + how
            b.destroy_ship = destroy
            b.resolve_missile(m, 0, 0)
        r = _state_case(w, rng, model, lambda b: w.o.call(F_RESOLVE_MISSILE, eax=m) and None, prep=prep)
        if r:
            bad.append((m, bearing[0], r))
    return n, bad


def check_fighter_volley(w: World, n: int, rng: random.Random):
    """0x3d2df for fighter stacks (weapons 28..31) and the reload of a stack aimed at its own launcher: weakest-shield
    facing, the beam and bomb routines run for real; the target check, point defence, kill / retarget / destroy, the
    planet's defence mask and the capture routine (0x37da8) are stand-ins whose calls are compared."""
    bad = []
    si = Standins(w)
    o = w.o
    o.unreplace(F_MISSILE_HIT)
    log: list = []
    alive = {"seq": []}
    defences = [0]
    seen: dict = {}
    o.w16(G_DRAW_EFFECTS, 0)
    p1, p2 = o.alloc(8), o.alloc(8)

    def alive_emu(o_, r):
        m = C.s16(r["eax"])
        v = alive["seq"].pop(0) if alive["seq"] else 0
        log.append(("alive", m, v))
        return v

    def kill_emu(o_, r):
        m = C.s16(r["eax"])
        log.append(("kill", m))
        o_.w8(w.missiles + m * C.MISSILE_REC + 0x19, 0)

    def destroy_emu(o_, r):
        log.append(("destroy", C.s16(r["eax"]), C.s16(r["ecx"])))
        o_.w8(w.ships + C.s16(r["eax"]) * C.SHIP_REC + 0x24, 0x10 + C.s16(r["ecx"]))
    o.replace(F_TARGET_ALIVE, alive_emu)
    o.replace(F_FINAL_FIRE, lambda o_, r: log.append(("fire", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]))))
    o.replace(F_BEARING_XY, lambda o_, r: 0)
    o.replace(F_KILL_MISSILE, kill_emu)
    o.replace(F_RETARGET_MISSILE, lambda o_, r: log.append(("retarget", C.s16(r["eax"]))))
    o.replace(F_DESTROY_SHIP, destroy_emu)
    o.replace(F_DEFENCES, lambda o_, r: defences[0])

    def planet_emu(o_, r):
        log.append(("planet", C.s16(o_.r16(r["eax"])), C.s16(r["edx"]), C.s16(r["ebx"])))
        return si._planet_emu(o_, r)
    o.replace(F_PLANET_DAMAGE, planet_emu)
    o.replace(F_CAPTURE, lambda o_, r: log.append(("capture", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]),
                                                   C.s16(r["ecx"]), C.s16(o_.r32(r["esp"] + 4)))), ret_pop=4)
    for k in range(n):
        m = rng.randrange(N_MISSILES)
        seq = [rng.choice([1, 1, 1, 0]) for _ in range(rng.randrange(0, 14))] + [1] * rng.choice([0, 20])
        reload = rng.random() < 0.15
        defences[0] = rng.choice([0, 0, 1, 5])

        def prep(b):
            log.clear()
            alive["seq"] = list(seq)
            b.extra = {G_DRAW_EFFECTS: (2, 0)}
            b.fighter_bomb_weapon = [rng.choice([rng.randrange(46), 28, 29, 30, 31, 3, 5, 7, 9]) for _ in range(9)]
            b.fighter_beam_weapon = [rng.choice([rng.randrange(46), 1, 2, 3, 4, 6, 11]) for _ in range(9)]
            for s_ in b.ships:
                s_.owner = rng.randrange(9)
                s_.structure_max = rng.randrange(1, 300)
                s_.structure_damage = rng.randrange(0, s_.structure_max)
                s_.removed = rng.choice([0, 0, 0, 0, 1])
                s_.departed = rng.choice([0, 0, 0, 1])
                s_.stasis_by = rng.choice([0xFF, 0xFF, 0xFF, 3])
                base = rng.randrange(20, 60)
                for f in range(4):
                    s_.shield_facing[f] = rng.choice([base, base, base + rng.randrange(0, 40), rng.randrange(0, 60),
                                                      rng.randrange(190, 260)])   # many ties at the lowest value
            for mm in b.missiles:
                mm.weapon = rng.choice([14, 15, 20, 28, 29, 30, 31, 31, 29, 40])
                mm.ship = rng.randrange(N_SHIPS)
                mm.count = rng.randrange(-1, 12)
                mm.partial = rng.randrange(0, 20)
                mm.target_is_missile = rng.choice([0, 0, 0, 1])
                mm.target = rng.randrange(N_MISSILES if mm.target_is_missile else N_SHIPS)
                mm.mods = rng.choice([0, 0x800, 0x200, rng.randrange(65536)])
                mm.owner = rng.randrange(9)
                mm.shots = rng.choice([0, 1, 1, 2, 3, 255])
                mm.state = rng.choice([1, 1, 1, 1, 0])
            M = b.missiles[m]
            M.weapon = rng.choice([28, 29, 30, 31])
            if reload:
                M.target = M.ship
                M.target_is_missile = 0
                for j in range(8):
                    b.ships[M.ship].weapon_id[j] = rng.choice([M.weapon, M.weapon, rng.randrange(46)])
                    b.ships[M.ship].weapon_ammo[j] = rng.choice([0, 0, 1])
            elif rng.random() < 0.4:
                b.ships[M.ship].owner = M.owner
            if not reload and rng.random() < 0.3:
                M.target = 0
                M.target_is_missile = 0
            si.band = rng.randrange(9)
            for q in range(8):
                b.player_buf[q * C.PLAYER_REC + 0x1B7] = rng.choice([0, 3])

        def model(b):
            log.clear()
            alive["seq"] = list(seq)
            si.attach(b)
            b.target_alive = lambda mm: (lambda v: (log.append(("alive", mm, v)), v)[1])(alive["seq"].pop(0) if alive["seq"] else 0)
            b.final_fire = lambda t, x, y, mm: log.append(("fire", t, x, y, mm))
            b.bearing_xy = lambda t, x, y: 0

            def kill(mm):
                log.append(("kill", mm))
                b.missiles[mm].state = 0
            b.kill_missile = kill
            b.retarget_missile = lambda mm: log.append(("retarget", mm))

            def destroy(t, how):
                log.append(("destroy", t, how))
                b.ships[t].removed = 0x10 + how
            b.destroy_ship = destroy
            b.planet_defences = lambda: defences[0]
            b.capture = lambda ship, t, cnt, x, y: log.append(("capture", ship, t, cnt, x, y))
            b.planet_damage = lambda dmg, mods, wflags: (log.append(("planet", dmg, mods, wflags)), (si.planet(dmg), 2))[1]
            b.resolve_missile(m, rng_xy[0], rng_xy[1])
            for e in log:
                seen[e[0]] = seen.get(e[0], 0) + 1
            M_ = b.missiles[m]
            if M_.state == 1:
                seen["to_launcher"] = seen.get("to_launcher", 0) + 1
            return None, tuple(log)

        rng_xy = [rng.randrange(-100, 700), rng.randrange(-100, 500)]

        def emu(b):
            log.clear()
            o.call(F_RESOLVE_MISSILE, eax=m, edx=rng_xy[0], ebx=rng_xy[1])
            return None, tuple(log)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((m, reload, r))
    logging.getLogger("check_combat").info("fighter_volley coverage (calls seen in the model): %s", seen)
    return n, bad


def check_fire_rules(w: World, n: int, rng: random.Random):
    """The small routines the ship fire loop asks: slot switched on 0x4584c, range 0x39f1d, legal target 0x389e8
    (with 0x3a7aa for missile stacks). Range bands come from the stand-in; the stasis test and special lookup are real."""
    bad = []
    si = Standins(w)
    o = w.o
    for k in range(n):
        which = k % 4
        sl, i, t = rng.randrange(8), rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)
        tm = rng.randrange(N_MISSILES)
        flag = rng.choice([0, 0, 1])
        given = rng.choice([0, 0, rng.randrange(-3, 12)])
        wid = rng.choice([0, 1, 5, 13, 19, 20, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 44, 45, rng.randrange(46)])
        mods = rng.choice([0, 2, 4, 6, rng.randrange(65536)])
        if which == 3:
            flag = 1

        def prep(b):
            si.band = rng.randrange(-2, 12)
            b.ships[i].weapon_id[sl] = wid
            b.ships[i].weapon_mods[sl] = mods
            b.ships[i].weapon_state[sl] = rng.choice([0, 1, 1, 2])
            b.ships[t].original_owner = rng.choice([0, 7, 8, 9, 10])
            b.ships[t].vortex_turns = rng.choice([0, 0, 3])
            b.missiles[tm].weapon = rng.choice([14, 20, 28, 31, 40, 17])
            b.ships[t].owner = rng.choice([0, 8, 9, 10])
            b.ships[t].stasis_by = rng.choice([0xFF, 0xFF, 3])

        tgt = tm if flag == 1 else t
        if which == 0:
            r = _state_case(w, rng, lambda b: b.weapon_is_on(i, sl), lambda b: o.call(F_WEAPON_ON, eax=i, edx=sl).eax & 0xFF, prep=prep)
        elif which == 1:
            r = _state_case(w, rng, lambda b: (si.attach(b), b.weapon_in_range(sl, i, t, flag, given))[1],
                            lambda b: o.call(F_IN_RANGE, eax=sl, edx=i, ebx=t, ecx=flag, stack=(given,)).eax & 0xFFFF, prep=prep)
        elif which == 2:
            flag = 0
            r = _state_case(w, rng, lambda b: b.target_legal(wid, mods, t, 0),
                            lambda b: o.call(F_LEGAL, eax=wid, edx=mods, ebx=t, ecx=0).eax & 0xFFFF, prep=prep)
        else:
            r = _state_case(w, rng, lambda b: b.target_legal(wid, mods, tm, 1),
                            lambda b: o.call(F_LEGAL, eax=wid, edx=mods, ebx=tm, ecx=1).eax & 0xFFFF, prep=prep)
        if r:
            bad.append((which, i, t, sl, wid, hex(mods), flag, given, r))
    return n, bad


def check_fire_ship(w: World, n: int, rng: random.Random):
    """0x38b5e with effects off: the slot loop, reloading of shots, cloak changes, per-kind firing and the clean-up
    (destroy calls, flags). The real slot / range / legality routines run; pre-fire specials, the beam routine, missile
    launch, bomb run, special weapons, destruction and the bearing are stand-ins whose calls and outputs are compared."""
    bad = []
    si = Standins(w)
    o = w.o
    log: list = []
    seen: dict = {}
    G_LAST, G_REAL = 0x1918F4, 0x19357C
    o.w16(G_DRAW_EFFECTS, 0)
    o.unreplace(F_MISSILE_HIT)
    beam_out = {"v": (0, 0, 0, 0)}
    emu_res = [0]

    def beam_emu(o_, r):
        fl, hit, o2, refl = beam_out["v"]
        ship, t, wid, mods = C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), r["ecx"] & 0xFFFF
        sp = r["esp"]
        log.append(("beam", ship, t, wid, mods, C.s16(o_.r32(sp + 4))))
        o_.w16(o_.r32(sp + 8), hit)
        o_.w32(o_.r32(sp + 12), o2 & 0xFFFFFFFF)
        o_.w32(o_.r32(sp + 16), refl & 0xFFFFFFFF)
        return fl
    o.replace(F_FIRE_BEAM, beam_emu, ret_pop=16)
    o.replace(0x49ED1, lambda o_, r: None)             # ship centre offsets and weapon arcs only feed the drawing
    o.replace(0x32AD1, lambda o_, r: 0)
    o.replace(F_PRE_SPECIALS, lambda o_, r: log.append(("pre", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]))))
    o.replace(F_FIRE_MISSILE, lambda o_, r: log.append(("launch", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]))))
    o.replace(F_SALVO, lambda o_, r: (log.append(("salvo", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]))),
                                      C.s16(r["eax"]) * 7 + C.s16(r["ebx"]) - 3)[1])
    def special_emu(o_, r):
        a, slot = C.s16(r["eax"]), C.s16(o_.r32(r["esp"] + 4))
        log.append(("special", a, C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]), slot, C.s16(o_.r32(r["esp"] + 8))))
        o_.w8(w.ships + a * C.SHIP_REC + 0x5B + slot * 11, 0)       # the real routine clears the slot's shots
    o.replace(F_SPECIAL, special_emu, ret_pop=8)

    def destroy_emu(o_, r):
        log.append(("destroy", C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"])))
        o_.w8(w.ships + C.s16(r["eax"]) * C.SHIP_REC + 0x24, 0x10 + C.s16(r["ecx"]))
    o.replace(F_DESTROY_SHIP, destroy_emu)
    o.replace(F_CAN_MISSILES, lambda o_, r: (log.append(("canmiss", C.s16(r["eax"]), r["edx"] & 0xFFFF)), 0)[1] if False else None)
    o.unreplace(F_CAN_MISSILES)
    for k in range(n):
        i, t = rng.randrange(1, N_SHIPS), rng.choice([0, 0, rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)])
        tm = rng.randrange(N_MISSILES)
        flag = rng.choice([0, 0, 0, 1])
        pos = [rng.randrange(0, 640), rng.randrange(0, 480), rng.randrange(0, 640), rng.randrange(0, 480)]
        beam_out["v"] = (rng.randrange(0, 4), rng.randrange(-2, 12), rng.randrange(0, 5), rng.choice([0, 0, rng.randrange(1, 30)]))
        tgt = tm if flag else t

        def prep(b):
            log.clear()
            b.extra = {G_DRAW_EFFECTS: (2, 0), G_LAST: (2, 0x1234), G_REAL: (1, 0)}
            si.band = rng.randrange(0, 10)
            si.bearing = rng.randrange(360)
            b.ships[i].cloak_state = rng.randrange(8)
            for s_ in b.ships:
                s_.stasis_by = rng.choice([0xFF] * 9 + [3])
                s_.removed = rng.choice([0] * 9 + [1])
                s_.original_owner = rng.choice([0, 7, 8, 9])
                s_.vortex_turns = rng.choice([0, 0, 0, 2])
                s_.owner = rng.choice([0, 1, 8, 9, 10])
                for f in range(4):
                    s_.shield_facing[f] = rng.randrange(0, 40)
                s_.structure_max = rng.randrange(1, 300)
                s_.structure_damage = rng.randrange(0, s_.structure_max)
            sh = b.ships[i]
            for sl in range(8):
                sh.weapon_id[sl] = rng.choice([rng.choice([0, 1]), rng.choice([1, 2, 3, 5, 7]), rng.choice([14, 15, 16, 19, 20, 40]),
                                               rng.choice([21, 22, 25, 26]), rng.choice([28, 29, 30, 31]),
                                               rng.choice([13, 32, 33, 34, 35, 36, 37, 38, 39, 44]), rng.randrange(46)])
                sh.weapon_mods[sl] = rng.choice([0, 0, 2, 4, rng.randrange(65536)])
                sh.weapon_arc[sl] = rng.choice([0xF, 0xF, 0xF, 1, 0x10, rng.randrange(256)])
                sh.weapon_ammo[sl] = rng.choice([0, 0, 1, 2, rng.randrange(-2, 5)])
                sh.weapon_state[sl] = rng.choice([1, 1, 1, 0, 2])
                sh.weapon_shots[sl] = rng.choice([0, 0, 1, 2, 4])
                sh.weapon_fired[sl] = rng.choice([0, 1, 1, 2])
                sh.weapon_count[sl] = rng.randrange(0, 5)
            for mm in b.missiles:
                mm.count = rng.randrange(-1, 12)
                mm.weapon = rng.choice([0, 14, 15, 20, 28, 31, 40])
                mm.partial = rng.randrange(20)

        def model(b):
            log.clear()
            si.attach(b)
            b.pre_weapon_specials = lambda a, tt, f: log.append(("pre", a, tt, f))
            b.beam_weapon = lambda a, tt, wid, mods, f: (log.append(("beam", a, tt, wid, mods, f)), beam_out["v"])[1]
            b.fire_missile = lambda a, tt, kk, f: log.append(("launch", a, tt, kk, f))

            def salvo(a, tt, kk):
                log.append(("salvo", a, tt, kk))
                return a * 7 + kk - 3
            b.fire_bomb = salvo
            def special(a, x, y, tt, slot, f, *rest):
                log.append(("special", a, x, y, tt, slot, f))
                b.ships[a].weapon_shots[slot] = 0
            b.special_weapon = special

            def destroy(tt, how):
                log.append(("destroy", tt, pos[0] if tt == i else pos[2], pos[1] if tt == i else pos[3], how))
                b.ships[tt].removed = 0x10 + how
            b.destroy_ship = destroy
            b.planet_damage = lambda dmg, mods, wflags: (si.planet(dmg), 2)
            r = b.fire_ship(i, pos[0], pos[1], tgt, pos[2], pos[3], flag)
            if r is None:                      # no slot was looked at: the original returns an unset local
                seen["unset"] = seen.get("unset", 0) + 1
                r = emu_res[0]
            for e in log:
                seen[e[0]] = seen.get(e[0], 0) + 1
            return r, tuple(log)

        def emu(b):
            log.clear()
            r = o.call(F_FIRE_SHIP, eax=i, edx=pos[0], ebx=pos[1], ecx=tgt, stack=(pos[2], pos[3], flag)).eax
            emu_res[0] = C.s16(r)
            return C.s16(r), tuple(log)
        res = _state_case(w, rng, model, emu, prep=prep)
        if res:
            bad.append((i, tgt, flag, res))
    logging.getLogger("check_combat").info("fire_ship coverage: %s", seen)
    return n, bad


def _destroy_standin(w: World, b: C.Battle | None = None):
    """Ship removal (0x39e15) replaced in both: marks the removed byte with 0x10 + the reason."""
    if b is None:
        w.o.replace(F_DESTROY_SHIP, lambda o, r: o.w8(w.ships + C.s16(r["eax"]) * C.SHIP_REC + 0x24,
                                                      0x10 + C.s16(r["ecx"])))
        return

    def destroy(t, how):
        b.ships[t].removed = 0x10 + how
    b.destroy_ship = destroy


def check_turn_effects(w: World, n: int, rng: random.Random):
    """0x4a790 shield recharge, 0x4a4e4 vortex count-down, 0x4a5ce web damage (with the real ship damage),
    0x3b627 vortex hit (state only, effects off)."""
    bad = []
    si = Standins(w)
    _destroy_standin(w)
    w.o.w16(G_DRAW_EFFECTS, 0)
    for _ in range(n):
        which = rng.randrange(4)
        side = rng.randrange(15)
        a, t = rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)

        def prep(b):
            for s in b.ships:
                s.web_damage = rng.choice([0, 0, rng.randrange(-3, 40)])
                s.vortex_turns = rng.randrange(0, 3)

        def model(b):
            _destroy_standin(w, b)
            b.planet_damage = lambda dmg, mods, wflags: (si.planet(dmg), 2)
            return [b.recharge_shields, lambda: b.vortex_turn(side), lambda: b.web_turn(side),
                    lambda: b.vortex_hit(a, t)][which]()

        def emu(b):
            f, kw = [(F_RECHARGE, {}), (F_VORTEX_TURN, {"eax": side}), (F_WEB_TURN, {"eax": side}),
                     (F_VORTEX_HIT, {"eax": a, "edx": t})][which]
            w.o.call(f, **kw)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, side, a, t, r))
    return n, bad


def check_missile_killer(w: World, n: int, rng: random.Random):
    """0xaba09: anti-missile shots at a stack (stack removal 0x3bc80 replaced: zeroes the record)."""
    bad = []
    w.o.replace(F_KILL_MISSILE, lambda o, r: o.write(w.missiles + C.s16(r["eax"]) * C.MISSILE_REC,
                                                     bytes(C.MISSILE_REC)))
    w.o.w16(G_DRAW_EFFECTS, 0)
    for _ in range(n):
        i, slot, m, units = rng.randrange(N_SHIPS), rng.randrange(8), rng.randrange(N_MISSILES), rng.randrange(9)

        def model(b):
            def kill(mm):
                b.missile_buf[mm * C.MISSILE_REC:(mm + 1) * C.MISSILE_REC] = bytes(C.MISSILE_REC)
            b.kill_missile = kill
            b.missile_killer(i, slot, m, units)

        def prep(b):
            b.missiles[m].count = rng.randrange(0, 8)

        r = _state_case(w, rng, model, lambda b: w.o.call(F_MISSILE_KILLER, eax=i, ecx=m, stack=(slot, units)) and None,
                        prep=prep)
        if r:
            bad.append((i, slot, m, units, r))
    return n, bad


def check_auto_resolve(w: World, n: int, rng: random.Random):
    """Auto-resolve (Tactical Combat off): 0x41e88 random target, 0x41f20 strongest target, 0x40c2a damage,
    0x4221f beam, 0x41f80 missile, 0x4215c special and 0x420c0 bomb volleys."""
    bad = []
    for _ in range(n):
        which = rng.randrange(7)
        a = rng.randrange(N_SHIPS)
        t = rng.randrange(N_SHIPS)
        dmg = rng.randrange(-5, 300)

        def prep(b):
            for k in range(8):
                b.player_buf[k * C.PLAYER_REC + 0x1B7] = rng.choice([0, 3])
                b.player_buf[k * C.PLAYER_REC + 0x18B] = rng.choice([0, 3])
                b.player_buf[k * C.PLAYER_REC + 0x1CC] = rng.choice([0, 3])

        def model(b):
            r = [lambda: b.q_target(a), lambda: b.q_target_strongest(a), lambda: b.q_damage(t, dmg),
                 lambda: b.q_beams(a, t), lambda: b.q_missiles(a, t), lambda: b.q_specials(a, t),
                 lambda: b.q_bombs(a)][which]()
            return C.s16(r) if which in (0, 1) else None

        def emu(b):
            f, kw = [(F_Q_TARGET, {"eax": a}), (F_Q_STRONGEST, {"eax": a}), (F_Q_DAMAGE, {"eax": t, "edx": dmg}),
                     (F_Q_BEAMS, {"eax": a, "edx": t}), (F_Q_MISSILES, {"eax": a, "edx": t}),
                     (F_Q_SPECIALS, {"eax": a, "edx": t}), (F_Q_BOMBS, {"eax": a})][which]
            r = w.o.call(f, **kw)
            return C.s16(r.eax) if which in (0, 1) else None
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, a, t, dmg, r))
    return n, bad


F_DISSIPATOR, F_RETREAT, F_RETARGET_AT = 0x42A61, 0x45964, 0x3891E


def check_retreat(w: World, n: int, rng: random.Random):
    """0x42a61 retreat blocker, 0x45964 retreat with 0x4588c (held effects end); missile retargeting replaced."""
    bad = []
    w.o.replace(F_RETARGET_AT, lambda o, r: None)
    w.o.w16(G_DRAW_EFFECTS, 0)
    for _ in range(n):
        which, i, side = rng.randrange(2), rng.randrange(N_SHIPS), rng.randrange(15)
        if which == 0:
            r = _state_case(w, rng, lambda b: b.dissipator_present(side),
                            lambda b: C.s16(w.o.call(F_DISSIPATOR, eax=side).eax))
        else:
            def prep(b):
                for s in b.ships:
                    s.stasis_by = rng.choice([0xFF, i, rng.randrange(N_SHIPS)])
                    s.black_hole_by = rng.choice([0xFF, i])
                    s.tractor_target = rng.choice([0xFF, i])
            r = _state_case(w, rng, lambda b: b.retreat_ship(i), lambda b: w.o.call(F_RETREAT, eax=i) and None,
                            prep=prep)
        if r:
            bad.append((which, i, side, r))
    return n, bad


F_COLONY_DAMAGE, F_REMOVE_BUILDING = 0x423F6, 0x145EA
ROUND_START, ROUND_END = 0x40410, 0x40648


def building_strength(colony: int, kind: int) -> int:
    return 1 + (kind * 7 + colony * 3) % 60


def _prep_rounds(rng: random.Random, b: C.Battle) -> None:
    """A random state for the combat rounds."""
    b.count = rng.choice([rng.randrange(1, N_SHIPS + 1), rng.randrange(4, N_SHIPS + 1)])
    b.attacker_count = rng.choice([rng.randrange(0, b.count + 1), rng.randrange(1, max(2, b.count))])
    b.colony_flags = rng.choice([0, 15, rng.randrange(16), rng.randrange(256)])
    b.turn = rng.choice([0] * 12 + [1, 2, 47, 48, 49, 50])
    b.colony_slot = rng.choice([-1, rng.randrange(0, 200)])
    b.attacker_player = rng.choice([0, 1, 2, 8, 9])
    b.remove_building = building_strength
    for q in b.q:
        q.owner = rng.choice([b.attacker_player, b.attacker_player, 1 - b.attacker_player % 2, 2, 8, 9])
        q.hull_class = rng.randrange(9)
        q.state = rng.choice([0, 0, 0, 0, 0, 0, 1, 2])
        if rng.random() < 0.8:                    # long battles: sturdy records, many without some weapon kinds
            q.hit_points = rng.randrange(1, 30000)
            q.damage = rng.randrange(0, q.hit_points)
            q.shield = rng.choice([0, 1, 2, 3, 4, 5, 7])
        if rng.random() < 0.5:
            q.beam_weapon = q.missile_weapon = 0
        if rng.random() < 0.5:
            q.special_weapon = q.bomb_weapon = 0
    if rng.random() < 0.05:                       # every ship comes worn out: no strongest enemy for the colony
        b.colony_flags |= 4
        b.q[0].state = 0
        for q in b.q[1:]:
            q.hit_points = rng.randrange(1, 300)
            q.damage = q.hit_points + rng.randrange(0, 200)


def check_auto_rounds(w: World, n: int, rng: random.Random):
    """The auto-resolve round loop (0x40410..0x40648 of 0x40148) and the colony damage step 0x423f6: the real volley
    routines run in both; only the colony's building removal is replaced."""
    bad = []
    w.o.replace(F_REMOVE_BUILDING, lambda o, r: {"ecx": building_strength(C.s16(r["eax"]), C.s16(r["edx"]))})
    for k in range(n):
        which = 0 if k % 4 == 0 else 1

        def prep(b):
            _prep_rounds(rng, b)
            if which == 0:                       # the colony step alone: the colony record carries random damage
                b.q[0].damage = rng.choice([0, 39, 40, rng.randrange(-100, 3000), rng.randrange(0, 30000)])
                b.q[0].state = rng.choice([0, 1, 2])

        def model(b):
            if which == 0:
                b.q_colony_damage()
                return None
            return C.s16(b.q_rounds(w.rules.weapons[38].dmax))

        def emu(b):
            if which == 0:
                w.o.call(F_COLONY_DAMAGE)
                return None
            ebp = w.o.run(ROUND_START, ROUND_END)
            return C.s16(w.o.r32(ebp + 0x56))
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, r))
    return n, bad


F_PLANET_REAL, F_PLANET_SALVO, F_DEFENCES, F_DESTROY_DEF, F_BOMB_HITS = 0x3A3C3, 0x3A6CA, 0x3A142, 0x3A19E, 0xDD2F2
EXTRA_GLOBALS = ((0x1918E2, 2), (0x191B5F, 1), (0x191B60, 2), (0x191B5C, 1), (0x1918F6, 2))


def bomb_apply(rec: bytearray) -> None:
    """Stand-in for the colony's reaction (0xdd2f2): results that depend only on the damage record."""
    v = sum((i + 1) * x for i, x in enumerate(rec[:0x20]))
    rec[0x2A], rec[0x25], rec[0x26] = (v >> 1) % 3 == 0, (v >> 3) % 3 == 0, (v >> 5) % 3 == 0
    struct.pack_into("<i", rec, 0x45, v % 40 - 5)


def check_planet(w: World, n: int, rng: random.Random):
    """0x3a3c3 (hit on the planet slot) and 0x3a6ca (a weapon slot's shots at the planet). The colony routines it
    calls (0x3a142, 0x3a19e, 0xdd2f2) are replaced by small functions of their input in both."""
    o = w.o
    ctx = {"defences": 0, "calls": []}
    o.replace(F_DEFENCES, lambda o, r: ctx["defences"])

    def destroy(o, r):
        ctx["calls"].append(C.s16(r["eax"]))

    def bomb(o, r):
        rec = bytearray(o.read(r["eax"], 0x49))
        ctx["calls"].append(bytes(rec))
        bomb_apply(rec)
        o.write(r["eax"], bytes(rec))
    o.replace(F_DESTROY_DEF, destroy)
    o.replace(F_BOMB_HITS, bomb)
    scratch = o.alloc(64)
    bad = []
    codebytes = (o.r8(0x14AA5), o.r8(0x14AAB), o.r8(0x14AA8))
    for k in range(n):
        which = k % 3
        wflags = rng.choice([0, 0, 8, 0x20, 0x28, 0x80, 0x88, 0xA0, 0x100, 0x4])
        dmg = rng.choice([rng.randrange(-5, 400), rng.randrange(0, 40), rng.randrange(0, 120), rng.randrange(0, 120), 32767, -32768, rng.randrange(-32768, 32768)])
        defences = rng.choice([0, 0, 1, 2, 5, 0x100, -3])
        slot = rng.randrange(8)
        a = rng.randrange(1, N_SHIPS)

        def prep(b):
            b.defender_player = rng.randrange(8)
            b.attacker_player = rng.choice([0, 1, 5, 9, 200])
            b.colony_slot = rng.choice([-1, 3, 7, 200, 255, 300])
            b.bomb_losses = codebytes
            for pb in range(8):
                b.player_buf[pb * C.PLAYER_REC + 0x182] = rng.choice([0, 3, 3, 7])
                b.player_buf[pb * C.PLAYER_REC + 0x1D8] = rng.choice([0, 3, 3, 7])
            P = b.ships[0]
            P.owner = rng.randrange(8)
            P.shield_type = rng.choice([0, 0, 1, 3, 0x17, 7])
            for f in range(2):
                P.shield_facing[f] = rng.choice([0, rng.randrange(0, 80), rng.randrange(0, 500)])
            P.structure_damage = rng.choice([0, rng.randrange(0, 90), rng.randrange(0, 3000), rng.randrange(0, 32768)])
            P.structure_max = rng.choice([0, rng.randrange(0, 150), rng.randrange(0, 600), 0x7CF0, 0x7D00, 0x7FFF])
            for k in range(5):
                P.specials[k] = rng.choice([0, 0, 0x80, 0xFF])
                P.damaged_specials[k] = rng.choice([0, 0, 0, 0x80])
            b.extra = {a_: (sz, rng.choice([0, 1, rng.randrange(0, 1 << (8 * sz))])) for a_, sz in EXTRA_GLOBALS}
            if rng.random() < 0.7:
                b.extra[0x1918F6] = (2, 1)
            A = b.ships[a]
            A.owner = rng.randrange(8)
            for sl in range(8):
                A.weapon_id[sl] = rng.randrange(0, 46)
                A.weapon_shots[sl] = rng.choice([0, 1, 2, 3, 6])
            b.ordnance = [rng.choice([0, 50, 100, 100, 150, 200, 325]) for _ in range(16)]
            ctx["defences"], ctx["calls"] = defences, []
            b.planet_defences = lambda: ctx["defences"]
            b.destroy_defences = lambda n_: ctx["calls"].append(n_)

            def bh(rec):
                ctx["calls"].append(bytes(rec))
                bomb_apply(rec)
            b.bomb_hits = bh

        def model(b):
            if which == 2:
                r = (b.planet_salvo(a, slot), tuple(ctx["calls"]))
            else:
                r = b.planet_damage_real(dmg, 0, wflags) + (tuple(ctx["calls"]),)
            ctx["calls"] = []
            return r

        def emu(b):
            ctx["calls"] = []
            if which == 2:
                r = o.call(F_PLANET_SALVO, eax=a, ebx=slot)
                out = (C.s32(r.eax), tuple(ctx["calls"]))
            else:
                o.w16(scratch, dmg)
                r = o.call(F_PLANET_REAL, eax=scratch, edx=0, ebx=wflags)
                out = (C.s16(o.r16(scratch)), r.eax & 0xFFFF, tuple(ctx["calls"]))
            ctx["calls"] = []
            return out
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, wflags, dmg, defences, r))
    return n, bad


F_FINAL_FIRE_REAL, F_OVERWATCH, F_MAX_RANGE = 0x36C9C, 0x36ED1, 0x37173
F_CENTER, F_WILL_DAMAGE, F_SAFE_FIRE, F_FIRE_AT = 0x49ED1, 0x2AED2, 0x27F9F, 0x38B5E
F_RANGE_XY, F_EXPECTED_DAMAGE, F_CHASE_TIME = 0x286E8, 0x289C4, 0x3F95F


def pd_center(i):
    return (i * 3) % 7 - 2, (i * 5) % 11 - 3


def pd_will(i, m):
    return int((i * 3 + m) % 4 != 0)


def pd_safe(i, sphere, w, saved):
    return int((i + w + saved) % 3 != 0)


def pd_range(i, x, y):
    return ((C.s16(x) * 7 + C.s16(y) * 13 + i * 3) & 0xFFFF) % 12


def pd_expected(i, slot, t, z, r):
    return (i * 5 + slot * 3 + r) % 5 - 1


def pd_chase(j, gx, gy):
    return (j * 5 + gx * 3 + gy) % 30


def check_point_defence(w: World, n: int, rng: random.Random):
    """Point defence: 0x36c9c (a ship fires its defensive weapons at a missile stack), 0x36ed1 (defensive fire at a
    moving ship), 0x37173 (the range a ship keeps for it). Geometry, the weapon animation and the damage estimate are
    replaced in both by small functions of their inputs; the slot states, the ship's range byte and the call lists
    are compared."""
    o = w.o
    ctx = {"calls": [], "limit": 2, "kill": None}
    o.replace(F_CENTER, lambda o, r: (o.w32(r["edx"], pd_center(C.s16(r["eax"]))[0] & 0xFFFFFFFF),
                                      o.w32(r["ebx"], pd_center(C.s16(r["eax"]))[1] & 0xFFFFFFFF)) and None)
    o.replace(F_WILL_DAMAGE, lambda o, r: pd_will(C.s16(r["eax"]), C.s16(r["edx"])))
    o.replace(F_SAFE_FIRE, lambda o, r: pd_safe(C.s16(r["eax"]), r["edx"] & 0xFF, C.s16(r["ebx"]), C.s16(r["ecx"])))
    o.replace(F_RANGE_XY, lambda o, r: pd_range(C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"])))
    o.replace(F_CHASE_TIME, lambda o, r: pd_chase(C.s16(r["eax"]), r["edx"] & 0xFF, r["ebx"] & 0xFF))

    def expected(o, r):
        return pd_expected(C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]),
                           C.s16(o.r32(r["esp"] + 4)))
    o.replace(F_EXPECTED_DAMAGE, expected, ret_pop=4)

    def fire(o, r):
        ctx["calls"].append((C.s16(r["eax"]), C.s16(r["edx"]), C.s16(r["ebx"]), C.s16(r["ecx"]),
                             C.s16(o.r32(r["esp"] + 4)), C.s16(o.r32(r["esp"] + 8)), o.r32(r["esp"] + 12),
                             tuple(o.r8(w.ships + C.s16(r["eax"]) * C.SHIP_REC + 0x5A + 11 * q) for q in range(8))))
        if ctx["kill"] is not None and len(ctx["calls"]) >= ctx["limit"]:
            o.w16(w.missiles + ctx["kill"] * C.MISSILE_REC, 0)
    o.replace(F_FIRE_AT, fire, ret_pop=12)
    bad = []
    for k in range(n):
        which = k % 3
        i, m = rng.randrange(N_SHIPS), rng.randrange(N_MISSILES)
        pos = {"x": rng.randrange(-30, 400), "y": rng.randrange(-30, 400)}
        x1, y1, x2, y2 = (rng.randrange(-10, 300) for _ in range(4))

        def prep(b):
            b.count = rng.randrange(1, N_SHIPS + 1)
            ctx["calls"], ctx["limit"] = [], rng.randrange(1, 5)
            ctx["kill"] = m if which == 0 else None
            b.center_offsets = pd_center
            b.will_damage, b.safe_to_fire, b.range_to_xy = pd_will, pd_safe, pd_range
            b.expected_damage, b.chase_time = pd_expected, pd_chase

            def fire_at(i_, dx, dy, t, mx, my, f):
                ctx["calls"].append((i_, dx, dy, t, mx, my, f, tuple(b.ships[i_].weapon_state)))
                if ctx["kill"] is not None and len(ctx["calls"]) >= ctx["limit"]:
                    b.missiles[ctx["kill"]].weapon = 0
            b.fire_at = fire_at
            for s_ in b.ships:
                s_.defence_range = rng.choice([0, 1, 5, 12, 24, 24, 255, 100] + [rng.randrange(1, 25)])
                s_.cloak_state = rng.choice([0, 0, 0, 1, 2, 3, 4])
                s_.removed = rng.choice([0, 0, 0, 0, 1])
                s_.departed = rng.choice([0, 0, 0, 0, 1])
                s_.structure_damage = rng.randrange(0, s_.structure_max) if rng.random() < 0.9 else s_.structure_max
                s_.owner = rng.choice([0, 1, 2, 3])
                for sl in range(8):
                    s_.weapon_id[sl] = rng.choice([rng.randrange(46), 13, 0x21, 1, 3, 5, 2, 4, 6, 7, 8, 9, 10, 11, 12])
                    s_.weapon_mods[sl] = rng.choice([0, 0, 2, 4, 4, 4, 5, 6, rng.randrange(65536)])
                    s_.weapon_state[sl] = rng.choice([0, 1, 1, 2, 0xFF, rng.randrange(256)])
                    s_.weapon_shots[sl] = rng.choice([0, 1, 2, 5])
                s_.grid_x, s_.grid_y = rng.randrange(0, 20), rng.randrange(0, 20)
                if rng.random() < 0.3:
                    s_.weapon_id[rng.randrange(8)] = 13
            for mm in b.missiles:
                mm.weapon = rng.choice([14, 20, 28, 40, 15, 29, rng.randrange(46)])
                mm.count = rng.choice([-1, 1, 5, 30, 30])
                mm.x, mm.y = rng.randrange(-5, 300), rng.randrange(-5, 300)
            ship = b.ships[i]
            if which == 0 and rng.random() < 0.5:        # a sphere weapon at the ship's own cell
                a = pd_center(i)
                ship.grid_x, ship.grid_y = rng.randrange(0, 15), rng.randrange(0, 15)
                pos["x"] = ship.grid_x * 20 + a[0]
                pos["y"] = ship.grid_y * 20 + a[1]
            ship.drive_hp = max(1, ship.drive_hp)
            ship.removed = ship.departed = 0

        def model(b):
            ctx["calls"] = []
            if which == 0:
                b.final_fire_real(i, pos["x"], pos["y"], m)
                return tuple(ctx["calls"])
            if which == 1:
                b.overwatch(i, x1, y1, x2, y2)
                return tuple(ctx["calls"])
            return b.max_defence_range(i)

        def emu(b):
            ctx["calls"] = []
            if which == 0:
                o.call(F_FINAL_FIRE_REAL, eax=i, edx=pos["x"], ebx=pos["y"], ecx=m)
                return tuple(ctx["calls"])
            if which == 1:
                o.call(F_OVERWATCH, eax=i, edx=x1, ebx=y1, ecx=x2, stack=(y2,))
                return tuple(ctx["calls"])
            return C.s32(o.call(F_MAX_RANGE, eax=i).eax)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, i, r))
    return n, bad


F_TURN_START, F_BEING_CAPTURED, F_SET_CAPTURING, F_NET_WAIT = 0x42B70, 0x388CE, 0x388E7, 0x3FBFE


def check_turn_start(w: World, n: int, rng: random.Random):
    """0x42b70: the start of a ship's turn (with the real retreat 0x45964 and speed 0x4528f); the capture query,
    its flag setter and the network wait are replaced in both by small stand-ins whose calls are compared."""
    o = w.o
    ctx = {"calls": [], "capt": 0}
    o.replace(F_BEING_CAPTURED, lambda o, r: ctx["capt"])
    o.replace(F_SET_CAPTURING, lambda o, r: ctx["calls"].append(("capturing", C.s16(r["eax"]))))
    o.replace(F_NET_WAIT, lambda o, r: ctx["calls"].append(("net", C.s16(r["eax"]))))
    o.replace(F_RETARGET_AT, lambda o, r: None)
    o.w16(G_DRAW_EFFECTS, 0)
    bad = []
    for _ in range(n):
        i = rng.randrange(N_SHIPS)

        def prep(b):
            b.count = rng.randrange(1, N_SHIPS + 1)
            ctx["calls"], ctx["capt"] = [], rng.choice([0, 0, 1, 2, 3])
            b.being_captured = lambda i_: ctx["capt"]
            b.set_capturing = lambda i_: ctx["calls"].append(("capturing", i_))
            b.net_wait = lambda f: ctx["calls"].append(("net", f))
            b.extra = {0x1918CE: (2, rng.choice([0, 1])), 0x175853: (2, rng.choice([0, 1])), G_DRAW_EFFECTS: (2, 0)}
            b.retarget_missiles_at = lambda t: None
            for s_ in b.ships:
                s_.retreating = rng.choice([0, 0, 1, 2])
                s_.departed = rng.choice([0, 0, 0, 1])
                s_.stasis_by = rng.choice([0xFF, i, i, rng.randrange(N_SHIPS)])
                s_.cloak_state = rng.choice([0, 1, 2, 3, 4, 6, 7])
                s_.drive_hp = rng.randrange(0, 20)
                for k in range(8):
                    s_.weapon_id[k] = rng.choice([0x20, 0x20, 0, rng.randrange(46), 1, 14, 18, 20, 40])
                    s_.weapon_count[k] = rng.choice([0, 1, 2, 3, 6, 255, rng.randrange(256)])
                    s_.weapon_state[k] = rng.choice([0, 1, 2, 0xFF])
                    s_.weapon_fired[k] = rng.choice([0, 1, 2, 3])
                    s_.weapon_ammo[k] = rng.choice([-1, 0, 1, 5, 100])

        def model(b):
            ctx["calls"] = []
            b.turn_start(i)
            return tuple(ctx["calls"])

        def emu(b):
            ctx["calls"] = []
            o.call(F_TURN_START, eax=i)
            return tuple(ctx["calls"])
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((i, r))
    return n, bad


F_ENERGY = 0x3B077


def check_energy_discharge(w: World, n: int, rng: random.Random):
    """0x3b077: the energy store's discharge on a ship (with the real beam modifiers, facing, ship damage and
    dead test; distances, bearing, planet damage and the ship removal replaced in both; animation off)."""
    bad = []
    si = Standins(w)
    _destroy_standin(w)
    w.o.w16(G_DRAW_EFFECTS, 0)
    calls = []

    def planet_emu(o, r):                     # the planet step logs what it is asked, then answers like the stand-in
        calls.append((C.s16(o.r16(r["eax"])), C.s16(r["edx"]), C.s16(r["ebx"])))
        return si._planet_emu(o, r)
    w.o.replace(F_PLANET_DAMAGE, planet_emu)
    for _ in range(n):
        a, t = rng.randrange(1, N_SHIPS), rng.choice([0, rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)])
        si.band, si.bearing = rng.randrange(9), rng.randrange(360)

        def prep(b):
            b.ships[a].absorbed_energy = rng.choice([0, 1, 4, rng.randrange(0, 200), rng.randrange(0, 5000),
                                                     rng.randrange(-32768, 32768)])
            b.ships[a].owner = rng.randrange(8)

        def model(b):
            si.attach(b)
            _destroy_standin(w, b)
            calls.clear()
            b.planet_damage = lambda dmg, mods, wflags: (calls.append((dmg, mods, wflags)), (si.planet(dmg), 2))[1]
            b.energy_discharge(a, t)
            return tuple(calls)

        def emu(b):
            calls.clear()
            w.o.call(F_ENERGY, eax=a, edx=t)
            return tuple(calls)

        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((a, t, si.band, si.bearing, r))
    return n, bad


F_LOAD_SIDE, F_COLONY_HP = 0x416CF, 0x42371
F_BEST_MISSILE, F_BEST_BEAM, F_BEST_BOMB, F_BEST_SHIELD, F_BEST_ATTACK = 0x56B26, 0x568EB, 0x56CA2, 0x5679E, 0x5EB39
F_HULL_SPECIAL, F_SHIP_PREPARE = 0x56D3A, 0x5794B


def tech_missile(p):
    return ((p * 3) & 0xFFFF) % 7 + 14


def tech_beam(p):
    return ((p * 5) & 0xFFFF) % 13 + 1


def tech_bomb(p):
    return (p & 0xFFFF) % 6 + 21


def tech_shield(p):
    return (p * 11 & 0xFFFF) % 6


def tech_attack(p):
    return ((p * 7) & 0xFFFF) % 50 - 10


def tech_hull_special(p, hull):
    return ((p * 3 + hull * 5) & 0xFFFF) % 40


def check_load_side(w: World, n: int, rng: random.Random):
    """0x416cf (builds the auto-resolve records of one side from the campaign ship and colony tables) and 0x42371
    (colony hit points). The side's best components come from small stand-in functions of the player in both."""
    o = w.o
    calls = []
    o.replace(F_BEST_MISSILE, lambda o, r: tech_missile(C.s16(r["eax"])))
    o.replace(F_BEST_BEAM, lambda o, r: tech_beam(C.s16(r["eax"])))
    o.replace(F_BEST_BOMB, lambda o, r: tech_bomb(C.s16(r["eax"])))
    o.replace(F_BEST_SHIELD, lambda o, r: tech_shield(C.s16(r["eax"])))
    o.replace(F_BEST_ATTACK, lambda o, r: tech_attack(C.s16(r["eax"])))
    o.replace(F_HULL_SPECIAL, lambda o, r: tech_hull_special(C.s16(r["eax"]), C.s16(r["edx"])))
    o.replace(F_SHIP_PREPARE, lambda o, r: calls.append(C.s16(r["eax"])))
    lst = o.alloc(64)
    bad = []
    for k in range(n):
        which = 0 if k % 8 == 0 else 1
        ships = [rng.randrange(12) for _ in range(rng.choice([0, 1, 2, 3, 5]))]
        bonus_a, bonus_b, stack1 = (rng.choice([0, 5, -3, 20, rng.randrange(-30, 100)]) for _ in range(3))

        def prep(b):
            b.count = rng.randrange(1, 6)
            b.ship_tab[:] = rng.randbytes(len(b.ship_tab))
            b.colony_tab[:] = rng.randbytes(len(b.colony_tab))
            for r_ in range(12):
                R = r_ * 0x81
                b.ship_tab[R + 0x11] = rng.choice([0, 0, 0, 1])
                b.ship_tab[R + 0x10] = rng.randrange(9)
                b.ship_tab[R + 0x63] = rng.choice([rng.randrange(0, 15), rng.randrange(0, 8), 255])
                for off in (0x17, 0x76):
                    for j in range(5):
                        b.ship_tab[R + off + j] = rng.choice([0, 0xFF, rng.randrange(256), rng.randrange(256) & rng.randrange(256)])
            for c_ in range(4):
                C0 = c_ * 0x169
                b.colony_tab[C0] = rng.choice([0, 1, 2, 3, 8, 255])
                for off in (0x152, 0x14D, 0x14E, 0x150, 0x165, 0x151, 0x160, 0x15E, 0x13E, 0x15F):
                    b.colony_tab[C0 + off] = rng.choice([0, 0, 1, rng.randrange(256)])
                for j in range(0x31):
                    b.colony_tab[C0 + 0x136 + j] = rng.choice([0, 0, 1, 5])
            b.colony_slot = rng.randrange(4) if not ships else rng.choice([-1, 0, 1, 2, 3])
            first = b.ship_tab[ships[0] * 0x81 + 0x63] if ships else b.colony_tab[s16_(b.colony_slot) * 0x169]
            p = first - 256 if first >= 128 else first
            b.defender_player = p if rng.random() < 0.7 else rng.randrange(10)
            b.colony_flags = rng.choice([0, 0, 1, 7])
            b.q_buf[:] = rng.randbytes(len(b.q_buf))
            b.armour_bonus = w.armour_bonus
            for q in b.q:
                q.owner = rng.randrange(256)
            b.best_missile, b.best_beam, b.best_bomb = tech_missile, tech_beam, tech_bomb
            b.best_shield, b.best_beam_attack, b.hull_special = tech_shield, tech_attack, tech_hull_special
            b.ship_prepare = lambda idx: calls.append(idx)

        def model(b):
            calls.clear()
            if which == 0:
                b.colony_slot = b.colony_slot if b.colony_slot != -1 else 0
                return (b.colony_hit_points() & 0xFFFF,)
            b.q_load_side(ships, len(ships), bonus_a, bonus_b, stack1)
            return tuple(calls)

        def emu(b):
            calls.clear()
            if which == 0:
                if C.s16(b.colony_slot) == -1:
                    o.w16(G_COLONY_SLOT, 0)
                return (o.call(F_COLONY_HP).eax & 0xFFFF,)
            o.write(lst, b"".join(struct.pack("<h", x) for x in ships) + bytes(2))
            o.call(F_LOAD_SIDE, eax=lst, edx=len(ships), ebx=bonus_a, ecx=bonus_b, stack=(stack1, 0))
            return tuple(calls)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, ships, r))
    return n, bad


F_LEADER_BONUSES, F_SPECIAL_WEAPON, F_Q_SPECIAL38, F_REFRESH_SCREEN = 0x40034, 0x3A82F, 0x4213B, 0x2C601


def check_leaders(w: World, n: int, rng: random.Random):
    """0x40034 (the five skill bonuses of the leaders of a fleet, with the helpers 0x3677d, 0x35f4d, 0x3607a, 0x367ae
    and 0x367df; the leader level lookup replaced by a function of the officer number in both)."""
    bad = []
    fleet = w.o.alloc(16 * 2)
    out = w.o.alloc(5 * 2)
    for _ in range(n):
        cnt = rng.randrange(0, 13)
        idx = [rng.randrange(12) for _ in range(12)]
        init = [rng.choice([-5, 0, 3, rng.randrange(-40, 40)]) for _ in range(5)]
        leaders = [rng.choice([-1, rng.randrange(N_LEADERS), rng.randrange(N_LEADERS)]) for _ in range(12)]

        def prep(b):
            for k in range(12):
                struct.pack_into("<h", b.ship_tab, k * 0x81 + 0x74, leaders[k])
            for lead in b.leaders:
                lead.skills_a = rng.choice([0, 1, 2, 3, 0x10, 0x20, 0x30, 0x40, 0x80, 0xC0, rng.randrange(256)])
                lead.skills_b = rng.choice([0, 4, 8, 12, 0x40, 0x80, 0xC0, rng.randrange(256)])
                lead.unavailable = rng.choice([0, 0, 0, 1, rng.randrange(256)])

        def model(b):
            return tuple(b.leader_combat_bonuses(idx, cnt, list(init)))

        def emu(b):
            w.o.write(fleet, struct.pack("<16h", *(idx + [0] * 4)))
            w.o.write(out, struct.pack("<5h", *init))
            w.o.call(F_LEADER_BONUSES, eax=fleet, edx=cnt, ebx=out, ecx=out + 2, stack=(out + 4, out + 6, out + 8))
            return struct.unpack("<5h", w.o.read(out, 10))
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((cnt, idx, leaders, init, r))
    return n, bad


def check_special_weapons(w: World, n: int, rng: random.Random):
    """0x3a82f (the special weapon routine with effects off: stasis hold, anti-missile shot, gyro, web, black hole,
    weapon 0x26 all-facings hit, weapon 0x27 hold) with its real callees 0xac136, 0xacf83, 0xad98a, 0xad3ca, 0xaba09, 0x3b627, the
    ship damage 0x39985 and the speed 0x4528f; geometry, planet damage, the stack removal and the missile retargeting
    are replaced in both. Plus the auto-resolve special weapon 38 0x4213b. Compared: every byte, the rng state and the
    log of the replaced calls."""
    bad = []
    si = Standins(w)
    o = w.o
    log: list = []
    o.w16(G_DRAW_EFFECTS, 0)
    o.replace(F_RETARGET_AT, lambda o, r: log.append(("retarget", C.s16(r["eax"]))))
    o.replace(F_REFRESH_SCREEN, lambda o, r: None)
    o.replace(F_CENTER, lambda o, r: (o.w32(r["edx"], pd_center(C.s16(r["eax"]))[0] & 0xFFFFFFFF),
                                      o.w32(r["ebx"], pd_center(C.s16(r["eax"]))[1] & 0xFFFFFFFF)) and None)
    o.replace(F_KILL_MISSILE, lambda o, r: o.write(w.missiles + C.s16(r["eax"]) * C.MISSILE_REC, bytes(C.MISSILE_REC)))

    def planet_emu(o, r):
        log.append(("planet", C.s16(o.r16(r["eax"])), C.s16(r["edx"]), C.s16(r["ebx"])))
        return si._planet_emu(o, r)
    o.replace(F_PLANET_DAMAGE, planet_emu)
    ids = [0xD, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2C, 0x2D]
    for k in range(n):
        a = rng.randrange(1, N_SHIPS)
        flag = rng.choice([0, 0, 1])
        t = rng.randrange(N_MISSILES) if flag else rng.choice([0, rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)])
        slot = rng.randrange(8)
        x, y = rng.randrange(-30, 400), rng.randrange(-30, 400)
        si.band = rng.randrange(9)
        which = rng.randrange(12)
        wid = ids[which] if which < len(ids) else rng.randrange(46)
        q38_case = k % 25 == 24
        if k % 6 == 5:                                    # the anti-missile shot is rare otherwise
            flag, wid, t = 1, 0x21, rng.randrange(N_MISSILES)

        def prep(b):
            log.clear()
            b.extra = {G_DRAW_EFFECTS: (2, 0)}
            A = b.ships[a]
            A.weapon_id[slot] = wid
            A.weapon_shots[slot] = rng.choice([0, 1, 2, 5, 17, 255, rng.randrange(256)])
            A.weapon_ammo[slot] = rng.choice([-1, 0, 3, 50])
            A.tractor_target = rng.choice([0xFF, 0xFF, t & 0xFF, rng.randrange(N_SHIPS)])
            A.owner = rng.choice([0, 1, 2, 3, 4, 5, 6, 7])
            if rng.random() < 0.5:
                A.structure_max = rng.randrange(1, 300)
                A.structure_damage = rng.choice([0, A.structure_max, A.structure_max - 1, rng.randrange(0, A.structure_max)])
            for s_ in b.ships:
                s_.structure_max = rng.randrange(1, 300)
                s_.structure_damage = rng.choice([0, s_.structure_max, rng.randrange(0, s_.structure_max)])
                s_.web_damage = rng.choice([0, rng.randrange(-5, 40), 32760])
            for m in b.missiles:
                m.weapon = rng.choice([0, 14, 18, 20, 28, 29, 30, 31, 3, 1, rng.randrange(46)])
                m.owner = rng.choice([A.owner, rng.randrange(0, 9), rng.randrange(0, 9)])
                m.count = rng.randrange(-1, 8)
                m.x, m.y = rng.randrange(-50, 500), rng.randrange(-50, 500)
                if rng.random() < 0.6:                        # exact distances at the band edges
                    cx, cy = pd_center(a)
                    m.x, m.y = x + cx + rng.choice([1, 21, 41, 61, 20, 40, 19, 81, rng.randrange(0, 200)]), y + cy
            for q in b.q:
                q.shield = rng.choice([0, 1, 2, 3, 4, 5, 7])
                q.hit_points = rng.randrange(1, 400)
                q.damage = rng.randrange(0, 400)
            b.rules.weapons[0x22] = b.rules.weapons[0x22]

        def model(b):
            log.clear()
            si.attach(b)
            b.center_offsets = pd_center
            b.retarget_missiles_at = lambda i: log.append(("retarget", i))

            def kill(mm):
                b.missile_buf[mm * C.MISSILE_REC:(mm + 1) * C.MISSILE_REC] = bytes(C.MISSILE_REC)
            b.kill_missile = kill
            b.planet_damage = lambda dmg, mods, wflags: (log.append(("planet", dmg, mods, wflags)), (si.planet(dmg), 2))[1]
            if q38_case:
                b.q_special38(a)
            else:
                b.special_weapon(a, x, y, t, slot, flag)
            return tuple(log)

        def emu(b):
            if q38_case:
                o.call(F_Q_SPECIAL38, eax=a)
            else:
                o.call(F_SPECIAL_WEAPON, eax=a, edx=x, ebx=y, ecx=t, stack=(slot, flag))
            return tuple(log)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((a, x, y, t, slot, flag, wid, r))
    return n, bad



def check_fighters(w: World, n: int, rng: random.Random):
    """0x3ac20 (fighter bombs on a ship) and 0x3ad57 (fighter beams at a ship or a missile stack) with the real fighter
    attack 0x3df8d, stack defence 0x3dfe0, ship damage 0x39985 and stack hit 0x3a0b9; the target-alive test, the
    stack removal and retargeting and the planet damage are replaced in both (calls compared)."""
    bad = []
    si = Standins(w)
    o = w.o
    o.unreplace(F_MISSILE_HIT)             # the real stack hit routine runs here
    log: list = []
    alive = {"seq": []}
    o.w16(G_DRAW_EFFECTS, 0)
    p1, p2 = o.alloc(8), o.alloc(8)

    def alive_emu(o_, r):
        m = C.s16(r["eax"])
        v = alive["seq"].pop(0) if alive["seq"] else 0
        log.append(("alive", m, v))
        return v
    o.replace(F_TARGET_ALIVE, alive_emu)
    o.replace(F_KILL_MISSILE, lambda o_, r: log.append(("kill", C.s16(r["eax"]))))
    o.replace(F_RETARGET_MISSILE, lambda o_, r: log.append(("retarget", C.s16(r["eax"]))))

    def planet_emu(o_, r):
        log.append(("planet", C.s16(o_.r16(r["eax"])), C.s16(r["edx"]), C.s16(r["ebx"])))
        return si._planet_emu(o_, r)
    o.replace(F_PLANET_DAMAGE, planet_emu)
    for k in range(n):
        which = k % 3
        m = rng.randrange(N_MISSILES)
        facing = rng.randrange(4)
        seq = [rng.choice([1, 1, 1, 0]) for _ in range(rng.randrange(0, 14))] + [1] * rng.choice([0, 20])
        at_missile = int(which == 2)

        def prep(b):
            log.clear()
            alive["seq"] = list(seq)
            b.extra = {G_DRAW_EFFECTS: (2, 0)}
            b.fighter_bomb_weapon = [rng.choice([rng.randrange(46), 28, 29, 30, 31, 3, 5, 7, 9]) for _ in range(9)]
            b.fighter_beam_weapon = [rng.choice([rng.randrange(46), 1, 2, 3, 4, 6, 11]) for _ in range(9)]
            for s_ in b.ships:
                s_.owner = rng.randrange(9)
                s_.structure_max = rng.randrange(1, 300)
                s_.structure_damage = rng.randrange(0, s_.structure_max)
            for mm in b.missiles:
                mm.weapon = rng.choice([14, 15, 16, 17, 18, 19, 20, 28, 29, 30, 31, 40])
                mm.ship = rng.randrange(N_SHIPS)
                mm.count = rng.randrange(-1, 12)
                mm.partial = rng.randrange(0, 20)
                mm.target = rng.randrange(N_MISSILES if at_missile else N_SHIPS)
                mm.mods = rng.choice([0, 0x800, rng.randrange(65536)])
            b.missiles[m].target = rng.choice([0, 1, 2, rng.randrange(N_MISSILES if at_missile else N_SHIPS)])
            si.band = rng.randrange(9)
            for q in range(8):
                b.player_buf[q * C.PLAYER_REC + 0x1B7] = rng.choice([0, 3])

        def model(b):
            log.clear()
            alive["seq"] = list(seq)
            si.attach(b)
            b.kill_missile = lambda mm: log.append(("kill", mm))
            b.retarget_missile = lambda mm: log.append(("retarget", mm))

            def target_alive(mm):
                v = alive["seq"].pop(0) if alive["seq"] else 0
                log.append(("alive", mm, v))
                return v
            b.target_alive = target_alive
            b.planet_damage = lambda dmg, mods, wflags: (log.append(("planet", dmg, mods, wflags)), (si.planet(dmg), 2))[1]
            r = b.fighter_bomb(m, facing) if which == 0 else b.fighter_beam(m, facing, at_missile)
            return r, tuple(log)

        def emu(b):
            log.clear()
            o.w16(p1, 0x7777)
            o.w16(p2, 0x7777)
            if which == 0:
                o.call(F_FIGHTER_BOMB, eax=m, edx=facing, ebx=p1, ecx=p2)
            else:
                o.call(F_FIGHTER_BEAM, eax=m, edx=facing, ebx=at_missile, ecx=p1, stack=(p2,))
            return (C.s16(o.r16(p1)), C.s16(o.r16(p2))), tuple(log)
        r = _state_case(w, rng, model, emu, prep=prep)
        if r:
            bad.append((which, m, facing, at_missile, r))
    return n, bad


def s16_(v):
    return C.s16(v)


CHECKS = {
    "tables": check_tables, "distance": check_distance, "facing": check_facing,
    "range_to_hit": check_range_to_hit, "beam_modifiers": check_beam_modifiers,
    "shield_strength": check_shield_strength, "speed": check_speed,
    "ship_damage": check_ship_damage, "beam_fire": check_beam_fire,
    "bonuses": check_bonuses, "initiative": check_initiative, "missiles": check_missiles,
    "missile_hit": check_missile_hit, "missile_volley": check_missile_volley,
    "turn_effects": check_turn_effects, "missile_killer": check_missile_killer,
    "auto_resolve": check_auto_resolve, "retreat": check_retreat, "auto_rounds": check_auto_rounds, "planet": check_planet, "load_side": check_load_side, "energy": check_energy_discharge, "turn_start": check_turn_start, "point_defence": check_point_defence,
    "fighter_volley": check_fighter_volley, "fire_rules": check_fire_rules, "fire_ship": check_fire_ship, "leaders": check_leaders, "fighters": check_fighters, "special_weapons": check_special_weapons,
}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000, help="random cases per check")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--only", default="", help="comma separated check names")
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    names = [x for x in a.only.split(",") if x] or list(CHECKS)
    failed = 0
    for name in names:
        w = World(a.exe)                      # fresh emulator per check (replacements stay local to a check)
        rng = random.Random(f"{a.seed}:{name}")
        total, bad = CHECKS[name](w, a.count, rng)
        failed += len(bad)
        print(f"{name:16s} {total:6d} cases, {len(bad)} mismatches")
        for x in bad[:5]:
            print("   MISMATCH", x)
    return 0 if failed == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
