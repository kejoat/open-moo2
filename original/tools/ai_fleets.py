# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""The AI fleet pass of 1.31 (turn step 14, #192): the per-empire fleet planner and the monster moves.

Model of the original's step 14 (`ai_fleet_pass`, docs/re/ai-fleet-planner.md). Pure integer code in the original's
order, on the game tables of `economy.Game` (bytes in the original layout) plus the tables of the AI data pass
(`FleetData`, the original's layout too), so every byte can be compared with the routine oracle
(`oracle/check_ai_fleet*.py`). Movement orders use the verified movement model (`movement.plan_trip`,
`movement.set_destination`), strengths the verified strength model (`ai_power`).

The planner is split into parts, each in its own module (all on `Fleets`):

| part | module | routines |
|---|---|---|
| data pass tables the planner reads | `ai_fleet_data.py` | the rest of the AI data pass (turn step 5) |
| attack missions | `ai_fleet_attack.py` | attack and invasion target choice per fleet |
| colony ships | `ai_fleet_colony.py` | colonisable list, colony ship dispatch with escorts |
| defence | `ai_fleet_defence.py` | threatened stars and the defence moves |
| the rest | `ai_fleet_misc.py` | invasion plan, war declaration, transports, staging, monster moves |
"""
from __future__ import annotations

import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_power as PW  # noqa: E402
import economy as E  # noqa: E402
import movement as M  # noqa: E402

STAR_SLOTS = 72
SHIP_SLOTS = 500
PLANET_SLOTS = 360
REC_SHIP, REC_STAR, REC_PLAYER, REC_COLONY, REC_PLANET = 0x81, 0x71, 0xEA9, 0x169, 0x11
HUMAN = 100                    # personality byte +0x28 of a human empire


def s8(v: int) -> int:
    """Signed views of 8, 16 and 32 bit values."""
    v &= 0xFF
    return v - 0x100 if v & 0x80 else v


def s16(v: int) -> int:
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    v &= 0xFFFFFFFF
    return v - 0x100000000 if v & 0x80000000 else v


def u32(v: int) -> int:
    return v & 0xFFFFFFFF


# Sizes of the data pass tables, as the original allocates them (name, global of the pointer, bytes).
DATA_TABLES = (
    ("strength", 0x1A21DC, SHIP_SLOTS * 16),         # [ship][empire] u16: strength against that empire
    ("strength_neb", 0x1A21F4, 8000),                # [ship][empire] u16: the same in a nebula (no shields)
    ("bomb", 0x1A21FC, 4000),                        # [ship][level 0..3] u16: bomb strength vs a planetary shield
    ("colony_worth", 0x1A21BC, 0x1680),              # [planet][owner] u16: worth of a colonised planet to its owner
    ("star_value", 0x1A2210, 0x900),                 # [star][empire] i32
    ("star_threat", 0x1A21E0, 0x900),                # [star][empire] u32
    ("turns", 0x1A21E8, 0xA200),                     # [a][b][empire] u8: travel turns (ai_travel)
    ("stop_cache", 0x1A21B8, 0x28800),               # [a][b][empire] 4 bytes: cache of turns_with_stop
    ("ship_turns", 0x1A21B4, 36000),                 # [ship][star] u8: turns of a ship on its way to a star
    ("ship_turns2", 0x1A21C0, 72000),                # [ship][star] 2 bytes: cache of the defence planner
    ("reach", 0x1A2208, 0x2D000),                    # [star][empire][foe][turn] u32: strength that can be there
    ("at_star", 0x1A21F0, 0x2D000),                  # [star][empire][foe][turn] u32: strength there or arriving
    ("colony_info", 0x1A21EC, 0x6D6),                # [colony] 7 bytes (ai_data)
    ("info", 0x1A2204, 0x1D0),                       # [empire] 0x3A bytes (ai_data)
    ("star_info", 0x1A21F8, 0xDC8),                  # [star] 0x31 bytes (ai_data)
    ("range", 0x1A2214, 0x48),                       # [star] bit = empire, normal range (ai_data)
    ("range_ext", 0x1A2200, 0x48),                   # [star] bit = empire, extended range (ai_data)
    ("enroute", 0x1A21E4, 0x1680),                   # [star][empire][turn] u8 (ai_data)
    ("enroute_human", 0x1A21D8, 0x2D0),              # [star][turn] u8 (ai_data)
    ("visible", 0x1A220C, 0x240),                    # [star][empire] u8: a ship without stealth is there
    ("ship_list", 0x1A21D4, 1000),                   # [k] s16: the warships, sorted by owner and place
    ("fleet", 0x1A21C8, 0x490),                      # [empire][star 0..72] s16: first ship_list index there
    ("tech", 0x1A21D0, 0xA8),                        # [empire] 21 bytes (ai_tech)
    ("refit_list", 0x1A21C4, 0x5DD0),                # [empire] 0xBBA bytes: count, then (ship, gain) entries
    ("refit_gain", 0x1A21CC, 2000),                  # [ship] u32
)
G_SHIP_LIST_COUNT = 0x1A2218


@dataclass
class FleetData:
    """The data pass tables the fleet planner reads, in the original's layout (bytearrays by name)."""
    t: dict = field(default_factory=dict)
    ship_list_count: int = 0

    def __post_init__(self) -> None:
        for name, _g, size in DATA_TABLES:
            self.t.setdefault(name, bytearray(size))

    def __getitem__(self, name: str) -> bytearray:
        """A table of the AI data pass by name."""
        return self.t[name]

    # typed accessors
    def u8(self, name: str, off: int) -> int:
        return self.t[name][off]

    def u16(self, name: str, off: int) -> int:
        return struct.unpack_from("<H", self.t[name], off)[0]

    def i16(self, name: str, off: int) -> int:
        return struct.unpack_from("<h", self.t[name], off)[0]

    def u32(self, name: str, off: int) -> int:
        return struct.unpack_from("<I", self.t[name], off)[0]

    def i32(self, name: str, off: int) -> int:
        return struct.unpack_from("<i", self.t[name], off)[0]

    def w8(self, name: str, off: int, v: int) -> None:
        self.t[name][off] = v & 0xFF

    def w16(self, name: str, off: int, v: int) -> None:
        struct.pack_into("<H", self.t[name], off, v & 0xFFFF)

    def w32(self, name: str, off: int, v: int) -> None:
        struct.pack_into("<I", self.t[name], off, v & 0xFFFFFFFF)

    # the common lookups
    def strength(self, ship: int, foe: int, nebula: bool = False) -> int:
        return self.u16("strength_neb" if nebula else "strength", ship * 16 + foe * 2)

    def fleet(self, p: int, star: int) -> int:
        """First ship_list index of the empire's ships at the star, -1 when it has none."""
        return self.i16("fleet", p * 0x92 + star * 2)

    def set_fleet(self, p: int, star: int, v: int) -> None:
        self.w16("fleet", p * 0x92 + star * 2, v)

    def ship_at(self, k: int) -> int:
        """Ship in entry k of the warship list (sorted by owner and place)."""
        return self.i16("ship_list", k * 2)

    def in_range(self, star: int, p: int) -> bool:
        """Whether the star is within the empire's fuel range."""
        return bool(self.t["range"][star] >> p & 1)

    def in_range_ext(self, star: int, p: int) -> bool:
        """The same for the extended range."""
        return bool(self.t["range_ext"][star] >> p & 1)

    def reach(self, star: int, p: int, foe: int, turn: int) -> int:
        """Strength of foe that can reach the star within "turn" turns."""
        return self.u32("reach", star * 0xA00 + p * 0x140 + foe * 0x28 + turn * 4)

    def at_star(self, star: int, p: int, foe: int, turn: int) -> int:
        """Strength of foe at the star."""
        return self.u32("at_star", star * 0xA00 + p * 0x140 + foe * 0x28 + turn * 4)

    def info16(self, p: int, off: int) -> int:
        """A word of the per-empire info record."""
        return self.i16("info", p * 0x3A + off)


@dataclass
class Fleets:
    """State of one fleet pass: the game, the data pass tables, the globals the routines read, and the planner's own
    per-empire working tables (the original's globals 0x1A223C..0x1A224E)."""
    g: "E.Game"
    fd: FleetData
    pw: "PW.PowerWorld"                 # strength routines (share g's tables)
    world: "M.World" = None             # movement routines (share g's tables)
    difficulty: int = 0                 # 0x191CB0
    num_planets: int = 0                # 0x1919A2
    base_worth: bytes = b""             # 0x17B554: [empire][planet] u16 (360 per empire), the base planet worth
    worth: bytes = b""                  # 0x17B558: the same after the neighbourhood correction
    event9_running: bool = False        # event slot 9 active (the routine 0x233FA)
    stardate: int = 35000               # 0x18AFD8 (a new monster's +0x61 takes its low word)
    monster_name: bytes = b""           # the text the monster design routine 0x57D14 copies (player's data)
    # per-empire working state of the planner (set by `planner`)
    p: int = 0                          # 0x1A224C
    colonisable: list = field(default_factory=list)   # 0x1A2244 / 0x1A224E: [(planet, worth)]
    star_marks: bytearray = field(default_factory=lambda: bytearray(STAR_SLOTS * 10))   # 0x1A2240 [star][turn]
    monster_at: bytearray = field(default_factory=lambda: bytearray(STAR_SLOTS))         # 0x1A223C [star]
    effects: list = field(default_factory=list)       # calls with effects outside the tables (messages, war)

    def __post_init__(self) -> None:
        g = self.g
        if self.world is None:
            self.world = M.World(g.players.data, g.ships.data, g.stars.data, g.leaders.data, g.colonies.data,
                                 g.planets.data, g.num_ships, g.num_stars, g.num_players, g.num_colonies)
            self.world.rng = g.rng

    # ---- table helpers ----
    @property
    def rng(self):
        return self.g.rng

    def player(self, p: int, off: int) -> int:
        return self.g.players.u8(p, off)

    def ship_owner(self, i: int) -> int:
        return self.g.ships.i8(i, 0x63)

    def ship_mode(self, i: int) -> int:
        return self.g.ships.u8(i, 0x64)

    def ship_loc(self, i: int) -> int:
        return self.g.ships.i16(i, 0x65)

    def star_of_planet(self, planet: int) -> int:
        return self.g.planets.u8(planet, 2)

    def plan_trip(self, ships: list, dest: int) -> bytearray:
        """Route of a group of ships to a star."""
        return M.plan_trip(self.world, ships, dest)

    def set_destination(self, ships: list, dest: int, trip: bytes) -> None:
        """Sends ships on their way (docs/re/ai-fleet-planner.md)."""
        M.set_destination(self.world, ships, dest, trip)
        # the original's move order then calls 0xA1C0D when the list holds a colony ship or outpost ship (kind 1 / 4;
        # the movement model only records it as the effect `ship_refresh`): their target planet (+0x1C) becomes -1 and
        # +0x24 becomes 0
        sh = self.g.ships
        if any(sh.u8(i, M.S_KIND) in (1, 4) for i in ships):
            for i in ships:
                if sh.u8(i, M.S_KIND) in (1, 4):
                    sh.w16(i, 0x1C, 0xFFFF)
                    sh.w16(i, 0x24, 0)


def planner(f: Fleets, p: int) -> None:
    """0xDB47E: the fleet planner of one AI empire (the order of the original's calls)."""
    import ai_fleet_attack as FA
    import ai_fleet_colony as FC
    import ai_fleet_defence as FD
    import ai_fleet_misc as FM
    f.p = p
    FC.colonisable_planets(f)               # 0xD76B8 + library sort by worth
    f.star_marks = bytearray(STAR_SLOTS * 10)
    FM.mark_enemy_stars(f)                  # 0xDB3E5
    f.monster_at = bytearray(STAR_SLOTS)
    for i in range(f.g.num_ships - 1, -1, -1):
        owner = f.ship_owner(i)
        if owner > 7 and f.ship_mode(i) == 0:
            f.monster_at[f.ship_loc(i)] = owner & 0xFF
    FC.drop_assigned_planets(f)             # 0xD7764
    FM.invasion_plan(f)                     # 0xDB257
    FA.attack_fleets(f, 6, 2)               # 0xD97EE (kind, ...)
    FD.defence(f)                           # 0xD9F85
    FA.attack_fleets(f, 1, 2)
    FC.colony_ships(f)                      # 0xD896F
    FA.attack_fleets(f, 2, 2)
    FA.attack_fleets(f, 6, 0)
    FA.attack_fleets(f, 1, 0)
    FA.attack_fleets(f, 2, 0)
    FM.transports(f)                        # 0xDA99C
    FM.idle_fleets(f)                       # 0xDA485
    if f.fd.info16(p, 0x18) == f.fd.info16(p, 0x0A) or f.difficulty == 0:
        FM.gather_fleets(f)                 # 0xDAFD4
    f.colonisable = []


def fleet_pass(f: Fleets) -> None:
    """0xDBB29 (turn step 14): every AI empire, last first, then the monster moves."""
    import ai_fleet_misc as FM
    g = f.g
    for p in range(g.num_players - 1, -1, -1):
        if g.players.u8(p, 0x28) == HUMAN or g.players.u8(p, 0x5A0) == 0:
            continue
        if g.players.u8(p, 0x8BC) == 0 and f.event9_running:
            continue
        planner(f, p)
    FM.monster_moves(f)                     # 0xDB8D8
