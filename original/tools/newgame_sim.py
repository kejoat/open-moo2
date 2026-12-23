# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Own model of the simulation part of a new game's set-up in the 1.31 original (issue #145, docs/re/new-game-sim.md).

Three pieces that run before the first turn, all from the start-up random stream (the galaxy seed):

* ``leader_init_draws``: the draws of the leader set-up (two special leaders roll skills, one rolls two technology
  numbers); they come first in the stream and so decide the computer players' draws.
* ``draw_players``: the races, race customisation (hard levels), banner colours and ruler names of the computer players.
* ``start_ships``: the ships every empire starts with, by the start option, as 0x81-byte ship records.

Pure integer code on plain bytes; rule values come from ``newgame.rules`` / ``design`` data given by the caller. The
generator of the rule file is ``newgame_gen.py``; the checks are ``tests/test_newgame_sim.py`` (synthetic data) and
``oracle/check_newgame.py`` (against the original's routines).
"""
from __future__ import annotations

import sys
from dataclasses import dataclass, field
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from moo2rng import Moo2Rng  # noqa: E402

PICKS = 31  # pick bytes per race
SHIP_REC = 0x81
DESIGN_LEN = 99
O_OWNER_IN_DESIGN, O_OWNER, O_MODE, O_STAR, O_X, O_Y, O_DEST = 0x5D, 0x63, 0x64, 0x65, 0x67, 0x69, 0x74


@dataclass
class Rules:
    """The numbers of a new game's set-up."""
    races: int = 13
    banners: int = 8
    names_per_race: int = 8
    custom_first_difficulty: int = 3
    custom_variants: int = 3
    leader_tech_range: int = 102
    start_stardate_x10: int = 35000
    skill_mask: list = field(default_factory=list)  # 54
    skill_kind: list = field(default_factory=list)  # 54
    pick_remap: list = field(default_factory=list)  # 31
    race_custom: list = field(default_factory=list)  # 13 x 170
    race_extra: list = field(default_factory=list)  # 13 x 50
    # start fleet (docs/re/new-game-sim.md "Start fleets")
    fleet_average: tuple = (0, 0, 5)  # design slots of the three ships of the average start
    advanced_cap: int = 3  # highest design slot of an advanced start ship ...
    advanced_cap_tech: int = 4  # ... with the technology advanced_tech known
    advanced_tech: int = 186  # technology number that lifts the cap (known = state 3)
    advanced_treasury_add: int = 2
    advanced_treasury_unit: int = 100


def read_rules(path: Path) -> Rules:
    """Reads newgame.rules (our rule-table format: `value NAME N`, `table NAME ROWS COLS` + one line per row)."""
    values: dict[str, int] = {}
    tables: dict[str, list] = {}
    lines = [ln.split("#", 1)[0].strip() for ln in Path(path).read_text(encoding="utf-8").splitlines()]
    lines = [ln for ln in lines if ln]
    i = 0
    while i < len(lines):
        w = lines[i].split()
        if w[0] == "value":
            values[w[1]] = int(w[2])
        elif w[0] == "table":
            rows, cols = int(w[2]), int(w[3])
            tables[w[1]] = [[int(x) for x in lines[i + 1 + r].split()] for r in range(rows)]
            assert all(len(r) == cols for r in tables[w[1]]), w[1]
            i += rows
        i += 1
    return Rules(
        races=values["newgame.races"], banners=values["newgame.banners"],
        names_per_race=values["newgame.names_per_race"],
        custom_first_difficulty=values["newgame.custom_first_difficulty"],
        custom_variants=values["newgame.custom_variants"], leader_tech_range=values["newgame.leader_tech_range"],
        start_stardate_x10=values["newgame.start_stardate_x10"],
        skill_mask=tables["newgame.skill_mask"][0], skill_kind=tables["newgame.skill_kind"][0],
        pick_remap=tables["newgame.pick_remap"][0], race_custom=tables["newgame.race_custom"],
        race_extra=tables["newgame.race_extra"], fleet_average=tuple(tables["newgame.fleet_average"][0]),
        advanced_cap=values["newgame.advanced_cap"], advanced_cap_tech=values["newgame.advanced_cap_tech"],
        advanced_tech=values["newgame.advanced_tech"], advanced_treasury_add=values["newgame.advanced_treasury_add"],
        advanced_treasury_unit=values["newgame.advanced_treasury_unit"],
    )


# ---------------------------------------------------------------------------------------------------------------
# Leader set-up draws
# ---------------------------------------------------------------------------------------------------------------
def random_skills(rng: Moo2Rng, r: Rules, kind: int, count: int, flag: bool) -> tuple[int, int]:
    """The leader skill roll. Returns (kind skills, common skills) = the two masks the original stores at leader
    record +0x2A and +0x26. Per skill: with `flag`, a draw of 1..7 below 3 turns the roll into a common-skill roll;
    then a weighted pick (each eligible pair of table entries counts once; the pair's second entry is taken on a draw
    of 1 of 2 not being 1) among the pairs whose two masks are not in the set yet."""
    spec = com = 0
    for _ in range(count):
        chosen = 0
        mode_common = kind == 0  # the roll of common skills (kind 0) ...
        if flag and rng.rnd(7) < 3:
            mode_common = True  # ... or a draw below 3 of 7 turns any roll into one
        tries = 0
        for j in range(0, 54, 2):
            if mode_common:
                if r.skill_kind[j] != 0:
                    continue
                have = com
            else:
                if r.skill_kind[j] != kind:
                    continue
                have = spec
            if (r.skill_mask[j] & have) or (r.skill_mask[j + 1] & have):
                continue
            tries += 1
            if rng.rnd(tries) == 1:
                chosen = j if rng.rnd(2) == 1 else j + 1
        if mode_common:
            com = (com + r.skill_mask[chosen]) & 0xFFFFFFFF
        else:
            spec = (spec + r.skill_mask[chosen]) & 0xFFFFFFFF
    return spec, com


@dataclass
class LeaderDraws:
    """The random values a leader gets at the start of a game."""
    colony_special: tuple  # leader record 0x29: (kind skills, common skills)
    officer_special: tuple  # leader record 0x34
    tech_a: int  # leader record 0x41: first random technology number (+0x2E)
    tech_b: int  # second (+0x2F)


def leader_init_draws(rng: Moo2Rng, r: Rules) -> LeaderDraws:
    """The draws of the leader set-up, in the original's order: record 0x29 (kind 2), record 0x34 (kind 1), then the
    two technology numbers of record 0x41."""
    a = random_skills(rng, r, 2, 5, True)
    b = random_skills(rng, r, 1, 5, True)
    ta = (rng.rnd(r.leader_tech_range) - 1) & 0xFF
    tb = (rng.rnd(r.leader_tech_range) + 0x65) & 0xFF
    return LeaderDraws(a, b, ta, tb)


# ---------------------------------------------------------------------------------------------------------------
# Computer players' races
# ---------------------------------------------------------------------------------------------------------------
@dataclass
class PlayerDraw:
    race: int
    banner: int
    name_index: int  # 0..7 within the race's ruler names
    picks: bytearray  # first pick block (player record +0x89F), signed bytes as 0..255
    picks_copy: bytearray  # second block (+0x8BE)


def _s8(v: int) -> int:
    return v - 256 if v & 0x80 else v


def customise(rng: Moo2Rng, r: Rules, race: int, difficulty: int, a: bytearray, b: bytearray) -> None:
    """Race customisation of a computer player on the hard levels: one variant is drawn (1..3), its picks are set in
    both blocks, a second table sets picks in the second block only."""
    if difficulty < r.custom_first_difficulty:
        return
    level = difficulty - r.custom_first_difficulty
    v = rng.rnd(r.custom_variants) - 1
    base = v * 17 + level * 85
    row = r.race_custom[race]
    for i in range(row[base]):
        idx, val = row[base + 1 + 2 * i], row[base + 2 + 2 * i]
        a[idx] = b[idx] = val & 0xFF
    ebase = v * 5 + level * 25
    row = r.race_extra[race]
    for i in range(row[ebase]):
        b[row[ebase + 1 + 2 * i]] = row[ebase + 2 + 2 * i] & 0xFF


def remap(r: Rules, blk: bytearray) -> None:
    """Re-map of the picks 1..9 of a computer player (value 0 stays 0)."""
    for k in range(1, 10):
        if blk[k] != 0:
            blk[k] = r.pick_remap[3 * k + _s8(blk[k])] & 0xFF


def draw_players(rng: Moo2Rng, r: Rules, players: int, human: int, human_race: int, human_banner: int, difficulty: int,
                 race_picks: list) -> list[PlayerDraw]:
    """The players' races in player order: the human's race and banner are taken as given (picks re-mapped), every other player draws a race that no
    earlier player has (1..13), customises it (hard levels), re-maps the picks, draws a banner colour (1..8, then the
    next free one upwards, wrapping) and a ruler name (1..8). `race_picks` = the 13 premade records of 31 bytes."""
    out: list[PlayerDraw] = []
    for p in range(players):
        if p == human:
            pk = bytearray(v & 0xFF for v in race_picks[human_race])
            remap(r, pk)  # the human's picks are re-mapped too (seen in the player record; done by the race screen)
            out.append(PlayerDraw(human_race, human_banner, -1, pk, bytearray(pk)))
            continue
        while True:
            race = rng.rnd(r.races) - 1
            if all(o.race != race for o in out):
                break
        a = bytearray(v & 0xFF for v in race_picks[race])
        b = bytearray(a)
        customise(rng, r, race, difficulty, a, b)
        remap(r, a)
        remap(r, b)
        banner = rng.rnd(r.banners) - 1
        while any(o.banner == banner for o in out):
            banner = (banner + 1) % r.banners
        name = rng.rnd(r.names_per_race) - 1
        out.append(PlayerDraw(race, banner, name, a, b))
    return out


# ---------------------------------------------------------------------------------------------------------------
# Start fleets
# ---------------------------------------------------------------------------------------------------------------
@dataclass
class Home:
    player: int
    star: int
    x: int
    y: int


def ship_record(r: Rules, design: bytes, owner: int, star: int, x: int, y: int) -> bytes:
    """The 0x81-byte record of a new ship: the 99-byte design copy (its name field still the design's), the owner
    in the design copy and at +0x63, mode 0 (in a system), the star, its position and the "no destination" mark."""
    rec = bytearray(SHIP_REC)
    rec[:DESIGN_LEN] = design[:DESIGN_LEN]
    rec[O_OWNER_IN_DESIGN] = owner
    rec[O_OWNER] = owner
    rec[O_MODE] = 0
    rec[O_STAR:O_STAR + 2] = star.to_bytes(2, "little")
    rec[O_X:O_X + 2] = x.to_bytes(2, "little")
    rec[O_Y:O_Y + 2] = y.to_bytes(2, "little")
    rec[O_DEST:O_DEST + 2] = b"\xff\xff"
    return bytes(rec)


def advanced_slots(r: Rules, budget_min: int, tech_known: bool) -> list[int]:
    """Design slots of the ships of one empire's advanced start: a budget (the lowest command points of all empires) is
    spent from the best class downwards; a ship of slot s costs s + 1. Class cap: (budget - 2) / 2 (truncated towards
    zero), at most `advanced_cap` (`advanced_cap_tech` with the technology), at least 0."""
    k = int((budget_min - 2) / 2)  # truncates towards zero like the original's shift
    cap = r.advanced_cap_tech if tech_known else r.advanced_cap
    k = 0 if k < 0 else (cap if k >= 4 else k)
    left = budget_min
    out = []
    while left > 0:  # a budget of zero or less (never met) makes no ships
        s = min(left - 1, k)
        out.append(s)
        left -= s + 1
    return out


def start_ships(r: Rules, tech_level: int, homes: list, monsters: int, designs: dict, command_points: dict,
                tech_known: dict) -> list[tuple[int, bytes, int]]:
    """Ship table entries (slot, record) the start creates, by start option `tech_level` (0 pre-warp, 1 average, 2
    advanced). `homes` = the empires' home stars in the order the home colonies were made (star order); `monsters` =
    number of monster-side ship records already in the table when the advanced start runs, and the number that follow
    in the average start; `designs[p][slot]` = the 99-byte design; `command_points[p]`; `tech_known[p]` = the
    technology of the class cap is known. Average: per home colony in order slots (0, 0, 5) of that empire, before the
    monsters. Advanced: after the monsters, empires from the last to the first, the budget ships of `advanced_slots`.
    Each entry is (slot, record, name number): the ship's name is the design's name and the number of ships of the
    same hull class the empire made before (the name bytes of the record are left as the design's).
    Design byte +0x5C (the design's rating) is the design's value at that moment and later refreshed: the caller
    passes the designs as they are when the ships are made."""
    out: list[tuple[int, bytes, int]] = []
    counters: dict = {}

    def add(slot: int, h: Home, s: int) -> None:
        """Puts a starting ship of a design into the ship table and numbers it per hull."""
        d = designs[h.player][s]
        hull = d[0x10]
        num = counters.get((h.player, hull), 0)
        counters[(h.player, hull)] = num + 1
        out.append((slot, ship_record(r, d, h.player, h.star, h.x, h.y), num))

    if tech_level == 1:
        for h in homes:
            for s in r.fleet_average:
                add(len(out), h, s)
    elif tech_level == 2:
        budget = min(command_points[h.player] for h in homes)
        n = monsters
        for h in sorted(homes, key=lambda h: -h.player):
            for s in advanced_slots(r, budget, tech_known.get(h.player, False)):
                add(n, h, s)
                n += 1
    return out


def start_treasury(r: Rules, pick_money: int) -> int:
    """Treasury of an advanced start: (pick byte 5, signed + 2) x 100 BC (the original computes x 400 / 4)."""
    return (pick_money + r.advanced_treasury_add) * r.advanced_treasury_unit
