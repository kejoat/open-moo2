# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Own model of the combat rules of Master of Orion II 1.31 (issue #71, docs/re/combat.md).

Each routine below ports one routine of the 1.31 EXE in own words and own names; `original/tools/oracle/
check_combat.py` runs the original routine in the routine oracle on the same inputs and compares every result and
every byte the routine writes. The model keeps the original's memory layout for the combat ship records (0x139 bytes,
field names are our own), so that the comparison is byte exact; all arithmetic follows the original's integer
widths (16-bit fields wrap, C division truncates toward zero).

No game data in this file: component tables (weapons, shields, computers) are passed in as `Rules` (numbers only,
read from the player's EXE by the oracle check or made up by the tests); the few constants below are numeric rule
values (allowed by the project rules, see CLAUDE.md "own rule tables").

Address column: the 1.31 routine each method ports (labels.csv has our names for them).
"""
from __future__ import annotations

import struct
from dataclasses import dataclass, field

import combat_callees as callees
import ground
from moo2rng import Moo2Rng

# --- numeric rule constants (1.31 data object, verified equal by check_combat.py) -----------------------------------
RANGE_TO_HIT = (0, 0, -10, -20, -30, -40, -55, -70, -85)   # 0x175855: to-hit change per range band
RANGE_DAMAGE = (0, 0, -10, -20, -30, -40, -50, -60, -65)   # 0x175867: damage percent change per range band
# 0x17516e: crew level 0..4 = (experience needed, beam attack bonus, beam defence bonus, fourth column)
CREW_TABLE = ((0, 0, 0, 0), (50, 15, 15, 5), (150, 30, 30, 10), (500, 50, 50, 15), (1000, 75, 75, 20))

SHIP_REC = 0x139      # combat ship record size
PLAYER_REC = 0xEA9    # player record size
MISSILE_REC = 0x1A    # missile/fighter record size

# Ship special bit numbers (bit field of the combat ship record; bit n = record n of the specials table, whose
# names are the player's own game text). Own names by effect.
SP_ARMOUR_BYPASS = 1       # attacker: its hits skip the armour
SP_SPEED_PLUS5 = 2         # +5 combat speed
SP_REPAIR = 3
SP_EXTRA_SPACE = 4
SP_ATTACK_PLUS50 = 5       # +50 beam attack
SP_CLOAK = 6
SP_DAMAGE_QUARTER = 7      # every hit / 4
SP_MISS_CHANCE = 8         # 30 % of hits miss
SP_JAMMER_A = 9
SP_ENERGY_STORE = 10       # takes a quarter of each hit and stores it
SP_LONG_RANGE = 11
SP_FAST_MISSILES = 12
SP_SHIELD_HARD = 13        # -3 more per hit, not pierced, works in a nebula
SP_PIERCE_IMMUNE = 14      # armour piercing has no effect
SP_BEAM_PLUS50 = 15        # +50 % beam damage
SP_BEAM_RECHARGE = 16
SP_DEFENCE_A = 17
SP_DEFENCE_B = 18
SP_MISSILE_FIELD = 19
SP_SHIELD_X15 = 20         # shield strength x 1.5
SP_JAMMER_B = 21
SP_SHIFT = 22
SP_CLOAK_B = 23
SP_DEATH_BLAST = 24        # a destroyed ship explodes
SP_RANGE_THIRD = 25        # range band / 3 for the to-hit penalty
SP_REFLECT = 26            # may reflect a hit
SP_HULL_BONUS = 27
SP_NONPLAYER_BONUS = 28
SP_SECURITY = 29
SP_SHIELD_FULL_RECHARGE = 30   # shields recharge fully each turn
SP_STEALTH = 31
SP_DAMAGE_X2 = 32          # attacker: damage x 2
SP_TELEPORT = 33
SP_TIME = 34
SP_TRANSPORT = 35
SP_TROOPS_X2 = 36
SP_NO_RETREAT = 37
SP_JAMMER_C = 38

# Weapon ids with special handling in the damage code
W_FREEZE = 0x20          # holds a ship (stasis)
W_MISSILE_KILLER = 0x21  # shoots down missiles
W_VORTEX = 0x25          # holds and destroys a ship after two turns
W_SLOWING = 0x27         # beams that slow or stop a ship

# Internal-system kinds chosen for a hit (select_internal)
K_STRUCTURE, K_SHIELD, K_WEAPON, K_DRIVE, K_ARMOUR, K_COMPUTER, K_SPECIAL = 0, 2, 3, 5, 7, 8, 9


class ModelFault(Exception):
    """The original would touch memory outside a record table here (a quirk; the oracle faults on it too)."""


def s16(v: int) -> int:
    """Signed views of the original's 8, 16 and 32 bit values."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s8(v: int) -> int:
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def tdiv(a: int, b: int) -> int:
    """C integer division (truncates toward zero), as IDIV does."""
    if b == 0:
        raise ModelFault("division by zero (the original raises a divide error)")
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def tmod(a: int, b: int) -> int:
    return a - tdiv(a, b) * b


def grid_distance(x1: int, y1: int, x2: int, y2: int) -> int:
    """0x134637: distance on the combat grid = larger axis difference + half the smaller one (truncated)."""
    dx, dy = abs(s16(x2 - x1)), abs(s16(y2 - y1))
    return s16(dx + dy // 2) if dx > dy else s16(dy + dx // 2)


def range_band(distance: int) -> int:
    """Range band of a grid distance as the ship range routines return it: (distance + 2) / 3, so band 0 is
    distance 0, band 1 is 1..3, band 2 is 4..6 and so on."""
    return tdiv(s16(distance) + 2, 3)


# --- records -------------------------------------------------------------------------------------------------------
class _Array:
    __slots__ = ("_b", "_o", "_fmt", "_n", "_stride", "_size")

    def __init__(self, buf, off, fmt, n, stride):
        """A view of a fixed array of numbers inside a record buffer; index errors instead of overruns."""
        self._b, self._o, self._fmt, self._n, self._stride = buf, off, fmt, n, stride
        self._size = struct.calcsize("<" + fmt)

    def __len__(self):
        return self._n

    def _at(self, i):
        """A record of the array; refuses an index outside it."""
        if not 0 <= i < self._n:
            raise IndexError(f"index {i} outside 0..{self._n - 1}")
        return self._o + i * self._stride

    def __getitem__(self, i):
        return struct.unpack_from("<" + self._fmt, self._b, self._at(i))[0]

    def __setitem__(self, i, v):
        bits = 8 * self._size
        v &= (1 << bits) - 1
        if self._fmt.islower() and v >= 1 << (bits - 1):
            v -= 1 << bits
        struct.pack_into("<" + self._fmt, self._b, self._at(i), v)

    def __iter__(self):
        return (self[i] for i in range(self._n))


def _record_class(name: str, size: int, fields: dict, arrays: dict):
    """A class whose attributes read/write a little-endian record in a shared buffer (writes wrap like the
    original's fixed-width fields)."""
    ns = {"__slots__": ("_b", "_o"), "SIZE": size, "FIELDS": fields, "ARRAYS": arrays}

    def __init__(self, buf, off):
        """Attribute access to the fields of one record inside the buffer."""
        object.__setattr__(self, "_b", buf)
        object.__setattr__(self, "_o", off)
    ns["__init__"] = __init__
    for fname, (off, fmt) in fields.items():
        ns[fname] = property(
            lambda self, o=off, f=fmt: struct.unpack_from("<" + f, self._b, self._o + o)[0],
            lambda self, v, o=off, f=fmt: _pack(self._b, self._o + o, f, v))
    for aname, (off, fmt, n, stride) in arrays.items():
        ns[aname] = property(lambda self, o=off, f=fmt, n=n, st=stride: _Array(self._b, self._o + o, f, n, st))
    return type(name, (), ns)


def _pack(buf, off, fmt, v):
    """Stores a number, wrapped to the width and sign of the format."""
    bits = 8 * struct.calcsize("<" + fmt)
    v &= (1 << bits) - 1
    if fmt.islower() and v >= 1 << (bits - 1):
        v -= 1 << bits
    struct.pack_into("<" + fmt, buf, off, v)


# Combat ship record (own field names; offsets are the original's). Index 0 of the combat array is the planet slot.
SHIP_FIELDS = {
    "ship_index": (0x1E, "h"), "owner": (0x20, "B"), "grid_x": (0x21, "B"), "grid_y": (0x22, "B"),
    "removed": (0x24, "B"), "hull_class": (0x25, "B"), "shield_type": (0x26, "B"), "shield_max": (0x27, "h"),
    "drive": (0x31, "B"), "computer": (0x32, "B"), "armour_type": (0x33, "B"),
    "beam_attack": (0x34, "h"), "beam_defence": (0x36, "h"), "missile_defence": (0x38, "h"),
    "base_speed": (0x3A, "B"), "speed": (0x3B, "h"), "moves_left": (0x3D, "h"), "cloak_state": (0x40, "B"),
    "tractor_target": (0x42, "B"), "web_damage": (0x43, "h"), "absorbed_energy": (0x45, "h"), "flag_48": (0x48, "B"), "flag_49": (0x49, "B"), "stasis_by": (0x4A, "B"),
    "retreating": (0x4B, "B"), "structure_max": (0xAA, "h"), "crew_level": (0xAC, "B"), "leader": (0xAD, "h"),
    "marines": (0xAF, "B"), "departed": (0xB0, "B"), "defence_range": (0xB1, "B"), "structure_damage": (0xC0, "h"), "armour": (0xC2, "h"),
    "drive_max": (0xCA, "h"), "computer_max": (0xCC, "h"), "shield_hp_max": (0xFE, "h"),
    "drive_hp": (0x100, "h"), "computer_hp": (0x102, "h"), "shield_hp": (0x134, "h"),
    "vortex_turns": (0x136, "B"), "black_hole_by": (0x137, "B"), "original_owner": (0x138, "B"),
}
SHIP_ARRAYS = {
    "shield_facing": (0x29, "h", 4, 2), "specials": (0x4C, "B", 5, 1), "damaged_specials": (0xB2, "B", 5, 1),
    "weapon_id": (0x52, "h", 8, 11), "weapon_count": (0x54, "B", 8, 11), "weapon_arc": (0x55, "B", 8, 11),
    "weapon_mods": (0x56, "H", 8, 11), "weapon_ammo": (0x58, "h", 8, 11), "weapon_state": (0x5A, "B", 8, 11),
    "weapon_shots": (0x5B, "B", 8, 11), "weapon_fired": (0x5C, "B", 8, 11),
    "weapon_hp": (0x104, "h", 8, 2), "weapon_unit_hp": (0x114, "h", 8, 2), "special_hp": (0x124, "h", 8, 2),
}
Ship = _record_class("Ship", SHIP_REC, SHIP_FIELDS, SHIP_ARRAYS)

# Missile/fighter stack record (0x1A bytes)
MISSILE_FIELDS = {"weapon": (0x0, "h"), "owner": (0x2, "h"), "ship": (0x4, "h"), "target": (0x6, "h"),
                  "target_is_missile": (0x8, "B"), "x": (0x9, "h"), "y": (0xB, "h"), "partial": (0xD, "h"),
                  "count": (0xF, "h"), "mods": (0x11, "H"), "flight": (0x13, "h"), "facing": (0x15, "B"),
                  "speed": (0x16, "B"), "shots": (0x17, "B"), "state": (0x19, "B")}
Missile = _record_class("Missile", MISSILE_REC, MISSILE_FIELDS, {})

# Auto-resolve ("strategic") combat record (0x21 bytes per ship; slot 0 = the colony)
QSHIP_REC = 0x21
QSHIP_FIELDS = {"owner": (0x0, "B"), "hull_class": (0x1, "B"), "state": (0x6, "B"), "shield": (0x9, "h"),
                "missile_weapon": (0xB, "h"), "beam_weapon": (0xD, "h"), "bomb_weapon": (0xF, "h"),
                "special_weapon": (0x11, "h"), "missile_defence": (0x13, "h"), "beam_defence": (0x15, "h"),
                "beam_attack": (0x17, "h"), "beam_bonus": (0x19, "h"), "missile_bonus": (0x1B, "h"),
                "hit_points": (0x1D, "h"), "damage": (0x1F, "h"), "ship": (0x2, "h"), "aux": (0x4, "h"), "leader": (0x7, "h")}
QShip = _record_class("QShip", QSHIP_REC, QSHIP_FIELDS, {})

# Player record fields read by combat (offsets of the 0xEA9-byte player record)
PLAYER_FIELDS = {"control": (0x28, "B"), "mode_145": (0x145, "B"), "f11b": (0x11B, "B"), "f8b0": (0x8B0, "B"), "f1ca": (0x1CA, "B"), "race_defence": (0x8A5, "b"), "race_attack": (0x8A6, "b"), "fast_ships": (0x8BC, "B")}
Player = _record_class("Player", PLAYER_REC, PLAYER_FIELDS, {})

# Leader record (0x3B bytes): skill bit fields read by the combat bonuses
LEADER_REC = 0x3B
LEADER_FIELDS = {"ship": (0x35, "h"), "owner": (0x3A, "b"), "skills_c": (0x26, "B"), "skills_a": (0x2A, "B"), "skills_b": (0x2B, "B"), "unavailable": (0x37, "B")}
Leader = _record_class("Leader", LEADER_REC, LEADER_FIELDS, {})


@dataclass
class Weapon:
    """One weapon table entry, fields with their offsets."""
    kind: int = 0        # +12: 0 beam, 1 missile, 2 torpedo, 3 bomb, 4 fighter, 5 special
    flags: int = 0       # +18 u16 combat flags (see combat.md)
    dmin: int = 0        # +20
    dmax: int = 0        # +22
    reload: int = 0      # +13: shots a torpedo slot holds after firing (turns until it is ready)


@dataclass
class Rules:
    """Numbers from the component tables the combat code reads (own format)."""
    weapons: list = field(default_factory=lambda: [Weapon() for _ in range(46)])
    shield_level: list = field(default_factory=lambda: [0, 1, 3, 5, 7, 10])     # shields +32
    # hull table +16/+18/+20/+22: weapons counted per hull class in auto-resolve (beam, missile, special, bomb)
    hull_beams: list = field(default_factory=lambda: [1, 2, 4, 6, 10, 20, 4, 8, 16])
    hull_missiles: list = field(default_factory=lambda: [1, 1, 2, 3, 5, 10, 2, 4, 8])
    hull_specials: list = field(default_factory=lambda: [0, 1, 1, 2, 3, 5, 1, 2, 4])
    hull_bombs: list = field(default_factory=lambda: [1, 1, 2, 4, 6, 10, 0, 0, 0])
    computer_attack: list = field(default_factory=lambda: [0, 25, 50, 75, 100, 125])  # computers +20
    hull_defence: list = field(default_factory=lambda: [0] * 9)      # hull table +24: beam defence of the hull
    hull_hp: list = field(default_factory=lambda: [10] * 9)          # hull table +26: hit points of the hull
    net_chance: list = field(default_factory=lambda: [0] * 9)        # words at 0x178EC8: percent chance of a minefield hit by hull class
    # component table (39 records of 47 bytes): kind (byte +0) and value (s16 +1) of the ship components that matter
    component_kind: list = field(default_factory=lambda: [0] * 39)
    component_value: list = field(default_factory=lambda: [0] * 39)
    hit_radius: list = field(default_factory=lambda: [20] * 9)       # words at 0x175881: radius of a hull class in pixels
    # 16 facings x 8 points (x, y) of the formation table inside the code object (0x3b83d): offsets of the stacks of one launch
    formation: list = field(default_factory=lambda: [[(0, 0)] * 8 for _ in range(16)])


def bit(buf: _Array, n: int) -> int:
    """Bit n of a byte array."""
    return (buf[n >> 3] >> (n & 7)) & 1


def set_bit(buf: _Array, n: int) -> None:
    buf[n >> 3] = buf[n >> 3] | (1 << (n & 7))


class Battle:
    """State of one tactical combat as far as the modelled routines read it (global variables of the original).

    `ships[0]` is the planet slot; `count` = combat ship count (global s16). Hooks for routines outside the model
    (geometry, planets) are plain attributes so tests and the oracle check can set them.
    """

    def __init__(self, n_ships: int, rules: Rules | None = None, rng: Moo2Rng | None = None,
                 n_missiles: int = 0, n_players: int = 8, n_leaders: int = 67) -> None:
        """Sets up n empty ship records with the rules, generator and hooks."""
        self.rules = rules or Rules()
        self.rng = rng or Moo2Rng(1)
        self.buf = bytearray(n_ships * SHIP_REC)
        self.ships = [Ship(self.buf, i * SHIP_REC) for i in range(n_ships)]
        self.count = n_ships
        self.missile_buf = bytearray(max(1, n_missiles) * MISSILE_REC)
        self.missiles = [Missile(self.missile_buf, i * MISSILE_REC) for i in range(n_missiles)]
        self.player_buf = bytearray(n_players * PLAYER_REC)
        self.players = [Player(self.player_buf, i * PLAYER_REC) for i in range(n_players)]
        self.q_buf = bytearray(n_ships * QSHIP_REC)
        self.q = [QShip(self.q_buf, i * QSHIP_REC) for i in range(n_ships)]
        self.leader_buf = bytearray(n_leaders * LEADER_REC)
        self.leaders = [Leader(self.leader_buf, i * LEADER_REC) for i in range(n_leaders)]
        self.ordnance = [100] * 16        # s16 per player: damage percent of the best ordnance technology
        self.nebula = 0                   # s16: combat inside a nebula
        self.attacker_player = 0          # s16 globals: the two sides (values above 8 = non-player sides)
        self.defender_player = 1
        self.colony_slot = -1             # s16: colony in the planet slot (-1 = none)
        # hooks for routines outside this model (tech knowledge, leader levels, geometry, planets)
        self.officer_level = lambda officer: 0           # 0x94951: leader level, at most 5
        self.best_drive = lambda owner: 1                # 0x56726: best known drive of a player (1..6)
        self.best_computer = lambda owner: 0             # 0x5680d: best known computer (0..5)
        self.best_armour = lambda owner: 1               # 0x5685f: best known armour (1..6)
        self.armour_bonus = [-100, 0, 100, 300, 500, 700, 900]  # armour table +10: hit point bonus percent
        self.range_to_ship = lambda a, t: 0
        self.range_to_missile = lambda a, m: 0
        self.bearing = lambda t, a: 0
        self.planet_damage = lambda dmg, mods, wflags: (dmg, 0)
        self.missile_defence = self.missile_dcv
        self.missile_damage = lambda m, dmg, mods, wflags: self.missile_hit(m, dmg)
        self.target_alive = lambda m: 1                  # 0x3d299
        self.final_fire = lambda t, x, y, m: None        # 0x36c9c: the target's point defence fires at the stack
        self.bearing_xy = lambda t, x, y: 0              # 0x329a4
        self.kill_missile = lambda m: None               # 0x3bc80
        self.retarget_missile = lambda m: None           # 0x3ddd8: a stack whose target is gone picks a new one
        self.facing16 = lambda x1, y1, x2, y2: 0         # 0x3f5f1: facing (0..15) of the line from point 1 to point 2 (atan2 based)
        self.launch_fx = lambda m, x, y, flag: None      # 0xaf37e: the launch animation of a stack (effects on)
        self.combat_init = 0                             # u16 at 0x175853: set while the combat starts (stacks keep shots 0xff)
        self.stardate = 0                                # s32 at 0x18afd8 (read by the formation table routine)
        self.fighter_bomb_weapon = [0] * 9                 # s16 per player (0x191242): the bomb weapon of its fighters
        self.fighter_beam_weapon = [0] * 9                 # s16 per player (0x191254): the beam weapon of its fighters
        self.capture = lambda ship, target, boarders, x, y: None   # 0x37da8: boarding by a capture stack (weapon 28)
        self.ground_rules = ground.GroundRules()        # tables of the ground fight (0xec15c family)
        self.take_ship = lambda t, x, y, flag: None     # 0x38312: the boarders take the ship (+ texts, sounds)
        # ship fire loop (0x38b5e): the routines it calls
        self.pre_weapon_specials = lambda i, t, flag: None            # 0x3b332
        self.beam_weapon = lambda i, t, weapon, mods, flag: (0, 0, 0, 0)   # 0x394f7 family: (flags, hit total, total2, reflected)
        self.fire_missile = lambda i, t, k, flag: None                # 0x3bf72
        self.fire_bomb = self.planet_salvo_hook = lambda i, t, k: 0   # 0x3a6ca: a bomb run at the planet slot
        self.destroy_ship = lambda t, how: None          # 0x39e15: removal, explosion, retargeting
        self.retarget_missiles_at = lambda i: None       # 0x3891e: stacks aimed at a leaving ship pick new targets
        self.being_captured = lambda i: 0                # 0x388ce: ship is being boarded (count of boarders)
        self.set_capturing = lambda i: None              # 0x388e7
        self.net_wait = lambda f: None                   # 0x3fbfe: wait for the network opponent
        # auto-resolve loader (0x416cf): tables behind pointers and the tech lookups it calls
        self.ship_tab = bytearray(0x81 * 12)             # [0x18ff9c]: campaign ship records (0x81 bytes)
        self.colony_tab = bytearray(0x169 * 4)           # [0x18ab18]: colony records (0x169 bytes)
        self.best_missile = lambda p: 0                  # 0x56b26 .. 0x5eb39: best known component of a player
        self.best_beam = lambda p: 0
        self.best_bomb = lambda p: 0
        self.best_shield = lambda p: 0
        self.best_beam_attack = lambda p: 0
        self.hull_special = lambda p, hull: 0            # 0x56d3a: special weapon of a player for a hull class
        self.ship_prepare = lambda idx: None             # 0x5794b
        # point defence (0x36c9c, 0x36ed1, 0x37173): outside routines they call
        self.center_offsets = lambda i: (0, 0)           # 0x49ed1: offset of a ship's centre
        self.will_damage = lambda i, m: 1                # 0x2aed2: can the ship's fire damage the stack at all
        self.safe_to_fire = lambda i, sphere, w, saved: 1    # 0x27f9f: no friendly ship in the line of a sphere weapon
        self.fire_at = lambda i, dx, dy, m, mx, my, f: None  # 0x38b5e: fire the armed weapons at a position
        self.range_to_xy = lambda i, x, y: 0             # 0x286e8: range band from a ship to a position
        self.expected_damage = lambda i, slot, t, z, r: 0    # 0x289c4: damage a slot would do at that range
        self.chase_time = lambda j, gx, gy: 0            # 0x3f95f: turns the ship needs to reach a grid position
        # planet slot (0x3a3c3): outside routines it calls, data bytes it reads, extra globals it writes
        self.planet_defences = lambda: 0                 # 0x3a142: bit mask of the colony's defence kinds (0 = none)
        self.destroy_defences = lambda n: None           # 0x3a19e: the colony loses up to n defence kinds
        self.bomb_hits = lambda record: None             # 0xdd2f2: applies a damage record to the colony, fills its results
        self.bomb_losses = (0, 0, 0)                     # bytes of the code object at 0x14aa5, 0x14aab, 0x14aa8
        self.extra = {}                                  # linear address -> (size, value): globals the routines touch
        # auto-resolve round loop state (globals) and the colony building removal (0x145ea, returns its strength)
        self.turn = 0                     # s16: round counter
        self.attacker_count = 0           # s16: living records of the attacker side
        self.defender_count = 0           # s16: living records of the defender side
        self.colony_flags = 0             # u8: colony defence bits 1, 2, 4, 8 still standing
        self.remove_building = lambda colony, kind: 40
        # the whole routine 0x40148: the calls it makes outside the rounds (stand-ins in the oracle check)
        self.cur_x = 0                                    # s16 at 0x1918f0 / 0x1918f2: grid origin of the screen
        self.cur_y = 0
        self.sphere_width = lambda kind: 40               # width of the effect picture of a kind (the player's graphics)
        self.draw_xy = lambda i: (0, 0)                   # 0x34543: draw position of a ship
        self.num_stars = 0                                # s16 at 0x19199a: the star count (the Antaran home has this number)
        self.ship_damage_mode = 0                         # u8 at 0x191cb4
        self.star_tab = bytearray(callees.STAR_REC * 72)  # [0x18b06c]: star records (0x71 bytes)
        self.antaran = callees.AntaranCounters()          # 0x19117a, 0x19118c, 0x19119e
        self.sc_colony_update = lambda slot: None         # 0xe2d72: colony recalculation after a governor leaves
        self.sc_ship_check = lambda ship: None            # 0x77ff5: validity check of a ship number
        self.sc_kill_ship = self._remove_ship             # 0xa163a: remove a campaign ship
        self.sc_bonuses = lambda fleet, n, owner: (0, 0, 0, 0, 0)  # 0x40034: (+0x1e, +0x5a, +0x52, +0x62 values, owner counter)
        self.sc_load = lambda which, fleet, n, bon: None  # 0x416cf / 0x3fef2: appends the records of one side
        self.sc_has_artemis = lambda player, star: callees.net_present(
            self.star_tab[star * callees.STAR_REC:(star + 1) * callees.STAR_REC], player)   # 0x79cf9
        self.sc_apply_artemis = lambda flag: self.q_minefield()   # 0x3868f with flag 1
        self.sc_ship_structure = lambda ship, pct: 0      # 0x58387: structure value of a campaign ship (AX); EDX stays
        self.sc_officer_pool = lambda off: callees.officer_return_to_pool(   # 0x944a3
            self.leader_buf, self.ship_tab, self.star_tab, off, self.sc_colony_update)
        self.sc_officer_kill = lambda off: callees.officer_remove(           # 0x941c6
            self.leader_buf, self.ship_tab, self.star_tab, off, self.sc_colony_update)
        self.sc_relations = lambda v, a, d, kind, star, flag: None   # 0xf975c
        self.sc_monster = lambda a, b, c: None            # 0xf9711
        self.sc_message = lambda a3, a4, star, flags, result: None   # 0x40d40
        self.sc_destroy_colony = lambda colony: None      # 0xdcdac
        self.sc_kill_antaran_defence = lambda hull: self.antaran.defence_lost(hull)   # 0x646f9
        self.sc_kill_antaran_offence = lambda hull: self.antaran.offence_lost(hull)   # 0x6474b

    def rnd(self, n: int) -> int:
        return self.rng.rnd(n)

    # --- small helpers ------------------------------------------------------------------------------------------
    def has_special(self, i: int, sp: int) -> int:
        """0x4b0d3: installed and not damaged."""
        s = self.ships[i]
        return 1 if bit(s.specials, sp) == 1 and bit(s.damaged_specials, sp) == 0 else 0

    @staticmethod
    def facing_shield(bearing: int) -> int:
        """0x39de0: shield facing hit for a relative bearing in degrees: 0 front (316..45), 3 (46..135),
        2 rear (136..225), 1 (226..315)."""
        b = s16(bearing)
        if b > 315 or b <= 45:
            return 0
        if b <= 135:
            return 3
        if b <= 225:
            return 2
        return 1

    def in_stasis(self, i: int) -> bool:
        """Whether the ship is held in stasis."""
        return self.ships[i].stasis_by != 0xFF

    def in_black_hole(self, i: int) -> bool:
        """Whether the ship is caught in a black hole."""
        return self.ships[i].black_hole_by != 0xFF

    def functional(self, i: int) -> int:
        """0x42a27: present, not departed, not in stasis."""
        s = self.ships[i]
        return 1 if s.removed == 0 and s.departed == 0 and not self.in_stasis(i) else 0

    # --- beam to-hit and damage ---------------------------------------------------------------------------------
    def range_to_hit(self, i: int, band: int) -> int:
        """0x39406: to-hit change for a range band; special 25 divides the band by 3 first."""
        b = tdiv(s16(band), 3) if self.has_special(i, SP_RANGE_THIRD) == 1 else s16(band)
        return RANGE_TO_HIT[b]

    def beam_modifiers(self, i: int, band: int, mods: int, weapon: int) -> tuple[int, int]:
        """0x39434: (to-hit change, damage percent) of a beam shot at a range band.

        Heavy mount (mods 2) halves the band, point defence (4) doubles it (at most 8). The weapon flag 2 doubles
        the range penalty. special 15 +50 %; range dissipation unless mods 0x20 or weapon flag 4;
        point defence +25 to hit and -50 %, heavy mount +50 %."""
        band = s16(band)
        if mods & 2:
            band = tdiv(band, 2)
        elif mods & 4:
            band = min(band * 2, 8)
        hit = s16(self.range_to_hit(i, band))
        wflags = self.rules.weapons[weapon].flags
        if wflags & 2:
            hit = s16(hit << 1)
        pct = 100
        if self.has_special(i, SP_BEAM_PLUS50):
            pct += 50
        if not mods & 0x20 and not wflags & 4:
            pct += RANGE_DAMAGE[band]
        if mods & 4:
            hit = s16(hit + 25)
            pct -= 50
        elif mods & 2:
            pct += 50
        return hit, s16(pct)

    def beam_fire(self, a: int, t: int, weapon: int, mods: int, at_missile: int) -> tuple[int, int, int, int]:
        """0x394f7: one beam weapon (all its shots) of ship `a` at ship or missile `t`.

        Returns (result flags, damage done, damage taken by shields, damage reflected)."""
        w = self.rules.weapons[weapon]
        wflags = w.flags
        mods &= 0xFFFF
        if wflags & 0x100:
            mods |= 0x40
        if wflags & 0x200:
            mods |= 0x100
        if wflags & 0x40:
            mods |= 0x10
        facing = 0
        if not at_missile:
            facing = self.facing_shield(self.bearing(t, a))
            band = self.range_to_ship(a, t)
        else:
            band = self.range_to_missile(a, t)
        to_hit, pct = self.beam_modifiers(a, band, mods, weapon)
        A = self.ships[a]
        if not at_missile:
            diff = s16(A.beam_attack - self.ships[t].beam_defence)
        else:
            m = self.missiles[t]
            diff = s16(A.beam_attack - self.missile_defence(m.weapon, self.ships[m.ship].owner))
        shots = 1
        if mods & 0x80:            # auto fire: three shots at -20
            shots = 3
            diff = s16(diff - 20)
        if mods & 0x10:
            diff = s16(diff + 25)
        factor = self.ordnance[A.owner] - 100 + pct
        lo = tdiv(factor * w.dmin + 50, 100)
        if lo <= 1:
            lo = 1
        hi = tdiv(factor * w.dmax + 50, 100)
        if hi < s16(lo):
            hi = s16(lo)
        spread = s16(hi - lo)
        threshold = 40 - to_hit
        if threshold > 95:
            threshold = 95
        threshold = s16(threshold)
        result = total = shield_total = reflected = 0
        go = True
        shot = 0
        while shot < shots and go:
            roll = self.rnd(100)
            if wflags & 0x400:
                roll = 100
            if s16(roll) > 95:
                roll = 100
            else:
                roll = s16(roll + diff)
                if roll > 100:
                    roll = 100
            if self.has_special(t, SP_MISS_CHANCE) and self.rnd(100) <= 30:
                roll = -1000                       # note: tests the ship record even for a missile target
            if s16(roll) >= threshold:
                if spread > 0:
                    dmg = tdiv((spread + 1) * (s16(roll) - threshold), 100 - threshold) + s16(lo)
                else:
                    dmg = lo
                if s16(dmg) > s16(hi):
                    dmg = hi
                dmg = s16(dmg)
                if not at_missile:
                    if t == 0:
                        dmg = tdiv(dmg, 2)          # the planet slot takes half
                    if self.has_special(t, SP_REFLECT):
                        if self.rnd(s16(dmg + 15)) > dmg:
                            reflected = s16(reflected + dmg)
                            dmg = 0
                    if dmg > 0:
                        # the attacker's specials are read again before every hit (a ship can hit itself)
                        def an():
                            return self.has_special(a, SP_DAMAGE_X2)

                        def ach():
                            """Whether the attacker has the special that bypasses armour."""
                            return self.has_special(a, SP_ARMOUR_BYPASS)
                        if mods & 0x100:            # enveloping: the full damage on all four facings
                            for f in range(4):
                                fl, d, ab = self.ship_damage(t, dmg, f, mods, wflags, an(), ach(), 0)
                                result |= fl
                                total = s16(total + d)
                                shield_total = s16(shield_total + ab)
                        else:
                            fl, dmg, ab = self.ship_damage(t, dmg, facing, mods, wflags, an(), ach(), 0)
                            result |= fl
                            total = s16(total + dmg)
                            shield_total = s16(shield_total + ab)
                else:
                    result = 2
                    for _ in range(4 if mods & 0x100 else 1):
                        d = self.missile_damage(t, dmg, mods, wflags)
                        m = self.missiles[t]
                        if m.count <= 0 or m.weapon == 0:
                            go = False
                        total = s16(total + d)
            shot += 1
        return result, total, shield_total, reflected

    # --- damage to a ship ---------------------------------------------------------------------------------------
    def shield_strength(self, i: int) -> int:
        """0x494a8: shield points per facing = (hull class + 1, + 2 from class 5) x level x 5; 0 in a nebula
        without special 13; x 3 / 2 with special 20."""
        s = self.ships[i]
        if s.shield_type == 0:
            return 0
        k = s.hull_class + (1 if s.hull_class < 5 else 2)
        v = k * ((self.rules.shield_level[s.shield_type] * 5) & 0xFFFF)
        if self.nebula and not self.has_special(i, SP_SHIELD_HARD):
            v = 0
        if self.has_special(i, SP_SHIELD_X15):
            v = tdiv(s16(v) * 3, 2)
        return v

    def ship_damage(self, t: int, dmg: int, facing: int, mods: int, wflags: int, doubler: int, bypass: int,
                    drive_first: int) -> tuple[int, int, int]:
        """0x39985: one hit on ship `t`. Returns (flags: 1 shield hit, 2 damage done; damage done; damage taken
        by the shield facing)."""
        dmg = s16(dmg)
        absorbed = 0
        extra = 0
        result = 0
        if t == 0:
            dmg, result = self.planet_damage(dmg, s16(mods), s16(wflags))
            return result, s16(dmg + extra), absorbed
        T = self.ships[t]
        if self.has_special(t, SP_ENERGY_STORE):
            q = tdiv(dmg, 4)
            if q <= 1:
                q = 1
            dmg = s16(dmg - q)
            T.absorbed_energy = T.absorbed_energy + q
        if self.has_special(t, SP_DAMAGE_QUARTER) == 1:
            dmg = tdiv(dmg, 4)
        pool = T.shield_facing[facing]
        if mods & 0x40 and not self.has_special(t, SP_SHIELD_HARD):
            pool = 0                                   # shield piercing
        if T.shield_type > 0 and T.shield_hp > 0:
            hard = self.has_special(t, SP_SHIELD_HARD)
            if hard and mods & 0x40:
                mods ^= 0x40
            if not mods & 0x40 and (self.nebula == 0 or self.has_special(t, SP_SHIELD_HARD)):
                dmg = s16(dmg - self.rules.shield_level[T.shield_type])
                if self.has_special(t, SP_SHIELD_HARD):
                    dmg = s16(dmg - 3)
            if dmg < 0:
                dmg = 0
            if dmg > 0 and (self.nebula == 0 or self.has_special(t, SP_SHIELD_HARD)):
                result = 1
            if s16(pool) > dmg:
                T.shield_facing[facing] = T.shield_facing[facing] - dmg
                absorbed = dmg
                dmg = 0
            else:
                dmg = s16(dmg - pool)
                absorbed = s16(pool)
                T.shield_facing[facing] = T.shield_facing[facing] - pool
        if wflags & 1:
            dmg = 0
        if wflags & 0x10 and not self.has_special(t, SP_DAMAGE_QUARTER) and T.marines < 0xFF:
            self.kill_crew(t, tdiv(dmg, 5))
        if doubler:
            dmg = s16(dmg << 1)
        if bypass:
            ap = 1
        else:
            ap = 1 if mods & 8 else 0
            if self.has_special(t, SP_PIERCE_IMMUNE) or T.armour_type == 6:
                ap = 0
        ion = wflags & 8
        if ion and T.owner > 9:
            dmg = tdiv(dmg, 4)                         # monsters take a quarter from these weapons
        if dmg > 0:
            result |= 2
            if wflags & 0x20:                          # extra structure damage of half the hit
                half = tdiv(dmg, 2)
                T.structure_damage = T.structure_damage + half
                if T.structure_max > T.structure_damage:
                    T.structure_damage = T.structure_damage + half
                else:
                    T.structure_damage = T.structure_max
                extra = half
            done = 0
            if ap:
                left = dmg
                done = dmg
                while s16(left) > 0 and not self.is_dead(t):
                    kind, slot = self.select_internal(t, bypass, ion, 1, drive_first)
                    if kind == -1:
                        left = 0
                    left = self.internal_damage(t, left, kind, slot, 1)
            left = s16(dmg - done)
            while left > 0 and not self.is_dead(t):
                kind, slot = self.select_internal(t, bypass, ion, 0, drive_first)
                if kind == -1:
                    left = 0
                left = s16(self.internal_damage(t, left, kind, slot, 1))
        return result, s16(dmg + extra), absorbed

    def kill_crew(self, i: int, n: int) -> None:
        """0x366af: marines on board drop by n (not below 0)."""
        s = self.ships[i]
        s.marines = 0 if s.marines < s16(n) else s.marines - n

    def internal_space(self, i: int) -> int:
        """0x36b64: half the drive points + computer + weapon + special + shield system points."""
        s = self.ships[i]
        v = tdiv(s.drive_hp, 2) + s.computer_hp + sum(s.weapon_hp) + sum(s.special_hp) + s.shield_hp
        return s16(v)

    def is_dead(self, i: int) -> int:
        """0x3897a: 1 destroyed (structure damage reached the maximum), 3 drive gone (normal ships), 4 destroyed
        and exploding (special 24); 0 alive. The planet slot never dies here."""
        if i == 0:
            return 0
        s = self.ships[i]
        r = 0
        if s.structure_damage < s.structure_max:
            if s.drive_hp == 0 and s.owner < 10 and s.drive != 0:
                r = 3
        else:
            r = 1
        if r and self.has_special(i, SP_DEATH_BLAST):
            r = 4
        return r

    def weighted_choice(self, weights: list[int]) -> int:
        """0xfe92d: index chosen with probability weight / sum (u16 weights); -1 when the sum is 0."""
        total = sum(w & 0xFFFF for w in weights)
        if total == 0:
            return -1
        r = self.rnd(total)
        i = 0
        while (weights[i] & 0xFFFF) < r:
            r -= weights[i] & 0xFFFF
            i += 1
        return i

    def select_internal(self, i: int, bypass: int, ion: int, ap_pass: int, drive_first: int) -> tuple[int, int]:
        """0x36810: where a hit lands: (kind, slot). Armour first while it lasts (unless armour piercing or the
        ion flag); then internal systems with chance space x 100 / (structure left + space) (100 for the ion
        flag, at most 25 for monsters), else the structure. Systems by weight: drive, computer, weapons and
        shield x 3 with special 1 on the attacker, specials."""
        roll = self.rnd(100)
        s = self.ships[i]
        if drive_first:
            return K_DRIVE, 0
        if ap_pass == 0 and s.armour > 0 and ion == 0:
            return K_ARMOUR, 0
        space = self.internal_space(i)
        if ion == 0:
            chance = tdiv(space * 100, s16(s.structure_max - s.structure_damage) + space)
        else:
            chance = 100
        if s.owner > 9 and s16(chance) > 25:
            chance = 25
        if s16(chance) < s16(roll):
            return K_STRUCTURE, 0
        k3 = 3 if bypass else 1
        weights = [s.drive_hp, s.computer_hp] + [s16(s.weapon_hp[j] * k3) for j in range(8)] + \
            list(s.special_hp) + [s16(s.shield_hp * k3)]
        c = self.weighted_choice(weights)
        if c == 0:
            return K_DRIVE, 0
        if c == 1:
            return K_COMPUTER, 0
        if 2 <= c <= 9:
            return K_WEAPON, c - 2
        if 10 <= c <= 17:
            return K_SPECIAL, c - 10
        if c == 18:
            return K_SHIELD, 0
        return -1, 0

    def internal_damage(self, i: int, dmg: int, kind: int, slot: int, crew_loss: int) -> int:
        """0x35251: apply `dmg` to one part; returns the damage left over for the next pick."""
        s = self.ships[i]
        dmg = s16(dmg)
        if kind == K_ARMOUR:
            if s.armour < dmg:
                dmg = s16(dmg - s.armour)
                kind = -1
                s.armour = 0
            else:
                s.armour = s.armour - dmg
                dmg = 0
        taken = dmg
        if taken > 0:
            dmg = self._internal_part(i, dmg, kind, slot)
        taken = s16(taken - dmg)
        if crew_loss == 1 and s.marines != 0xFF:
            for _ in range(taken):
                if self.rnd(100) <= 1:
                    s.marines = 0 if s.marines < 1 else s.marines - 1
        return dmg

    def _internal_part(self, i: int, dmg: int, kind: int, slot: int) -> int:
        """Damage to one system inside the ship, by its kind."""
        s = self.ships[i]
        if kind == K_SHIELD:
            s.shield_hp = s.shield_hp - dmg
            if s.shield_hp < 1:
                dmg = abs(s.shield_hp)
                s.shield_hp = 0
                for f in range(4):
                    s.shield_facing[f] = 0
                s.shield_max = 0
                return dmg
            m = s16(self.shield_strength(i))
            for f in range(4):
                if m < s.shield_facing[f]:
                    s.shield_facing[f] = m
            return 0
        if kind == K_WEAPON:
            unit = s.weapon_unit_hp[slot]
            part = s16(tmod(s.weapon_hp[slot], unit))
            if part == 0:
                part = unit
            if part < dmg:
                s.weapon_hp[slot] = s.weapon_hp[slot] - part
                dmg = s16(dmg - part)
            else:
                s.weapon_hp[slot] = s.weapon_hp[slot] - dmg
                dmg = 0
            old = s.weapon_count[slot]
            s.weapon_count[slot] = tdiv(s.weapon_hp[slot] + unit - 1, unit)
            new = s.weapon_count[slot]
            if s.weapon_id[slot] == W_FREEZE and new != old:
                left = new
                for j in range(1, self.count):
                    if self.ships[j].stasis_by == i:
                        if left == 0:
                            self.release_stasis(j)
                        else:
                            left -= 1
            if s.weapon_id[slot] == W_VORTEX and new != old:
                left = new
                for j in range(1, self.count):
                    o = self.ships[j]
                    if o.black_hole_by == i:
                        if left == 0:
                            o.vortex_turns = 0
                            o.black_hole_by = 0xFF
                        else:
                            left -= 1
            return dmg
        if kind == K_DRIVE:
            s.drive_hp = s.drive_hp - dmg
            if s.drive_hp < 0:
                dmg = abs(s.drive_hp)
                s.drive_hp = 0
            else:
                dmg = 0
            s.speed = self.current_speed(i)
            if dmg < 1:
                return dmg
            s.structure_damage = min(s16(s.structure_damage + dmg), s.structure_max)
            return 0
        if kind == K_COMPUTER:
            s.computer_hp = s.computer_hp - dmg
            if s.computer_hp < 0:
                dmg = abs(s.computer_hp)
                s.computer_hp = 0
                return dmg
            return 0
        if kind == K_SPECIAL:
            s.special_hp[slot] = s.special_hp[slot] - dmg
            if s.special_hp[slot] < 0:
                dmg = abs(s.special_hp[slot])
                s.special_hp[slot] = 0
                n = 0
                for b in range(0x27):
                    if bit(s.specials, b):
                        if n == slot:
                            set_bit(s.damaged_specials, b)
                            if b == SP_SHIELD_HARD and self.nebula == 1:
                                for f in range(4):
                                    s.shield_facing[f] = 0
                                s.shield_max = 0
                            break
                        n += 1
                return dmg
            return 0
        if kind in (K_ARMOUR, K_STRUCTURE):
            s.structure_damage = min(s16(s.structure_damage + dmg), s.structure_max)
            return 0
        return dmg

    def release_stasis(self, i: int) -> None:
        """0x3afb3: a ship leaves stasis; its weapons lose their remaining shots this turn."""
        s = self.ships[i]
        for k in range(8):
            s.weapon_shots[k] = 0
        s.stasis_by = 0xFF

    def current_speed(self, i: int) -> int:
        """0x4528f: combat speed now: base (+5 with special 2) scaled by the drive's damage (normal ships: full
        at full drive points, 0 at half; monsters linear), +4 for the player trait, then slowing beams (weapon
        0x27) aimed at the ship: speed - beams x speed / (hull class + 1), at least 1; 0 if the beams reach
        hull class + 1."""
        s = self.ships[i]
        v = 0
        if s.drive != 0 and not self.in_black_hole(i):
            base = s.base_speed
            if self.has_special(i, SP_SPEED_PLUS5) == 1:
                base += 5
            if s.owner < 10:
                half = tdiv(s.drive_max, 2)
                v = tdiv((s.drive_hp - half) * s16(base), s.drive_max - half)
            else:
                v = tdiv(s16(base) * s.drive_hp, s.drive_max)
            if s16(v) < 0:
                v = 0
            if s.owner < 8 and self.players[s.owner].fast_ships != 0:
                v += 4
            v = s16(v)
            if v >= 1:
                beams = 0
                for j in range(self.count):
                    if self.ships[j].tractor_target == i and self.functional(j):
                        o = self.ships[j]
                        for k in range(8):
                            if o.weapon_id[k] == W_SLOWING:
                                beams += o.weapon_count[k]
                need = s.hull_class + 1
                if s16(beams) < need:
                    v = s16(v - tdiv(s16(beams) * v, need))
                    if v < 1:
                        v = 1
                else:
                    v = 0
            if s16(v) < 1:
                s.retreating = 0
            return s16(v)
        s.retreating = 0
        return 0

    # --- beam attack, beam and missile defence, initiative --------------------------------------------------------
    def leader_skill(self, officer: int, skill: str) -> int:
        """0x3677d (helm), 0x367ae (weapons), 0x367df (lore), 0x35e6a (pilot): a leader's combat skill bonus,
        (level + 1) x 5 for the normal skill, (level + 1) x 15 / 2 for the improved one (level at most 5)."""
        off, normal, improved = {"helm": ("skills_a", 0x40, 0x80), "weapons": ("skills_b", 0x40, 0x80),
                                 "lore": ("skills_a", 0x10, 0x20), "pilot": ("skills_a", 0x04, 0x08)}[skill]
        bits = getattr(self.leaders[officer], off)
        if bits & normal:
            return s16((self.officer_level(officer) + 1) * 5)
        if bits & improved:
            return s16(tdiv((s16(self.officer_level(officer)) + 1) * 15, 2))
        return 0

    def _fleet(self, owner: int):
        """Ships of a side that take part (owner matches, not departed, not removed)."""
        for j in range(self.count):
            s = self.ships[j]
            if s.owner == (owner & 0xFFFF) and s.departed == 0 and s.removed == 0:
                yield j, s

    def fleet_attack_bonus(self, owner: int) -> int:
        """0x36266: side-wide beam attack bonus: a base without drive in the fleet (hull class 3: +10, 4: +20),
        the best weapons leader, and against the non-player sides (a side number above 8) the best lore leader and
        +20 if a ship has special 28."""
        nonplayer = self.attacker_player > 8 or self.defender_player > 8
        station = best_w = best_l = extra = 0
        for j, s in self._fleet(owner):
            if s.drive == 0:
                station = {2: 0, 3: 10, 4: 20}.get(s.hull_class, station)
            if s.leader > -1:
                v = self.leader_skill(s.leader, "weapons")
                if s16(v) > s16(best_w):
                    best_w = v
                if nonplayer:
                    v = self.leader_skill(s.leader, "lore")
                    if s16(v) > s16(best_l):
                        best_l = v
            if nonplayer and self.has_special(j, SP_NONPLAYER_BONUS):
                extra = 20
        return s16(station + best_w + best_l + extra)

    def fleet_defence_bonus(self, owner: int, missile: int) -> tuple[int, int]:
        """0x36139: side-wide defence bonus and jammer value. Beams: the best helm leader (the base bonus of the
        attack side is coded here too but always 0). Missiles: half the best helm leader + 70 if any ship of the
        side has special 38 (the side-wide jammer)."""
        best = 0
        jam = 0
        for j, s in self._fleet(owner):
            if missile == 1 and self.has_special(j, SP_JAMMER_C):
                jam = 70
            if s.leader > -1:
                v = self.leader_skill(s.leader, "helm")
                if s16(v) > s16(best):
                    best = v
        if missile != 1:
            return s16(best), jam
        return s16(tdiv(s16(best), 2) + jam), jam

    def specials_defence_bonus(self, i: int, missile: int) -> tuple[int, int]:
        """0x36a63: defence from the ship's own specials and its jammer value. Beams: +80 while cloaked
        (cloak state 1), special 17 +100, 18 +50. Missiles: the best jammer (38: 130, 21: 100, 9: 70; not
        added together), 17 +50, 18 +25."""
        s = self.ships[i]
        v = 80 if s.cloak_state == 1 and missile == 0 else 0
        jam = 0
        for sp, val in ((SP_JAMMER_C, 130), (SP_JAMMER_B, 100), (SP_JAMMER_A, 70)):
            if self.has_special(i, sp):
                if missile == 1:
                    v += val
                    jam = val
                break
        if self.has_special(i, SP_DEFENCE_A):
            v += 100 if missile == 0 else 50 if missile == 1 else 0
        if self.has_special(i, SP_DEFENCE_B):
            v += 50 if missile == 0 else 25 if missile == 1 else 0
        return s16(v), jam

    def computer_bonus(self, i: int) -> int:
        """0x35c7f: attack bonus of the ship's computer while the computer system has points left."""
        s = self.ships[i]
        return self.rules.computer_attack[s.computer] if s.computer_hp >= 1 else 0

    def attack_bonus(self, i: int) -> int:
        """0x366dd: beam attack = crew + computer + 50 (special 5) + side bonus + racial attack (players 0..7)."""
        s = self.ships[i]
        v = CREW_TABLE[s.crew_level][1] + self.computer_bonus(i)
        if self.has_special(i, SP_ATTACK_PLUS50):
            v += 50
        v += self.fleet_attack_bonus(s.owner)
        if s.owner < 8:
            v += self.players[s.owner].race_attack
        return s16(v)

    def defence_bonus(self, i: int, missile: int) -> int:
        """0x35d0d: beam defence (missile = 0) = 5 x combat speed (-20 when immobile) + crew + specials + side +
        racial defence (ships with a drive of players 0..7). Missile defence (1): half the crew value, no speed
        term. The ship's and the side's jammers do not add up: only the larger counts."""
        s = self.ships[i]
        crew = CREW_TABLE[s.crew_level][2]
        if missile == 0:
            base = s16(s.speed * 5)
            if s.speed == 0:
                base -= 20
        else:
            crew = tdiv(s16(crew), 2)
            base = 0
        spec, jam_s = self.specials_defence_bonus(i, missile)
        side, jam_f = self.fleet_defence_bonus(s.owner, missile)
        if s16(jam_f) > s16(jam_s):
            spec -= jam_s
        else:
            side -= jam_f
        race = self.players[s.owner].race_defence if s.drive != 0 and s.owner < 8 else 0
        return s16(base + crew + spec + side + race)

    def set_attack_defence_all(self) -> None:
        """0x42de8: beam attack, beam defence and missile defence of every present ship (the planet slot only
        when a colony takes part)."""
        for i in range(self.count):
            if i != 0 or self.colony_slot != -1:
                s = self.ships[i]
                if s.removed == 0:
                    s.beam_attack = self.attack_bonus(i)
                    s.beam_defence = self.defence_bonus(i, 0)
                    s.missile_defence = self.defence_bonus(i, 1)

    def initiative(self, i: int) -> int:
        """0x42e66: initiative = combat speed + beam attack / 10 (truncated); -5 for no ship. Ships act in
        falling initiative; equal values have no tie-break (the comparator returns 0)."""
        if s16(i) == -1:
            return -5
        s = self.ships[i]
        return s16(s.speed + tdiv(s.beam_attack, 10))

    # --- missiles and fighters ----------------------------------------------------------------------------------
    def missile_speed(self, weapon: int, mods: int, owner: int) -> int:
        """0x3cd21: speed of a missile or fighter: missiles (weapon 14..17) 12, torpedoes 18/19 20, 20 24,
        fighters 28: 6, 29: 8, 30: 8, 31: 10 (+4 each with the fast-ship trait of players 0..7), id 40 24;
        missiles and fighters (not torpedoes) + 2 per drive level above the first; modifier 0x1000 +4."""
        w = weapon & 0xFFFF
        owner = s16(owner)
        players = owner < 8
        drive = True
        v = 0
        if 0xE <= w <= 0x11:
            v = 12
        elif w in (0x12, 0x13):
            v, drive = 20, False
        elif w in (0x14, 0x28):
            v, drive = 24, False
        elif w == 0x1C:
            v = 10 if players and self.players[owner].fast_ships else 6
        elif w in (0x1D, 0x1E):
            v = 12 if players and self.players[owner].fast_ships else 8
        elif w == 0x1F:
            v = 14 if players and self.players[owner].fast_ships else 10
        if drive:
            v += (self.best_drive(owner) - 1) * 2
        if mods & 0x1000:
            v += 4
        return v

    def fleet_pilot_bonus(self, owner: int) -> int:
        """0x35eae: the best pilot leader of a side."""
        best = 0
        for _, s in self._fleet(owner):
            if s.leader > -1:
                v = self.leader_skill(s.leader, "pilot")
                if s16(best) < s16(v):
                    best = v
        return best

    def missile_dcv(self, weapon: int, owner: int) -> int:
        """0x3dfe0: defence of a missile or fighter against beams = 5 x speed (without modifiers) + type bonus:
        missiles 14: -10, 15: +15, 16: +40, 17: +70; fighters (kind 4) + best pilot + racial defence."""
        v = self.missile_speed(weapon, 0, owner) * 5
        bonus = 0
        if self.rules.weapons[weapon].kind == 4:
            bonus = self.fleet_pilot_bonus(owner)
            if s16(owner) < 8 and s16(owner) != -1:
                bonus = bonus + self.players[owner].race_defence
        w = weapon & 0xFFFF
        if w < 0x12:
            v += {0xE: -10, 0xF: 15, 0x10: 40, 0x11: 70}.get(w, 0)
        elif 0x1C <= w <= 0x1F:
            v += bonus
        return s16(v)

    def fighter_attack(self, owner: int) -> int:
        """0x3df8d: beam attack of a side's fighters = side attack bonus + its best computer + racial attack
        (players 0..7) + best pilot + 50."""
        v = self.fleet_attack_bonus(owner)
        v = s16(v + self.rules.computer_attack[self.best_computer(owner)])
        if s16(owner) < 8:
            v += self.players[owner].race_attack
        return s16(v + self.fleet_pilot_bonus(owner) + 50)

    def missile_hits(self, weapon: int, owner: int, mods: int) -> int:
        """0x3e095: hit points of a missile or fighter: missiles 14..17: 4, 8, 12, 16; torpedoes 18..20 and id 40:
        5; fighters (armour bonus % + 100) x k / 200 with k = 6 (28), 10 (29), 8 (30), 4 (31) and the owner's
        best armour; modifier 0x800 doubles. Other ids leave the caller's ECX (not modelled: returns None)."""
        w = weapon & 0xFFFF
        if 0xE <= w <= 0x11:
            v = (w - 0xD) * 4
        elif 0x12 <= w <= 0x14 or w == 0x28:
            v = 5
        elif 0x1C <= w <= 0x1F:
            k = {0x1C: 6, 0x1D: 10, 0x1E: 8, 0x1F: 4}[w]
            v = tdiv((self.armour_bonus[self.best_armour(owner)] + 100) * k, 200)
        else:
            return None
        if mods & 0x800:
            v *= 2
        return v

    def missile_hit(self, m: int, dmg: int) -> int:
        """0x3a0b9: a beam hit on a missile/fighter stack. One shot counts at most one unit's hit points; damage
        below a unit's points is kept (`partial`) and adds to the next hit. Returns the number of units destroyed
        (the caller removes them from the stack)."""
        M = self.missiles[m]
        hits = s16(self.missile_hits(M.weapon, self.ships[M.ship].owner, M.mods))
        dmg = s16(dmg)
        if hits < dmg:
            dmg = hits
        dmg = s16(dmg + M.partial)
        kills = 0
        while hits <= dmg:
            kills += 1
            dmg = s16(dmg - hits)
        M.partial = dmg
        return kills

    def missile_evasion(self, t: int, owner: int, mods: int, weapon: int) -> int:
        """Part of 0x3d2df: chance (percent) that a missile is jammed: the target's missile defence minus the
        launcher's best scanner (players 0..7: 70, 40 or 20 by the three scanner techs read at player +0x1b7,
        +0x18b, +0x1cc, else 0; other sides 40), at least 0, halved with modifier 0x400; weapon 40 is never
        jammed."""
        v = self.ships[t].missile_defence
        if s16(owner) < 8:
            p = self.player_buf
            base = int(owner) * PLAYER_REC
            if p[base + 0x1B7] == 3:
                v = s16(v - 70)
            elif p[base + 0x18B] == 3:
                v = s16(v - 40)
            elif p[base + 0x1CC] == 3:
                v = s16(v - 20)
        else:
            v = s16(v - 40)
        if v < 0:
            v = 0
        elif mods & 0x400:
            v = tdiv(v, 2)
        if weapon == 0x28:
            v = 0
        return v

    def missile_damage_per_hit(self, m: int) -> int:
        """Part of 0x3d2df: damage of one warhead = ordnance percent of the owner (+50 with modifier 0x4000) x the
        weapon's maximum / 100; weapon 20 loses (max(0, speed x 20 - 20 - flight) / 20) x 5 and weapon 40
        (max(0, 9980 - flight) / 20) x 15 (both unless modifier 0x20; `flight` = stack field +0x13, meaning
        open); a planet takes half from torpedoes (kind 2). A result of 0 or less empties the stack."""
        M = self.missiles[m]
        w = M.weapon
        ordn = s16(self.ordnance[M.owner])
        if M.mods & 0x4000:
            ordn += 50
        dmg = tdiv(s16(ordn) * self.rules.weapons[w].dmax, 100)
        if w in (0x14, 0x28) and not M.mods & 0x20:
            if w == 0x14:
                left = s16(self.missile_speed(0x14, s16(M.mods), M.owner) * 20 - M.flight - 20)
                cut = tdiv(max(left, 0), 20) * 5
            else:
                left = s16(10000 - M.flight - 20)
                cut = tdiv(max(left, 0), 20) * 15
            dmg = s16(dmg) - cut
            if s16(dmg) <= 0:
                M.count = 0
        if M.target == 0 and self.rules.weapons[w].kind == 2:
            dmg = tdiv(s16(dmg), 2)
        return s16(dmg)

    def weakest_shield(self, t: int) -> int:
        """0x3db8f: the shield facing with the lowest value below 200 (first one on a tie; 0 when none is below 200)."""
        low, best = 200, 0
        for f in range(4):
            v = self.ships[t].shield_facing[f]
            if not low <= v:
                best, low = f, v
        return best

    def resolve_missile(self, m: int, x: int, y: int) -> None:
        """0x3d2df (missiles, torpedoes and fighters; a stack aimed at its own launcher reloads it): the target's
        field special 19 removes each unit with 49 % (the stack shrinks while it is counted, so fewer than half go), the
        target's point defence fires, a modifier 0x200 stack splits into 4 warheads each, then every warhead rolls
        1..100: special 8 on the target turns 29 % into misses, a cloaked target (state 1) 49 %; a roll above the
        evasion hits with the full damage (on all four facings with modifier 0x100; modifier 0x2000 sends it to the
        drive first). A fighter stack (weapon kind 4) hits the weakest shield facing instead (section 7b): weapon 28
        boards (capture routine), 29 and 31 fire the beam (31 uses a shot), 30 only bombs, and bombs fall while shots
        are left (not for 31); afterwards the stack flies on, retargets at an undefended planet, returns to its
        launcher when the shots are gone, or is removed."""
        M = self.missiles[m]
        if M.state != 1:
            return
        t = M.target
        if M.ship == t and M.target_is_missile == 0:
            units = tdiv(M.count, 4)
            k = 0
            while units != 0 and k < 8:
                sh = self.ships[M.ship]
                if sh.weapon_id[k] == M.weapon and sh.weapon_ammo[k] == 0:
                    sh.weapon_ammo[k] = 1
                    sh.weapon_shots[k] = 0
                    if units < sh.weapon_count[k]:
                        sh.weapon_count[k] = units
                        units = 0
                    else:
                        units = s16(units - sh.weapon_count[k])
                k += 1
            self.kill_missile(m)
            return
        if not self.target_alive(m):
            return
        ev = 0
        facing = 0
        fighter = self.rules.weapons[s16(M.weapon)].kind == 4
        if M.target_is_missile == 0:
            if self.has_special(t, SP_MISSILE_FIELD):
                i = 0
                while i < M.count:
                    if self.rnd(100) < 50:
                        M.count = M.count - 1
                    i += 1
            self.final_fire(t, x, y, m)
            self.bearing_xy(t, M.x, M.y)
            if fighter:
                facing = self.weakest_shield(t)
            else:
                facing = self.facing_shield(self.bearing_xy(t, M.x, M.y))
                ev = self.missile_evasion(t, M.owner, M.mods, M.weapon)
        if M.count <= 0:
            self.kill_missile(m)
            return
        if M.mods & 0x200:
            M.count = M.count << 2
        if fighter:
            self._fighter_attack(m, t, x, y, facing)
            return
        dmg = self.missile_damage_per_hit(m)
        mods = s16(M.mods)
        drive_first = M.mods & 0x2000
        i = 0
        while i < M.count:
            roll = self.rnd(100)
            if self.has_special(t, SP_MISS_CHANCE) and self.rnd(100) < 30:
                roll = -1000
            if self.ships[t].cloak_state == 1 and self.rnd(100) < 50:
                roll = -1000
            if s16(roll) > ev:
                if M.mods & 0x100:
                    for f in range(4):
                        self.ship_damage(t, dmg, f, mods, 0, 0, 0, drive_first)
                else:
                    self.ship_damage(t, dmg, facing, mods, 0, 0, 0, drive_first)
            i += 1
        self.kill_missile(m)
        if M.target_is_missile == 0:
            dead = self.is_dead(t)
            if dead:
                self.destroy_ship(t, dead)

    def _fighter_attack(self, m: int, t: int, x: int, y: int, facing: int) -> None:
        """The fighter branch of 0x3d2df (see resolve_missile)."""
        M = self.missiles[m]
        at_missile = M.target_is_missile
        w = s16(M.weapon)
        M.state = 0
        if w == 28:
            self.capture(M.ship, t, s16(M.count), x, y)
            M.shots = M.shots - 1
        else:
            if w != 30:
                self.fighter_beam(m, facing, at_missile)
                if w != 29:
                    M.shots = M.shots - 1
            if M.shots != 0 and w != 31:
                self.fighter_bomb(m, facing)
                M.shots = M.shots - 1
        if at_missile == 0:
            dead = self.is_dead(t)
            if dead:
                self.destroy_ship(t, dead)
        if M.shots != 0:
            if M.target == 0 and M.target_is_missile == 0 and s16(self.planet_defences()) == 0:
                self.retarget_missile(m)
            return
        if self.ships[M.ship].owner == (M.owner & 0xFFFF) and self.functional(M.ship) and w != 28:
            M.target_is_missile = 0
            M.state = 1
            M.target = M.ship
            return
        self.kill_missile(m)

    # --- turn effects and special weapons -----------------------------------------------------------------------
    def recharge_shields(self) -> None:
        """0x4a790: at a turn change every ship with a working shield system (not in stasis) recharges 30 % of
        its shield strength (100 % with special 30), handed out one point at a time to the facings below the
        strength in turn order 0..3 until the points run out or all facings are full."""
        for i in range(1, self.count):
            s = self.ships[i]
            if s.shield_type != 0 and not self.in_stasis(i) and s.shield_hp > 0:
                k = 10 if self.has_special(i, SP_SHIELD_FULL_RECHARGE) else 3
                pool = tdiv(s.shield_max * k, 10)
                more = True
                while pool > 0 and more:
                    more = False
                    for f in range(4):
                        if s.shield_facing[f] < s.shield_max and pool > 0:
                            more = True
                            pool -= 1
                            s.shield_facing[f] = s.shield_facing[f] + 1

    def vortex_hit(self, a: int, t: int) -> None:
        """0x3b627 (state part; the animation is skipped): ship `t` is caught by ship `a`'s weapon 0x25."""
        T = self.ships[t]
        T.vortex_turns = 1
        T.black_hole_by = a

    def vortex_turn(self, side: int) -> None:
        """0x4a4e4: at the end of a side's turn every caught ship of that side (present, not in stasis) counts one
        turn up; at 3 (two full turns after the hit) it is destroyed."""
        for i in range(1, self.count):
            s = self.ships[i]
            if s.removed == 0 and s.owner == (side & 0xFFFF) and not self.in_stasis(i) and self.in_black_hole(i):
                s.vortex_turns = s.vortex_turns + 1
                if s.vortex_turns == 3:
                    self.destroy_ship(i, 1)

    def web_turn(self, side: int) -> None:
        """0x4a5ce: lasting web damage of a side's ships (field +0x43): the full value hits all four facings
        (normal ship damage, no modifiers), then it fades by 5 per turn; a ship it kills is destroyed."""
        for i in range(self.count):
            s = self.ships[i]
            if s.removed == 0 and s.web_damage > 0 and s.owner == (side & 0xFFFF) and not self.in_stasis(i):
                for f in range(4):
                    self.ship_damage(i, s.web_damage, f, 0, 0, 0, 0, 0)
                dead = self.is_dead(i)
                if dead == 0:
                    s.web_damage = max(s.web_damage - 5, 0)
                else:
                    self.destroy_ship(i, dead)

    def missile_killer(self, i: int, slot: int, m: int, rng_units: int) -> int:
        """0xaba09: the anti-missile weapon of slot `slot` fires its remaining shots at stack `m`; range in
        3-square units. Each shot uses one shot and one ammunition and kills one unit when 1..100 is below
        70 - ((range + 2) x 10 / 3 - 1), i.e. 64 % at range 0, 60 % at 1, 57 % at 2 ... Returns the kills."""
        chance = s16(70 - (s16(tdiv((rng_units + 2) * 10, 3)) - 1))
        s = self.ships[i]
        shots = s.weapon_shots[slot]
        kills = 0
        for _ in range(shots):
            M = self.missiles[m]
            if M.weapon == 0:
                break
            roll = self.rnd(100)
            s.weapon_shots[slot] = s.weapon_shots[slot] - 1
            s.weapon_ammo[slot] = s.weapon_ammo[slot] - 1
            if s16(roll) < chance:
                M.count = M.count - 1
                if M.count < 1:
                    self.kill_missile(m)
                kills += 1
        return kills

    # --- auto-resolve (Tactical Combat off) -----------------------------------------------------------------------
    def q_target(self, a: int) -> int:
        """0x41e88: a random living enemy (slots 1..count-1, owner differs, state 0); with none left the
        attacker side may still shoot at the colony (slot 0, when one takes part and is alive); else -1."""
        own = self.q[a].owner
        alive = [j for j in range(1, self.count) if self.q[j].owner != own and self.q[j].state == 0]
        if not alive:
            if own == (self.attacker_player & 0xFFFF) and self.colony_slot != -1 and self.q[0].state == 0:
                return 0
            return -1
        return alive[self.rnd(len(alive)) - 1]

    def q_target_strongest(self, a: int) -> int:
        """0x41f20: the living enemy with the most hit points left (first one on ties), -1 if none."""
        own = self.q[a].owner
        best, left = -1, 0
        for j in range(1, self.count):
            t = self.q[j]
            if t.owner != own and t.state == 0 and left < s16(t.hit_points - t.damage):
                best, left = j, s16(t.hit_points - t.damage)
        return best

    def q_damage(self, t: int, dmg: int) -> None:
        """0x40c2a: one hit in auto-resolve: shield value 7 quarters it, else the shield level is subtracted;
        damage adds up (at most 30000) and the ship dies when it reaches its hit points."""
        T = self.q[t]
        dmg = s16(dmg)
        if T.shield == 7:
            dmg = tdiv(dmg, 4)
        else:
            dmg = s16(dmg - self.rules.shield_level[T.shield])
        if dmg < 0:
            dmg = 0
        T.damage = T.damage + dmg
        if T.damage > 30000:
            T.damage = 30000
        if T.hit_points <= T.damage:
            T.state = 1

    def q_minefield(self) -> int:
        """0x3868f with flag 1: the defender's minefield before an automatic battle. Every loaded record is hit with the
        chance of its hull class and takes rnd(201) + 74 points without its shield; a destroyed one gets state 2 and no
        longer counts as an attacker. 1 = every attacker was destroyed."""
        done = 1
        for i in range(1, s16(self.count)):
            q = self.q[i]
            if self.rnd(100) > s16(self.rules.net_chance[q.hull_class]):
                done = 0
                continue
            points = self.rnd(0xC9) + 0x4A
            shield, q.shield = q.shield, 0
            self.q_damage(i, points)
            q.shield = shield
            if q.state == 1:
                self.attacker_count = s16(self.attacker_count - 1)
                q.state = 2
            else:
                done = 0
        return done

    def q_beams(self, a: int, t: int) -> int:
        """0x4221f: the beam volley of a ship: hull-class shots; a shot hits when 1..100 >= 40 - (attack -
        defence) (at most 95; no automatic hit); damage uniform in min..max of the best beam (both raised by the
        beam bonus percent); a killed target is replaced by a new random one. Returns the last target."""
        A = self.q[a]
        w = A.beam_weapon
        thr = s16(40 - s16(A.beam_attack - self.q[t].beam_defence))
        if thr > 95:
            thr = 95
        shots = s16(self.rules.hull_beams[A.hull_class])
        if not (w > 0 and shots > 0):
            return None
        lo, hi = self.rules.weapons[w].dmin, self.rules.weapons[w].dmax
        if A.beam_bonus > 0:
            k = A.beam_bonus + 100
            lo, hi = tdiv(k * lo, 100), tdiv(hi * k, 100)
        while True:
            if s16(self.rnd(100)) >= thr:
                d = self.rnd(hi - lo + 1)
                self.q_damage(t, s16(d + lo - 1))
                if self.q[t].state == 1:
                    t = self.q_target(a)
            shots -= 1
            if shots < 1:
                return t
            if s16(t) == -1:
                return -1

    def q_missiles(self, a: int, t: int) -> int:
        """0x41f80: the missile volley: hull-class missiles of the best missile weapon with its maximum damage
        (raised by the missile bonus percent); hit when 1..100 >= the target's missile defence minus the
        launcher's scanner (70/40/20/0 by the three scanner techs; 70 for non-players); a roll above 95 always
        hits."""
        A = self.q[a]
        w = A.missile_weapon
        ev = self.q[t].missile_defence
        n = s16(self.rules.hull_missiles[A.hull_class])
        if not (w > 0 and n > 0):
            return n
        dmg = s16(self.rules.weapons[w].dmax)
        if A.missile_bonus > 0:
            dmg = s16(tdiv((A.missile_bonus + 100) * dmg, 100))
        v = s16(ev - 70)
        if A.owner < 8:
            base = A.owner * PLAYER_REC
            pb = self.player_buf
            if pb[base + 0x1B7] != 3:
                v = s16(ev - 40) if pb[base + 0x18B] == 3 else s16(ev - 20) if pb[base + 0x1CC] == 3 else ev
        while True:
            roll = self.rnd(100)
            if s16(roll) > 95:
                roll = 1000
            if v <= s16(roll):
                self.q_damage(t, dmg)
                if self.q[t].hit_points <= self.q[t].damage:
                    self.q[t].state = 1
                    t = self.q_target(a)
            n -= 1
            if n < 1:
                return t
            if s16(t) == -1:
                return -1

    def q_specials(self, a: int, t: int) -> int:
        """0x4215c: the special-weapon volley: hull-class shots (weapon 0x25: half, rounded up; 0x26: a quarter,
        rounded up), damage uniform in the weapon's min..max."""
        A = self.q[a]
        w = A.special_weapon
        n = s16(self.rules.hull_specials[A.hull_class])
        if w == 0x25:
            n = tdiv(n + 1, 2)
        elif w == 0x26:
            n = tdiv(n + 3, 4)
        if not (w > 0 and s16(n) > 0):
            return n
        while True:
            lo = self.rules.weapons[w].dmin
            d = self.rnd(self.rules.weapons[w].dmax - lo + 1)
            self.q_damage(t, s16(d + lo - 1))
            if self.q[t].state == 1:
                t = self.q_target(a)
            n -= 1
            if s16(n) < 1:
                return t
            if s16(t) == -1:
                return -1

    def q_bombs(self, a: int) -> None:
        """0x420c0: bombs of a ship on the colony (slot 0): hull-class bombs of the best bomb, uniform damage."""
        A = self.q[a]
        w = A.bomb_weapon
        n = self.rules.hull_bombs[A.hull_class]
        if w > 0 and s16(n) > 0:
            lo = self.rules.weapons[w].dmin
            while True:
                d = self.rnd(self.rules.weapons[w].dmax - lo + 1)
                self.q_damage(0, s16(d + lo - 1))
                if self.q[0].hit_points <= self.q[0].damage:
                    self.q[0].state = 1
                n -= 1
                if s16(n) <= 0:
                    return

    def q_colony_damage(self) -> None:
        """0x423f6: damage the colony record has taken in auto-resolve destroys its defences. While the colony is
        alive and its damage / 40 is positive, each standing defence (bits 4, 1, 2, 8 in this order; kinds 0x2a, 0x1a,
        0x1b, 0x2f) is removed and its strength (returned by the removal, default 40) is taken off the damage; bit 2
        also lowers the colony's missile defence by 10. The rest of the damage is kept modulo the last strength; with
        no defence left a living colony record becomes "just died"."""
        c = self.q[0]
        step = 40
        if c.state <= 1 and tdiv(c.damage, 40) > 0 and s16(self.colony_slot) != -1:
            for bit, kind in ((4, 0x2A), (1, 0x1A), (2, 0x1B), (8, 0x2F)):
                if tdiv(c.damage, 40) > 0 and self.colony_flags & bit:
                    self.colony_flags ^= bit
                    step = s16(self.remove_building(self.colony_slot, kind))
                    if bit == 2:
                        c.missile_defence = c.missile_defence - 10
                    c.damage = c.damage - step
            c.damage = tmod(c.damage, step)
            if self.colony_flags == 0 and c.state == 0:
                c.state = 1

    def q_rounds(self, strongest_damage: int) -> int:
        """0x40410..0x40648, the round loop of the auto-resolve battle (0x40148): up to 50 rounds. Each record that is
        not yet counted dead, in slot order, picks one random enemy at the start of its turn (a ship destroyed earlier
        in the round still fires; it is counted dead after the round). The colony record with defence bit 4 first hits
        the strongest enemy four times with `strongest_damage` (the maximum damage of weapon 38). Rounds 1..3 fire
        missiles (side 8 fires beams instead) for bases (hull class above 5) and the colony, round 4 on only those;
        from round 3 on specials and beams; from round 4 on bombs of the attacker side on a living colony. The target
        picked at the start of the turn is passed to every volley. The colony's damage is resolved after every
        round. Result = attacker count - defender count (after 50 rounds: 0 if no defender is left, else -1)."""
        self.defender_count = s16(self.count - self.attacker_count)
        if self.colony_flags == 0:
            self.defender_count = s16(self.defender_count - 1)
        while self.attacker_count > 0 and self.defender_count > 0 and self.turn < 50:
            self.turn = s16(self.turn + 1)
            i = 0
            while i < self.count:
                a = self.q[i]
                if a.state != 2:
                    t = s16(self.q_target(i))
                    if t != -1:
                        if i == 0 and self.colony_flags & 4:
                            s = s16(self.q_target_strongest(i))
                            if s != -1:       # else the hits go to the memory before the table: lost, no draw
                                for _ in range(4):
                                    self.q_damage(s, strongest_damage)
                            t = s16(self.q_target(0))
                        if t != -1 and (self.turn < 4 or a.hull_class > 5 or i == 0):
                            if a.owner == 8:
                                self.q_beams(i, t)
                            else:
                                self.q_missiles(i, t)
                        if t != -1 and (self.turn > 2 or i == 0):
                            self.q_specials(i, t)
                        if t != -1 and (self.turn > 2 or i == 0):
                            self.q_beams(i, t)
                        if self.turn > 3 and a.owner == (self.attacker_player & 0xFFFF) and self.q[0].state == 0 \
                                and s16(self.colony_slot) != -1:
                            self.q_bombs(i)
                i += 1
            self.q_colony_damage()
            for i in range(self.count):
                if self.q[i].state == 1:
                    self.q[i].state = 2
                    if self.q[i].owner == (self.attacker_player & 0xFFFF):
                        self.attacker_count = s16(self.attacker_count - 1)
                    else:
                        self.defender_count = s16(self.defender_count - 1)
        if self.turn < 50:
            return s16(self.attacker_count - self.defender_count)
        return 0 if self.defender_count <= 0 else -1

    # --- the strategic (auto-resolve) combat routine as a whole: 0x40148 (#105 part 4b) -----------------------------
    def use_tech_lookups(self, tables: "callees.TechTables") -> None:
        """Answers the nine tech lookups (0x56b26 .. 0x5eb39, 0x56d3a, drive, computer, armour) from the player records
        of this battle and the component tables read from the EXE (ported, check `callees`)."""
        look = callees.TechLookups(tables, self.player_buf)
        self.best_missile, self.best_beam, self.best_bomb = look.missile, look.beam, look.bomb
        self.best_shield, self.best_beam_attack, self.hull_special = look.shield, look.attack, look.hull_special
        self.best_drive, self.best_armour = look.drive, look.armour

    def _remove_ship(self, ship: int) -> None:
        """0xa163a (ported, check `callees`): the ship validity check, then the removal."""
        self.sc_ship_check(ship)
        callees.remove_campaign_ship(self.leader_buf, self.ship_tab, self.star_tab, ship, self.sc_colony_update)

    def strategic_combat(self, fa: list, na: int, fd: list, nd: int, star: int, colony: int, arg3: int, arg4: int) -> int:
        """0x40148: the auto-resolve battle of fleet `fa` (campaign ship ids; the attacker's side is the owner of its first
        ship) against fleet `fd` (nd ships; nd = 0: the colony in slot `colony`), at star `star` (= the star count: the
        Antaran home). Two shortcuts come first: attacker owner 9 (monsters) against a defender owner of 8 or above (no
        player): the defender fleet is simply removed (result 1); the other way round the attacker fleet (-1). Else
        the records of both sides are loaded (with the leader bonuses of each fleet), a defender at a star below the star
        count whose owner is a player (below 8) may have its 'net' used up by the attacker (result -1 and no battle), then
        `q_rounds` fights. Afterwards, per record: a base or the colony record (hull class above 4) destroys the colony's
        buildings it lost (hull class 6: kind 0x28, 7: 8, 8: 0x29, not at the Antaran home); the campaign ship's damage
        word becomes 0 (the owner has the counter above 0, or is a player slot with +0x11b = 3 or +0x8b0 set), or the
        record's damage (when the byte 0x191cb4 is 1) or its percentage of the hit points scaled by the ship helper; ships
        of the non-attacker side add (hull class + 1) to the loss sum (x -15 later: a relations change); leaders of dead
        records move to the pool (or die; a computer-controlled owner's leader may be taken over by a living record of the
        same owner without a leader). The loss relations are applied when both sides are players, dead records are removed
        (monster fleets give their own removal call first); a won monster fight sets the result to +-1 and updates the
        monster state; the end-of-combat message is built; a colony left with no population and nothing in the build queue is
        destroyed. Returns the 16-bit result: attacker count - defender count of `q_rounds`."""
        cnt = [0] * 20
        pending: list = []
        losses = 0
        result = 0
        artemis = 0
        saved_flags = 0
        sb = self.ship_tab

        def sh(i, off, fmt):
            """Reads a field of ship i from the raw ship table."""
            return struct.unpack_from("<" + fmt, sb, i * 0x81 + off)[0]

        def sh_set(i, off, fmt, v):
            """Writes a field of ship i into the raw ship table."""
            wide = fmt in "hH"
            struct.pack_into("<H" if wide else "<B", sb, i * 0x81 + off, v & (0xFFFF if wide else 0xFF))
        self.colony_slot = s16(colony)
        self.turn = 0
        for j in range(len(self.q_buf)):          # 0x127776 clears the block of the records first
            self.q_buf[j] = 0
        self.attacker_player = sh(fa[0], 0x63, "b")
        if s16(star) == self.num_stars:
            self.defender_player = 8
        elif nd == 0:
            self.defender_player = struct.unpack_from("<b", self.colony_tab, self.colony_slot * 0x169)[0]
        else:
            self.defender_player = sh(fd[0], 0x63, "b")
        if self.attacker_player == 9 and self.defender_player >= 8:
            for k in range(nd):
                self.sc_kill_ship(fd[k])
            return 1
        if self.defender_player == 9 and self.attacker_player >= 8:
            for k in range(na):
                self.sc_kill_ship(fa[k])
            return -1
        self.count = 1
        self.colony_flags = 0
        bon = self.sc_bonuses(fa, na, self.attacker_player)
        cnt[self.attacker_player] = bon[4]
        self.sc_load("attacker", fa, na, bon)
        self.attacker_count = s16(self.count - 1)
        if self.defender_player < 8 and s16(star) < self.num_stars:
            if self.sc_has_artemis(self.defender_player, star) & 0xFF:
                artemis = self.sc_apply_artemis(1) & 0xFF
                if artemis:
                    result = -1
        if artemis == 0:
            if s16(star) == self.num_stars:
                self.sc_load("antaran", [], 0, (0, 0, 0, 0, 0))
            else:
                bon = self.sc_bonuses(fd, nd, self.defender_player)
                cnt[self.defender_player] = bon[4]
                self.sc_load("defender", fd, nd, bon)
            self.defender_count = s16(self.count - self.attacker_count)
            if self.colony_flags == 0:
                self.defender_count = s16(self.defender_count - 1)
            saved_flags = self.colony_flags
            result = s16(self.q_rounds(self.rules.weapons[38].dmax))
        for i in range(s16(self.count)):
            Q = self.q[i]
            if Q.state > 0 and Q.hull_class > 4 and s16(star) != self.num_stars:
                kind = {6: 0x28, 7: 8, 8: 0x29}.get(Q.hull_class)
                if kind is not None:
                    self.remove_building(self.colony_slot, kind)
            if Q.ship != -1:
                o = Q.owner
                p = self.players[o] if o < 8 else None
                if cnt[o] > 0 or (o < 8 and (p.f11b == 3 or p.f8b0 != 0)):
                    Q.damage = 0
                    sh_set(Q.ship, 0x7D, "h", 0)
                elif self.ship_damage_mode == 1:
                    sh_set(Q.ship, 0x7D, "h", Q.damage)
                else:
                    pct = tdiv(Q.damage * 100, Q.hit_points)
                    ax = self.sc_ship_structure(Q.ship, pct)      # the helper leaves EDX = pct untouched
                    sh_set(Q.ship, 0x7D, "h", tdiv(s16(ax) * pct, 100))
            if Q.state > 0 and Q.ship != -1:
                if Q.owner != (self.attacker_player & 0xFFFF):
                    losses = s32(losses + Q.hull_class + 1)
                off = Q.leader
                if off > -1:
                    L = self.leaders[off]
                    if s8(L.unavailable) > 0:
                        self.sc_officer_pool(off)
                        sh_set(Q.ship, 0x74, "h", 0xFFFF)
                    elif Q.owner >= len(self.players):
                        raise ModelFault("owner outside the player table")
                    elif self.players[Q.owner].f1ca == 3:
                        pending.append(off)
                    else:
                        self.sc_officer_kill(off)
        if self.attacker_player < 8 and self.defender_player < 8:
            if self.colony_slot != -1:
                self.sc_relations(-10000, self.attacker_player, self.defender_player, 0xA, s16(star), 1)
            self.sc_relations(s32(losses * -15), self.attacker_player, self.defender_player, 0xB, s16(star), 0)
        for off in pending:
            found = moved = 0
            j = 1
            while j < s16(self.count) and not found:
                Q = self.q[j]
                if Q.state == 0 and Q.ship != -1:
                    L = self.leaders[off]
                    if s8(L.owner) == Q.owner:
                        if Q.leader == -1:
                            sh_set(Q.ship, 0x74, "h", off)
                            Q.leader = off
                            sh_set(L.ship, 0x74, "h", 0xFFFF)
                            found = 1
                            L.ship = Q.ship
                        moved = 1
                j += 1
            if not found:
                if moved:
                    self.sc_officer_pool(off)
                else:
                    self.sc_officer_kill(off)
        for i in range(s16(self.count)):
            Q = self.q[i]
            if s16(star) == self.num_stars and Q.owner == 8 and Q.state != 0 and Q.hull_class < 6:
                self.sc_kill_antaran_defence(Q.hull_class)
            elif Q.state != 0 and Q.ship != -1:
                if Q.owner == 8:
                    self.sc_kill_antaran_offence(Q.hull_class)
                if sh(Q.ship, 0x74, "h") > -1:
                    self.sc_officer_pool(sh(Q.ship, 0x74, "h"))
                self.sc_kill_ship(Q.ship)
        if result >= 1 and self.attacker_player < 8 and self.defender_player >= 10 and sh(fd[0], 0x13, "B") != 0:
            result = 1
            self.sc_monster(self.defender_player, -1, self.attacker_player)
        if result <= -1 and self.defender_player < 8 and self.attacker_player >= 10 and sh(fa[0], 0x13, "B") != 0:
            result = -1
            self.sc_monster(self.attacker_player, -1, self.defender_player)
        self.sc_message(arg3, arg4, s16(star), saved_flags, s16(result))
        if self.colony_slot != -1:
            c0 = self.colony_slot * 0x169
            if self.colony_tab[c0 + 0xA] == 0:
                k = 0
                v = 0
                while k < 0x31 and v == 0:
                    v = self.colony_tab[c0 + 0x136 + k]
                    k += 1
                if v == 0:
                    self.sc_destroy_colony(self.colony_slot)
        return s16(result)

    # --- auto-resolve loader ----------------------------------------------------------------------------------------
    def colony_hit_points(self) -> int:
        """0x42371: hit points of the colony in the planet slot of an auto-resolve battle: 40 per (population byte
        + two counters + each building present except three kinds)."""
        c = s16(self.colony_slot) * 0x169
        t = self.colony_tab
        n = (t[c + 0xA] + struct.unpack_from("<h", t, c + 0x130)[0] + struct.unpack_from("<h", t, c + 0x132)[0]) & 0xFFFF
        for k in range(0x31):
            if t[c + 0x136 + k] != 0 and k not in (8, 0x28, 0x29):
                n = (n + 1) & 0xFFFF
        return s32(s16(n) * 0x28)        # only the low 16 bits are defined (the upper half is the caller's EDX)

    def q_load_side(self, ships: list[int], n: int, bonus_a: int, bonus_b: int, stack1: int) -> None:
        """0x416cf: builds the auto-resolve records of one side after the ones already loaded (count in the global).
        `ships` = campaign ship indices (`n` of them), or empty for a colony-only side. The side is the owner of the
        first ship (or of the colony). Its best known components (missile, beam, bomb, shield, computer attack, drive,
        armour) come from the tech lookups; every ship with byte +0x11 = 0 gets a record: owner, hull class, the side's
        weapons, its special weapon for the hull, hit points = hull points x (armour bonus + 100) / 100 (not for sides
        above 9), beam defence = hull value + (drive - 1) x 10 + race value, attack = computer attack, then the bonuses
        of every component it carries (bit set in +0x17, not in +0x76; component kinds: 1 attack, 2 and 7 missile
        defence group, 3 and 6 beam defence, 4 and 6 ... see code) plus the leader bonuses; note that these maxima are
        **not reset between ships of one side**, so a later ship inherits the best component values of earlier ones.
        With no ships and a colony of the defending side (global colony slot, defender player) record 0 becomes the
        colony: hit points from 0x42371, defence flags (global bits 1 missile defence building (tech #321), 2 beam,
        4 and 8 for more defences) multiply its defence value, and up to one planetary base record (hull class 6, 7 or
        8) follows."""
        t, ct = self.ship_tab, self.colony_tab
        b0 = ct[s16(self.colony_slot) * 0x169] if n == 0 else t[ships[0] * 0x81 + 0x63]
        p = b0 - 256 if b0 >= 128 else b0
        att_a = att_b = att_c = att_d = att_e = 0           # [ebp-0x20] attack, -4, -8, -0x10, DI
        best_missile, best_beam, best_bomb = self.best_missile(p), self.best_beam(p), self.best_bomb(p)
        shield, comp_att = self.best_shield(p), self.best_beam_attack(p)
        def_base = (self.best_drive(p) - 1) * 10
        if p < 8:
            if p < 0:                                   # reads the record before the player table (quirk)
                raise ModelFault("side owner below 0")
            r = self.player_buf[p * PLAYER_REC + 0x8A5]
            def_base += r - 256 if r >= 128 else r
        arm = s16(self.armour_bonus[self.best_armour(p)])
        for k in range(s16(n)):
            idx = s16(ships[k])
            R = idx * 0x81
            if t[R + 0x11] != 0:
                continue
            hull = t[R + 0x10]
            special = self.hull_special(p, hull)
            self.ship_prepare(idx)
            q = self.q[s16(self.count)]
            q.state = 0
            q.aux = -1
            q.owner = t[R + 0x63]
            q.beam_weapon = best_beam
            q.ship = idx
            q.hull_class = hull
            q.missile_weapon = best_missile
            q.bomb_weapon = best_bomb
            q.special_weapon = special
            q.shield = shield
            q.hit_points = s16(tdiv((arm + 100) * self.rules.hull_hp[hull], 100)) if q.owner <= 9 \
                else self.rules.hull_hp[hull]
            q.missile_defence = 0
            q.beam_bonus = 0
            q.missile_bonus = 0
            q.beam_attack = comp_att
            q.beam_defence = s16(self.rules.hull_defence[hull] + def_base)
            for c in range(0x27):
                if t[R + 0x17 + (c >> 3)] >> (c & 7) & 1 and not t[R + 0x76 + (c >> 3)] >> (c & 7) & 1:
                    kind, val = self.rules.component_kind[c], self.rules.component_value[c]
                    if kind == 1:
                        att_a = max(att_a, val)
                    elif kind == 2:
                        att_b = max(att_b, val)
                    elif kind == 3:
                        att_c = max(att_c, val)
                    elif kind == 4:
                        att_e = max(att_e, val)
                    elif kind == 5:
                        att_d = max(att_d, val)
                    elif kind == 6:
                        att_c = max(att_c, val)
                        att_e = max(att_e, val)
                    elif kind == 7:
                        att_d = max(att_d, val)
                        att_b = max(att_b, val)
            q.beam_defence = s16(q.beam_defence + att_c + bonus_a)
            q.missile_bonus = s16(q.missile_bonus + att_d + bonus_b)
            q.beam_attack = s16(q.beam_attack + att_a + stack1)
            q.beam_bonus = s16(q.beam_bonus + att_b + bonus_b)
            q.missile_defence = s16(q.missile_defence + att_e)
            q.leader = struct.unpack_from("<h", t, R + 0x74)[0]
            q.damage = struct.unpack_from("<h", t, R + 0x7D)[0]
            self.count = s16(self.count + 1)
        # the colony record (slot 0)
        base_special = self.hull_special(p, 5)
        c0 = self.q[0]
        c0.hull_class = 4
        c0.ship = c0.aux = -1
        c0.damage = 0
        c0.hit_points = 0
        c0.missile_weapon = c0.beam_weapon = c0.bomb_weapon = c0.special_weapon = 0
        c0.missile_defence = 0
        c0.beam_defence = 0
        slot = s16(self.colony_slot)
        if slot == -1 or p != s16(self.defender_player):
            c0.state = 2
            return
        C0 = slot * 0x169
        c0.owner = ct[C0]
        c0.hit_points = s16(self.colony_hit_points())
        c0.ship = -1
        for off, mult in ((0x152, 10), (0x14D, 30), (0x14E, 20)):
            if ct[C0 + off] != 0:
                c0.beam_defence = s16(c0.beam_defence * mult)
                c0.missile_defence = s16(c0.missile_defence + mult)
        c0.missile_weapon = 0
        if ct[C0 + 0x150] != 0:
            self.colony_flags = (self.colony_flags + 1) & 0xFF
            c0.missile_weapon = best_missile
        if ct[C0 + 0x165] != 0:
            self.colony_flags = (self.colony_flags + 8) & 0xFF
            c0.special_weapon = base_special
        if ct[C0 + 0x151] != 0:
            self.colony_flags = (self.colony_flags + 2) & 0xFF
            c0.beam_weapon = best_beam
        if ct[C0 + 0x160] != 0:
            self.colony_flags = (self.colony_flags + 4) & 0xFF
        c0.state = 0 if self.colony_flags > 0 else 2
        cnt = s16(self.count)
        for off, hull, in ((0x15E, 6), (0x13E, 7), (0x15F, 8)):
            if ct[C0 + off] != 0:
                r = self.q[cnt]
                r.ship = r.aux = -1
                r.hull_class = hull
                r.state = 0
                r.owner = ct[C0]
                r.beam_weapon = best_beam
                r.special_weapon = base_special
                r.missile_weapon = best_missile
                r.bomb_weapon = best_bomb
                r.shield = shield
                r.hit_points = s16(tdiv((arm + 100) * self.rules.hull_hp[hull], 100))
                r.missile_defence = 0
                r.damage = 0
                r.beam_defence = self.rules.hull_defence[hull]
                r.beam_attack = comp_att
                self.count = s16(self.count + 1)
                break

    # --- energy store -----------------------------------------------------------------------------------------------
    def energy_discharge(self, a: int, t: int) -> None:
        """0x3b077: ship `a` releases the energy its store has absorbed (field +0x45) as one hit on ship `t`: damage =
        stored x (ordnance percent - 100 + the beam damage percent of a range-band shot with weapon 3) / 100 (rounded
        to nearest); a target with special 8 takes nothing 69 % of the time; halved against the planet slot. The hit
        goes through the normal ship damage (the attacker's armour bypass special 1 and damage doubler special 32); a destroyed target is
        removed, and the store is emptied."""
        A = self.ships[a]
        energy = s16(A.absorbed_energy)
        facing = self.facing_shield(self.bearing(t, a))
        band = self.range_to_ship(a, t)
        _, pct = self.beam_modifiers(a, band, 0, 3)
        dmg = tdiv(energy * (s16(self.ordnance[A.owner]) - 100 + pct) + 50, 100)
        if self.has_special(t, SP_MISS_CHANCE) and self.rnd(100) > 30:
            dmg = 0
        if t == 0:
            dmg = tdiv(s16(dmg), 2)
        if s16(dmg) > 0:
            self.ship_damage(t, dmg, facing, 0, 0, self.has_special(a, 32), self.has_special(a, SP_ARMOUR_BYPASS), 0)
        dead = self.is_dead(t)
        if dead:
            self.destroy_ship(t, dead)
        A.absorbed_energy = 0

    # --- leaders' fleet bonuses and the special weapon routine ------------------------------------------------------
    def leader_combat_bonuses(self, fleet: list[int], n: int, best: list[int]) -> list[int]:
        """0x40034: for the first `n` ship table indices of `fleet`, every ship whose leader is set (not -1) and
        available (leader byte +0x37 is 0) offers five skill bonuses; `best` (five s16 values: helm, ordnance,
        engineering, weaponry, galactic lore, in the order of the output pointers) keeps the largest of each (signed
        compare). Skill bonus = (level + 1) x 5 (x 2 for engineering) for the plain skill bit, (level + 1) x 15 / 2
        (x 3 for engineering) for the improved bit; plain wins when both bits are set."""
        for k in range(s16(n)):
            leader = struct.unpack_from("<h", self.ship_tab, fleet[k] * 0x81 + 0x74)[0]
            if leader == -1 or self.leaders[leader].unavailable != 0:
                continue
            got = (self.leader_skill(leader, "helm"), self.leader_skill_b(leader), self.leader_engineer(leader),
                   self.leader_skill(leader, "weapons"), self.leader_skill(leader, "lore"))
            for j in range(5):
                if best[j] < got[j]:
                    best[j] = got[j]
        return best

    def leader_skill_b(self, officer: int) -> int:
        """0x35f4d: skill bonus of the second skill pair (leader bits +0x2b 0x04 plain, 0x08 improved)."""
        bits = self.leaders[officer].skills_b
        if bits & 4:
            return s16((self.officer_level(officer) + 1) * 5)
        if bits & 8:
            return s16(tdiv((s16(self.officer_level(officer)) + 1) * 15, 2))
        return 0

    def leader_engineer(self, officer: int) -> int:
        """0x3607a: engineering skill bonus (leader bits +0x2a 0x01 plain: x 2, 0x02 improved: x 3)."""
        bits = self.leaders[officer].skills_a
        if bits & 1:
            return s16((self.officer_level(officer) + 1) * 2)
        if bits & 2:
            return s16((self.officer_level(officer) + 1) * 3)
        return 0

    # --- ground fight: boarding (0x37da8) ---------------------------------------------------------------------------
    def _fleet_leader_bonus(self, owner: int, which: str) -> int:
        """0x35fda (commando bonus, helper 0x36036) and 0x360aa (security bonus, helper 0x36106): the largest bonus
        (signed 16 bit, at least 0) of the leaders of the owner's ships that take part (not departed, not removed,
        leader >= 0). Commando: leader byte +0x26 bit 4 = (level + 1) x 2, bit 8 = (level + 1) x 3. Security: byte
        +0x2b bit 0x10 = (level + 1) x 2, bit 0x20 = (level + 1) x 3."""
        best = 0
        for j in range(s16(self.count)):
            s = self.ships[j]
            if s.owner == (owner & 0xFFFF) and s.departed == 0 and s.removed == 0 and s16(s.leader) >= 0:
                ld = self.leaders[s.leader]
                bits, lo, hi = (ld.skills_c, 4, 8) if which == "commando" else (ld.skills_b, 0x10, 0x20)
                v = 0
                if bits & lo:
                    v = (self.officer_level(s.leader) + 1) * 2
                elif bits & hi:
                    v = (self.officer_level(s.leader) + 1) * 3
                if s16(best) < s16(v):
                    best = v
        return s16(best)

    def resolve_capture(self, a: int, t: int, n: int, x: int, y: int) -> None:
        """0x37da8 without texts and sounds: ship `a` sends `n` boarders at ship `t`. Nothing happens between ships of one
        owner. The boarders fight the target's marines in rounds of ground combat (section 7c) until one side is
        gone; the survivors become the target's marine byte; a won fight hands the ship over to `take_ship` (which
        gets the text flag: 0 when the winner's side is a human player's, otherwise 1)."""
        A_, T_ = self.ships[a], self.ships[t]
        if A_.owner == T_.owner:
            return
        marines = T_.marines
        n = s16(n)
        bonus_a = self._fleet_leader_bonus(A_.owner, "commando")
        bonus_t = s16(self._fleet_leader_bonus(T_.owner, "commando") + self._fleet_leader_bonus(T_.owner, "security")
                      + self.has_special(t, SP_SECURITY) * 0x14)
        sa, sb = ground.board_setup(self.ground_rules, bytes(self.player_buf), A_.owner, n, bonus_a, T_.owner,
                                    marines, bonus_t)
        count_a, count_b = n, marines
        while count_a > 0 and count_b > 0:
            ground.round_(self.rnd, sa, sb)
            if ground.s8(sa[0x19]) > -1:
                count_a = s16(count_a - 1)
            if ground.s8(sb[0x19]) > -1:
                count_b = s16(count_b - 1)
        g10, g12 = self.extra.get(0x18AB10, (2, 0))[1], self.extra.get(0x18AB12, (2, 0))[1]
        quiet_t = (g10 if T_.owner == self.attacker_player else g12) == 0 and self._human_slot(T_.owner)
        quiet_a = self.extra.get(0x191900, (2, 0))[1] == 0 and self._human_slot(A_.owner)
        flag = 0 if (quiet_t or quiet_a) else 1
        if count_a > 0:
            count_a = s16(count_a - count_b)
            T_.marines = count_a
            self.take_ship(t, x, y, flag)
        else:
            T_.marines = count_b

    def _human_slot(self, owner: int) -> bool:
        """Player number below 8 whose control byte (+0x28) is 0x64."""
        return owner < 8 and self.players[owner].control == 0x64

    # --- ground fight: raids (0x37308) -------------------------------------------------------------------------------
    def crew_boarding_bonus(self, i: int) -> int:
        """0x35cad: the fourth column of the crew table for the ship's crew level (0..4)."""
        return CREW_TABLE[self.ships[i].crew_level][3]

    def select_raid_internal(self, i: int) -> tuple[int, int]:
        """0x384a8: the part a raider hits: (kind, slot), kind -1 when no part is left. One random roll (1..100) is drawn
        and thrown away; every system point value (drive points halved, computer, 8 weapons, 8 specials, shield) that
        is not 0 gets weight 100 - points x 100 / internal space (16-bit); the weighted choice picks the part: 0
        drive (kind 5), 1 computer (8), 2..9 weapon slot (3), 10..17 special slot (9), 18 shield (2)."""
        self.rnd(100)
        s = self.ships[i]
        space = s16(self.internal_space(i))
        w = [tdiv(s.drive_hp, 2), s.computer_hp] + [s.weapon_hp[k] for k in range(8)] + \
            [s.special_hp[k] for k in range(8)] + [s.shield_hp]
        out = []
        for v in w:
            v &= 0xFFFF
            if v != 0:
                if space == 0:
                    raise ModelFault("raid part weights divide by an internal space of 0")
                v = (100 - tdiv(v * 100, space)) & 0xFFFF
            out.append(v)
        c = s16(self.weighted_choice(out))
        if c == 0:
            return 5, 0
        if c == 1:
            return 8, 0
        for k in range(8):
            if c == k + 2:
                return 3, k
        for k in range(8):
            if c == k + 10:
                return 9, k
        if c == 0x12:
            return 2, 0
        return -1, 0

    def resolve_raid(self, a: int, t: int, n: int) -> int:
        """0x37308 without texts and sounds: ship `a` sends `n` raiders at ship `t` (nothing between ships of one
        owner). Returns the raiders left (the original writes it back through a pointer). Every raider rolls 1..100 for
        itself and 1..100 for the defence on top of the first-class strengths of the ground set-up: a difference
        above 20 damages two parts of the target (50 points shared), above 50 also kills a defending marine, below
        -50 loses the raider. The marines left go to the target's marine byte; when any part was hit and the target
        is dead, `destroy_ship` is called."""
        A_, T_ = self.ships[a], self.ships[t]
        if A_.owner == T_.owner:
            return n
        marines = T_.marines
        raiders = n
        bonus_a = (self._fleet_leader_bonus(A_.owner, "commando") + self.crew_boarding_bonus(a)) & 0xFFFF
        bonus_t = (self._fleet_leader_bonus(T_.owner, "commando") + self._fleet_leader_bonus(T_.owner, "security")
                   + self.has_special(t, SP_SECURITY) * 0x14 + self.crew_boarding_bonus(t)) & 0xFFFF
        sa, sb = ground.board_setup(self.ground_rules, bytes(self.player_buf), A_.owner, s16(n), s16(bonus_a), T_.owner,
                                    marines, s16(bonus_t))
        strength_a, strength_b = ground._w(sa, 4), ground._w(sb, 4)
        hits = 0
        for _ in range(s16(n)):
            dmg = 0x32
            diff = s16(strength_a + self.rnd(100) - (self.rnd(100) + strength_b))
            if diff > 0x14:
                for _k in range(2):
                    kind, slot = self.select_raid_internal(t)
                    if kind != -1:
                        if kind in (5, 2, 8, 3, 9):
                            hits += 1
                        dmg = self.internal_damage(t, dmg, kind, slot, 0)
            if diff > 0x32 and s16(marines) > 0:
                marines -= 1
            if diff < -0x32:
                raiders -= 1
        if s16(hits) > 0:
            dead = self.is_dead(t)
            if s16(dead) > 0:
                self.destroy_ship(t, dead)
        T_.marines = marines
        return raiders

    def special_gyro(self, a: int, t: int, shots: int) -> None:
        """0xac136 (effects off): the gyro weapon (weapon 34) adds to the target's structure damage directly:
        every shot rolls uniformly in the weapon's damage range and counts x (target hull class + 1); the sum x the
        attacker's ordnance percent / 100, stopped at the target's structure maximum."""
        W = self.rules.weapons[0x22]
        span = s16(W.dmax - W.dmin) + 1
        total = 0
        mult = self.ships[t].hull_class + 1
        for _ in range(s16(shots)):
            total = s32(total + s32((self.rnd(span) + W.dmin - 1) * mult))
        dmg = s16(tdiv(s16(total) * s16(self.ordnance[self.ships[a].owner]), 100))
        T = self.ships[t]
        if s16(T.structure_damage) + dmg > s16(T.structure_max):
            dmg = s16(T.structure_max - T.structure_damage)
        T.structure_damage = T.structure_damage + dmg

    def special_web(self, a: int, t: int, slot: int) -> None:
        """0xacf83 (effects off): the web weapon of slot `slot`: each shot adds a uniform amount between the
        weapon's damage range scaled by the ordnance percent to the target's lasting web damage (+0x43)."""
        A = self.ships[a]
        W = self.rules.weapons[s16(A.weapon_id[slot])]
        shots = A.weapon_shots[slot]
        pct = s16(self.ordnance[A.owner])
        lo, hi = s16(tdiv(W.dmin * pct, 100)), s16(tdiv(W.dmax * pct, 100))
        span = s16(hi - lo)
        total = 0
        for _ in range(shots):
            total = s32(total + lo + tdiv(s16(self.rnd(100)) * span, 100))
        self.ships[t].web_damage = self.ships[t].web_damage + total

    def special_all_facings(self, a: int, t: int, shots: int) -> None:
        """0xad98a (effects off): weapon 0x26 hits ship `t` once on every shield facing with damage =
        weapon 38's maximum x shots x ordnance percent / 100, normal ship damage with the attacker's specials 1 and
        32 (a destroyed ship is not removed here)."""
        dmg = s32(tdiv(s32(s32(s16(self.rules.weapons[38].dmax) * s16(shots)) * s16(self.ordnance[self.ships[a].owner])), 100))
        for f in range(4):
            self.ship_damage(t, dmg, f, 0, 0, self.has_special(a, 32), self.has_special(a, SP_ARMOUR_BYPASS), 0)

    def special_hold(self, a: int, t: int) -> None:
        """0xad3ca (effects off): ship `a` takes hold of `t`: the target's speed is recomputed with the hold."""
        self.ships[a].tractor_target = t
        self.ships[t].speed = self.current_speed(t)

    def q_special38(self, i: int) -> None:
        """0x4213b: the special weapon 38 in auto-resolve hits record `i` four times with weapon 38's maximum."""
        for _ in range(4):
            self.q_damage(i, self.rules.weapons[38].dmax)

    def special_weapon(self, a: int, x: int, y: int, t: int, slot: int, at_missile: int, draw_effects: int = 0) -> None:
        """0x3a82f: the special weapon of slot `slot` of ship `a` is used at ship (or missile stack, when `at_missile`)
        `t` / position (x, y). With effects off (`draw_effects` 0) the rules part is: weapon 0x20 holds the target
        in stasis (not at a missile, not at the planet slot); 0x21 shoots at an enemy missile stack; 0x22 gyro; 0x23
        and 0x2d web (target must not be the planet slot); 0x25 catches the target in a black hole; 0x26 all-facings hit
        hit; 0x27 takes hold with a beam; weapons 0xd, 0x24 and 0x2c have only an effect. The slot's
        remaining shots are cleared by each branch that uses them up."""
        a, t, slot = s16(a), s16(t), s16(slot)
        ox, oy = self.center_offsets(a)
        if at_missile == 0:
            rng_units = self.range_to_ship(a, t)
        else:
            M = self.missiles[t]
            d = grid_distance(s16(x + ox), s16(y + oy), s16(M.x), s16(M.y))
            rng_units = tdiv(tdiv(s16(d) + 0x13, 0x14) + 2, 3)
        A = self.ships[a]
        w = A.weapon_id[slot] & 0xFFFF

        def clear():
            A.weapon_shots[slot] = 0
        if w in (0xD, 0x24, 0x2C):
            clear()
        elif w == W_FREEZE:
            if t != 0 and at_missile == 0:
                self.ships[t].stasis_by = a
                self.retarget_missiles_at(t)
                A.weapon_shots[slot] = A.weapon_shots[slot] - 1
        elif w == W_MISSILE_KILLER:
            if at_missile != 0:
                kind = self.rules.weapons[s16(self.missiles[t].weapon)].kind
                if kind in (1, 4) and s16(self.missiles[t].owner) != A.owner:
                    self.missile_killer(a, slot, t, rng_units)
        elif w == 0x22:
            if t != 0 and at_missile == 0:
                self.special_gyro(a, t, A.weapon_shots[slot])
                clear()
        elif w in (0x23, 0x2D):
            if t != 0:
                self.special_web(a, t, slot)
                clear()
            elif draw_effects == 0:
                clear()
        elif w == W_VORTEX:
            if t != 0 and at_missile == 0:
                self.vortex_hit(a, t)
                clear()
        elif w == 0x26:
            if at_missile == 0:
                self.special_all_facings(a, t, A.weapon_shots[slot])
                clear()
        elif w == W_SLOWING:
            if t != 0 and at_missile == 0 and A.tractor_target != t and A.weapon_shots[slot] > 0:
                self.special_hold(a, t)
                clear()
            if (t != 0 or draw_effects != 0) and A.tractor_target == 0xFF:
                return
            clear()

    def fighter_bomb(self, m: int, facing: int) -> tuple[int, int]:
        """0x3ac20 (fighters dropping bombs on a ship): every fighter of stack `m` rolls 1..100; the damage is the bomb
        weapon's minimum plus a share of its range (the roll plus 100 / (2 x range)) x range / 100; each is a normal ship
        damage on `facing` (modifier 0x40 when the weapon has flag 0x100, the weapon's own flags passed on). Returns the
        damage done and the second total (the facing's absorbed part) summed over the fighters."""
        M = self.missiles[m]
        t = M.target
        owner = self.ships[M.ship].owner
        W = self.rules.weapons[s16(self.fighter_bomb_weapon[owner])]
        flags = s16(W.flags)
        mods = 0x40 if W.flags & 0x100 else 0
        lo = W.dmin & 0xFFFF
        span = s16(W.dmax - lo)
        tot1 = tot2 = 0
        i = 0
        while s16(i) < M.count:
            roll = self.rnd(100)
            if s16(roll) > 0:
                dmg = lo
                if span > 0:
                    dmg = tdiv((tdiv(100, span * 2) + s16(roll)) * span, 100) + s16(lo)
                res = self.ship_damage(t, dmg, facing, mods, flags, 0, 0, 0)
                tot1 = s16(tot1 + res[1])
                tot2 = s16(tot2 + res[2])
            i += 1
        return tot1, tot2

    def fighter_beam(self, m: int, facing: int, at_missile: int) -> tuple[int, int]:
        """0x3ad57 (fighters firing beams at a ship, or at a missile stack when `at_missile`): the to-hit base is the
        side's fighter attack minus the target's beam defence (ship) or the stack's defence (missile stack); each
        fighter, while the stack's target lives, rolls 1..100 (above 95: 100; else plus the base, at most 100); from 40
        up it hits for the weapon's minimum plus (value - 40) x (range + 1) / 60 of its range, halved at the planet
        slot. Hits on a ship are normal ship damage; on a stack they remove units (one shot kills at most one unit, partial damage is kept). A dead stack target ends it: the
        fighter stack then retargets and the dead stack is removed. Returns (first total, second total)."""
        M = self.missiles[m]
        t = M.target
        owner = self.ships[M.ship].owner
        W = self.rules.weapons[s16(self.fighter_beam_weapon[owner])]
        flags = s16(W.flags)
        mods = 0x40 if W.flags & 0x100 else 0
        lo = W.dmin & 0xFFFF
        span = s16(W.dmax - lo)
        if at_missile == 0:
            base = s16(self.fighter_attack(owner) - self.ships[t].beam_defence)
        else:
            T = self.missiles[t]
            base = s16(self.fighter_attack(owner) - self.missile_defence(T.weapon, self.ships[T.ship].owner))
        tot1 = tot2 = 0
        i = 0
        while s16(i) < self.missiles[m].count and self.target_alive(m):
            roll = self.rnd(100)
            v = 100 if s16(roll) > 0x5F or s16(roll + base) > 100 else s16(roll + base)
            if v >= 0x28:
                dmg = lo
                if span > 0:
                    dmg = tdiv((v - 0x28) * (span + 1), 0x3C) + s16(lo)
                if at_missile == 0:
                    if t == 0:
                        dmg = tdiv(s16(dmg), 2)
                    res = self.ship_damage(t, dmg, facing, mods, flags, 0, 0, 0)
                    tot1 = s16(tot1 + res[1])
                    tot2 = s16(tot2 + res[2])
                else:
                    kills = self.missile_hit(t, dmg)
                    self.missiles[t].count = self.missiles[t].count - kills
                    tot1 = s16(tot1 + kills)
            i += 1
        if not self.target_alive(m) and at_missile == 1:
            self.retarget_missile(m)
            self.kill_missile(t)
        return tot1, tot2

    # --- stacks of missiles, torpedoes and fighters: launch, flight, retarget, removal (#105 part 4b) ------------------
    def next_missile_id(self) -> int:
        """0x3d21d: the first free stack record (weapon 0), -1 when all 300 are in use."""
        for i, M in enumerate(self.missiles):
            if M.weapon == 0:
                return i
        return -1

    def missile_target_xy(self, t: int, flag: int) -> tuple[int, int]:
        """Position (pixels) of a target: the centre of a ship (offset + grid x 20) or of a stack (flag 1)."""
        if flag != 0:
            return self.missiles[t].x, self.missiles[t].y
        ox, oy = self.center_offsets(t)
        S = self.ships[t]
        return ox + S.grid_x * 20, oy + S.grid_y * 20

    def missile_facing(self, m: int, t: int, flag: int) -> int:
        """0x3cc9c: facing (0..15) from a stack to its target (a ship centre, or the stack `t` when flag is not 0)."""
        tx, ty = self.missile_target_xy(t, flag)
        M = self.missiles[m]
        return self.facing16(M.x, M.y, s16(tx), s16(ty))

    def launch_missile(self, a: int, t: int, k: int, flag: int) -> None:
        """0x3c892: ship `a` launches the stack of weapon slot `k` at target `t` (a ship, or a stack with flag 1).
        The first free record (none: nothing happens) is cleared and filled from the slot: owner, weapon, count and
        modifiers, the launcher and the target, position = the launcher's centre, facing to the target, speed and
        flight points (speed x 20), state 1. During the combat set-up (global 0x175853) the shot counter is 0xff, else 0;
        a fighter stack (weapon kind 4) has 4 x the slot's count and a shot counter by weapon (28: 1, 29: 2, 30: 4,
        31: 1, hypothesis from the decompiler: the oracle decides). The stack then resolves at the target's position at
        once, or with the launch animation when effects are on (not for weapons 0x13 and 0x28 in super-fast mode). A
        record equal to an existing one in weapon, modifiers, target, position and target kind merges into it."""
        m = self.next_missile_id()
        if m == -1:
            return
        M = self.missiles[m]
        for j in range(MISSILE_REC):
            self.missile_buf[m * MISSILE_REC + j] = 0
        S = self.ships[a]
        M.ship = a
        M.partial = 0
        M.owner = S.owner
        M.weapon = S.weapon_id[k]
        M.count = S.weapon_count[k]
        M.mods = S.weapon_mods[k]
        M.target = t
        ox, oy = self.center_offsets(a)
        M.x = ox + S.grid_x * 20
        M.y = oy + S.grid_y * 20
        M.facing = self.missile_facing(m, t, flag)
        M.shots = 0xFF if self.combat_init != 0 else 0
        sp = self.missile_speed(M.weapon, M.mods, S.owner)
        M.speed = sp
        M.flight = (sp & 0xFF) * 20
        M.state = 1
        M.target_is_missile = flag
        if self.rules.weapons[M.weapon].kind == 4:
            M.count = S.weapon_count[k] << 2
            M.shots = {0x1C: 1, 0x1D: 2, 0x1E: 1, 0x1F: 4}.get(M.weapon, M.shots)
        tx, ty = self.missile_target_xy(t, flag)
        if self.extra.get(0x1918F6, (2, 0))[1] == 1 and (self.extra.get(0x1918E0, (2, 0))[1] == 0 or M.weapon not in (0x13, 0x28)):
            self.launch_fx(m, s16(tx), s16(ty), flag)
        else:
            self.resolve_missile(m, s16(tx), s16(ty))
        if M.weapon > 0:
            for j, R in enumerate(self.missiles):
                if (R.weapon == M.weapon and R.mods == M.mods and R.target == M.target and R.x == M.x and R.y == M.y
                        and R.target_is_missile == M.target_is_missile and j != m):
                    R.count = R.count + M.count
                    self.kill_missile(m)

    @staticmethod
    def step_toward(x1: int, y1: int, x2: int, y2: int, step: int) -> tuple[int, int]:
        """0x3bbf6: step of `step` (a byte) along the longer axis toward a point; the other axis gets the proportional
        part (truncated). Returns (dx, dy)."""
        sy, sx = s16(y2 - y1), s16(x2 - x1)
        if abs(sx) < abs(sy):
            dy = s16((1 if sy >= 0 else -1) * (step & 0xFF))
            dx = s16(tdiv(dy * sx, sy))
        else:
            dx = s16((1 if sx >= 0 else -1) * (step & 0xFF))
            dy = s16(tdiv(dx * sy, sx))
        return dx, dy

    def missile_reached(self, m: int, x: int, y: int) -> int:
        """0x3bccd: 1 when (x, y) is nearer to the stack than its target's hit radius (squared distance below the squared
        radius of the target's hull class, or 8 pixels when the target is a stack)."""
        M = self.missiles[m]
        d2 = s32(s16(x) - M.x) ** 2 + s32(s16(y) - M.y) ** 2
        lim = 0x40 if M.target_is_missile == 1 else self.rules.hit_radius[self.ships[M.target].hull_class] ** 2
        return 1 if s32(d2) < lim else 0

    def move_missile(self, m: int, x: int, y: int, step: int) -> int:
        """0x3ceb7: moves stack `m` up to `step` points toward (x, y) (a fighter stack aimed at a ship stops half the
        target's hit radius short on the x axis), never beyond its remaining flight points. Stacks aimed at this stack
        follow it (and resolve when they arrive). The new position never overshoots the point by more than 3 on an axis.
        Returns 1 when the stack is already at the point (nothing moves) or came within the hit radius. A seeker stack
        (weapons 0x14, 0x28) that has not hit and whose modifiers lack 0x20 is removed when its damage, reduced by its
        fuel (remaining distance / 20 x 5, or x 15 for weapon 0x28), is not above 0."""
        M = self.missiles[m]
        x, y, step = s16(x), s16(y), s16(step)
        if self.rules.weapons[M.weapon].kind == 4 and M.target_is_missile == 0:
            x = s16(x + tdiv(self.rules.hit_radius[self.ships[M.target].hull_class], 2))
        if x == M.x and y == M.y:
            return 1
        hit = 0
        if M.weapon > 0:
            if M.flight < step:
                step = M.flight
            dx, dy = self.step_toward(M.x, M.y, x, y, step)
            M.x = M.x + dx
            M.y = M.y + dy
            for j, R in enumerate(self.missiles):
                if R.weapon > 0 and R.target_is_missile == 1 and R.target == m:
                    if self.move_missile(j, M.x, M.y, step) & 0xFF:
                        self.resolve_missile(j, M.x, M.y)
            if dx > 0 and M.x > x - 3:
                M.x = x - 3
            if dx < 0 and M.x < x + 3:
                M.x = x + 3
            if dy > 0 and M.y > y - 3:
                M.y = y - 3
            if dy < 0 and M.y < y + 3:
                M.y = y + 3
            hit = self.missile_reached(m, x, y)
            M.flight = M.flight - step
            M.facing = self.facing16(M.x, M.y, x, y) & 0xFF
        if M.weapon in (0x14, 0x28) and hit == 0 and (M.mods & 0x20) == 0:
            sp = self.missile_speed(M.weapon, M.mods, M.owner)
            remaining = s16(s16((M.shots + 1) * sp * 20) - M.flight)
            pct = self.ordnance[M.owner]
            if M.mods & 0x4000:
                pct += 0x32
            dmg = s16(tdiv(self.rules.weapons[M.weapon].dmax * s16(pct), 100))
            cost = tdiv(remaining, 20) * (5 if M.weapon == 0x14 else 15)
            if s16(dmg - cost) <= 0:
                self.kill_missile(m)
        return hit

    def kill_missile_real(self, m: int) -> None:
        """0x3bc80: clears stack `m`; every stack aimed at it (target kind 1) picks a new target."""
        for j in range(MISSILE_REC):
            self.missile_buf[m * MISSILE_REC + j] = 0
        for j, R in enumerate(self.missiles):
            if R.target == m and R.target_is_missile == 1:
                self.retarget_real(j)

    def retarget_real(self, m: int) -> None:
        """0x3ddd8: a fighter stack, or a stack of a player with the byte at +0x145 equal to 3 (a computer-controlled
        side), whose target is gone looks for the nearest enemy ship (range band of 0x28836, the first wins ties)
        that is a legal target for the weapon, not the old target, not departed, not removed, not at the +0x40 state 4, not in
        stasis (the planet slot only when the colony still has defences). No ship: a fighter stack flies back to its
        launcher when that is still there, anything else is removed (0x3bc80)."""
        M = self.missiles[m]
        owner = self.ships[M.ship].owner
        best = -1
        if self.rules.weapons[M.weapon].kind == 4 or (owner < 8 and self.players[owner].mode_145 == 3):
            bestd = 30000
            other = self.defender_player if owner == self.attacker_player else self.attacker_player
            for j in range(s16(self.count)):
                if (s16(self.target_legal(M.weapon, 0, j, 0)) != 0 and (j != 0 or self.planet_defences() != 0)):
                    S = self.ships[j]
                    if (S.owner == other and S.departed == 0 and S.cloak_state != 4 and S.stasis_by == 0xFF
                            and S.removed == 0 and j != M.target):
                        d = s16(self.range_to_missile(j, m))
                        if d < bestd:
                            bestd = d
                            best = j
        if best == -1:
            if self.rules.weapons[M.weapon].kind != 4 or self.ships[M.ship].removed != 0:
                self.kill_missile(m)
                return
            best = M.ship
        M.target_is_missile = 0
        M.target = best

    def formation_points(self, m: int, n: int) -> tuple[list, list]:
        """0x3bf72: x and y offsets (9 words each) of the n (1..9) stacks drawn for one launch, from the formation table
        row of the stack's facing; the arrays start zeroed. Counts 2 and 3 use the first half-points of the row, 3 picks
        by the parity of the stardate, 8 and 9 take the whole row (9 shifted by one place)."""
        row = self.rules.formation[self.missiles[m].facing]
        xs, ys = [0] * 9, [0] * 9

        def put(k, p, half=False):
            x, y = row[p]
            xs[k], ys[k] = (tdiv(x, 2), tdiv(y, 2)) if half else (x, y)
        if 1 <= n <= 9:
            if n == 2:
                put(0, 1, True)
                put(1, 5, True)
            elif n == 3:
                a, b = (3, 7) if tmod(self.stardate, 2) == 1 else (1, 5)
                put(1, a)
                put(2, b)
            else:
                picks = {4: [(0, 1), (1, 3), (2, 5), (3, 7)], 5: [(1, 1), (2, 3), (3, 5), (4, 7)],
                         6: [(0, 1), (1, 2), (2, 3), (3, 5), (4, 6), (5, 7)],
                         7: [(1, 1), (2, 2), (3, 3), (4, 5), (5, 6), (6, 7)],
                         8: [(k, k) for k in range(8)], 9: [(k + 1, k) for k in range(8)]}.get(n, [])
                for k, p in picks:
                    put(k, p)
        return xs, ys

    # --- spherical weapon effect 0xade18, the rules part (effects off) (#105 part 4b) ---------------------------------
    SPHERE_WEAPON = (0x2C, 0x24, 0x0D)

    def sphere_effect(self, a: int, x: int, y: int, kind: int, shots: int) -> None:
        """0xade18 with the effects off (global 0x1918f6 not 1): the animation is skipped, the damage is not. The centre of the
        blast is the firing ship's centre offset plus (x, y), less the screen origin x 20; the radius is half the width of the
        effect picture of the kind (a stand-in for the player's graphics). Ships (1 .. count - 1, not removed, not held in
        stasis, not the firing ship) whose draw position is inside are hit; then stacks (not torpedoes; fighters survive on a
        50 % roll): kinds 0..2 roll the weapon's damage `shots` times and take the ordnance percent, kinds 3 and 4 take
        `shots` with a loss of 100 x distance squared / radius squared percent; each unit of a stack dies on a roll
        1..100 not above (damage x 25 / hit points of one unit); an empty stack is removed. Then every hit ship: the same
        damage (at least 1 after the loss), then hull class + 1 times a roll 1..damage (a first roll of 1 counts 1, any other
        first roll is thrown away for a second roll), summed; kind 2 adds the damage itself to the structure damage (no
        shields, no armour), the others are a normal ship hit from the bearing of the firing ship. Every hit ship that is
        dead afterwards is destroyed."""
        a = s16(a)
        ox, oy = self.center_offsets(a)
        cx = s16(s16(x + ox) - s16(self.cur_x * 20))
        cy = s16(s16(y + oy) - s16(self.cur_y * 20))
        if kind == 3:
            self.rnd(10)
        width = s16(self.sphere_width(kind))
        r2 = s16(tdiv(width, 2)) ** 2
        hits: list = []
        for i in range(1, s16(self.count)):
            if self.ships[i].removed == 0 and not self.in_stasis(i) and i != a and self.ships[i].removed != 5:
                px, py = self.draw_xy(i)
                dx, dy = abs(s16(s16(px) - cx)), abs(s16(s16(py) - cy))
                d2 = s16(dx) ** 2 + s16(dy) ** 2
                if d2 <= r2:
                    hits.append((i, d2))
        wpn = self.SPHERE_WEAPON[kind] if kind < 3 else 0

        def damage(d2: int) -> int:
            if kind < 3:
                W = self.rules.weapons[wpn]
                total = 0
                for _ in range(s16(shots)):
                    total = s16(total + self.rnd(W.dmax - W.dmin + 1) + W.dmin - 1)
                return s16(tdiv(s16(self.ordnance[self.ships[a].owner]) * total, 100)), 0
            return s16(shots), s16(tdiv(d2 * 100, r2))
        for j, M in enumerate(self.missiles):
            if M.weapon > 0 and self.rules.weapons[M.weapon].kind != 2:
                if self.rules.weapons[M.weapon].kind == 4 and self.rnd(2) == 1:
                    continue
                mx = s16(s16(M.x - s16(self.cur_x * 20)) - cx)
                my = s16(s16(M.y - s16(self.cur_y * 20)) - cy)
                d2 = s16(abs(mx)) ** 2 + s16(abs(my)) ** 2
                if d2 <= r2:
                    dmg, loss = damage(d2)
                    eff = tdiv(dmg * (100 - s16(loss)), 100)
                    hp = self.missile_hits(M.weapon, M.owner, s16(M.mods))
                    chance = tdiv(s16(eff) * 0x19, s16(hp))
                    for _ in range(s16(M.count)):
                        if self.rnd(100) <= s16(chance):
                            M.count = M.count - 1
                    if M.count == 0:
                        self.kill_missile(j)
        for i, d2 in hits:
            dmg, loss = damage(d2)
            dd = tdiv(dmg * (100 - s16(loss)), 100)
            if dd < 2:
                dd = 1
            S = self.ships[i]
            total = 0
            for _ in range(S.hull_class + 1):
                first = self.rnd(s16(dd))
                v = 1 if first < 2 else self.rnd(s16(dd))
                total = s16(total + v)
            if kind == 2:
                S.structure_damage = S.structure_damage + s16(dd)
            else:
                fac = self.facing_shield(self.bearing(i, a))
                self.ship_damage(i, total, fac, 0, 0, 0, 0, 0)
        for i, _ in hits:
            if self.ships[i].removed == 0:
                dead = self.is_dead(i)
                if dead != 0:
                    self.destroy_ship(i, dead)

    def weapon_is_on(self, i: int, k: int) -> int:
        """0x4584c: weapon slot `k` of ship `i` is switched on (its state byte is 1)."""
        return 1 if self.ships[i].weapon_state[k] == 1 else 0

    def can_fire_at_missiles(self, weapon: int, mods: int) -> int:
        """0x3a7aa: a beam may fire at a missile stack unless its mount has modifier bit 2; no missiles or torpedoes;
        of the fighter weapons only 31; of the special weapons only 0xd, 0x21 and 0x24."""
        w = s16(weapon)
        if w == 0:
            return 0
        kind = self.rules.weapons[w].kind
        if kind == 0:
            return 0 if mods & 2 else 1
        if kind < 4 or kind > 5:
            return 0
        if kind == 4:
            return 1 if w == 0x1F else 0
        return 1 if w in (0x24, 0xD, 0x21) else 0

    def weapon_in_range(self, k: int, i: int, t: int, flag: int, rng: int = 0) -> int:
        """0x39f1d: slot `k` of ship `i` reaches the target: the range band (the given one, or from the range
        routines) doubled by mount bit 4, halved by bit 2; beams reach 8; missiles, torpedoes and fighters any range
        (weapon 19 up to 8, weapon 40 up to 5); bombs 1 (4 with special 35) and only the planet slot; special weapons
        their own ranges (0x26 any)."""
        sl = self.ships[i]
        mods, w = sl.weapon_mods[k], s16(sl.weapon_id[k])
        r = rng
        if r == 0:
            r = self.range_to_missile(i, t) if s16(flag) == 1 else self.range_to_ship(i, t)
        if mods & 4:
            r = r * 2
        if mods & 2:
            r = tdiv(s16(r), 2)
        r = s16(r)
        kind = self.rules.weapons[w].kind
        if kind == 0:
            return 0 if r > 8 else 1
        if kind in (1, 2, 4):
            if w == 0x13 and r > 8:
                return 0
            if w != 0x28:
                return 1
            return 0 if r > 5 else 1
        if kind == 3:
            ok = 0 if (r > 4 if self.has_special(i, 0x23) else r > 1) else 1
            return 0 if s16(t) != 0 else ok
        if kind == 5:
            reach = {0x27: 4, 0x20: 1, 0x21: 5, 0x22: 5, 0x23: 5, 0x24: 1, 0x25: 5, 0xD: 1, 0x2C: 1, 0x2D: 5}
            if w == 0x26:
                return 1
            return 1 if w in reach and r <= reach[w] else 0
        return 0

    def target_legal(self, weapon: int, mods: int, t: int, flag: int) -> int:
        """0x3868f: may this weapon be fired at the target. At a missile stack: the beam / fighter / special rules
        (can_fire_at_missiles), never weapon 33 at a fighter stack, never at a torpedo stack. At a ship: not one in
        stasis, no flag-8 weapon at an owner above 9, a bomb only at the planet slot, never weapon 33; at the planet
        slot not weapon 28 and not the specials 13, 32, 34..37, 39, 44, 45; weapon 28 only at an owner below 9; a
        ship in a vortex (+0x136) is never a target of weapon 37."""
        w = weapon & 0xFFFF
        if s16(flag) == 1:
            r = self.can_fire_at_missiles(w, mods)
            mw = s16(self.missiles[t].weapon)
            if self.rules.weapons[mw].kind == 4 and w == 0x21:
                r = 0
            if self.rules.weapons[mw].kind == 2:
                return 0
            return r
        W = self.rules.weapons[s16(w)]
        T = self.ships[t]
        r = 1
        if (self.in_stasis(t) or (W.flags & 8 and T.original_owner >= 8 and T.original_owner != 9) or
                (W.kind == 3 and t != 0) or w == 0x21):
            r = 0
        elif t == 0:
            if w == 0x1C:
                r = 0
            if W.kind == 5 and (w == 0xD or w == 0x20 or 0x22 <= w <= 0x25 or w == 0x27 or w in (0x2C, 0x2D)):
                r = 0
        elif w == 0x1C and T.owner >= 9:
            r = 0
        if T.vortex_turns != 0 and w == 0x25:
            return 0
        return r

    def fire_ship(self, i: int, dx: int, dy: int, t: int, x: int, y: int, flag: int) -> int:
        """0x38b5e (effects off: every arc is allowed): ship `i` fires every armed weapon slot at target `t` (a ship, or
        with `flag` 1 a missile stack). Per slot 0..7 while the target lives: the slot must hold a weapon, be switched on,
        have an arc, ammunition (a torpedo needs none), range and a legal target; an empty shot counter is reloaded from
        the slot's count; a cloaked firer (1, 4) becomes 2 / 6 and an ending cloak (3, 7) too; then shots are fired
        until the counter is empty (beams one per call and a reflected part hits the firer; missiles, torpedoes and
        fighters launch and clear the counter; a bomb run clears it; a special weapon fires once, the stasis hold
        stops the slot). Returns 1 when the last slot that held a weapon fired, else 0 (None when no slot held one)."""
        s16_, I = s16, self.ships[i]
        self.extra[0x1918F4] = (2, 0)
        done = 0
        acted = None            # the original returns an unset local when no slot holds a weapon
        reflected = 0
        self.pre_weapon_specials(i, t, flag)
        ok = False
        if flag == 1 or not self.in_stasis(t):
            ok = (flag != 0 and s16(self.missiles[t].count) > 0) or (flag == 0 and self.is_dead(t) == 0)
        if ok:
            k = 0
            while k < 8 and done == 0:
                if self.is_dead(i) != 0:
                    break
                got1 = got2 = lost = 0
                if I.weapon_id[k] != 0:
                    wid = I.weapon_id[k]
                    kind = self.rules.weapons[wid].kind
                    acted = 0
                    if (self.weapon_is_on(i, k) and I.weapon_arc[k] & 0xF and
                            ((kind != 2 and I.weapon_ammo[k] != 0) or (kind == 2 and I.weapon_ammo[k] == 0)) and
                            self.weapon_in_range(k, i, t, flag) and self.target_legal(wid, I.weapon_mods[k], t, flag)):
                        if I.weapon_shots[k] == 0 and I.weapon_fired[k] == 1:
                            I.weapon_fired[k] = 0
                            I.weapon_shots[k] = I.weapon_count[k]
                        if I.cloak_state == 1:
                            I.cloak_state = 2
                        elif I.cloak_state == 4:
                            I.cloak_state = 6
                        more = 1
                        while done == 0 and I.weapon_shots[k] != 0 and more == 1:
                            if self.is_dead(i) != 0:
                                break
                            if kind == 0:
                                fl, hit_total, o2, reflected = self.beam_weapon(i, t, wid, I.weapon_mods[k], flag)
                                if s16(reflected) > 0:
                                    fac = self.facing_shield(self.bearing(i, t))
                                    res = self.ship_damage(i, reflected, fac, 0, self.rules.weapons[wid].flags, 0, 0, 0)
                                    reflected = s16(res[1])
                                    got1 = s16(got1 + reflected)
                                    lost = s16(lost + res[2])
                                got2 = s16(got2 + hit_total)
                                I.weapon_shots[k] = I.weapon_shots[k] - 1
                            elif kind in (1, 2, 4):
                                self.fire_missile(i, t, k, flag)
                                if kind == 2:
                                    I.weapon_ammo[k] = self.rules.weapons[I.weapon_id[k]].reload
                                else:
                                    I.weapon_ammo[k] = I.weapon_ammo[k] - 1
                                I.weapon_shots[k] = 0
                            elif kind == 3:
                                got2 = s16(self.fire_bomb(i, t, k))
                                I.weapon_shots[k] = 0
                                I.weapon_ammo[k] = I.weapon_ammo[k] - 1
                            elif kind == 5:
                                self.special_weapon(i, dx, dy, t, k, flag)
                                if I.weapon_id[k] == 0x20:
                                    more = 0
                            acted = 1
                            self.extra[0x19357C] = (1, 1)
                            if I.weapon_fired[k] == 2:
                                I.weapon_fired[k] = 0
                            if flag == 0:
                                done = self.is_dead(t) & 0xFF
                            else:
                                M = self.missiles[t]
                                if s16(M.count - s16(got2)) < 1 or M.weapon == 0:
                                    done = 1
                        if I.cloak_state == 3:
                            I.cloak_state = 2
                        if I.cloak_state == 7:
                            I.cloak_state = 6
                k += 1
        dead = self.is_dead(i)
        if s16(dead) > 0:
            self.destroy_ship(i, dead)
        if done != 0 and flag == 0 and self.ships[t].removed == 0:
            self.destroy_ship(t, done)
        self.extra[0x1918F4] = (2, 0xFFFF)
        return acted

    # --- start of a ship's turn -----------------------------------------------------------------------------------
    def turn_start(self, i: int) -> None:
        """0x42b70: a ship's turn begins. Capture status is refreshed (flag +0x48 cleared, +0x49 cleared). An ordered
        retreat runs now (after a network wait when playing over a network). A departed ship gets no movement and no
        shots. Otherwise the speed and the movement points are set from the current speed, cloak state 2 becomes 3 and 6
        becomes 7, and every weapon slot gets its shots: slots of weapon 0x20 share the number of ships this ship holds
        in stasis (the held ships take shots from the slots in order; a slot with at least that many shots left keeps
        count minus the capture count), the others their count; a slot not switched off is switched on; the recharge
        special (16) lets beam slots fire again (state 2), the fast-missile special (12) missile slots, and a kind-2
        weapon (torpedo) with stored ammunition uses up one."""
        i = s16(i)
        S = self.ships[i]
        capt = s16(self.being_captured(i))
        S.flag_48 = 0
        if capt:
            self.set_capturing(i)
        S.flag_49 = 0
        if S.retreating == 1:
            if self.gget(0x1918CE) != 0 and self.gget(0x175853) != 0:
                self.net_wait(1)
            self.retreat_ship(i)
        elif S.departed == 1:
            S.moves_left = 0
            S.cloak_state = 2
            for k in range(8):
                S.weapon_shots[k] = 0
                S.weapon_fired[k] = 0
        else:
            held = sum(1 for j in range(1, self.count) if self.ships[j].stasis_by == (i & 0xFFFF))
            spd = s16(self.current_speed(i))
            S.speed = spd
            S.moves_left = spd
            if S.cloak_state == 2:
                S.cloak_state = 3
            if S.cloak_state == 6:
                S.cloak_state = 7
            for k in range(8):
                w = S.weapon_id[k]
                cnt = S.weapon_count[k]
                if w == 0x20:
                    if cnt < s16(held):
                        S.weapon_shots[k] = 0
                        held = held - cnt
                    else:
                        S.weapon_shots[k] = (cnt - capt) & 0xFF
                else:
                    S.weapon_shots[k] = cnt
                if S.weapon_state[k] != 0xFF:
                    S.weapon_state[k] = 1
                kind = self.rules.weapons[w].kind
                if self.has_special(i, SP_BEAM_RECHARGE) and kind == 0 and S.weapon_fired[k] != 1:
                    S.weapon_fired[k] = 2
                if self.has_special(i, SP_FAST_MISSILES) and kind == 1 and S.weapon_fired[k] != 1:
                    S.weapon_fired[k] = 2
                if w > 0 and kind == 2 and S.weapon_ammo[k] > 0:
                    S.weapon_ammo[k] = S.weapon_ammo[k] - 1

    # --- point defence --------------------------------------------------------------------------------------------
    def final_fire_real(self, i: int, x: int, y: int, m: int) -> None:
        """0x36c9c: ship `i` fires its point-defence weapons at the missile or fighter stack `m` at (x, y), unless the
        stack's weapon is of kind 2 or the ship cannot damage it. The slot states are saved and set to "off"; a slot
        fires when it holds a kind-0 weapon with modifier bit 4 (defence mount), when it is the sphere weapon 13 that
        passes the safety test (and had a state), or when it is weapon 0x21 (anti-missile); the sphere weapon only at a
        multiple of 20 that matches the ship's own grid cell. The loop stops when the stack is gone. All states are
        restored at the end."""
        i, m = s16(i), s16(m)
        ox, oy = self.center_offsets(i)
        if not self.will_damage(i, m):
            return
        M = self.missiles[m]
        if self.rules.weapons[s16(M.weapon)].kind == 2 or M.count <= 0:
            return
        S = self.ships[i]
        saved = []
        for k in range(8):
            saved.append(s16(S.weapon_state[k] - 256 if S.weapon_state[k] >= 128 else S.weapon_state[k]))
            S.weapon_state[k] = 0xFF
        k = 0
        while k < 8 and M.weapon > 0:
            w = S.weapon_id[k]
            sphere = w == 13
            ok = bool(self.safe_to_fire(i, sphere, w, saved[k])) and sphere and saved[k] != -1
            S.weapon_state[k] = 1
            if (self.rules.weapons[w].kind == 0 and S.weapon_mods[k] & 4) or ok or w == 0x21:
                dx, dy = s32(x - ox), s32(y - oy)
                go = True
                if w == 13:
                    go = tmod(s16(dx), 20) == 0 and tmod(s16(dy), 20) == 0 and \
                        tdiv(s16(dx), 20) == S.grid_x and tdiv(s16(dy), 20) == S.grid_y
                if go:
                    self.fire_at(i, s16(dx), s16(dy), m, M.x, M.y, 1)
            S.weapon_state[k] = 0xFF
            k += 1
        for k in range(8):
            S.weapon_state[k] = saved[k] & 0xFF

    def max_defence_range(self, i: int) -> int:
        """0x37173: the range a ship's defensive fire should keep: 24 while it has a kind-0 weapon slot without
        modifier bits 2 or 4 that has shots left (else -1), lowered to the (time an enemy needs to reach its cell minus
        the enemy's current speed), at least 1, over the enemies that are present (other owner, not departed or
        removed)."""
        S = self.ships[i]
        best = -1
        for k in range(8):
            w = s16(S.weapon_id[k])
            if w > 0 and self.rules.weapons[w].kind == 0 and not S.weapon_mods[k] & 2 and not S.weapon_mods[k] & 4 \
                    and S.weapon_shots[k] > 0:
                best = 24
        if best > 0:
            j = 1
            while j < self.count:
                J = self.ships[j]
                if S.owner != J.owner and J.departed == 0 and J.removed == 0:
                    d = s32(self.chase_time(j, S.grid_x, S.grid_y) - self.current_speed(j))
                    if s16(d) <= 0:
                        d = 1
                    if s16(d) < s16(best):
                        best = d
                j += 1
        return best

    def overwatch(self, mover: int, x1: int, y1: int, x2: int, y2: int) -> None:
        """0x36ed1: ship `mover` moves from (x1, y1) to (x2, y2); every enemy ship with defensive fire range fires at
        it once, with chance (9 - range at the start) x 100 / (9 - (defence range + 2) / 3) per cent, when the mover
        starts within 8 and does not come closer than at the end. Weapons it uses: the kind-0 slots without modifier
        bits 2 or 4 that would do damage at that range. Afterwards the shooter's defence range is recomputed."""
        mover = s16(mover)
        if self.ships[mover].cloak_state == 4:
            return
        si = 0
        while si < self.count:
            if self.is_dead(mover):
                return
            S, Mv = self.ships[si], self.ships[mover]
            if S.owner != Mv.owner and self.functional(si) and S.cloak_state != 1 and S.cloak_state != 4 \
                    and S.defence_range > 0:
                ox, oy = self.center_offsets(mover)
                d1 = s16(self.range_to_xy(si, s16(x1 + ox), s16(y1 + oy)))
                d2 = s16(self.range_to_xy(si, s16(x2 + ox), s16(y2 + oy)))
                d1 = max(d1, 1)
                if d1 < 9 and d1 <= d2:
                    k = tdiv(S.defence_range + 2, 3)
                    chance = s16(tdiv((9 - d1) * 100, 9 - k))
                    if self.rnd(100) <= chance:
                        saved = []
                        for k2 in range(8):
                            st = S.weapon_state[k2]
                            saved.append(st)
                            w = S.weapon_id[k2]
                            if self.rules.weapons[w].kind == 0 and st != 0xFF and not S.weapon_mods[k2] & 2 \
                                    and not S.weapon_mods[k2] & 4:
                                S.weapon_state[k2] = 1 if s16(self.expected_damage(si, k2, mover, 0, d1)) > 0 else 0xFF
                            else:
                                S.weapon_state[k2] = 0xFF
                        self.fire_at(si, S.grid_x * 20, S.grid_y * 20, mover, x1, y1, 0)
                        S.defence_range = self.max_defence_range(si)
                        for k2 in range(8):
                            S.weapon_state[k2] = saved[k2]
            si += 1

    # --- planet slot ----------------------------------------------------------------------------------------------
    def gset(self, addr: int, size: int, v: int) -> None:
        self.extra[addr] = (size, v & ((1 << (8 * size)) - 1))

    def gget(self, addr: int) -> int:
        """Value of a remembered global of the planet slot."""
        return self.extra[addr][1]

    def planet_damage_real(self, dmg: int, mods: int, wflags: int) -> tuple[int, int]:
        """0x3a3c3: a hit on the planet slot (slot 0). Returns (damage stored back, flags: 1 = the planet's shield
        absorbed or stopped part of it). The slot's fields are reused: shield facings 0 and 1 hold the colony's
        shield and defence barrier, the structure field is a running total of colony damage points.
        Weapon flag 0x80 (biological, rolls against a chance): halved / quartered by two player byte values of the
        defender, hits with probability = the chance (1 point, a colony record is built and handed to the colony).
        Otherwise: special 7 quarters the hit and takes 1 more; with defences standing the hit is reduced by the
        barrier, else by the shield; weapon flag 8 stops damage to the structure, flag 0x20 doubles it. Structure
        damage adds up; above (armour bonus + 100) points whole units destroy defences. A colony hit counts up a
        total and reports to the colony at more than 100."""
        P = self.ships[0]
        di = s16(self.armour_bonus[self.best_armour(P.owner)] + 100)
        si = bx = flag = 0
        rec = bytearray(0x49)
        d = s16(dmg)
        att, col = self.attacker_player & 0xFF, self.colony_slot & 0xFF
        if wflags & 0x80:
            self.gset(0x1918E2, 2, 1)
            rec[5] = 1
            self.gset(0x191B5F, 1, 1)
            if P.shield_type == 0x17:
                return 0, 0
            pb = self.player_buf
            base = s16(self.defender_player) * PLAYER_REC
            if pb[base + 0x182] == 3:
                d = tdiv(d, 2)
            elif pb[base + 0x1D8] == 3:
                d = tdiv(d, 4)
            if self.rnd(100) > d:
                return 0, 0
            rec[2] = 0
            rec[3:5] = b"\0\0"
            self.gset(0x191B5F, 1, 1)
            struct.pack_into("<h", rec, 6, 1)
            self.gset(0x191B60, 2, self.gget(0x191B60) + 1)
            rec[0], rec[1] = att, col
            if self.gget(0x1918F6) != 0 and s16(self.colony_slot) != -1:
                self.bomb_hits(rec)
            return 1, 0
        if self.has_special(0, SP_DAMAGE_QUARTER) == 1:
            d = s16(tdiv(d, 4) - 1)
        bx = 0
        if s16(self.planet_defences()) > 0:
            si = s16(d - P.shield_facing[0])
            if P.shield_type > 0:
                flag = 1
        else:
            si = 0
            if P.shield_type > 0:
                flag = 1
            bx = (d - P.shield_facing[1]) & 0xFFFF
        if si > 0 and not wflags & 8:
            if wflags & 0x20:
                si = s16(si * 2)
            P.structure_damage = P.structure_damage + si
            if di < P.structure_damage:
                q = s16(tdiv(P.structure_damage, di))
                self.destroy_defences(q)
                P.structure_damage = tmod(P.structure_damage, di)
        else:
            si = 0
        if s16(bx) <= 0:
            bx = 0
        elif s16(self.colony_slot) == -1:
            pass
        elif wflags & 8:
            bx = 0
        else:
            if wflags & 0x20:
                bx = (bx * 2) & 0xFFFF
            if P.structure_max < 0x7D00:
                P.structure_max = P.structure_max + s16(bx)
            if P.structure_max > 100:
                rec[0], rec[1], rec[2] = att, col, 1
                struct.pack_into("<h", rec, 3, tdiv(P.structure_max, 100))
                self.gset(0x191B5C, 1, 1)
                if self.gget(0x1918F6) != 0:
                    self.bomb_hits(rec)
                    loss = (self.bomb_losses[0] if rec[0x2A] else self.bomb_losses[1] if rec[0x25]
                            else self.bomb_losses[2] if rec[0x26] else None)
                    if loss is not None:
                        P.shield_type = 0
                        P.shield_facing[0] = P.shield_facing[0] - loss
                        P.shield_facing[1] = P.shield_facing[1] - loss
                    P.structure_max = P.structure_max - struct.unpack_from("<i", rec, 0x45)[0] * 100
        return s16(si + bx), flag

    def planet_salvo(self, a: int, slot: int) -> int:
        """0x3a6ca: every shot of weapon slot `slot` of ship `a` against the planet slot: damage uniform between the
        weapon's minimum and maximum scaled by the owner's ordnance percent, through the planet damage step; returns the
        sum of the damage stored."""
        A = self.ships[a]
        w = A.weapon_id[slot]
        wp = self.rules.weapons[w]
        pct = s16(self.ordnance[A.owner])
        lo = tdiv(wp.dmin * pct, 100)
        span = tdiv(wp.dmax * pct, 100) - lo
        total = 0
        done = 0
        while A.weapon_shots[slot] > done:
            r = s16(self.rnd(100))
            d = tdiv(r * s16(span), 100) + lo
            res, _ = self.planet_damage_real(d, 0, wp.flags)
            done += 1
            total += (d & ~0xFFFF) | (res & 0xFFFF)       # the routine overwrites only the low word of the damage
        return s32(total)

    # --- retreat ------------------------------------------------------------------------------------------------
    def dissipator_present(self, side: int) -> int:
        """0x42a61: 1 if a present ship of another side carries special 37, which keeps this side from
        retreating."""
        r = 0
        for j in range(self.count):
            s = self.ships[j]
            if self.has_special(j, SP_NO_RETREAT) and s.departed == 0 and s.removed == 0 and \
                    s.owner != (side & 0xFFFF):
                r = 1
        return r

    def end_held_effects(self, i: int) -> None:
        """0x4588c: ship `i` leaves: ships it held in stasis are released, its vortex victims are freed and its
        slowing beams let go."""
        for j in range(self.count):
            o = self.ships[j]
            if o.stasis_by == (i & 0xFFFF):
                self.release_stasis(j)
            if o.black_hole_by == (i & 0xFFFF):
                o.vortex_turns = 0
                o.black_hole_by = 0xFF
            if o.tractor_target == (i & 0xFFFF):
                o.tractor_target = 0xFF

    def retreat_ship(self, i: int) -> None:
        """0x45964 (state part, animation off): a ship that ordered a retreat (flag 1, set in the previous turn)
        leaves at the start of its turn unless it is already dead: removed = 5, retreat flag 2, missiles aimed
        at it look for new targets, and the effects it held end."""
        if self.is_dead(i) == 0:
            s = self.ships[i]
            s.removed = 5
            s.retreating = 2
            self.retarget_missiles_at(i)
            self.end_held_effects(i)
