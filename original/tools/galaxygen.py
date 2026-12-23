# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Model of the Master of Orion II 1.31 galaxy generator (issue #70): rebuilds the star and planet tables of a new
game from the galaxy seed, draw for draw, with our RNG model (moo2rng.py). Written from our own reading of the 1.31
EXE (docs/re/galaxy-generator.md); own names, no game data in this file.

The tables are kept as byte arrays with the save layout (star 0x71 bytes, planet 0x11 bytes, docs/re/formats/save.md)
because the original reads some fields outside their records (kept as quirks). Player data the generator needs
(star names, the label font, nebula pictures) comes from the player's own install at run time (`PlayerData.load`);
the unit tests use synthetic data.

  py -3 -I original/tools/galaxygen.py --install DIR --seed 0x11111111 [--size 1] [--age 1] [--players 5]
      [--difficulty 0] [--races RACES.json] [--json] [--trace]
"""
from __future__ import annotations

import argparse
import json
import logging
import struct
import sys
from dataclasses import dataclass, field
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from moo2rng import Moo2Rng  # noqa: E402

log = logging.getLogger('galaxygen')

MAX_STARS = 72
MAX_PLANETS = 360
STAR_REC = 0x71
PLANET_REC = 0x11

# star record fields (own names; offsets as in the save)
S_NAME, S_X, S_Y, S_SIZE, S_OWNER, S_PICTURE, S_CLASS = 0x00, 0x0F, 0x11, 0x13, 0x14, 0x15, 0x16
S_BLOCKED = 0x1F          # 9 bytes: bit j = the lane to star j passes a black hole
S_SPECIAL, S_WORMHOLE, S_VISITED = 0x28, 0x29, 0x33
S_FLAGS8, S_ORBITS, S_WORDS8, S_SAVED_SPECIAL, S_IN_NEBULA = 0x42, 0x4A, 0x54, 0x64, 0x6F
S_ARTIFACT_FLAG = 0x70    # set when an empire has a colony at a star with the artifacts special
# planet record fields
P_COLONY, P_STAR, P_ORBIT, P_KIND, P_SIZE, P_GRAVITY, P_ZONE, P_CLIMATE = 0x0, 0x2, 0x3, 0x4, 0x5, 0x6, 0x7, 0x8
P_PICTURE, P_MINERALS, P_FOOD, P_FARMS, P_SPECIAL = 0x9, 0xA, 0xB, 0xD, 0xF

BLACK_HOLE = 6
KIND_ASTEROIDS, KIND_GAS_GIANT, KIND_PLANET = 1, 2, 3
SPECIAL_WORMHOLE, SPECIAL_HERO, SPECIAL_MONSTER, SPECIAL_ARTIFACTS, SPECIAL_ORION = 1, 8, 9, 10, 11
CLIMATE_TERRAN, CLIMATE_OCEAN, CLIMATE_GAIA = 8, 5, 9

# ---- rule tables (numeric values of 1.31; rows/columns as described in docs/re/galaxy-generator.md) ----------------
# bodies around a star: row = rnd(10)-1, column = star class 0..5
BODY_COUNT = [[0, 0, 1, 2, 0, 0], [1, 1, 2, 2, 1, 0], [1, 1, 2, 2, 1, 0], [2, 1, 2, 3, 1, 0], [3, 2, 3, 3, 2, 0],
              [3, 2, 3, 4, 2, 0], [4, 3, 4, 4, 2, 0], [4, 3, 4, 5, 3, 1], [5, 4, 5, 5, 3, 1], [5, 4, 5, 5, 4, 1]]
# body kind: row = rnd(10)-1, column = orbit; 4 = asteroids or (rarely, orbit 0) a companion star
BODY_KIND = [[1, 1, 1, 1, 1], [4, 1, 1, 1, 2], [3, 2, 1, 2, 2], [3, 3, 2, 2, 2], [3, 3, 2, 2, 2],
             [3, 3, 3, 3, 2], [3, 3, 3, 3, 3], [3, 3, 3, 3, 3], [3, 3, 3, 3, 3], [3, 3, 3, 3, 3]]
# mineral class: row = rnd(10)-1, column = star class 0..5
MINERALS = [[2, 1, 1, 0, 0, 1], [2, 1, 1, 1, 0, 2], [2, 2, 1, 1, 1, 2], [2, 2, 2, 1, 1, 2], [3, 2, 2, 1, 1, 2],
            [3, 2, 2, 2, 1, 2], [3, 3, 2, 2, 2, 3], [3, 3, 3, 2, 2, 3], [4, 3, 3, 2, 2, 3], [4, 4, 4, 3, 2, 4]]
GRAVITY = [[0, 0, 0, 1, 1], [0, 0, 1, 1, 1], [0, 1, 1, 1, 2], [1, 1, 1, 2, 2], [1, 1, 2, 2, 2]]   # [minerals][size]
ZONE = [[0, 0, 0, 0, 1], [0, 0, 1, 2, 3], [0, 1, 2, 2, 3], [1, 2, 2, 2, 3], [1, 2, 3, 3, 3], [0, 0, 1, 2, 3]]  # [class][orbit]
# climate weights [climate][zone]; HOME = the table the home-world step checks, ORGANIC = organic rich galaxies
CLIMATE_HOME = [[15, 15, 10, 20], [55, 50, 15, 0], [25, 25, 10, 70], [5, 10, 10, 0], [0, 5, 10, 8], [0, 0, 10, 2],
                [0, 0, 11, 0], [0, 0, 11, 0], [0, 0, 11, 0], [0, 0, 2, 0]]
CLIMATE_NORMAL = CLIMATE_HOME   # the original reads this copy for mineral rich and average galaxies
CLIMATE_ORGANIC = [[15, 5, 5, 20], [40, 30, 8, 0], [20, 20, 8, 50], [25, 25, 13, 0], [0, 20, 13, 30], [0, 0, 13, 0],
                   [0, 0, 13, 0], [0, 0, 13, 0], [0, 0, 10, 0], [0, 0, 4, 0]]
SIZE_LIMITS = [1, 3, 7, 9, 10]          # size = first k with rnd(10) <= SIZE_LIMITS[k]
FARMS = [2, 4, 5, 7, 10]                # by size
FOOD = [0, 0, 0, 1, 1, 2, 2, 1, 2, 3]   # by climate
SPECIAL_NONE_LIMIT = 64                 # rnd(100) <= 64: no special
SPECIAL_WEIGHTS = [64, 5, 3, 2, 3, 2, 9, 4, 3, 0, 5, 0]
STAR_CLASS = [[20, 10, 5], [25, 15, 5], [10, 16, 30], [10, 16, 21], [32, 37, 30], [1, 2, 3], [2, 4, 6]]  # [class][age]
ORBIT_WEIGHTS = [[25, 20, 10], [18, 20, 22], [17, 20, 30], [15, 20, 33], [25, 20, 5]]                       # [orbit][age]
# advanced start: planet worth (rule values, see docs/re/advanced-start.md)
SIZE_POP_BASE = [5, 10, 15, 20, 25]                 # max population base by planet size
CLIMATE_POP_PERCENT = [25, 25, 25, 25, 25, 25, 40, 60, 80, 100]
MINERAL_YIELD = [1, 2, 3, 5, 8]                     # industry per worker by mineral class
CLIMATE_UPKEEP = [50, 25, 0, 25, 0, 0, 0, 0, 0, 0]  # worth is reduced by a quarter of this percentage
SPECIAL_WORTH = {4: 0x500, 5: 0xA00, 10: 0x280, 11: 0x640}
BLACK_HOLE_TEST = 24                    # side of the square tested against nebulae
# by galaxy size 0..3: star count, grid columns, rows, extent, whole-galaxy scale
GALAXY = [(20, 5, 4, 506, 400, 10), (36, 6, 6, 759, 600, 15), (54, 9, 6, 1012, 800, 20), (71, 9, 8, 1518, 1200, 30)]
PLACEMENT = {10: (50, 8), 15: (50, 8), 20: (36, 6), 30: (30, 4)}   # scale -> (min. label distance, extra y margin)
LABEL_FONT = {10: 3, 15: 2, 20: 2, 30: 1}
STAR_MARGIN = 37                        # star sprite box used for the border margins


def c_div(a: int, b: int) -> int:
    """C integer division (truncates toward zero)."""
    q = abs(a) // abs(b)
    return q if (a >= 0) == (b >= 0) else -q


def c_mod(a: int, b: int) -> int:
    return a - c_div(a, b) * b


def s16(v: int) -> int:
    """Signed 16 bit view."""
    v &= 0xFFFF
    return v - 0x10000 if v & 0x8000 else v


def s32(v: int) -> int:
    """Signed 32 bit view."""
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


def isqrt_capped(v: int) -> int:
    """Integer square root, at most 0xFFFF."""
    if v >= 0xFFFE0001:
        return 0xFFFF
    import math
    return math.isqrt(v)


def watcom_qsort(items: list, cmp, pivot_in_place: bool) -> None:
    """In-place sort with the C library's algorithm (shell sort below 16 elements, else a 3-way partition with a
    median-of-3 / ninther pivot), so that equal keys end in the same order as in the original.
    pivot_in_place: True when the element size is not a multiple of 4 (the pivot is swapped to the front)."""
    def sort(lo: int, n: int) -> None:
        """Sorts one range as the original's compiled quicksort does."""
        while n > 1:
            if n < 16:
                for gap in (3, 1):          # the first pass only sorts the chain 0, 3, 6, ...
                    for p1 in range(lo + gap, lo + n, gap):
                        p2 = p1
                        while p2 > lo and cmp(items[p2 - gap], items[p2]) > 0:
                            items[p2], items[p2 - gap] = items[p2 - gap], items[p2]
                            p2 -= gap
                return
            mid = lo + (n >> 1)
            if n > 29:
                p1, p2 = lo, lo + n - 1
                if n > 42:
                    s = n >> 3
                    p1 = med3(p1, p1 + s, p1 + 2 * s)
                    mid = med3(mid - s, mid, mid + s)
                    p2 = med3(p2 - 2 * s, p2 - s, p2)
                mid = med3(p1, mid, p2)
            if pivot_in_place:
                items[lo], items[mid] = items[mid], items[lo]
                pv = lambda: items[lo]   # noqa: E731
            else:
                v = items[mid]
                pv = lambda: v           # noqa: E731
            pa = pb = lo
            pc = pd = lo + n - 1
            while True:
                while pb <= pc:
                    c = cmp(items[pb], pv())
                    if c > 0:
                        break
                    if c == 0:
                        items[pa], items[pb] = items[pb], items[pa]
                        pa += 1
                    pb += 1
                while pb <= pc:
                    c = cmp(items[pc], pv())
                    if c < 0:
                        break
                    if c == 0:
                        items[pc], items[pd] = items[pd], items[pc]
                        pd -= 1
                    pc -= 1
                if pb > pc:
                    break
                items[pb], items[pc] = items[pc], items[pb]
                pb += 1
                pc -= 1
            pn = lo + n
            s = min(pa - lo, pb - pa)
            vecswap(lo, pb - s, s)
            s = min(pd - pc, pn - pd - 1)
            vecswap(pb, pn - s, s)
            r, s = pb - pa, pd - pc
            if r > 1:
                sort(lo, r)
            lo, n = pn - s, s

    def med3(a: int, b: int, c: int) -> int:
        if cmp(items[a], items[b]) > 0:
            if cmp(items[a], items[c]) <= 0:
                return a
            return b if cmp(items[b], items[c]) > 0 else c
        if cmp(items[a], items[c]) >= 0:
            return a
        return c if cmp(items[b], items[c]) > 0 else b

    def vecswap(a: int, b: int, k: int) -> None:
        for i in range(k):
            items[a + i], items[b + i] = items[b + i], items[a + i]

    sort(0, len(items))


@dataclass
class PlayerData:
    """What the generator reads from the player's own data files."""
    star_names: list            # 829 names (bytes, no NUL); STARNAME.LBX entry 1
    font_widths: dict           # font -> (256 advance widths, horizontal spacing); FONTS.LBX entry 0
    nebula_first_size: tuple    # (w, h) of the first nebula picture (STARBG.LBX entry 6)
    nebula_masks: list          # 12 raw entries (STARBG.LBX 9 + 4k): bytes as loaded

    @staticmethod
    def load(install: Path) -> 'PlayerData':
        """Reads from the player's install what the generator needs."""
        import lbx

        def entries(name: str) -> list:
            p = next((q for q in Path(install).iterdir() if q.name.upper() == name), None)
            if p is None:
                raise FileNotFoundError(f'{name} not found in {install}')
            return lbx.parse_lbx(p.read_bytes(), name).entries
        names_entry = entries('STARNAME.LBX')[1]
        count, size = struct.unpack_from('<HH', names_entry, 0)
        names = [names_entry[4 + k * size:4 + (k + 1) * size].split(b'\0')[0] for k in range(count)]
        font = entries('FONTS.LBX')[0]
        widths = {}
        for f in range(6):
            hsp = struct.unpack_from('<h', font, 0x40 + 1340 + 2 * f)[0]
            widths[f] = (list(font[0x40 + 1372 + 256 * f:0x40 + 1372 + 256 * (f + 1)]), hsp)
        bg = entries('STARBG.LBX')
        first = struct.unpack_from('<HH', bg[6], 0)
        masks = [bytes(bg[9 + 4 * k]) for k in range(12)]
        return PlayerData(names, widths, first, masks)

    def text_width(self, font: int, text: bytes) -> int:
        """Width of a text in a font of the game, in pixels."""
        w, hsp = self.font_widths[font]
        total = 0
        for c in text:
            if c in (0, 0x15):
                break
            if c >= 32:
                total += w[c] + hsp
        return total


@dataclass
class Race:
    """Home-world traits of one player (player record fields, see galaxy-generator.md)."""
    race: int = 0               # index of the race picture/home name (+0x25)
    low_g: bool = False         # +0x8a9
    high_g: bool = False        # +0x8aa
    water_dweller: bool = False       # +0x8ab
    large_home: bool = False    # +0x8ad
    minerals: int = 0           # +0x8ae: -1 poor, 0 abundant, 1 rich
    artifacts: bool = False     # +0x8af
    no_food: bool = False       # +0x8b1
    # fields the advanced start's colony step reads (planet worth to the empire)
    growth: int = 0             # +0x8a0 (byte: 0, 0x32, 100 or 0xCE)
    underground: bool = False  # +0x8ac
    poor_food: bool = False     # +0x8b0
    pollution_proof: bool = False      # +0x8b6
    tech_pop5: bool = False     # technology state 3 at +0x11a
    tech_food: bool = False     # technology state 3 at +0x134
    tech_grav: bool = False     # technology state 3 at +0x19a


class AdvEmpire:
    """One empire's working data of the advanced start's colony step (see docs/re/advanced-start.md)."""

    def __init__(self) -> None:
        self.stars_used = self.count = self.selected = self.far = 0
        self.listed = [0] * MAX_PLANETS
        self.star_id = [-1] * MAX_STARS
        self.star_dist = [9999] * MAX_STARS
        # listed planets: [own-star flag, neighbourhood part, worth, planet, taken mark]
        self.recs = [[0, 0, 0, -1, 0] for _ in range(MAX_PLANETS)]


@dataclass
class Settings:
    """The choices of the new game screen."""
    seed: int
    size: int = 1               # 0 small .. 3 huge
    age: int = 1                # 0 mineral rich, 1 average, 2 organic rich
    players: int = 5
    difficulty: int = 0
    races: list = field(default_factory=list)   # Race per player (default: plain traits)
    leaders: list = field(default_factory=list)  # state byte (+0x39) of the 67 leaders before the step; -1 = free
    tech: int = 1               # start option: 0 pre-warp, 1 average, 2 advanced (extra colonies)


class Generator:
    """One generator run: the settings, the random state and the tables being built."""
    def __init__(self, settings: Settings, data: PlayerData, trace: bool = False) -> None:
        self.cfg = settings
        self.data = data
        self.rng = Moo2Rng(settings.seed)
        self.trace = [] if trace else None
        self.tag = ''
        self.races = list(settings.races) or [Race() for _ in range(settings.players)]
        n, self.cols, self.rows, self.ext_x, self.ext_y, self.scale = GALAXY[settings.size]
        self.star_total = n
        self.stars = bytearray(MAX_STARS * STAR_REC)
        self.planets = bytearray(MAX_PLANETS * PLANET_REC)
        self.bodies_used = 0
        self.nebulae: list[tuple[int, int, int]] = []
        self.name_order: list[int] = []
        self.colonies: list[tuple[int, int]] = []       # (owner, planet) in creation order
        self.home_list: list[int] = []
        self.home_planets: list[int] = [-1] * settings.players
        self.food_worlds = [-1] * 8
        self.passes = 0
        self.companion = 0
        self.make_food = False
        self.wormhole_count = 0
        self.hero_count = 0
        self.monster_count = 0
        self.specials_made = [0] * 12
        self.monster_stars: list[int] = []
        self.leader_state = list(settings.leaders) or [-1] * 67
        self.marooned: dict[int, int] = {}              # leader -> star

    # ---- random numbers --------------------------------------------------------------------------------------------
    def rnd(self, n: int) -> int:
        r = self.rng.rnd(n)
        if self.trace is not None:
            self.trace.append((n, self.tag, self.rng.state))
        return r

    def weighted(self, weights: list) -> int:
        """Weighted choice: rnd(sum), first index whose weight is >= the remaining value; -1 if the sum is 0."""
        total = sum(weights)
        if total == 0:
            return -1
        r = self.rnd(total)
        i = 0
        while weights[i] < r:
            r -= weights[i]
            i += 1
        return i

    # ---- record access ---------------------------------------------------------------------------------------------
    def sget(self, s: int, off: int, signed: bool = False) -> int:
        v = self.stars[s * STAR_REC + off]
        return v - 256 if signed and v > 127 else v

    def sset(self, s: int, off: int, v: int) -> None:
        self.stars[s * STAR_REC + off] = v & 0xFF

    def sw(self, s: int, off: int) -> int:
        return struct.unpack_from('<h', self.stars, s * STAR_REC + off)[0]

    def sws(self, s: int, off: int, v: int) -> None:
        struct.pack_into('<H', self.stars, s * STAR_REC + off, v & 0xFFFF)

    def orbit(self, s: int, o: int) -> int:
        return self.sw(s, S_ORBITS + 2 * o)

    def set_orbit(self, s: int, o: int, p: int) -> None:
        self.sws(s, S_ORBITS + 2 * o, p)

    def pget(self, p: int, off: int) -> int:
        return self.planets[p * PLANET_REC + off]

    def pset(self, p: int, off: int, v: int) -> None:
        self.planets[p * PLANET_REC + off] = v & 0xFF

    def cls(self, s: int) -> int:
        return self.sget(s, S_CLASS)

    def x(self, s: int) -> int:
        return self.sw(s, S_X)

    def y(self, s: int) -> int:
        return self.sw(s, S_Y)

    def px(self, v: int) -> int:
        """Galaxy units to map pixels at the whole-galaxy scale."""
        return c_div(v * 10, self.scale)

    def gx(self, v: int) -> int:
        """Map pixels to galaxy units."""
        return c_div(s16(v) * self.scale, 10)

    def parsecs(self, a: int, b: int) -> int:
        return self.parsecs_xy(self.x(a), self.y(a), self.x(b), self.y(b))

    @staticmethod
    def parsecs_xy(x1: int, y1: int, x2: int, y2: int) -> int:
        """Distance of two map points in parsecs."""
        d2 = (x1 - x2) ** 2 + (y1 - y2) ** 2
        q = isqrt_capped(d2 // 900)
        while q * q * 900 < d2:
            q += 1
        return q

    def dist2(self, a: int, b: int) -> int:
        return (self.x(a) - self.x(b)) ** 2 + (self.y(a) - self.y(b)) ** 2

    # ---- whole run -------------------------------------------------------------------------------------------------
    def run(self) -> 'Generator':
        """New game from the galaxy seed up to the wormholes (the order of docs/re/galaxy-generator.md)."""
        self.rng.seed(self.cfg.seed)
        first = True
        while True:
            self.universe(first)
            first = False
            if self.home_worlds():
                break
        self.limit_planets(250)
        self.mark_black_holes_visited()
        if self.cfg.tech == 2:
            self.advanced_colonies()
        self.place_monsters()
        self.monsters_into_ships()
        self.wormholes()
        self.maroon_heroes()
        self.block_lanes(45)
        self.nebula_flags()
        self.settle_colony_stars()
        for s in range(self.star_total):           # at the home star name prompt only the first player's home keeps
            self.sset(s, S_OWNER, 0xFF)         # its mark (observed; set by code after the generator)
        if self.home_planets[0] > -1:
            self.sset(self.pget(self.home_planets[0], P_STAR), S_OWNER, 0)
        self.rng.seed(self.cfg.seed)
        return self

    # ---- universe --------------------------------------------------------------------------------------------------
    def universe(self, first: bool) -> None:
        self.passes = 0
        while True:
            self.passes += 1
            self.tag = 'names'
            self.shuffle_names()
            if first:
                self.rng.seed(self.cfg.seed)
                first = False
            self.tag = 'nebulae'
            self.nebula_count()
            if self.nebulae:
                self.place_nebulae()
            self.reset_tables()
            if self.place_stars(color=True, names=True):
                continue                       # placement failed: start over (names are shuffled again)
            for i in range(self.star_total):
                self.star_contents(i)
            while True:
                if self.nebulae:
                    self.fix_black_holes()
                self.block_lanes(45)
                if self.connected():
                    break
                self.place_stars(color=False, names=False)
            return

    def reset_tables(self) -> None:
        """Empties the body and planet tables."""
        self.bodies_used = 0
        self.planets[:] = bytes(len(self.planets))
        self.stars[:] = bytes(len(self.stars))
        self.wormhole_count = self.hero_count = 0
        self.specials_made = [0] * 12
        self.monster_count = 0

    def shuffle_names(self) -> None:
        """Draws the order of the star names."""
        n = len(self.data.star_names)
        order = list(range(n))
        for _ in range(n):
            a, b = self.rnd(n) - 1, self.rnd(n) - 1
            if a != b:
                order[a], order[b] = order[b], order[a]
        self.name_order = order

    def nebula_count(self) -> None:
        """Draws how many nebulae the map gets."""
        size = self.cfg.size
        n = self.rnd(2) - 1 if size == 0 else self.rnd(2) if size == 1 else self.rnd(3) if size == 2 else \
            self.rnd(3) + 1 if size == 3 else 0
        self.nebulae = [(0, 0, 0)] * n

    def place_nebulae(self) -> None:
        """Places the nebulae."""
        count = len(self.nebulae)
        kinds = [self.rnd(12) - 1 for _ in range(count)]
        w0, h0 = self.data.nebula_first_size
        margin = 20
        dx_min = margin + self.px(165)
        dy_min = margin + self.px(130)
        y_end = 400 - self.px(130)
        x_end = 506 - self.px(165)
        attempt = 0
        while True:
            attempt += 1
            if attempt > 100:
                self.nebulae = self.nebulae[:1]
                return
            nx, ny = self.rnd(506 - w0), self.rnd(400 - h0)
            self.nebulae[0] = (self.gx(nx), self.gx(ny), kinds[0])
            if count <= 1:
                return
            min_d2 = (dx_min + margin) ** 2 + (dy_min + margin) ** 2
            points = self.far_points(nx, ny, 10, 10, x_end, y_end, min_d2, 30000)
            if count > len(points):
                margin -= 10
                continue
            chosen = [(nx, ny)]
            for p in points:
                if len(chosen) >= 10000:
                    break
                if all(p == q or (p[0] - q[0]) ** 2 + (p[1] - q[1]) ** 2 >= min_d2 for q in chosen):
                    chosen.append(p)
            if count > len(chosen):
                if attempt % 20 == 0:
                    margin -= 10
                continue
            weights = [1] * len(chosen)
            for s in range(count):
                k = self.weighted(weights)
                self.nebulae[s] = (self.gx(chosen[k][0]), self.gx(chosen[k][1]), kinds[s])
                weights[k] = 0
            return

    def shuffle_list(self, values: list) -> None:
        """Shuffles a list with the original's sequence of draws."""
        n = len(values)
        for _ in range(n * 3 // 2):
            a, b = self.rnd(n) - 1, self.rnd(n) - 1
            if a != b:
                values[a], values[b] = values[b], values[a]

    def far_points(self, px: int, py: int, x0: int, y0: int, x1: int, y1: int, min_d2: int, cap: int) -> list:
        """Random points of a rectangle that keep a minimum distance."""
        xs = [-1] * 640
        ys = [-1] * 480
        for v in range(x0, x1):
            xs[v] = v
        for v in range(y0, y1):
            ys[v] = v
        self.shuffle_list(xs)
        self.shuffle_list(ys)
        out = []
        for xv in xs:
            if xv < 0:
                continue
            for yv in ys:
                if yv >= 0 and (px - xv) ** 2 + (py - yv) ** 2 >= min_d2:
                    out.append((xv, yv))
                    if len(out) >= cap:
                        return out
        return out

    def star_class(self) -> int:
        return self.weighted([STAR_CLASS[k][self.cfg.age] for k in range(7)])

    def place_stars(self, color: bool, names: bool) -> bool:
        """Positions (and on the first pass classes and names) of all stars; True = failed, start over."""
        cell_w, cell_h = self.ext_x // self.cols, self.ext_y // self.rows
        max_px, max_py = self.px(self.ext_x), self.px(self.ext_y)
        min_dist, margin = PLACEMENT[self.scale]
        font = LABEL_FONT[self.scale]
        for i in range(self.star_total):
            self.tag = f'star {i} xy'
            xbase = (i % self.cols) * cell_w
            ybase = (cell_h * i) // self.cols
            if color:
                self.sset(i, S_CLASS, self.star_class())
            if names:
                name = self.data.star_names[self.name_order[i]]
                base = i * STAR_REC
                self.stars[base:base + len(name) + 1] = name + b'\0'
                label = b'(' + name + b')' + (b'w' if len(name) < 7 else b'')
                width = self.data.text_width(font, label)
                if self.passes >= 3:
                    width = 32 + self.rnd(8) + self.rnd(8) + self.rnd(8)
            else:
                width = 32 + self.rnd(8) + self.rnd(8) + self.rnd(8)
            width = s16(width)
            tries = 0
            while True:
                while True:
                    xv = c_mod(s16(xbase + self.rnd(cell_w * 2)), self.ext_x)
                    px = self.px(xv)
                    if 24 <= px <= max_px - STAR_MARGIN // 2:
                        break
                self.sws(i, S_X, xv)
                while True:
                    yv = c_mod(s16(ybase + self.rnd(cell_h * 2)), self.ext_y)
                    py = self.px(yv)
                    if 22 <= py <= max_py - (margin + STAR_MARGIN // 2):
                        break
                self.sws(i, S_Y, yv)
                if not self.position_bad(i, width, min_dist, px):
                    break
                tries += 1
                if tries > 150:
                    tries = 0
                    while True:
                        fx, fy = self.rnd(393) + 20, self.rnd(341) + 20
                        self.sws(i, S_X, self.gx(fx))
                        self.sws(i, S_Y, self.gx(fy))
                        if not self.position_bad(i, width, min_dist, fx):
                            break
                        tries += 1
                        if tries > 150:
                            return True
                    break
        return False

    def position_bad(self, i: int, width: int, min_dist: int, px_i: int) -> bool:
        """Whether a star's position is too close to others or off the map."""
        xi, yi = self.px(self.x(i)), self.px(self.y(i))
        max_px = self.px(self.ext_x)
        for j in range(i):
            dx = self.px(self.x(j)) - xi
            dy = self.px(self.y(j)) - yi
            if self.cls(j) == BLACK_HOLE or self.cls(i) == BLACK_HOLE:
                if self.parsecs(i, j) < 5:
                    return True
                continue
            near = dx * dx + dy * dy <= 800
            label = abs(dy) < min_dist and abs(dx) < width
            row = abs(dy) < 15 and abs(dx) < self.px(60)
            edge = c_div(width * 2, 3) + px_i > max_px
            if near or label or row or edge:
                return True
        return False

    def star_contents(self, i: int) -> None:
        """Draws the bodies and the special of one star."""
        self.tag = f'star {i}'
        for k in range(8):
            self.sws(i, S_WORDS8 + 2 * k, 0xFFFF)
        for k in range(8):
            self.sset(i, S_FLAGS8 + k, 0xFF)
        self.sset(i, S_WORMHOLE, 0xFF)
        self.sset(i, S_OWNER, 0xFF)
        r = self.rnd(10) - 1
        self.sset(i, S_SIZE, 0 if r < 3 else 1 if r < 7 else 2)
        self.sset(i, S_PICTURE, self.rnd(3) - 1)
        for o in range(5):
            self.set_orbit(i, o, -1)
        self.companion = 0
        bodies = 0
        if self.cls(i) < BLACK_HOLE:
            bodies = self.body_count(i)
            for _ in range(bodies):
                self.add_body(i)
        if self.cls(i) != BLACK_HOLE and bodies > 0 and i > 0:
            self.star_special(i)
        self.sset(i, S_WORMHOLE, 0xFF)

    def body_count(self, s: int) -> int:
        """Draws how many bodies a star has."""
        r = self.rnd(10) - 1
        return BODY_COUNT[r][self.cls(s)] if self.cls(s) < 6 else 0

    def free_orbit(self, s: int) -> int:
        """Draws a free orbit, weighted by the galaxy's age."""
        weights = [ORBIT_WEIGHTS[o][self.cfg.age] for o in range(5)]
        while True:
            o = self.weighted(weights)
            if self.orbit(s, o) == -1:
                return o

    def body_kind(self, s: int, o: int) -> int:
        """Draws the kind of a body."""
        while True:
            r = self.rnd(10) - 1
            kind = BODY_KIND[r][o]
            if kind == 4:
                a = self.rnd(100)
                if r == 1 and a < 11 and o == 0:
                    self.companion = 1
                    kind = 5 if self.cls(s) == 0 else self.cls(s) + 4
                else:
                    kind = KIND_ASTEROIDS
            if kind == KIND_GAS_GIANT and o == 0:
                continue
            return kind

    def add_body(self, s: int) -> None:
        """Adds one body to a star."""
        o = self.free_orbit(s)
        kind = self.body_kind(s, o)
        if kind in (1, 2, 3):
            p = self.bodies_used
            self.set_orbit(s, o, p)
            self.pset(p, P_ORBIT, o)
            self.pset(p, P_KIND, kind)
            self.fill_planet(s, p)
            self.bodies_used += 1

    def fill_planet(self, s: int, p: int) -> None:
        """Size, minerals, gravity, zone, climate, picture, farms, food of body p (the original's per-body step)."""
        self.pset(p, P_STAR, s)
        r = self.rnd(10)
        size = next((k for k in range(5) if r <= SIZE_LIMITS[k]), 0xFF)
        self.pset(p, P_SIZE, size)
        r = self.rnd(10) - 1
        minerals = MINERALS[r][self.cls(s)] if 0 <= self.cls(s) < 6 else 0xFF
        self.pset(p, P_MINERALS, minerals)
        self.pset(p, P_GRAVITY, GRAVITY[minerals][size] if minerals < 5 else 0)
        zone = self.zone(p)
        self.pset(p, P_ZONE, zone)
        self.pset(p, P_CLIMATE, self.climate(zone))
        self.pset(p, P_PICTURE, self.rnd(3) - 1)
        self.secondary(s, p)

    def zone(self, p: int) -> int:
        """The climate zone of a planet: orbit against star class."""
        o = self.pget(p, P_ORBIT)
        c = self.cls(self.pget(p, P_STAR))
        if self.companion == 1:
            o -= 2
            if o < 0:
                return 0
        return ZONE[c][o] if c < 6 else 0

    def climate(self, zone: int) -> int:
        """Draws the climate of a planet by zone and galaxy age."""
        table = CLIMATE_ORGANIC if self.cfg.age == 2 else CLIMATE_NORMAL
        weights = [table[k][zone] for k in range(10)]
        if self.make_food:
            food = [k for k in range(10) if weights[k] and FOOD[k] > 0]
            if len(food) == 1:
                return food[0]
            while True:
                c = self.weighted(weights)
                if FOOD[c]:
                    return c
        return self.weighted(weights)

    def secondary(self, s: int, p: int) -> None:
        """Farm and food values from size and climate."""
        livable = self.cls(s) < 6 or self.sget(s, S_SPECIAL) == SPECIAL_ORION
        self.pset(p, P_FARMS, FARMS[self.pget(p, P_SIZE)] if livable else 0)
        self.pset(p, P_FOOD, FOOD[self.pget(p, P_CLIMATE)] if livable else 0)
        struct.pack_into('<H', self.planets, p * PLANET_REC, 0xFFFF)

    def star_special(self, s: int) -> None:
        """Draws the special of a star."""
        special = 0
        if self.rnd(100) > SPECIAL_NONE_LIMIT:
            special = self.pick_special(s, True, 0)
        limit = 12 if self.cfg.difficulty == 4 else 8 if self.cfg.difficulty == 3 else 5
        if self.rnd(100) - 1 < limit:
            self.monster_count += 1
        self.specials_made[special] += 1

    def pick_special(self, s: int, apply: bool, excluded: int) -> int:
        """Draws a special for a star and its planets, excluding one."""
        free, big, livable = [0] * 5, [0] * 5, [0] * 5
        for o in range(5):
            p = self.orbit(s, o)
            if p > -1 and self.pget(p, P_KIND) == KIND_PLANET and self.pget(p, P_SPECIAL) == 0:
                free[o] = 1
                if self.pget(p, P_CLIMATE) in (3, 7, 4, 5, 6, 8, 9):
                    livable[o] = 1
                    if self.pget(p, P_SIZE) >= 2:
                        big[o] = 1
        weights = [0] * 12
        for k in range(1, 12):
            if (excluded >> k) & 1:
                continue
            if k == SPECIAL_HERO and self.hero_count > self.cfg.size + 2:   # the original compares with the map
                continue                                                      # zoom step (= size class here)
            if k in (6, 7) and not any(big):
                continue
            if k == SPECIAL_ARTIFACTS and not any(livable):
                continue
            if k == SPECIAL_MONSTER:
                continue                                         # weight 0 anyway
            weights[k] = SPECIAL_WEIGHTS[k]
        tries = 0
        while True:
            k = self.weighted(weights)
            done = False
            if k == SPECIAL_WORMHOLE:
                if apply and self.wormhole_count < self.cfg.size * 4 + 4:
                    self.wormhole_count += 1
                    done = True
            elif k == SPECIAL_HERO:
                self.hero_count += 1
                if apply:
                    self.sset(s, S_SPECIAL, k)
                done = True
            elif k in (2, 3, 9):
                if apply:
                    self.sset(s, S_SPECIAL, k)
                done = True
            elif k in (4, 5, 6, 7, 10):
                pool = free if k in (4, 5) else big if k in (6, 7) else livable
                o = self.weighted(pool)
                if o > -1:
                    if apply:
                        self.pset(self.orbit(s, o), P_SPECIAL, k)
                        self.sset(s, S_SPECIAL, k)
                    done = True
            tries += 1
            if not done and tries > 100:
                return 0
            if done:
                return k

    # ---- nebulae, black holes, lanes ---------------------------------------------------------------------------------
    def in_nebula(self, xv: int, yv: int) -> bool:
        for nx, ny, kind in self.nebulae:
            u = c_div(xv - nx, 3)
            v = c_div(yv - ny, 3)
            if u < 0 or v < 0:
                continue
            pic = self.data.nebula_masks[kind]
            w, h = struct.unpack_from('<HH', pic, 0)
            if u < w and v < h:
                k = 0x10 + v * w + u
                if k < len(pic) and pic[k] > 5:
                    return True
        return False

    def fix_black_holes(self) -> None:
        """Repairs the placement around black holes."""
        a, h = BLACK_HOLE_TEST, BLACK_HOLE_TEST // 2
        for s in range(self.star_total):
            if self.cls(s) != BLACK_HOLE:
                continue
            xv, yv = self.x(s), self.y(s)
            pts = [(xv, yv), (xv + a, yv), (xv, yv + a), (xv + a, yv + a), (xv + h, yv), (xv + a, yv + h),
                   (xv + h, yv + a), (xv, yv + h)]
            if any(self.in_nebula(s16(p), s16(q)) for p, q in pts):
                self.tag = f'black hole {s}'
                tries = 0
                while True:
                    self.sset(s, S_CLASS, self.star_class())
                    if tries > 200:
                        self.sset(s, S_CLASS, 4)
                    tries += 1
                    if self.cls(s) < 6:
                        break
                self.add_body(s)
                self.sset(s, S_VISITED, 0)

    def block_lanes(self, radius: int) -> None:
        """Sets for every pair of stars whether a black hole blocks the way."""
        holes = [s for s in range(self.star_total) if self.cls(s) == BLACK_HOLE]
        for s in range(self.star_total):
            base = s * STAR_REC + S_BLOCKED
            self.stars[base:base + 9] = bytes(9)
        for i in range(self.star_total):
            if self.cls(i) == BLACK_HOLE:
                continue
            for j in range(i):
                if self.cls(j) == BLACK_HOLE:
                    continue
                for b in holes:
                    if lane_near(self.x(b), self.y(b), radius, self.x(i), self.y(i), self.x(j), self.y(j)):
                        self.stars[i * STAR_REC + S_BLOCKED + (j >> 3)] |= 1 << (j & 7)
                        self.stars[j * STAR_REC + S_BLOCKED + (i >> 3)] |= 1 << (i & 7)
                        break

    def blocked(self, i: int, j: int) -> bool:
        return bool(self.stars[i * STAR_REC + S_BLOCKED + (j >> 3)] >> (j & 7) & 1)

    def connected(self) -> bool:
        """Whether every star can be reached despite the black holes."""
        self.tag = 'lanes'
        parent = [-1] * self.star_total

        def root(a: int) -> int:
            while parent[a] >= 0:
                a = parent[a]
            return a

        def union(a: int, b: int) -> None:
            ra, rb = root(a), root(b)
            while parent[a] >= 0:
                parent[a], a = ra, parent[a]
            while parent[b] >= 0:
                parent[b], b = rb, parent[b]
            if ra != rb:
                if self.rnd(2) == 1:
                    parent[ra] = rb
                else:
                    parent[rb] = ra
        for i in range(self.star_total):
            if self.cls(i) == BLACK_HOLE:
                continue
            for j in range(i + 1, self.star_total):
                if self.cls(j) == BLACK_HOLE or self.blocked(i, j):
                    continue
                if self.parsecs(i, j) <= 8:
                    union(i, j)
        roots = sum(1 for s in range(self.star_total) if self.cls(s) != BLACK_HOLE and parent[s] == -1)
        return roots == 1

    # ---- home worlds -------------------------------------------------------------------------------------------------
    def home_worlds(self) -> bool:
        self.tag = 'homes'
        players = self.cfg.players
        spacing = players + (self.cfg.size if players > 6 else 0)
        last = spacing + 4
        self.food_worlds = [-1] * 8
        while True:
            for s in range(self.star_total):
                self.sset(s, S_OWNER, 0xFF)
            dx = c_div(self.ext_x * self.scale, spacing * 10)
            dy = c_div(self.ext_y * self.scale, spacing * 10)
            min_d2 = max(dx * dx + dy * dy, 15000)
            group = self.home_group(min_d2)
            if group is not None:
                break
            spacing += 1
            if spacing > last:
                return False
        for _ in range(100):
            a, b = self.rnd(players) - 1, self.rnd(players) - 1
            if a != b:
                group[a], group[b] = group[b], group[a]
        self.home_list = group
        for k in range(players):
            self.sset(group[k], S_OWNER, k)
        self.modify_homes()
        self.orion()
        return True

    def home_group(self, min_d2: int) -> list | None:
        """Draws a group of stars far enough apart to be home stars, else None."""
        n = self.star_total
        far = [[j for j in range(n) if self.dist2(i, j) >= min_d2] for i in range(n)]
        far_sets = [set(f) for f in far]
        groups = [[] for _ in range(MAX_STARS)]
        for s in range(1, n):
            g = [s]
            for t in range(1, n):
                if s == t or t not in far_sets[s]:
                    continue
                if all(t == m or (t in far_sets[m] and self.dist2(m, t) >= min_d2) for m in g):
                    if len(g) < 20:
                        g.append(t)
                    else:                   # quirk: the 21st member is written over the member count
                        g = g[:min(t + 1, 20)]
            groups[s] = g
        chosen, k = -1, 1
        for gi in range(MAX_STARS):
            if len(groups[gi]) >= self.cfg.players and self.rnd(k) == 1:
                chosen = gi             # the divisor only grows when a group was taken (not a uniform pick)
                k += 1
        if chosen < 0:
            return None
        g = groups[chosen]
        for _ in range(4):
            a, b = self.rnd(len(g)) - 1, self.rnd(len(g)) - 1
            g[a], g[b] = g[b], g[a]
        return g[:self.cfg.players]

    def planets_of_kind3(self, s: int) -> int:
        return sum(1 for o in range(5) if self.orbit(s, o) != -1 and self.pget(self.orbit(s, o), P_KIND) == 3)

    def usable_orbit(self, s: int) -> int:
        """A random orbit of the star that can take a planet."""
        tries = 0
        while tries <= 100:
            c = self.rnd(5) - 1
            p = self.orbit(s, c)
            if p == -1:
                return c
            if -1 < p < self.bodies_used and self.pget(self.bodies_used, P_KIND) != KIND_PLANET:
                return c                 # quirk: tests the unused record after the last body
            tries += 1
        for c in range(5):
            p = self.orbit(s, c)
            if p == -1 or self.pget(p, P_KIND) != KIND_PLANET:
                return c
        return self.rnd(5) - 1

    def make_planet(self, s: int, idx: int, o: int, food: bool) -> None:
        """Creates one planet; a food planet moves the star to a warmer class."""
        if food and self.cls(s) >= 5:
            self.sset(s, S_CLASS, self.rnd(5) - 1)
        self.make_food = food
        self.planets[idx * PLANET_REC:(idx + 1) * PLANET_REC] = bytes(PLANET_REC)
        self.pset(idx, P_KIND, KIND_PLANET)
        self.pset(idx, P_ORBIT, o)
        self.fill_planet(s, idx)
        self.make_food = False
        if idx == self.bodies_used and self.orbit(s, o) >= 0:
            q = self.orbit(s, o)
            self.bodies_used -= 1
            self.planets[q * PLANET_REC:(q + 1) * PLANET_REC] = self.planets[idx * PLANET_REC:(idx + 1) * PLANET_REC]
        else:
            self.set_orbit(s, o, idx)

    def three_planets(self, s: int) -> None:
        """Makes sure a home star has three planets."""
        count = self.planets_of_kind3(s)
        if count >= 3:
            return
        while self.cls(s) >= 6:
            self.sset(s, S_CLASS, self.star_class())
        for _ in range(3 - count):
            o = self.usable_orbit(s)
            if self.orbit(s, o) == -1:
                self.make_planet(s, self.bodies_used, o, False)
                self.bodies_used += 1
            else:
                p = self.orbit(s, o)
                saved = self.bodies_used
                self.bodies_used = p
                self.pset(p, P_KIND, KIND_PLANET)
                self.pset(p, P_ORBIT, o)
                self.fill_planet(s, p)
                self.bodies_used = saved

    def home_climate(self, s: int, climate: int) -> int:
        """Gives the home planet this climate and returns its orbit."""
        bodies = []
        for o in range(5):
            p = self.orbit(s, o)
            if p > -1:
                bodies.append(p)
                if self.pget(p, P_CLIMATE) == climate:
                    self.pset(p, P_FOOD, self.food_value(s, p))
                    return p
        while True:
            zones = [g for g in range(4) if CLIMATE_HOME[climate][g] > 0]
            if any(ZONE[self.cls(s)][o] in zones for o in range(5)):
                break
            self.sset(s, S_CLASS, self.star_class())
        p = bodies[self.rnd(len(bodies)) - 1]
        self.pset(p, P_CLIMATE, climate)
        self.pset(p, P_ZONE, zones[self.rnd(len(zones)) - 1])
        self.pset(p, P_FOOD, self.food_value(s, p))
        return p

    def food_value(self, s: int, p: int) -> int:
        """Food one farmer gets there."""
        livable = self.cls(s) < 6 or self.sget(s, S_SPECIAL) == SPECIAL_ORION
        return FOOD[self.pget(p, P_CLIMATE)] if livable else 0

    def mineral_richness(self, p: int, m: int) -> None:
        """Sets the minerals and changes the star class until it allows them."""
        self.pset(p, P_MINERALS, m)
        s = self.pget(p, P_STAR)
        while not (self.cls(s) < 5 and any(MINERALS[r][self.cls(s)] == m for r in range(10))):
            self.sset(s, S_CLASS, self.star_class())
        self.pset(p, P_GRAVITY, GRAVITY[m][self.pget(p, P_SIZE)])

    def modify_homes(self) -> None:
        """Adjusts the home systems to the races' picks."""
        for s in range(self.star_total):
            owner = self.sget(s, S_OWNER, signed=True)
            if not 0 <= owner < 8:
                continue
            race = self.races[owner]
            self.tag = f'home {s}'
            self.three_planets(s)
            p = self.home_climate(s, CLIMATE_OCEAN if race.water_dweller else CLIMATE_TERRAN)
            self.sset(s, S_SPECIAL, 0)
            self.sset(s, S_WORMHOLE, 0xFF)
            for o in range(5):
                if self.orbit(s, o) > -1:
                    self.pset(self.orbit(s, o), P_SPECIAL, 0)
            self.home_planets[owner] = p
            if race.large_home:
                self.pset(p, P_SIZE, 3)
            elif self.pget(p, P_SIZE) != 2:
                self.pset(p, P_SIZE, 2)
                self.pset(p, P_FARMS, FARMS[2])
            self.pset(p, P_KIND, KIND_PLANET)
            self.pset(p, P_MINERALS, 2)
            if race.minerals > 0:
                self.mineral_richness(p, 3)
            elif race.minerals < 0:
                self.mineral_richness(p, 1)
            if race.artifacts:
                self.pset(p, P_SPECIAL, SPECIAL_ARTIFACTS)
                self.sset(s, S_SPECIAL, SPECIAL_ARTIFACTS)
            g = 0 if race.low_g else 2 if race.high_g else 1
            self.pset(p, P_GRAVITY, g)
            if self.pget(p, P_MINERALS) == 4 and not race.high_g:
                r = self.rnd(10) - 1
                self.pset(p, P_MINERALS, MINERALS[r][self.cls(s)] if self.cls(s) < 6 else 0xFF)
            self.colonies.append((owner, p))
            struct.pack_into('<H', self.planets, p * PLANET_REC, len(self.colonies) - 1)
            self.near_planet(s, 4)
            if self.sget(s, S_SPECIAL) == SPECIAL_MONSTER:
                self.sset(s, S_SPECIAL, 0)
        self.food_planets()

    def has_planet(self, s: int) -> bool:
        return self.cls(s) != BLACK_HOLE and self.planets_of_kind3(s) > 0

    def near_planet(self, home: int, max_pc: int) -> None:
        """Makes sure a star with a planet lies within max_pc parsecs of the home star."""
        n = self.star_total
        lst = [(999, 999)] * n
        for b in range(1, n):
            if b == home:
                continue
            d = self.parsecs(home, b)
            lst[b] = (d, b)
            if self.has_planet(b) and d <= max_pc:
                return
        watcom_qsort(lst, lambda a, b: 0 if a[0] == b[0] else (-1 if b[0] > a[0] else 1), False)
        k = 0
        while True:
            s = lst[k][1]
            if s not in self.home_list:
                break
            k += 1
            if k >= n:
                break
        s = s16(s)
        if not self.has_planet(s):
            self.tag = f'near planet {s}'
            self.sset(s, S_CLASS, 4)
            r = self.rnd(10) - 1
            self.sset(s, S_SIZE, 0 if r < 3 else 1 if r < 7 else 2)
            self.sset(s, S_PICTURE, self.rnd(3) - 1)
            for o in range(5):
                self.set_orbit(s, o, -1)
            for _ in range(2):
                o = self.free_orbit(s)
                self.set_orbit(s, o, self.bodies_used)
                self.pset(self.bodies_used, P_KIND, KIND_PLANET)
                self.pset(self.bodies_used, P_ORBIT, o)
                self.fill_planet(s, self.bodies_used)
                self.bodies_used += 1
        if k < n:
            while True:
                dx, dy = step_toward(self.x(s), self.y(s), self.x(home), self.y(home), 10)
                self.sws(s, S_X, self.x(s) + dx)
                self.sws(s, S_Y, self.y(s) + dy)
                if self.parsecs(home, s) <= max_pc:
                    break

    def food_planets(self) -> None:
        """Makes sure home systems have planets that give food."""
        non_food: list[int] = []        # quirk: one list for all players, never cleared between them
        for owner, home_p in self.colonies:
            if home_p <= -1 or self.races[owner].no_food:
                continue
            home = self.pget(home_p, P_STAR)
            found = False
            nearest, empty_star, near_star, result = 999, -1, -1, -1
            for s in range(1, self.star_total):
                if found:
                    break
                if s == home:
                    continue
                d = self.parsecs(home, s)
                if d < nearest:
                    nearest = d
                    if d <= 6:
                        near_star = s
                if d > 6:
                    continue
                if self.planets_of_kind3(s) == 0:
                    if self.cls(s) != BLACK_HOLE:
                        empty_star = s
                    continue
                found = any(self.orbit(s, o) > -1 and self.pget(self.orbit(s, o), P_FOOD) > 0 for o in range(5))
                if not found:
                    non_food += [self.orbit(s, o) for o in range(5) if self.orbit(s, o) > -1]
                elif result == -1:
                    result = s
            if not found:
                if empty_star > -1:
                    self.tag = f'food star {empty_star}'
                    o = self.usable_orbit(empty_star)
                    self.make_planet(empty_star, self.bodies_used, o, True)
                    self.bodies_used += 1
                    result = empty_star
                elif near_star > -1:
                    self.tag = 'food planet'
                    saved_count = self.bodies_used
                    p = non_food[self.rnd(len(non_food)) - 1]
                    special = self.pget(p, P_SPECIAL)
                    s = self.pget(p, P_STAR)
                    self.bodies_used = p
                    o = next(k for k in range(5) if self.orbit(s, k) == p)
                    self.make_planet(s, p, o, True)
                    self.pset(p, P_SPECIAL, special)
                    self.bodies_used = saved_count
                    result = s
            elif non_food and result == -1:
                result = self.pget(non_food[0], P_STAR)
            self.food_worlds[owner] = result

    # ---- Orion -------------------------------------------------------------------------------------------------------
    def is_home(self, s: int) -> bool:
        """A body of star s is the home planet of a player."""
        return any(self.orbit(s, o) > -1 and self.orbit(s, o) in self.home_planets for o in range(5))

    def orion_star(self) -> int:
        """The star nearest the middle that becomes the guarded special system."""
        cx = c_div(self.scale * 253, 10) + 21
        cy = c_div(self.scale * 200, 10) + 21
        taken = [False] * MAX_STARS
        lst = [(-1, -1)] * self.star_total
        count, radius = 0, 4
        while count < 4 and radius < 8:
            for s in range(self.star_total):
                if taken[s] or self.is_home(s) or s in self.food_worlds[:self.cfg.players]:
                    continue
                d = self.parsecs_xy(self.x(s), self.y(s), cx, cy)
                if d < radius:
                    taken[s] = True
                    if count < len(lst):
                        lst[count] = (d, s)
                    count += 1
            radius += 1
        watcom_qsort(lst, lambda a, b: a[0] - b[0], True)
        lst = [e for e in lst if e[0] > 0]
        if len(lst) > 1:
            return lst[self.rnd(len(lst)) - 1][1]
        while True:
            s = self.rnd(self.star_total) - 1
            if not self.is_home(s) and s not in self.food_worlds[:self.cfg.players]:
                return s

    def orion(self) -> None:
        """Sets up the guarded central system."""
        self.tag = 'orion'
        target = self.orion_star()
        chosen = -1
        for o in range(5):
            if self.orbit(0, o) > -1 and o > 2 and self.rnd(o - 1) == 1:
                chosen = o
        if chosen < 2:
            chosen = self.rnd(3) + 1
        p = self.orbit(0, chosen)
        if p == -1:
            p = self.bodies_used
            self.set_orbit(0, chosen, p)
            self.bodies_used += 1
        for o in range(5):
            if o != chosen and self.orbit(0, o) != -1:
                self.pset(self.orbit(0, o), P_KIND, KIND_ASTEROIDS)
        self.sset(0, S_SPECIAL, SPECIAL_ORION)
        self.stars[0:6] = b'\0' * 6          # the Orion name is written here (game text, taken from the player data)
        self.orion_name = True
        if self.cls(0) == BLACK_HOLE:
            self.sset(0, S_CLASS, self.rnd(6) - 1)
        tx, ty = self.x(target), self.y(target)
        self.sws(target, S_X, self.x(0))
        self.sws(target, S_Y, self.y(0))
        self.sws(0, S_X, tx)
        self.sws(0, S_Y, ty)
        self.planets[p * PLANET_REC:(p + 1) * PLANET_REC] = bytes(PLANET_REC)
        struct.pack_into('<H', self.planets, p * PLANET_REC, 0xFFFF)
        for off, v in ((P_KIND, 3), (P_SIZE, 4), (P_GRAVITY, 1), (P_ZONE, 2), (P_CLIMATE, CLIMATE_GAIA),
                       (P_MINERALS, 4), (P_SPECIAL, SPECIAL_ORION), (P_ORBIT, chosen)):
            self.pset(p, off, v)
        self.pset(p, P_FOOD, self.food_value(0, p))
        self.pset(p, P_FARMS, FARMS[4])

    # ---- after the home worlds ---------------------------------------------------------------------------------------
    def limit_planets(self, maximum: int) -> None:
        gas = sum(1 for s in range(self.star_total) for o in range(5)
                  if self.orbit(s, o) > -1 and self.pget(self.orbit(s, o), P_KIND) == KIND_GAS_GIANT)
        if self.bodies_used - gas < maximum:
            return
        self.tag = 'planet limit'
        homes = {self.pget(p, P_STAR) for p in self.home_planets if p > -1}
        copy = bytearray(self.planets)
        table = len(self.stars)
        old = self.bodies_used
        while self.bodies_used - gas >= maximum:
            idx = self.rnd(self.bodies_used) - 1
            rec = idx * PLANET_REC
            if struct.unpack_from('<h', copy, rec)[0] == -2:
                continue
            star = copy[rec + P_STAR]
            if star in homes:
                continue
            # quirk: the body index is used as an orbit slot of its star; beyond the star table the original reads
            # whatever follows it in memory (taken as empty here, hypothesis)
            off = star * STAR_REC + S_ORBITS + 2 * idx
            o = struct.unpack_from('<h', self.stars, off)[0] if off + 2 <= table else -1
            if o <= -1 or copy[o * PLANET_REC + P_KIND] == KIND_GAS_GIANT:
                continue
            self.bodies_used -= 1
            struct.pack_into('<h', copy, rec, -2)
        for s in range(self.star_total):
            for k in range(5):
                self.set_orbit(s, k, -1)
        new = 0
        for b in range(old):
            rec = b * PLANET_REC
            if struct.unpack_from('<h', copy, rec)[0] == -2:
                continue
            if b in self.home_planets:
                self.home_planets[self.home_planets.index(b)] = new
            self.planets[new * PLANET_REC:(new + 1) * PLANET_REC] = copy[rec:rec + PLANET_REC]
            self.set_orbit(copy[rec + P_STAR], copy[rec + P_ORBIT], new)
            new += 1

    def mark_black_holes_visited(self) -> None:
        """Marks the black holes as known."""
        for s in range(self.star_total):
            if self.cls(s) == BLACK_HOLE:
                self.sset(s, S_VISITED, 0xFF)

    def place_monsters(self) -> None:
        """Puts guards on stars with something worth guarding (at most 20)."""
        self.tag = 'monsters'
        n = min(self.monster_count, 20)
        if n <= 0:
            return
        far = self.px(self.ext_x) ** 2 + self.px(self.ext_y) ** 2
        free = [0] * self.star_total
        for s in range(self.star_total):
            if self.sget(s, S_SPECIAL) == SPECIAL_ORION or s in self.food_worlds[:self.cfg.players]:
                continue
            if self.is_home(s) or self.colonized(s) or self.empty(s) or self.cls(s) == BLACK_HOLE:
                continue
            free[s] = 1
        placed: list[int] = []
        for _ in range(n):
            min_d = far // max(2 * len(placed), 1) if len(placed) * 2 >= 2 else far
            chosen, tries = -1, 0
            while True:
                s = self.weighted(free)
                if all(self.dist2(s, q) >= min_d for q in placed):
                    chosen = s
                    break
                tries += 1
                if tries > 250:
                    break
            if chosen == -1:
                return
            self.sset(chosen, S_SAVED_SPECIAL, self.sget(chosen, S_SPECIAL))
            self.sset(chosen, S_SPECIAL, SPECIAL_MONSTER)
            free[chosen] = 0
            placed.append(chosen)
        self.monster_stars = placed

    # ---- advanced start: extra colonies for every empire (docs/re/advanced-start.md) ---------------------------------
    def planet_worth(self, pl: int, player: int) -> int:
        """Worth of a free planet to an empire (own port of the AI's free planet worth, ai_worth.uncolonized_worth,
        reading the race traits and three technologies of the empire); the low 16 bits are what the step stores."""
        r = self.races[player]
        if self.pget(pl, P_KIND) != KIND_PLANET:
            return 0
        size, ptype = self.pget(pl, P_SIZE), self.pget(pl, P_CLIMATE)
        pt = {4: 8, 6: 8, 5: 9, 8: 9}.get(ptype, ptype) if r.water_dweller else ptype
        pct = min(CLIMATE_POP_PERCENT[pt] + 25 * r.pollution_proof, 100)
        room = c_div(pct * SIZE_POP_BASE[size] + 50, 100)
        sub = (size + 1) * 2 if r.underground else 0
        if r.underground:
            room += sub
        room = s16(room) + (5 if r.tech_pop5 else 0)
        pops = s16(sub + (5 if r.tech_pop5 else 0) + s16(room))
        food = self.pget(pl, P_FOOD)
        if food == 0 and r.tech_food:
            food = 1
        mpm = MINERAL_YIELD[self.pget(pl, P_MINERALS)]
        third = s16(c_div((mpm + 1) * pops, 3))
        w = 0
        if r.growth == 0:
            w = mpm * 0x4B + third * 2
        elif r.growth == 0x32:
            w = mpm * 0x46 + third * 3
        elif r.growth == 100:
            w = mpm * 0x41 + (third << 2)
        elif r.growth == 0xCE:
            w = mpm * 0x50 + third
        if not r.no_food:
            w += food * (0x4B if r.poor_food else 0x96)
        w += SPECIAL_WORTH.get(self.pget(pl, P_SPECIAL), 0)
        w = c_div(s32((mpm + 7) * w * pops), 10)
        wet = ptype in (5, 6)
        if not wet or not r.water_dweller:
            w = c_div((100 - (CLIMATE_UPKEEP[ptype] >> 2)) * w, 100)
            if wet:
                w = c_div(w * 3, 4)
        g = self.pget(pl, P_GRAVITY)
        mult = div = None
        if g == 0:
            if not r.low_g:
                mult, div = int(r.tech_grav) + 0x12, 0x14
        elif g < 2:
            if r.low_g:
                mult, div = int(r.tech_grav) + 0x12, 0x14
        elif g == 2 and not r.high_g:
            mult, div = int(r.tech_grav) + 4, 6
        if mult is not None:
            w = c_div(mult * w, div)
        w = c_div(w, 64)
        return 0xFFFF if w > 0xFFFE else w

    def adv_parsec_table(self) -> None:
        """Distances between all stars for the advanced start."""
        n = self.star_total
        self.adv_dist = [[0] * MAX_STARS for _ in range(MAX_STARS)]
        for i in range(n):
            for j in range(n):
                if i != j:
                    self.adv_dist[i][j] = self.parsecs(i, j)

    def adv_limit(self) -> int:
        """Colonies per empire: ((stars / 2) * 10 / empires + 9) / 10 - 1."""
        return (c_div(self.star_total // 2 * 10, self.cfg.players) + 9) // 10 - 1

    def adv_proximity(self, p: int, pl: int) -> int:
        """How close a planet is to an empire's stars (advanced start)."""
        a, star, total = self.adv[p], self.pget(pl, P_STAR), 0
        for k in range(self.star_total):
            s = a.star_id[k]
            if s > -1 and self.adv_owner[s] == p:
                d = self.adv_dist[s][star]
                if d <= 9:
                    if d < 3:
                        total += 20 if d else 0
                    elif d <= 4:
                        total += 10
                    elif d == 5:
                        total += 5
        return total

    def adv_worthiness(self, p: int, pl: int) -> tuple[int, int, int]:
        """(worth, own-star flag, neighbourhood part) of a planet to an empire."""
        if pl < 0:
            return -1, 0, 0
        star = self.pget(pl, P_STAR)
        w = self.planet_worth(pl, p) & 0xFFFF
        ex = s16(c_div(s16(self.adv_proximity(p, pl)) * w, 100))
        flag = 0
        if self.adv_owner[star] == p:
            w = c_div(w * 0x43, 100)
            flag = 1
        return w + ex, flag, ex

    def adv_average(self, p: int) -> int:
        """Mean worth of the planets an empire has so far."""
        total = 0
        for pl in range(self.bodies_used):
            if self.adv_flag[pl] == p:
                total += self.adv_worthiness(p, pl)[0]
        return c_div(total * 10, s16(self.adv[p].selected))

    def adv_build(self) -> None:
        """Per empire: the stars within 9 parsecs of its colonies, the free planets there, their worth, sorted."""
        n_pl, n_st = self.cfg.players, self.star_total
        far = 0
        for p in range(n_pl):
            a = self.adv[p]
            a.stars_used = 0
            home = self.pget(self.home_planets[p], P_STAR)
            for k in range(1, MAX_STARS):
                far = max(far, self.adv_dist[home][k])
            a.far = far
            for c in range(1, MAX_STARS):
                if c >= n_st or self.sget(c, S_SPECIAL) == SPECIAL_MONSTER or self.adv_owner[c] != p:
                    continue
                for s in range(1, n_st):
                    d = self.adv_dist[c][s]
                    if d > 9 or self.sget(s, S_SPECIAL) == SPECIAL_MONSTER:
                        continue
                    a.star_dist[s] = min(a.star_dist[s], d)
                    a.star_id[s] = s
        for p in range(n_pl):
            a = self.adv[p]
            for k in range(MAX_STARS):
                st = a.star_id[k]
                if a.star_dist[k] > 9 or st <= 0:
                    continue
                a.stars_used += 1
                for o in range(5):
                    pl = self.orbit(st, o)
                    if (pl > -1 and self.pget(pl, P_KIND) == KIND_PLANET and not a.listed[pl]
                            and struct.unpack_from('<h', self.planets, pl * PLANET_REC)[0] == -1):
                        a.recs[a.count] = [0, 0, 0, pl, 0]
                        a.count += 1
                        a.listed[pl] = 1
        for p in range(n_pl):
            a = self.adv[p]
            for k in range(a.count):
                r = a.recs[k]
                worth, flag, ex = (0, 0, 0)
                if r[3] > -1 and self.adv_flag[r[3]] == -1:      # the original reads the byte before the flag table for planet -1: not 0xFF
                    worth, flag, ex = self.adv_worthiness(p, r[3])
                r[0], r[1], r[2] = flag, ex, worth
            watcom_qsort(a.recs, lambda x, y: y[2] - x[2], True)

    def adv_next(self, p: int) -> int:
        """Index of the best listed planet the empire may still take (-1 none)."""
        a = self.adv[p]
        if a.selected >= self.adv_limit():
            return -1
        home = self.pget(self.home_planets[p], P_STAR)
        reach = max(c_div(s16(a.far) << 2, 10), self.cfg.size + 9)
        for i in range(a.count):
            pl = a.recs[i][3]
            if pl <= -1 or self.adv_flag[pl] != -1:
                continue
            star = self.pget(pl, P_STAR)
            if self.adv_owner[star] > -1 and self.adv_owner[star] != p:
                continue
            if s16(self.adv_dist[home][star]) <= reach:
                return i
        return -1

    def adv_choose(self) -> None:
        """Advanced start: the empires pick further planets in turns."""
        n_pl, limit = self.cfg.players, self.adv_limit()
        order = list(range(n_pl)) + [-1] * (8 - n_pl)
        left = n_pl
        while True:
            chosen = [-1] * 8
            self.adv_build()
            for _ in range(12):                              # shuffle of the 8 order slots
                x, y = self.rnd(8) - 1, self.rnd(8) - 1
                if x != y:
                    order[x], order[y] = order[y], order[x]
            for i in range(8):
                p = order[i]
                if p == -1:
                    continue
                idx = self.adv_next(p)
                if idx == -1:
                    left -= 1
                    order[p] = -1                            # quirk: the slot of the empire's number, not of its turn
                else:
                    pl = self.adv[p].recs[idx][3]
                    chosen[p] = idx
                    self.adv_flag[pl] = p
                    self.adv_owner[self.pget(pl, P_STAR)] = p
            if sum(1 for p in range(n_pl) if chosen[p] != -1) == n_pl:
                for p in range(n_pl):
                    a, idx = self.adv[p], chosen[p]
                    cnt = a.count
                    a.selected += 1
                    a.recs[idx][4] = 1
                    a.recs[idx][2] = -32766
                    if cnt > 1:
                        a.recs[idx] = list(a.recs[cnt - 1])
                    a.count -= 1
                    if a.selected >= limit:
                        left -= 1
                        order[p] = -1
            else:
                for p in range(n_pl):                        # quirk: the list index is used as a planet number
                    if -1 < chosen[p] < MAX_PLANETS:
                        self.adv_flag[chosen[p]] = -1
                left = 0
            if left <= 0:
                break

    def adv_twiddle(self) -> None:
        """Improves the chosen planets of the empires whose average worth is more than a tenth below the best."""
        n_pl, nb = self.cfg.players, self.bodies_used
        best, best_p = 0, 0
        for p in range(n_pl):
            v = self.adv_average(p)
            if s16(best) < v:
                best, best_p = v, p
        cnt = [0] * 8
        for p in range(n_pl):
            for pl in range(nb):
                if self.adv_flag[pl] == p and self.pget(pl, P_SPECIAL) in (4, 5, 10):
                    cnt[p] += 1
        goal = c_div(s16(best) * 0x5A, 100)
        for p in range(n_pl):
            if p == best_p:
                continue
            done = False
            pl = 0
            while pl < nb and not done:
                if self.adv_flag[pl] == p:
                    star = self.pget(pl, P_STAR)
                    w = [(4 - self.pget(pl, P_SIZE)) & 0xFF, max(8 - self.pget(pl, P_CLIMATE), 0),
                         (4 - self.pget(pl, P_MINERALS)) & 0xFF]
                    stuck = False
                    if cnt[p] < cnt[best_p] and self.pget(pl, P_SPECIAL) == 0 and self.sget(star, S_SPECIAL) == 0:
                        sp = 0
                        if not (pl == self.home_planets[p] and self.races[p].artifacts):
                            t = 0
                            while True:
                                sp = self.pick_special(star, False, 0)
                                if sp in (4, 5, 10):
                                    t = 100
                                else:
                                    sp = 0
                                t += 1
                                if t >= 100:
                                    break
                        if sp > 0:
                            self.pset(pl, P_SPECIAL, sp)
                            cnt[p] += 1
                            self.sset(star, S_SPECIAL, sp)
                        if s16(self.adv_average(p)) >= goal:
                            done = True
                    tries = 0
                    while tries < 6 and not done and not stuck:
                        k = self.weighted(w)
                        if k == -1:
                            stuck = True
                        else:
                            if k == 0:
                                self.pset(pl, P_SIZE, min(self.pget(pl, P_SIZE) + 1, 4))
                            elif k == 1:
                                self.pset(pl, P_CLIMATE, min(self.pget(pl, P_CLIMATE) + 1, 9))
                            else:
                                self.pset(pl, P_MINERALS, min(self.pget(pl, P_MINERALS) + 1, 4))
                            w[k] = (w[k] - 1) & 0xFF
                        self.secondary(star, pl)
                        if s16(self.adv_average(p)) >= goal:
                            done = True
                        tries += 1
                pl += 1

    def advanced_colonies(self) -> None:
        """The colonies of an advanced start."""
        self.tag = 'advanced colonies'
        n_pl = self.cfg.players
        self.rng.seed(self.cfg.seed)
        self.adv_parsec_table()
        self.adv_flag = [-1] * MAX_PLANETS
        self.adv_owner = [-1] * MAX_STARS
        self.adv = [AdvEmpire() for _ in range(n_pl)]
        for p in range(n_pl):
            home_p = self.home_planets[p]
            star = self.pget(home_p, P_STAR)
            self.adv[p].star_id[star] = star
            self.adv_owner[star] = p
            self.adv[p].recs[home_p] = [1, 0, -32766, home_p, 1]
        self.adv_choose()
        self.adv_twiddle()
        for pl in range(self.bodies_used):
            if self.adv_flag[pl] != -1:
                self.colonies.append((self.adv_flag[pl], pl))
                struct.pack_into('<H', self.planets, pl * PLANET_REC, len(self.colonies) - 1)

    def colonized(self, s: int) -> bool:
        """Whether any orbit of a star has a colony."""
        return any(self.orbit(s, o) > -1 and struct.unpack_from('<h', self.planets, self.orbit(s, o) * PLANET_REC)[0]
                   != -1 for o in range(5))

    def empty(self, s: int) -> bool:
        return all(self.orbit(s, o) == -1 for o in range(5))

    def monsters_into_ships(self) -> None:
        """Turns the guards on the stars into ships."""
        self.tag = 'monster ships'
        for s in range(self.star_total - 1, -1, -1):
            if self.sget(s, S_SPECIAL) != SPECIAL_MONSTER:
                continue
            kind = self.rnd(5) + 9
            bodies = [1 if self.orbit(s, o) != -1 and 0 < self.pget(self.orbit(s, o), P_KIND) < 4 else 0
                      for o in range(5)]
            o = self.weighted(bodies)
            p = self.orbit(s, o)
            self.rnd(5)                      # placement of the monster ship
            self.sset(s, S_SPECIAL, self.sget(s, S_SAVED_SPECIAL))
            self.sset(s, S_SAVED_SPECIAL, 0)
            self.upgrade_guarded(p, kind)
        if any(self.sget(s, S_SPECIAL) == SPECIAL_ORION for s in range(self.star_total)):
            self.rnd(5)                      # placement of the Orion guardian ship

    def upgrade_guarded(self, p: int, kind: int) -> None:
        """Improves a guarded planet according to its guard."""
        sizes, minerals, climates = [0] * 5, [0] * 5, [0] * 10
        change_climate = True
        k = kind - 10
        if k == 0:
            sizes[2] = sizes[3] = sizes[4] = 1
            minerals[3] = minerals[4] = 1
            if self.pget(p, P_KIND) == KIND_PLANET:
                change_climate = False
            else:
                climates = [1] * 10
        elif k in (1, 4):
            sizes[3] = sizes[4] = 1
            minerals[3] = minerals[4] = 1
            climates[8] = climates[9] = 1
        elif k == 2:
            sizes[2] = sizes[3] = sizes[4] = 1
            minerals[3] = minerals[4] = 1
            climates[8] = climates[9] = 1
        elif k == 3:
            sizes[3] = sizes[4] = 1
            minerals[3] = minerals[4] = 1
            if self.pget(p, P_KIND) == KIND_PLANET:
                change_climate = False
            else:
                climates = [1] * 10
        self.pset(p, P_KIND, KIND_PLANET)
        v = self.weighted(sizes)
        if v > self.pget(p, P_SIZE):
            self.pset(p, P_SIZE, v)
        v = self.weighted(minerals)
        if v > self.pget(p, P_MINERALS):
            self.pset(p, P_MINERALS, v)
        if change_climate:
            v = self.weighted(climates)
            if v > self.pget(p, P_CLIMATE):
                self.pset(p, P_CLIMATE, v)
        s = self.pget(p, P_STAR)
        self.secondary(s, p)
        excluded = 0xA96 if kind == 12 else 0xF4E if kind == 13 else 2
        has_special = any(self.orbit(s, o) > -1 and self.pget(self.orbit(s, o), P_SPECIAL) > 0 for o in range(5))
        redo = not has_special
        if has_special and (excluded >> self.sget(s, S_SPECIAL)) & 1:
            for o in range(5):
                if self.orbit(s, o) > -1:
                    self.pset(self.orbit(s, o), P_SPECIAL, 0)
            redo = True
        if redo:
            while True:
                self.pick_special(s, True, excluded)
                if self.sget(s, S_SPECIAL, signed=True) > 0:
                    break

    def wormholes(self) -> None:
        """Links stars with wormholes, away from the home stars."""
        self.tag = 'wormholes'
        homes = {self.pget(p, P_STAR) for p in self.home_planets if p > -1}
        for _ in range(self.wormhole_count):
            a, tries = -1, 0
            while True:
                r = self.rnd(self.star_total - 1)
                if r != 0 and r not in homes and self.sget(r, S_SPECIAL) == 0 and not self.empty(r) \
                        and self.cls(r) != BLACK_HOLE and self.sget(r, S_WORMHOLE, signed=True) == -1:
                    a = r
                tries += 1
                if tries > 200 or a != -1:
                    break
            if a != -1:
                self.link_wormhole(a, homes)

    def link_wormhole(self, a: int, homes: set) -> None:
        """Draws the other end of a wormhole from star a."""
        cand = [-1] * 20
        count = 0
        for b in range(self.star_total):
            if self.parsecs(a, b) > self.cfg.size + 3 and b not in homes \
                    and self.sget(b, S_WORMHOLE, signed=True) == -1 and self.cls(b) != BLACK_HOLE \
                    and self.sget(b, S_SPECIAL) == 0 and b != a:
                cand[count] = b
                count += 1
                if count == 19:
                    break
        chosen = -1
        if count > 0:
            removed = 0
            for k in range(count):
                b = cand[k]
                if self.sget(b, S_WORMHOLE, signed=True) > 0 or self.empty(b):
                    removed += 1
                    cand[k] = -1
            if removed < count:
                for _ in range(count * 5 // 3):
                    u, v = self.rnd(count), self.rnd(count)
                    if u == v or cand[u] == -1 or cand[v] == -1:
                        continue
                    cand[u], cand[v] = cand[v], cand[u]
                k2 = 1
                for k in range(count):
                    if cand[k] != -1 and self.rnd(k2) == 1:
                        chosen = cand[k]        # as for the home group: the divisor grows only on a take
                        k2 += 1
        if chosen > -1:
            self.sset(chosen, S_WORMHOLE, a)
            self.sset(a, S_WORMHOLE, chosen)
        else:
            self.sset(a, S_WORMHOLE, 0)

    def maroon_heroes(self) -> None:
        """A leader for every star with the stranded-leader special: up to 100 picks among the first 38 leaders,
        a leader whose state byte is -1 (free) takes the star; without one the special is removed."""
        self.tag = 'heroes'
        for s in range(self.star_total):
            if self.sget(s, S_SPECIAL) != SPECIAL_HERO:
                continue
            taken = -1
            for _ in range(100):
                h = self.rnd(38) - 1
                if self.leader_state[h] == -1:
                    taken = h
                    break
            if taken == -1:
                self.sset(s, S_SPECIAL, 0)
            else:
                self.leader_state[taken] = 5
                self.marooned[taken] = s

    def settle_colony_stars(self) -> None:
        """What the original does for every colony after the galaxy (the settling step of the start): star specials 2 and 3
        vanish, natives and splinter colonies (6, 7) vanish with all planet specials of the star, a stranded leader (8)
        is released, artifacts (10) set a flag at the star."""
        for _owner, pl in self.colonies:
            s = self.pget(pl, P_STAR)
            sp = self.sget(s, S_SPECIAL)
            if sp in (2, 3):
                self.sset(s, S_SPECIAL, 0)
            elif sp in (6, 7):
                self.sset(s, S_SPECIAL, 0)
                for o in range(5):
                    if self.orbit(s, o) != -1:
                        self.pset(self.orbit(s, o), P_SPECIAL, 0)
            elif sp == SPECIAL_HERO:
                for leader in [k for k, st in self.marooned.items() if st == s]:
                    del self.marooned[leader]
                self.sset(s, S_SPECIAL, 0)
            elif sp == SPECIAL_ARTIFACTS:
                self.sset(s, S_ARTIFACT_FLAG, 1)

    def nebula_flags(self) -> None:
        """Marks the stars inside a nebula."""
        for s in range(self.star_total - 1, -1, -1):
            self.sset(s, S_IN_NEBULA, 1 if self.in_nebula(self.x(s), self.y(s)) else 0)

    # ---- output ------------------------------------------------------------------------------------------------------
    def summary(self) -> dict:
        stars = []
        for s in range(self.star_total):
            stars.append({'star': s, 'x': self.x(s), 'y': self.y(s), 'class': self.cls(s), 'size': self.sget(s, S_SIZE),
                          'owner': self.sget(s, S_OWNER, True), 'special': self.sget(s, S_SPECIAL),
                          'wormhole': self.sget(s, S_WORMHOLE, True),
                          'orbits': [self.orbit(s, o) for o in range(5)]})
        planets = []
        for p in range(self.bodies_used):
            planets.append({'planet': p, **{k: self.pget(p, off) for k, off in (
                ('star', P_STAR), ('orbit', P_ORBIT), ('kind', P_KIND), ('size', P_SIZE), ('gravity', P_GRAVITY),
                ('zone', P_ZONE), ('climate', P_CLIMATE), ('picture', P_PICTURE), ('minerals', P_MINERALS),
                ('food', P_FOOD), ('farms', P_FARMS), ('special', P_SPECIAL))}})
        return {'seed': self.cfg.seed, 'stars': stars, 'planets': planets, 'nebulae': self.nebulae,
                'draws': len(self.trace) if self.trace is not None else None}


def step_toward(x1: int, y1: int, x2: int, y2: int, step: int) -> tuple[int, int]:
    """A step of `step` units along the longer axis from (x1, y1) toward (x2, y2), the other axis in proportion."""
    dy_t, dx_t = s16(y2 - y1), s16(x2 - x1)
    if abs(dx_t) < abs(dy_t):
        dy = (-1 if dy_t < 0 else 1) * step
        return s16(c_div(dy * dx_t, dy_t)), dy
    dx = (-1 if dx_t < 0 else 1) * step
    return dx, s16(c_div(dx * dy_t, dx_t))


def side(px: int, py: int, qx: int, qy: int, x1: int, y1: int, x2: int, y2: int) -> int:
    """> 0 when P and Q lie on the same side of the line (x1,y1)-(x2,y2), < 0 on opposite sides, 0 if P is on it."""
    d = (x2 - x1) * (py - y1) - (y2 - y1) * (px - x1)
    if d == 0:
        return 0
    e = (x2 - x1) * (qy - y1) - (y2 - y1) * (qx - x1)
    return e if d > 0 else -e


def lane_near(cx: int, cy: int, r: int, x1: int, y1: int, x2: int, y2: int) -> bool:
    """Does the segment (x1,y1)-(x2,y2) pass within r of (cx, cy)? (integer test of the original, incl. its
    halving of all values when the products would overflow 32 bits)"""
    while True:
        a = y1 - y2
        b = x2 - x1
        c = -(x2 * a + y2 * b)
        val = a * cx + b * cy + c
        absval = abs(val)
        l2 = a * a + b * b
        r2 = r * r
        near = False
        if r2 == 0 or 0xFFFFFFFF // r2 >= l2:
            if absval <= 0xFFFF and absval * absval <= r2 * l2:
                near = True
            break
        if absval <= 0xFFFF:
            near = True
            break
        q = isqrt_capped(l2)
        if absval <= r * q:
            near = True
            break
        if (q + 1) * r < absval:
            break
        cx, cy, r = c_div(cx, 2), c_div(cy, 2), c_div(r, 2)
        x1, y1, x2, y2 = c_div(x1, 2), c_div(y1, 2), c_div(x2, 2), c_div(y2, 2)
    if not near:
        return False
    if val == 0:
        if x1 < x2:
            return x1 <= cx <= x2
        if x2 < x1:
            return x2 <= cx <= x1
        if y1 <= y2:
            return y1 <= cy <= y2
        return y2 <= cy <= y1
    pa, pb = a, b
    while pa * pa + pb * pb <= r2:
        pa += a
        pb += b
    px, py = cx + pa, cy + pb
    if side(px, py, cx, cy, x1, y1, x2, y2) > 0:
        px, py = cx - pa, cy - pb
    return side(x1, y1, x2, y2, px, py, cx, cy) <= 0


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--install', required=True, type=Path, help='folder of the player\'s installed game')
    ap.add_argument('--seed', required=True, type=lambda s: int(s, 0))
    ap.add_argument('--size', type=int, default=1)
    ap.add_argument('--age', type=int, default=1)
    ap.add_argument('--players', type=int, default=5)
    ap.add_argument('--difficulty', type=int, default=0)
    ap.add_argument('--races', type=Path, help='JSON list of Race fields per player (default: plain traits)')
    ap.add_argument('--json', action='store_true')
    ap.add_argument('--trace', action='store_true', help='print every draw (n, step, state)')
    ap.add_argument('--verbose', '-v', action='store_true')
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.WARNING)
    races = [Race(**r) for r in json.loads(a.races.read_text())] if a.races else []
    try:
        data = PlayerData.load(a.install)
    except (OSError, ValueError) as e:
        print(f'galaxygen: cannot read the player data in {a.install}: {e}', file=sys.stderr)
        return 2
    g = Generator(Settings(a.seed, a.size, a.age, a.players, a.difficulty, races), data, trace=a.trace).run()
    if a.trace:
        for n, tag, state in g.trace:
            print(f'R {n} {state:08x} {tag}')
    out = g.summary()
    if a.json:
        print(json.dumps(out, indent=1))
    else:
        for s in out['stars']:
            print(f"star {s['star']:2d} at {s['x']:4d},{s['y']:4d} class {s['class']} size {s['size']} "
                  f"owner {s['owner']:2d} special {s['special']:2d} wormhole {s['wormhole']:2d} orbits {s['orbits']}")
        print(f"{len(out['planets'])} bodies, nebulae {out['nebulae']}")
    return 0


if __name__ == '__main__':
    sys.exit(main())
