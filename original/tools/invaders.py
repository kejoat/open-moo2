# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Reference model of the race 13 attack rules of Master of Orion II 1.31 (issue #48), own code, stdlib only.

Integer-only functions that restate what the original's race 13 routines do (read from the code, the resource and
attack-trigger parts checked in the running game, see docs/re/rule-tables.md 2.1i). Numbers (costs, maxima) come from the
`invader_fleet` block of `ruletables.py`; the defaults below equal the 1.31 values. No game data is read here.

Terms: `turn` = stardate - 35000; `civ` = the New Game "civilization" option (0 pre-warp, 1 average, 2 advanced);
`difficulty` 0..4 = Tutor..Impossible; sizes 0..4 = small, medium, large, huge, titan (slots 5..8 are unused).
"""
from __future__ import annotations

COST = (2, 5, 12, 30, 75, 0, 0, 0, 0)
MAX_OFFENSIVE = (4, 4, 3, 2, 2, 0, 0, 0, 0)
MAX_DEFENSIVE = (0, 0, 3, 2, 7, 0, 0, 0, 0)
PERIOD = 25          # turns between resource increments
SHIPS_PER_WAVE = 6   # at most this many ships are created per deployment


def delay(civ: int) -> int:
    """Turns before the first resource increment (200 pre-warp, 100 average, 0 advanced)."""
    return 200 if civ == 0 else 100 if civ == 1 else 0


def bonus_percent(difficulty: int) -> int:
    """Resource bonus percent: 150 on Hard, 200 on Impossible, else 100 (same value for both pools)."""
    return 150 if difficulty == 3 else 200 if difficulty == 4 else 100


def income(turn: int, civ: int, difficulty: int) -> int | None:
    """Resource points each of the two increments adds at this turn's check, or None when no increment is due.

    An increment is due when `turn - delay` is a positive multiple of 25; with k = (turn - delay) / 25 each of the two
    increments is ceil(bonus x k / 100): the first goes to the offensive pool, the second to the defensive pool (to
    the offensive pool when every defensive ship type is at its maximum).
    """
    t = turn - delay(civ)
    if t <= 0 or t % PERIOD:
        return None
    return (bonus_percent(difficulty) * (t // PERIOD) + 99) // 100


def last_ship_turn(size: int, difficulty: int) -> int | None:
    """Turns after the attack start (turn - delay) beyond which a size is no longer built (small and medium only)."""
    if size not in (0, 1):
        return None
    if difficulty < 3:
        return 100 if size == 0 else 199
    div = bonus_percent(difficulty)
    return 12500 // div if size == 0 else 20000 // div


def build(pool: int, counts: list, maxima: tuple, since_start: int, civ: int, difficulty: int,
          cost: tuple = COST) -> tuple[int, list]:
    """One building pass of a pool: repeatedly buy the smallest allowed size that is affordable and below its maximum.

    Returns (pool left, new counts). Pre-warp and average games start at size 0, advanced games (civ 2) at size 1.
    The first titan bought on Hard or Impossible cuts every cost to 90 percent (integer division) afterwards.
    """
    counts, cost, titan_seen = list(counts), list(cost), False
    while True:
        pick = None
        for size in range(1 if civ == 2 else 0, 9):
            lim = last_ship_turn(size, difficulty)
            if lim is not None and lim < since_start:
                continue
            if cost[size] and pool >= cost[size] and counts[size] < maxima[size]:
                pick = size
                break
        if pick is None:
            return pool, counts
        counts[pick] += 1
        pool -= cost[pick]
        if pick == 4 and not titan_seen and difficulty > 2:
            titan_seen = True
            cost = [c * 90 // 100 for c in cost]


def attack_due(offensive_force: int, total_resources: int, undeployed: bool, counter: int, roll200: int):
    """The per-turn attack test. Returns (attack?, new counter).

    `offensive_force` = sum(cost x built offensive ships); `total_resources` = defensive force + offensive force + both
    pools. No attack unless 4 x offensive_force >= total_resources. The counter grows by one every turn while built
    offensive ships are still undeployed; with counter > 0 the attack starts when roll200 (1..200) <= counter + 1.
    """
    if 4 * offensive_force < total_resources:
        return False, counter
    if undeployed:
        counter += 1
    return (counter > 0 and roll200 <= counter + 1), counter
