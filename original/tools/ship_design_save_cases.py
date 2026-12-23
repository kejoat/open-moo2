# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated parity test of the ship design port (issue #148) from the player's own saves.

    py -3 -I original/tools/ship_design_save_cases.py --save-dir DIR --out local/tmp/ship-design-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the model (ship_design.py, ship_design_ai.py) runs stages on the player and ship
tables of the save (after the original's load fix-ups), with the generator state of the save, the current player 0, no
speed-bonus flag and invented hull names (the texts are the player's own data and never part of the comparison):

    stage strategic   update_strategic_designs of every empire (Tactical Combat off)
    stage ships       update_strategic_ship of every ship
    stage refresh     update_player_ship_designs of every empire with Tactical Combat on (humans follow the best equipment)
    stage ai          refresh_ai_designs of every empire that is no human (the AI's design routine, difficulty 2)
    stage template    initial_template of every design slot of every empire (the list: costs, space, speed)
    stage structure   ship_armour_hits of every ship, hull_structure of every hull class for every empire

Case file lines (same layout as movement_save_cases.py): save NAME / stage NAME / skip / rng N / d TABLE POS VALUE (tables:
players, ships) / list v1 v2 ... / end. The file holds values derived from the player's saves: keep it under local/, never
commit it. The test tests/sim/ship_design_save_parity_test.cpp reads it with OPENMOO2_DESIGN_CASES=<file> and MOO2_SAVE_DIR.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
import ship_design as S  # noqa: E402
import ship_design_ai as A  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from ship_design_unit_cases import HULL_NAMES, RULES, Strict  # noqa: E402

SEED_OFFSET = 0x257


def case(path: Path):
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    seed = int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little")
    lines = [f"save {path.name}"]
    g0 = E.Game.from_save(data)
    n_players, n_ships = g0.num_players, g0.num_ships

    def stage(name, body):
        """Runs one stage on the save and records the result."""
        g = E.Game.from_save(data)
        w = S.World(RULES, Strict(g.players.data), 0, 8, 0, 35000)
        ships = Strict(g.ships.data)
        rng = Moo2Rng(seed)
        before = [bytes(w.p), bytes(ships)]
        try:
            lst = body(w, ships, rng)
        except (IndexError, ValueError, ZeroDivisionError, KeyError, OverflowError):
            lines.extend([f"stage {name}", "skip"])
            return
        lines.extend([f"stage {name}", f"rng {rng.state}"])
        for t, (a, b) in enumerate(zip(before, [w.p, ships])):
            lines.extend(f"d {t} {i} {b[i]}" for i in range(len(a)) if a[i] != b[i])
        lines.append("list " + " ".join(map(str, lst)))

    def strategic(w, ships, rng):
        w.globals["tactical_off"] = 1
        for p in range(n_players):
            S.update_strategic_designs(w, p, HULL_NAMES)
        return []

    def per_ship(w, ships, rng):
        w.globals["tactical_off"] = 1
        for i in range(n_ships):
            S.update_strategic_ship(w, ships, i)
        return []

    def refresh(w, ships, rng):
        w.globals["tactical_off"] = 0
        for p in range(n_players):
            S.update_player_ship_designs(w, p, ships, n_ships, HULL_NAMES)
        return []

    def ai(w, ships, rng):
        for p in range(n_players):
            if w.p[p * S.PLAYER_REC + S.P_CONTROL] != 100:
                A.refresh_ai_designs(w, rng, p, ships, n_ships, HULL_NAMES, g0.difficulty, 0)
        return []

    def template(w, ships, rng):
        out = []
        for p in range(n_players):
            for slot in range(6):
                t = S.initial_template(w, p, slot)
                out += [S.g32(t, S.T_COST), S.g32(t, S.T_SPACE_USED), S.g32(t, S.T_HULL_SPACE), t[S.T_SPEED]]
        return out

    def structure(w, ships, rng):
        out = [S.ship_armour_hits(w, bytes(ships), i) for i in range(n_ships)]
        for p in range(n_players):
            out += [S.hull_structure(w, h, 0, p) for h in range(9)]
        return out

    for name, body in (("strategic", strategic), ("ships", per_ship), ("refresh", refresh), ("ai", ai),
                       ("template", template), ("structure", structure)):
        stage(name, body)
    lines.append("end")
    return lines


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--limit", type=int, default=0, help="at most this many saves (0 = all)")
    a = ap.parse_args()
    out, n = [], 0
    for path in sorted(a.save_dir.glob("*.GAM")):
        lines = case(path)
        if lines is not None:
            out.extend(lines)
            n += 1
        if a.limit and n >= a.limit:
            break
    a.out.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
    print(f"{n} saves -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
