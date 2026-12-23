# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Plausibility check of the AI colony building choice on turn pairs (#127).

    py -3 -I original/tools/ai_building_pairs.py BEFORE.GAM AFTER.GAM [...]   (pairs of consecutive saves, in order)

The original's draw cannot be placed in the generator stream between two saves (other steps draw as well), so this does
not reproduce the pick. It runs the model of the whole planner chain on the "before" save (colony pass, AI data pass,
job steps with the building choice hook) and asks: for every AI colony that started a new building during the turn
(first queue item empty / nothing yet / housing / trade goods before, a building, housing or trade goods after), does the
model give the item a weight above zero? Colonies whose queue was edited by the turn step itself are not counted.
Needs the owner's own saves (never committed). Exit code 0 when every counted pick has a weight.
"""
from __future__ import annotations

import copy
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_buildings as B  # noqa: E402
import ai_colonies as AC  # noqa: E402
import ai_data as AD  # noqa: E402
import economy as E  # noqa: E402

TRIGGER = (0xFFDA, 0xFFFD, 0xFFFE, 0xFFFF)


def index_of(item: int) -> int | None:
    """Building number of a queue item, None when it is not a building."""
    if 1 <= item <= 0x30:
        return item
    return {0xFFFD: 49, 0xFFFE: 50}.get(item)


def weights_of_turn(before: bytes) -> "dict[int, list[int]]":
    """colony -> the 51 weights of its building draw in the model's planner pass of the turn."""
    g = E.Game.from_save(before)
    E.all_colony_calculations(g)
    data = AD.compute(g)
    logged: dict[int, list[int]] = {}

    def colony_step(ai, entry) -> None:
        """Records the choice weights of the colonies whose queue will be chosen anew."""
        c = entry.c
        col = g.colonies
        if col.u8(c, 6) == 0 and col.u8(c, 0x0A) != 0 and col.u16(c, 0x115) in TRIGGER:
            logged[c] = B.choice_weights(g, data, c, lambda cc, b: B.can_build(g, cc, b))

    g.rng.state = 0x12345
    for p in range(g.num_players - 1, -1, -1):
        if g.is_ai(p):
            ai = AC.Ai(g, p)
            ai.collect()
            ai.before_jobs()
            ai.jobs(building_hooks=(lambda a: None, colony_step))
    return logged


def check_pair(before: bytes, after: bytes) -> "tuple[int, int, list[str]]":
    """Compares one turn pair: the colonies checked, those that fit the weights, and notes."""
    gb, ga = E.Game.from_save(before), E.Game.from_save(after)
    logged = weights_of_turn(before)
    counted = ok = 0
    notes: list[str] = []
    for c, w in logged.items():
        if ga.colonies.i8(c, 0) != gb.colonies.i8(c, 0):
            continue
        head = ga.colonies.u16(c, 0x115)
        if head == gb.colonies.u16(c, 0x115) or head in TRIGGER:
            continue
        idx = index_of(head)
        if idx is None:
            continue                        # an order of the player, a ship or an item of another planner step
        counted += 1
        if w[idx] > 0:
            ok += 1
        else:
            notes.append(f"colony {c}: picked index {idx}, model weight 0 (weights > 0 at {[i for i, v in enumerate(w) if v]})")
    return counted, ok, notes


def main(argv=None) -> int:
    paths = [Path(a) for a in (argv if argv is not None else sys.argv[1:])]
    if len(paths) < 2 or len(paths) % 2:
        print(__doc__)
        return 2
    tot = bad = 0
    for i in range(0, len(paths), 2):
        counted, ok, notes = check_pair(paths[i].read_bytes(), paths[i + 1].read_bytes())
        tot += counted
        bad += counted - ok
        print(f"{paths[i].name} -> {paths[i + 1].name}: {counted} new picks, {ok} with a model weight" +
              ("".join("\n    " + n for n in notes)))
    print(f"total: {tot} picks, {bad} without a model weight")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
