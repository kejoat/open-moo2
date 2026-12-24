# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
"""Reads data/rules/<set>/combat.rules into the combat model's rule structs (issue #120).

`read_rules(path)` returns (combat.Rules, ground.GroundRules, armour_bonus list); the file is written by
`combat_rules_gen.py` and read by the C++ code (sim/combat_rules.cpp) too, so the model and the port share one source
of the numbers.
"""
from __future__ import annotations

from pathlib import Path

import combat as C
import ground as G

DEFAULT = Path(__file__).resolve().parents[2] / "data" / "rules" / "classic-1.31" / "combat.rules"


def parse_tables(path: Path = DEFAULT) -> dict[str, list[list[int]]]:
    """The named tables of a rules file as rows of numbers."""
    tables: dict[str, list[list[int]]] = {}
    lines = [ln.split("#", 1)[0].strip() for ln in Path(path).read_text(encoding="utf-8").splitlines()]
    lines = [ln for ln in lines if ln]
    i = 0
    while i < len(lines):
        parts = lines[i].split()
        if parts[0] == "table":
            rows = int(parts[2])
            tables[parts[1]] = [[int(v) for v in lines[i + 1 + r].split()] for r in range(rows)]
            i += 1 + rows
        else:
            i += 1
    return tables


def read_rules(path: Path = DEFAULT):
    """A rules file as the combat model's rules object."""
    t = parse_tables(path)
    r = C.Rules()
    r.weapons = [C.Weapon(kind=w[0], reload=w[1], flags=w[2], dmin=w[3], dmax=w[4]) for w in t["combat.weapons"]]
    r.shield_level = t["combat.shield_level"][0]
    r.net_chance = t["combat.net_chance"][0]
    r.computer_attack = t["combat.computer_attack"][0]
    hull = t["combat.hull"]
    r.hull_beams, r.hull_missiles, r.hull_specials, r.hull_bombs, r.hull_defence, r.hull_hp = (
        [h[k] for h in hull] for k in range(6))
    r.component_kind = [c[0] for c in t["combat.component"]]
    r.component_value = [c[1] for c in t["combat.component"]]
    g = G.GroundRules()
    g.armour_tech, g.armour_a, g.armour_b = ([a[k] for a in t["ground.armour"]] for k in range(3))
    g.rifle_tech, g.rifle_a, g.rifle_b = ([a[k] for a in t["ground.rifle"]] for k in range(3))
    g.shield_tech, g.shield_a, g.shield_b = ([a[k] for a in t["ground.shield"]] for k in range(3))
    (g.other_armour_a, g.other_armour_b, g.other_rifle_a, g.other_rifle_b, g.other_shield_a,
     g.other_shield_b) = t["ground.no_player"][0]
    return r, g, t["combat.armour_bonus"][0]
