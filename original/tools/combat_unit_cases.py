# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes tests/sim/combat_cases_<group>.inc: generated combat cases for the C++ unit tests (issue #120).

    py -3 -I original/tools/combat_unit_cases.py [--group beam,missile,...] [--out-dir tests/sim] [-n 40] [--seed 1]

Every case is one random battle state (invented values, no game data; only the fields the routines read are set, the
rest of the tables stays 0) plus one call of a routine of the model (combat.py, verified against the original by the
routine oracle) with its arguments, the return values, the generator state afterwards and every table byte that the
call changed. The C++ test (tests/sim/combat_*_test.cpp) builds the same state, runs its port and must reproduce all of
it. Routines outside the combat rules (geometry, planets, animation, tech lookups) use the same small stand-ins on both
sides (see `World`); the rule numbers come from data/rules/classic-1.31/combat.rules, which the C++ code reads too.

A case is one string of `key=value` items separated by `;` (see tests/sim/combat_support.hpp):
  op, args, params (hook mode and globals), in0..in6 (sparse table bytes `offset:hexbytes+...`), ret, rng0, rng, out0..out6.
Table ids: 0 ships, 1 stacks, 2 players, 3 leaders, 4 auto-resolve records, 5 campaign ships, 6 colonies.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import combat as C  # noqa: E402
import combat_rules  # noqa: E402
import ground as G  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

GROUND: G.GroundRules | None = None   # the ground tables of the rule file (set in main)
N_SHIPS, N_STACKS, N_PLAYERS, N_LEADERS = 6, 4, 8, 8
TABLES = ("buf", "missile_buf", "player_buf", "leader_buf", "q_buf", "ship_tab", "colony_tab")
MAX_DRAWS = 3000


class CaseSkipped(Exception):
    """The model hit a quirk (the original faults or loops): the state is not a valid test case."""


class LimitedRng(Moo2Rng):
    """Moo2Rng that gives up after too many draws (a runaway loop of the model)."""

    def __init__(self, state: int) -> None:
        super().__init__(state)
        self.draws = 0

    def rnd(self, n: int) -> int:
        """Counts draws and skips a case that needs too many."""
        self.draws += 1
        if self.draws > MAX_DRAWS:
            raise CaseSkipped("too many draws")
        return super().rnd(n)


# ---- the stand-ins shared with the C++ test ----------------------------------------------------------------------------
def officer_level(o: int) -> int:
    return (o * 3) % 6


def best_drive(o: int) -> int:
    return o % 6 + 1


def best_computer(o: int) -> int:
    return o % 6


def best_armour(o: int) -> int:
    return o % 6 + 1


def stand_missile_dcv(w: int, o: int) -> int:
    return (w * 7 + o * 13) % 90 - 10


def tech_missile(p: int) -> int:
    return 14 + (p * 5) % 7


def tech_beam(p: int) -> int:
    return 1 + (p * 3) % 13


def tech_bomb(p: int) -> int:
    return 21 + p % 6


def tech_shield(p: int) -> int:
    return (p * 2 + 1) % 6


def tech_attack(p: int) -> int:
    return (p * 11) % 50


def tech_hull_special(p: int, hull: int) -> int:
    return 32 + (p + hull) % 8


def stand_planet(dmg: int) -> int:
    """Stand-in for the planet damage routine in a case."""
    return dmg - int(dmg / 4)


class World:
    """A battle with the stand-in hooks. mode 's': geometry, missile defence/damage and planet are stand-ins; mode 'r':
    only the geometry is (the missile rules are the real ones)."""

    def __init__(self, rng: random.Random, rules, mode: str, band: int, bearing: int) -> None:
        """One invented battle: ships, hooks and the numbers the hooks stand in with."""
        self.mode, self.band, self.bearing = mode, band, bearing
        self.seed = rng.getrandbits(32)
        self.rules = rules
        self.b = C.Battle(N_SHIPS, rules, LimitedRng(self.seed), n_missiles=N_STACKS, n_players=N_PLAYERS,
                          n_leaders=N_LEADERS)
        self.log: list[int] = []
        b = self.b
        b.strategic_log = self.log
        b.officer_level, b.best_drive, b.best_computer, b.best_armour = officer_level, best_drive, best_computer, best_armour
        b.range_to_ship = lambda a, t: band
        b.range_to_missile = lambda a, m: band
        b.bearing = lambda t, a: bearing
        b.bearing_xy = lambda t, x, y: 0
        if mode == "s":
            b.missile_defence = stand_missile_dcv
            b.planet_damage = lambda dmg, mods, wflags: (stand_planet(dmg), 2)

            def mdmg(m, dmg, mods, wflags):
                b.missiles[m].count = b.missiles[m].count - dmg
                return dmg
            b.missile_damage = mdmg
        b.remove_building = lambda colony, kind: (self.log.extend([5, colony, kind]) or (colony * 7 + kind * 3) % 60 + 5)
        b.best_missile, b.best_beam, b.best_bomb = tech_missile, tech_beam, tech_bomb
        b.best_shield, b.best_beam_attack, b.hull_special = tech_shield, tech_attack, tech_hull_special
        b.ship_prepare = lambda idx: self.log.extend([6, idx])
        b.take_ship = lambda t, x, y, flag: self.log.extend([7, t, x, y, flag])
        b.capture = b.resolve_capture
        b.center_offsets = lambda i: ((i * 3) % 7 - 2, (i * 5) % 11 - 3)
        b.retarget_missiles_at = lambda i: self.log.extend([8, i])
        self.pdef = 0
        b.planet_defences = lambda: self.pdef
        b.destroy_ship = lambda t, how: self.log.extend([1, t, how])
        b.kill_missile = lambda m: self.log.extend([2, m])
        b.retarget_missile = lambda m: self.log.extend([3, m])
        b.final_fire = lambda t, x, y, m: self.log.extend([4, t, x, y, m])


def runs(data: bytes) -> str:
    """Nonzero stretches of `data` as `offset:hex+offset:hex` (gaps of up to 3 zero bytes stay inside a run)."""
    out, i, n = [], 0, len(data)
    while i < n:
        if data[i] == 0:
            i += 1
            continue
        j, last = i, i
        while j < n and j - last <= 3:
            if data[j] != 0:
                last = j
            j += 1
        out.append(f"{i:x}:{data[i:last + 1].hex()}")
        i = last + 1
    return "+".join(out)


def diff_runs(a: bytes, b: bytes) -> str:
    """Bytes of `b` that differ from `a`, as runs of the new values."""
    out, i, n = [], 0, len(a)
    while i < n:
        if a[i] == b[i]:
            i += 1
            continue
        j, last = i, i
        while j < n and j - last <= 3:
            if a[j] != b[j]:
                last = j
            j += 1
        out.append(f"{i:x}:{b[i:last + 1].hex()}")
        i = last + 1
    return "+".join(out)


# ---- random states -----------------------------------------------------------------------------------------------------
GROUND_TECHS: list[int] = []


def random_ship(rng: random.Random, b: C.Battle, i: int, n_leaders: int = N_LEADERS) -> None:
    """Fills ship i with random values."""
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
        s.weapon_shots[k] = rng.randrange(0, 5)
        s.weapon_ammo[k] = rng.randrange(0, 5)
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
    s.missile_defence = rng.randrange(-20, 200)
    s.absorbed_energy = rng.randrange(0, 100)
    s.web_damage = rng.choice([0, 0, rng.randrange(1, 40)])
    s.retreating = rng.choice([0, 1])
    s.crew_level = rng.randrange(5)
    s.leader = rng.choice([-1, -1, rng.randrange(n_leaders)])
    s.cloak_state = rng.randrange(4)
    s.speed = rng.randrange(-2, 20)
    s.vortex_turns = rng.randrange(0, 3)


def random_state(rng: random.Random, w: World, nebula: int | None = None, parts: str = "ships") -> None:
    """Fills the whole battle state with random values."""
    b = w.b
    b.attacker_player = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14])
    b.defender_player = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 14])
    b.colony_slot = rng.choice([-1, -1, rng.randrange(0, 200)])
    b.nebula = rng.choice([0, 0, 0, 1]) if nebula is None else nebula
    b.ordnance = [rng.choice([100, 100, 120, 150, 175, 200]) for _ in range(16)]
    for p in range(N_PLAYERS):
        pl = b.players[p]
        pl.race_attack, pl.race_defence = rng.choice([0, 0, 10, -10, 20]), rng.choice([0, 0, 10, -10, 20])
        pl.fast_ships = rng.choice([0, 0, 1])
        base = p * C.PLAYER_REC
        for off in (0x1B7, 0x18B, 0x1CC):
            b.player_buf[base + off] = rng.choice([0, 3, 3, 1])
        if "ground" in parts:
            techs = [9, 24, 144] + [row for row in GROUND_TECHS]
            for tech in techs:
                b.player_buf[base + 0x117 + tech] = rng.choice([0, 3, 3, 1])
            for off in (0x8A7, 0x8AA, 0x8A9, 0x8AC):
                b.player_buf[base + off] = rng.choice([0, 0, 1, 5, 0xF6])
            b.player_buf[base + 0x28] = rng.choice([0x64, 0, 1])
            pl.control = b.player_buf[base + 0x28]
    for lo in range(N_LEADERS):
        L = b.leaders[lo]
        L.skills_a, L.skills_b = rng.getrandbits(8), rng.getrandbits(8)
    if "ships" in parts:
        for i in range(N_SHIPS):
            random_ship(rng, b, i)
    if "q" in parts:
        random_q(rng, b)
    if "tab" in parts:
        random_tables(rng, b)
    if "fighter" in parts:
        w.pdef = rng.choice([0, 0, 3])
        b.fighter_bomb_weapon = [rng.choice(range(21, 27)) for _ in range(9)]
        b.fighter_beam_weapon = [rng.choice(range(1, 14)) for _ in range(9)]
    for m in b.missiles:
        m.weapon = rng.choice([28, 29, 30, 31, 28, 29, 30, 31, 15, 20] if "fighter" in parts
                              else [14, 15, 16, 17, 18, 19, 20, 0x28])
        m.ship = rng.randrange(N_SHIPS)
        m.owner = rng.randrange(0, 15)
        m.target = rng.randrange(N_SHIPS)
        m.target_is_missile = 0
        m.count = rng.randrange(-2, 30) if "fighter" not in parts else rng.randrange(1, 20)
        m.shots = rng.randrange(0, 4)
        m.mods = rng.getrandbits(15)
        m.partial = rng.randrange(0, 6)
        m.flight = rng.randrange(0, 9999)
        m.state = rng.choice([1, 1, 1, 0])
        m.x, m.y = rng.randrange(0, 200), rng.randrange(0, 200)


def random_q(rng: random.Random, b: C.Battle) -> None:
    """Fills the strategic ship list with random values."""
    for q in b.q:
        q.owner = rng.choice([b.attacker_player & 0xFF, b.attacker_player & 0xFF, 1 - b.attacker_player % 2, 2, 8, 9])
        q.hull_class = rng.randrange(9)
        q.state = rng.choice([0, 0, 0, 0, 0, 0, 1, 2])
        q.shield = rng.choice([0, 1, 2, 3, 4, 5, 7])
        q.missile_weapon = rng.choice([0, rng.randrange(14, 21)])
        q.beam_weapon = rng.choice([0, rng.randrange(1, 14)])
        q.bomb_weapon = rng.choice([0, rng.randrange(21, 27)])
        q.special_weapon = rng.choice([0, rng.randrange(32, 40)])
        q.missile_defence, q.beam_defence = rng.randrange(-20, 150), rng.randrange(-20, 150)
        q.beam_attack = rng.randrange(-20, 200)
        q.beam_bonus, q.missile_bonus = rng.choice([0, 0, 25, 50, 100, -10]), rng.choice([0, 0, 25, 50, -10])
        q.hit_points = rng.choice([rng.randrange(1, 400), rng.randrange(1, 30000)])
        q.damage = rng.randrange(0, q.hit_points)


def random_tables(rng: random.Random, b: C.Battle) -> None:
    """Campaign ship and colony tables as the auto-resolve loader reads them (only those fields)."""
    for r in range(12):
        R = r * 0x81
        b.ship_tab[R + 0x11] = rng.choice([0, 0, 0, 1])
        b.ship_tab[R + 0x10] = rng.randrange(9)
        b.ship_tab[R + 0x63] = rng.choice([rng.randrange(0, 15), rng.randrange(0, 8)])
        b.ship_tab[R + 0x74:R + 0x76] = rng.choice([b"\xff\xff", rng.randrange(N_LEADERS).to_bytes(2, "little")])
        b.ship_tab[R + 0x7D:R + 0x7F] = rng.randrange(0, 90).to_bytes(2, "little")
        for off in (0x17, 0x76):
            for j in range(5):
                b.ship_tab[R + off + j] = rng.choice([0, 0xFF, rng.randrange(256), rng.randrange(256) & rng.randrange(256)])
    for c in range(4):
        C0 = c * 0x169
        b.colony_tab[C0] = rng.choice([0, 1, 2, 3, 8])
        b.colony_tab[C0 + 0xA] = rng.choice([0, 1, 20])
        b.colony_tab[C0 + 0x130:C0 + 0x132] = rng.randrange(0, 5).to_bytes(2, "little")
        b.colony_tab[C0 + 0x132:C0 + 0x134] = rng.randrange(0, 5).to_bytes(2, "little")
        for off in (0x152, 0x14D, 0x14E, 0x150, 0x165, 0x151, 0x160, 0x15E, 0x13E, 0x15F):
            b.colony_tab[C0 + off] = rng.choice([0, 0, 1, rng.randrange(1, 256)])
        for j in range(0x31):
            b.colony_tab[C0 + 0x136 + j] = rng.choice([0, 0, 1, 5])


def params_string(w: World) -> str:
    """The world's hook parameters as C++ text."""
    b = w.b
    tp = getattr(b, "test_params", {})
    return (f"k1={tp.get('k1', 0)},total={tp.get('total', 0)},pflags={tp.get('pflags', 0)},nstars={tp.get('nstars', 0)},"
            f"dmode={tp.get('dmode', 0)},level={tp.get('level', 0)},g10={tp.get('g10', 0)},g12={tp.get('g12', 0)},g1900={tp.get('g1900', 0)},"
            f"turn={b.turn},acount={b.attacker_count},dcount={b.defender_count},cflags={b.colony_flags},"
            f"mode={w.mode},band={w.band},bearing={w.bearing},neb={b.nebula},att={b.attacker_player},"
            f"pdef={w.pdef},fbomb={'/'.join(map(str, b.fighter_bomb_weapon))},fbeam={'/'.join(map(str, b.fighter_beam_weapon))},"
            f"def={b.defender_player},cslot={b.colony_slot},count={b.count},ord={'/'.join(map(str, b.ordnance))}")


# ---- the operations ----------------------------------------------------------------------------------------------------
# name -> (mode, argument generator(rng) -> list[int], runner(b, args) -> list[int])
OPS: dict[str, tuple] = {}


PARTS: dict[str, str] = {}   # op -> which random tables it needs: "ships", "q", "q+tab", "tab"


def op(name: str, mode: str = "s", parts: str = "ships"):
    """Registers an operation of the cases with what it needs filled."""
    def deco(fn):
        OPS[name] = (mode, fn)
        PARTS[name] = parts
        return fn
    return deco


def ship_i(rng):
    return rng.randrange(N_SHIPS)


def stack_i(rng):
    return rng.randrange(N_STACKS)


def flat(*vals) -> list[int]:
    """The arguments as one flat list."""
    out: list[int] = []
    for v in vals:
        out.extend(v if isinstance(v, (list, tuple)) else [v])
    return out


def build_ops() -> None:
    """Fills the table of all operations."""
    OPS.clear()
    build_ops_auto()
    build_ops_ground()
    build_ops_fighter()
    build_ops_strategic()

    @op("distance")
    def _(rng):
        a = [rng.randrange(-5, 40) for _ in range(4)]
        return a, lambda b: [C.grid_distance(*a), C.range_band(C.grid_distance(*a))]

    @op("facing")
    def _(rng):
        a = [rng.randrange(-10, 400)]
        return a, lambda b: [C.Battle.facing_shield(a[0])]

    @op("range_to_hit")
    def _(rng):
        a = [ship_i(rng), rng.randrange(9)]
        return a, lambda b: [b.range_to_hit(*a)]

    @op("beam_modifiers")
    def _(rng):
        a = [ship_i(rng), rng.randrange(9), rng.getrandbits(9) & 0x1FE, rng.randrange(46)]
        return a, lambda b: list(b.beam_modifiers(*a))

    @op("shield_strength")
    def _(rng):
        a = [ship_i(rng)]
        return a, lambda b: [C.s16(b.shield_strength(a[0]))]

    @op("current_speed")
    def _(rng):
        a = [ship_i(rng)]
        return a, lambda b: [b.current_speed(a[0])]

    @op("is_dead")
    def _(rng):
        a = [ship_i(rng)]
        return a, lambda b: [b.is_dead(a[0]), b.internal_space(a[0])]

    @op("ship_damage")
    def _(rng):
        mods = rng.choice([0, 0, 8, 0x40, 0x100, 0x2000, rng.getrandbits(14)])
        wfl = rng.choice([0, 0, 1, 8, 0x10, 0x20, rng.getrandbits(6)])
        a = [rng.randrange(N_SHIPS), rng.randrange(1, 150), rng.randrange(4), mods, wfl, rng.choice([0, 1]),
             rng.choice([0, 1]), rng.choice([0, 0, 1])]
        return a, lambda b: list(b.ship_damage(*a))

    @op("beam_fire")
    def _(rng):
        a = [ship_i(rng), ship_i(rng), rng.randrange(46), rng.choice([0, 0, 2, 4, 0x20, 0x80, 0x10, rng.getrandbits(9)]), 0]
        return a, lambda b: list(b.beam_fire(*a))

    @op("beam_fire_stack", "r")
    def _(rng):
        a = [ship_i(rng), stack_i(rng), rng.randrange(46), rng.choice([0, 0, 2, 4, 0x80, 0x100]), 1]
        return a, lambda b: list(b.beam_fire(*a))

    # -- step 2: shields, bonuses, turn effects
    @op("attack_bonus")
    def _(rng):
        a = [ship_i(rng)]
        return a, lambda b: [b.attack_bonus(a[0]), b.computer_bonus(a[0])]

    @op("defence_bonus")
    def _(rng):
        a = [ship_i(rng), rng.randrange(2)]
        return a, lambda b: [b.defence_bonus(*a)]

    @op("set_attack_defence_all")
    def _(rng):
        return [], lambda b: [b.set_attack_defence_all() or 0]

    @op("initiative")
    def _(rng):
        a = [rng.choice([-1, ship_i(rng), ship_i(rng)])]
        return a, lambda b: [b.initiative(a[0])]

    @op("fleet_bonuses")
    def _(rng):
        a = [rng.randrange(0, 15), rng.randrange(2)]
        return a, lambda b: flat(b.fleet_attack_bonus(a[0]), b.fleet_defence_bonus(*a), b.fleet_pilot_bonus(a[0]),
                                 b.specials_defence_bonus(ship_i_for(a[0]), a[1]))

    @op("leader_skill")
    def _(rng):
        a = [rng.randrange(N_LEADERS), rng.randrange(4)]
        return a, lambda b: [b.leader_skill(a[0], ["helm", "weapons", "lore", "pilot"][a[1]])]

    @op("recharge")
    def _(rng):
        return [], lambda b: [b.recharge_shields() or 0]

    @op("turn_effects")
    def _(rng):
        a = [rng.randrange(0, 15), rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)]

        def run(b):
            b.vortex_hit(a[1], a[2])
            b.vortex_turn(a[0])
            b.web_turn(a[0])
            b.release_stasis(a[1])
            return [0]
        return a, run

    # -- step 1 missiles
    @op("missile_values", "r")
    def _(rng):
        a = [rng.choice([14, 15, 16, 17, 18, 19, 20, 28, 29, 30, 31, 0x28]), rng.getrandbits(14), rng.randrange(0, 15)]

        def run(b):
            hits = b.missile_hits(a[0], a[2], a[1])
            return flat(b.missile_speed(*a[:1], a[1], a[2]), b.missile_dcv(a[0], a[2]),
                        -1 if hits is None else hits, b.fighter_attack(a[2]))
        return a, run

    @op("missile_hit", "r")
    def _(rng):
        a = [stack_i(rng), rng.randrange(0, 40)]
        return a, lambda b: [b.missile_hit(*a)]

    @op("missile_evasion", "r")
    def _(rng):
        a = [ship_i(rng), rng.randrange(0, 15), rng.getrandbits(14), rng.choice([14, 15, 16, 17, 18, 19, 20, 0x28])]
        return a, lambda b: [b.missile_evasion(*a), b.weakest_shield(a[0])]

    @op("missile_damage", "r")
    def _(rng):
        a = [stack_i(rng)]
        return a, lambda b: [b.missile_damage_per_hit(a[0])]

    @op("resolve_missile", "r")
    def _(rng):
        a = [stack_i(rng), rng.randrange(0, 200), rng.randrange(0, 200)]
        return a, lambda b: [b.resolve_missile(*a) or 0]

    @op("missile_killer", "r")
    def _(rng):
        a = [ship_i(rng), rng.randrange(8), stack_i(rng), rng.randrange(0, 8)]
        return a, lambda b: [b.missile_killer(*a)]


def ground_prep(rng: random.Random, b: C.Battle, **extra) -> dict:
    """Random ground fight inputs on top of a battle."""
    level = rng.randrange(256)
    gr = G.GroundRules(**GROUND.__dict__)
    gr.level = level
    b.ground_rules = gr
    b.extra[0x18AB10] = (2, extra.get("g10", 0))
    b.extra[0x18AB12] = (2, extra.get("g12", 0))
    b.extra[0x191900] = (2, extra.get("g1900", 0))
    b.test_params = {"level": level, **extra}
    return b.test_params


def build_ops_ground() -> None:
    """Operations of the ground fight and capture."""
    @op("ground_troops", parts="ground")
    def _(rng):
        a = [rng.choice([-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 11]), rng.choice([0, 1])]

        def run(b):
            if a[0] < 0:
                raise CaseSkipped("player -1")
            return list(G.troop_block(b.ground_rules, bytes(b.player_buf), a[0], a[1]))
        return a, run, lambda b: ground_prep(rng, b)

    @op("ground_fight", parts="ground")
    def _(rng):
        a = [rng.randrange(0, 12), rng.randrange(0, 12), rng.choice([0, 3, 12, 20, -5]), rng.randrange(0, 12),
             rng.randrange(0, 12), rng.choice([0, 3, 12, 20, -5]), rng.choice([0, 1]), rng.choice([0, 1, 3, 6, 40]), 0]
        a[1], a[4] = rng.randrange(0, 8), rng.randrange(0, 8)
        a[8] = rng.randrange(0, 20)

        def run(b):
            A, B = G.board_setup(b.ground_rules, bytes(b.player_buf), a[0], a[1], a[2], a[3], a[4], a[5], a[6])
            for _ in range(a[8]):
                G.round_(b.rnd, A, B)
            return list(A) + list(B)
        return a, run, lambda b: ground_prep(rng, b)

    @op("capture", parts="ships+ground")
    def _(rng):
        a = [rng.randrange(N_SHIPS), rng.randrange(N_SHIPS), rng.choice([0, 1, 3, 8, 20]), rng.randrange(0, 200),
             rng.randrange(0, 200)]
        return a, lambda b: [b.resolve_capture(*a) or 0], lambda b: ground_prep(
            rng, b, g10=rng.choice([0, 0, 1]), g12=rng.choice([0, 0, 1]), g1900=rng.choice([0, 0, 1]))

    @op("raid", parts="ships+ground")
    def _(rng):
        a = [rng.randrange(N_SHIPS), rng.randrange(N_SHIPS), rng.choice([0, 1, 3, 8, 20])]
        return a, lambda b: [b.resolve_raid(*a)], lambda b: ground_prep(rng, b)


def build_ops_fighter() -> None:
    """Operations of fighters and special weapons."""
    @op("fighter_bomb", "r", parts="ships+ground+fighter")
    def _(rng):
        a = [stack_i(rng), rng.randrange(4)]
        return a, lambda b: list(b.fighter_bomb(*a)), lambda b: ground_prep(rng, b)

    @op("fighter_beam", "r", parts="ships+ground+fighter")
    def _(rng):
        a = [stack_i(rng), rng.randrange(4), rng.choice([0, 0, 1])]
        return a, lambda b: list(b.fighter_beam(*a)), lambda b: ground_prep(rng, b)

    @op("fighter_volley", "r", parts="ships+ground+fighter")
    def _(rng):
        a = [stack_i(rng), rng.randrange(0, 200), rng.randrange(0, 200)]
        return a, lambda b: [b.resolve_missile(*a) or 0], lambda b: ground_prep(
            rng, b, g10=rng.choice([0, 0, 1]), g12=rng.choice([0, 0, 1]), g1900=rng.choice([0, 0, 1]))

    @op("special_weapon", "r", parts="ships+fighter")
    def _(rng):
        a = [ship_i(rng), rng.randrange(0, 200), rng.randrange(0, 200), rng.choice([0, ship_i(rng), ship_i(rng)]),
             rng.randrange(8), rng.choice([0, 0, 1]), rng.choice([0, 1])]

        def prep(b):
            s = b.ships[a[0]]
            s.weapon_id[a[4]] = rng.choice([0xD, 0x24, 0x2C, 0x20, 0x21, 0x22, 0x23, 0x2D, 0x25, 0x26, 0x27, 5])
            s.weapon_shots[a[4]] = rng.randrange(0, 5)
        return a, lambda b: [b.special_weapon(*a) or 0], prep

    @op("energy_discharge", "r")
    def _(rng):
        a = [ship_i(rng), ship_i(rng)]
        return a, lambda b: [b.energy_discharge(*a) or 0]


def sc_bonuses_standin(f0: int, n: int, owner: int) -> tuple:
    """Stand-in for the leader bonuses of the strategic fight."""
    k = (f0 * 7 + n * 3 + owner) % 11
    return (k - 3, (k * 5) % 9 - 2, k % 4 - 1, (k + n) % 5, (n + owner) % 3)


def build_ops_strategic() -> None:
    """Operations of the strategic (simulated) fight."""
    @op("strategic", "r", parts="q+tab")
    def _(rng):
        fa = [rng.randrange(12) for _ in range(rng.randrange(1, 5))]
        nd = rng.choice([0, 0, 1, 2, 3])
        fd = [rng.randrange(12) for _ in range(nd)]
        star = rng.choice([40, 40, rng.randrange(0, 40)])
        colony = rng.choice([-1, 0, 1, 2, 3])
        if nd == 0 and colony == -1:
            colony = 0
        total = rng.randrange(1, N_SHIPS + 1)
        k1 = rng.randrange(0, total)
        flags = rng.choice([0, 0, 1, 7, 15, rng.randrange(256)])
        mode = rng.choice([0, 1, 2])
        a = [star, colony, len(fa), nd, k1, total, flags, mode, 40] + fa + fd

        def prep(b):
            b.num_stars = 40
            b.ship_damage_mode = mode
            for i in range(12):
                R = i * 0x81
                b.ship_tab[R + 0x63] = rng.choice([0, 1, 2, 3, 9, 10, 11, 8, 7])
                b.ship_tab[R + 0x13] = rng.choice([0, 1, 1])
            for c in range(4):
                b.colony_tab[c * 0x169] = rng.choice([0, 1, 2, 3, 8, 9])
                b.colony_tab[c * 0x169 + 0xA] = rng.choice([0, 0, 1, 20])
                empty = rng.random() < 0.5
                for j in range(0x31):
                    b.colony_tab[c * 0x169 + 0x136 + j] = 0 if empty else rng.choice([0, 0, 0, 0, 1])
            first = b.ship_tab[fa[0] * 0x81 + 0x63]
            att = first - 256 if first >= 128 else first
            if star == 40:
                dfn = 8
            elif nd == 0:
                c0 = b.colony_tab[colony * 0x169]
                dfn = c0 - 256 if c0 >= 128 else c0
            else:
                d = b.ship_tab[fd[0] * 0x81 + 0x63]
                dfn = d - 256 if d >= 128 else d
            for p in range(8):
                pr = p * C.PLAYER_REC
                b.player_buf[pr + 0x11B] = rng.choice([0, 3, 1])
                b.player_buf[pr + 0x8B0] = rng.choice([0, 0, 1])
                b.player_buf[pr + 0x1CA] = rng.choice([0, 3, 3, 1])
            for lid in range(N_LEADERS):
                L = lid * C.LEADER_REC
                b.leader_buf[L + 0x37] = rng.choice([0, 1, 255, 5, 128])
                b.leader_buf[L + 0x3A] = rng.choice([0, 1, 2, 3, 8, 9, 255])
                b.leader_buf[L + 0x35:L + 0x37] = rng.randrange(12).to_bytes(2, "little")
            for i in range(12):
                b.ship_tab[i * 0x81 + 0x74:i * 0x81 + 0x76] = rng.choice([b"\xff\xff", rng.randrange(N_LEADERS).to_bytes(2, "little")])
            prep_rounds(rng, b)
            for q in b.q:
                q.ship = rng.choice([-1, -1, rng.randrange(12)])
                q.leader = rng.choice([-1, -1, rng.randrange(N_LEADERS)])
                q.owner = rng.choice([att, att, dfn, dfn, 8, 9, 3, 12])
                if q.leader != -1 and q.owner >= 8:
                    q.leader = -1
                q.hull_class = rng.randrange(9)
                q.state = rng.choice([0, 0, 0, 1, 2])
                if rng.random() < 0.97:
                    q.hit_points = max(1, q.hit_points)
            b.test_params = {"k1": k1, "total": total, "pflags": flags, "nstars": 40, "dmode": mode}
            b.colony_slot = colony
            b.attacker_player, b.defender_player = 0, 0

        def run(b):
            plan = bytes(b.q_buf)
            log = b.strategic_log

            def sc_load(which, fleet, n_, bon):
                f0 = fleet[0] if n_ > 0 else 0
                log.extend([11, 2] if which == "antaran" else [11, 0 if which == "attacker" else 1, f0, n_,
                                                               C.s16(bon[0]), C.s16(bon[1]), C.s16(bon[2]), C.s16(bon[3])])
                lo, hi = (1, 1 + k1) if which == "attacker" else (1 + k1, total)
                if which != "attacker":
                    b.q_buf[0:C.QSHIP_REC] = plan[:C.QSHIP_REC]
                b.q_buf[lo * C.QSHIP_REC:hi * C.QSHIP_REC] = plan[lo * C.QSHIP_REC:hi * C.QSHIP_REC]
                b.count = hi
                if which != "attacker":
                    b.colony_flags = flags

            def sc_bonuses(fleet, n_, owner):
                f0 = fleet[0] if n_ > 0 else 0
                log.extend([10, f0, n_, owner])
                return sc_bonuses_standin(f0, n_, owner)
            b.sc_load, b.sc_bonuses = sc_load, sc_bonuses
            b.sc_kill_ship = lambda sid: log.extend([12, sid])
            b.sc_has_artemis = lambda p, s: int((p * 3 + s) % 3 != 0)
            b.sc_apply_artemis = lambda flag: (log.extend([13, flag]), int(flag == 1 or flag == 7))[1]
            b.sc_ship_structure = lambda ship, pct: (ship * 37 + 5) % 300
            b.sc_officer_pool = lambda off: log.extend([14, off])
            b.sc_officer_kill = lambda off: log.extend([15, off])
            b.sc_relations = lambda v, a_, d, kind, star_, flag: log.extend([16, v, a_, d, kind, star_, flag])
            b.sc_monster = lambda x, y, z: log.extend([17, x, y, z])
            b.sc_message = lambda a3, a4, star_, fl, res: log.extend([18, a3, a4, star_, fl, res])
            b.sc_destroy_colony = lambda colony_: log.extend([19, colony_, 1])
            b.sc_kill_antaran_defence = lambda h: log.extend([20, h])
            b.sc_kill_antaran_offence = lambda h: log.extend([21, h])
            res = b.strategic_combat(fa, len(fa), fd, nd, star, colony, 111, 222)
            return [res]
        return a, run, prep


def prep_rounds(rng: random.Random, b: C.Battle) -> None:
    """Random starting state for the combat rounds."""
    b.count = rng.choice([rng.randrange(1, N_SHIPS + 1), rng.randrange(4, N_SHIPS + 1)])
    b.attacker_count = rng.choice([rng.randrange(0, b.count + 1), rng.randrange(1, max(2, b.count))])
    b.colony_flags = rng.choice([0, 15, rng.randrange(16), rng.randrange(256)])
    b.turn = rng.choice([0] * 12 + [1, 2, 47, 48, 49, 50])
    b.colony_slot = rng.choice([-1, rng.randrange(0, 200)])
    b.attacker_player = rng.choice([0, 1, 2, 8, 9])
    for q in b.q:
        q.owner = rng.choice([b.attacker_player, b.attacker_player, 1 - b.attacker_player % 2, 2, 8, 9])
        q.state = rng.choice([0, 0, 0, 0, 0, 0, 1, 2])
        if rng.random() < 0.8:
            q.hit_points = rng.randrange(1, 30000)
            q.damage = rng.randrange(0, q.hit_points)
        if rng.random() < 0.5:
            q.beam_weapon = q.missile_weapon = 0
        if rng.random() < 0.5:
            q.special_weapon = q.bomb_weapon = 0


def build_ops_auto() -> None:
    """Operations of the auto-resolve."""
    @op("q_basic", parts="q")
    def _(rng):
        a = [rng.randrange(N_SHIPS)]
        return a, lambda b: [b.q_target(a[0]), b.q_target_strongest(a[0])]

    @op("q_damage", parts="q")
    def _(rng):
        a = [rng.randrange(N_SHIPS), rng.randrange(-5, 300)]
        return a, lambda b: [b.q_damage(*a) or 0]

    @op("q_volley", parts="q")
    def _(rng):
        a = [rng.randrange(4), rng.randrange(N_SHIPS), rng.randrange(N_SHIPS)]

        def run(b):
            fn = (b.q_beams, b.q_missiles, b.q_specials, lambda x, y: b.q_bombs(x))[a[0]]
            r = fn(a[1], a[2])
            return [-99 if r is None else r]
        return a, run

    @op("q_special38", parts="q")
    def _(rng):
        a = [rng.randrange(N_SHIPS)]
        return a, lambda b: [b.q_special38(a[0]) or 0]

    @op("q_colony_damage", parts="q")
    def _(rng):
        def prep(b):
            b.colony_flags = rng.choice([0, 15, 4, 9, rng.randrange(256)])
            b.q[0].damage = rng.randrange(0, 600)
            b.q[0].state = rng.choice([0, 0, 0, 1, 2])
            b.colony_slot = rng.choice([-1, 0, 3, rng.randrange(200), rng.randrange(200)])
        return [], lambda b: [b.q_colony_damage() or 0], prep

    @op("q_rounds", parts="q")
    def _(rng):
        a = [rng.choice([400, 10, 100])]

        def run(b):
            return [C.s16(b.q_rounds(a[0])), b.turn, b.attacker_count, b.defender_count]
        return a, run, lambda b: prep_rounds(rng, b)

    @op("q_load", parts="q+tab")
    def _(rng):
        ships = [rng.randrange(12) for _ in range(rng.choice([0, 1, 2, 3, 5]))]
        a = [len(ships)] + [rng.choice([0, 5, -3, 20, rng.randrange(-30, 100)]) for _ in range(3)] + ships

        def run(b):
            b.q_load_side(ships, len(ships), a[1], a[2], a[3])
            return [b.count, b.colony_flags]

        def prep(b):
            b.count = rng.randrange(1, 6)
            b.colony_slot = rng.randrange(4) if not ships else rng.choice([-1, 0, 1, 2, 3])
            first = b.ship_tab[ships[0] * 0x81 + 0x63] if ships else b.colony_tab[C.s16(b.colony_slot) * 0x169]
            p = first - 256 if first >= 128 else first
            b.defender_player = p if rng.random() < 0.7 else rng.randrange(10)
            b.colony_flags = rng.choice([0, 0, 1, 7])
        return a, run, prep

    @op("colony_hp", parts="tab")
    def _(rng):
        return [], lambda b: [b.colony_hit_points() & 0xFFFF], lambda b: setattr(b, "colony_slot", rng.randrange(4))

    @op("leader_bonuses", parts="tab")
    def _(rng):
        fleet = [rng.randrange(12) for _ in range(rng.choice([0, 1, 3, 5]))]
        best = [rng.randrange(-5, 30) for _ in range(5)]
        a = [len(fleet)] + best + fleet
        return a, lambda b: list(b.leader_combat_bonuses(fleet, len(fleet), list(best)))


def ship_i_for(owner: int) -> int:
    return owner % N_SHIPS


GROUPS = {
    "strategic": ["strategic"],
    "fighter": ["fighter_bomb", "fighter_beam", "fighter_volley", "special_weapon", "energy_discharge"],
    "ground": ["ground_troops", "ground_fight", "capture", "raid"],
    "auto": ["q_basic", "q_damage", "q_volley", "q_special38", "q_colony_damage", "q_rounds", "q_load", "colony_hp",
             "leader_bonuses"],
    "beam": ["distance", "facing", "range_to_hit", "beam_modifiers", "beam_fire", "beam_fire_stack"],
    "damage": ["shield_strength", "current_speed", "is_dead", "ship_damage"],
    "missile": ["missile_values", "missile_hit", "missile_evasion", "missile_damage", "resolve_missile", "missile_killer"],
    "bonus": ["attack_bonus", "defence_bonus", "set_attack_defence_all", "initiative", "fleet_bonuses", "leader_skill",
              "recharge", "turn_effects"],
}
PER_OP = {"strategic": 90,
          "fighter_bomb": 14, "fighter_beam": 20, "fighter_volley": 36, "special_weapon": 40, "energy_discharge": 12,
          "ground_troops": 16, "ground_fight": 24, "capture": 32, "raid": 40,
          "q_basic": 10, "q_damage": 10, "q_volley": 40, "q_colony_damage": 24, "q_rounds": 40, "q_load": 24,
          "colony_hp": 6, "leader_bonuses": 10,
          "distance": 4, "facing": 4, "range_to_hit": 6, "beam_modifiers": 10, "beam_fire": 24, "beam_fire_stack": 12,
          "shield_strength": 8, "current_speed": 14, "is_dead": 8, "ship_damage": 30, "missile_values": 10,
          "missile_hit": 8, "missile_evasion": 8, "missile_damage": 8, "resolve_missile": 24, "missile_killer": 6}


def make_case(name: str, rng: random.Random, rules) -> str | None:
    """One case of an operation: world, arguments and the model's result; None when skipped."""
    mode, fn = OPS[name]
    w = World(rng, rules, mode, rng.randrange(0, 9), rng.randrange(0, 360))
    random_state(rng, w, parts=PARTS[name])
    try:
        res = fn(rng)
        args, run = res[0], res[1]
        if len(res) > 2:
            res[2](w.b)
        before = [bytes(getattr(w.b, t)) for t in TABLES]
        params = params_string(w)
        seed0 = w.b.rng.state
        ret = run(w.b)
    except (CaseSkipped, C.ModelFault, IndexError, ZeroDivisionError, TypeError, KeyError, ValueError):
        return None
    ret = [int(v) for v in ret]
    if w.log:
        ret += [-1] + w.log
    after = [bytes(getattr(w.b, t)) for t in TABLES]
    items = [f"op={name}", "args=" + ",".join(map(str, args)), "params=" + params]
    items += [f"in{k}={runs(before[k])}" for k in range(7) if any(before[k])]
    items += ["ret=" + ",".join(map(str, ret)), f"rng0={seed0}", f"rng={w.b.rng.state}"]
    items += [f"out{k}={diff_runs(before[k], after[k])}" for k in range(7) if before[k] != after[k]]
    return ";".join(items)


def write_group(group: str, out_dir: Path, n: int, seed: int, rules) -> int:
    """Writes the cases of one group into its .inc file."""
    rng = random.Random(f"{group}-{seed}")
    lines: list[str] = []
    for name in GROUPS[group]:
        want, tries = PER_OP.get(name, n), 0
        have = 0
        while have < want and tries < want * 40:
            tries += 1
            line = make_case(name, rng, rules)
            if line is not None:
                lines.append(line)
                have += 1
        if have < want:
            raise SystemExit(f"{name}: only {have} of {want} valid cases after {tries} tries")
    body = "\n".join(f'    "{ln}",' for ln in lines)
    text = (f"// Generated by original/tools/combat_unit_cases.py from the model (original/tools/combat.py): group '{group}'\n"
            f"// of the combat cases (invented values, no game data). Do not edit by hand.\n#pragma once\n\n"
            f"namespace openmoo2::sim::combat_cases {{\n\ninline constexpr const char* k{group.capitalize()}[] = {{\n{body}\n}};\n\n"
            f"}}  // namespace openmoo2::sim::combat_cases\n")
    (out_dir / f"combat_cases_{group}.inc").write_text(text, encoding="utf-8", newline="\n")
    return len(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--group", default=",".join(GROUPS))
    ap.add_argument("--out-dir", default=str(HERE.parents[1] / "tests" / "sim"))
    ap.add_argument("-n", type=int, default=8, help="cases per routine without its own count")
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    global GROUND
    rules, GROUND, armour_bonus = combat_rules.read_rules()
    GROUND_TECHS[:] = [row[0] for row in combat_rules.parse_tables()["ground.armour"][1:]] + \
        [row[0] for row in combat_rules.parse_tables()["ground.rifle"][1:]] + [combat_rules.parse_tables()["ground.shield"][1][0]]
    build_ops()
    for g in a.group.split(","):
        if g not in GROUPS:
            raise SystemExit(f"unknown group {g!r}; known: {', '.join(GROUPS)}")
        count = write_group(g, Path(a.out_dir), a.n, a.seed, rules)
        print(f"{g}: {count} cases")
    return 0


if __name__ == "__main__":
    sys.exit(main())
