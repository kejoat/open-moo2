# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated diplomacy and espionage parity test (issue #128) from the player's own saves.

    py -3 -I original/tools/diplomacy_save_cases.py --save-dir DIR --out local/tmp/diplomacy-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the models (diplomacy.py, diplomacy_ai.py, diplomacy_talk.py, espionage.py;
numbers from data/rules/classic-1.31/*.rules) run two stages on the tables of the save, with the options and the generator
state taken from the save and no galaxy lookups (every lookup answers 0 or "nothing"):

    stage dip   the diplomacy turn: pending actions, turn begin, the AI planners, attitude drift, the AI messages to the
                human, turn start
    stage esp   the espionage step of a turn (every AI empire may start spying: the star statistic is set to 1)

Case file lines (`error` = the model raised RuntimeError: the original would not terminate):

    save NAME
    stage dip|esp
    error                             (optional; no changes follow)
    rng N                             (generator state after the stage)
    effect V1 V2 ...                  (the effects in order; diplomacy: 0 a b = an offer queued, espionage: kind, values)
    skills V0 ... V15                 (espionage only)
    d PLAYER OFFSET VALUE             (changed player record byte)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/diplomacy_save_parity_test.cpp reads it with OPENMOO2_DIPLOMACY_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import diplomacy as D  # noqa: E402
import diplomacy_ai as AI  # noqa: E402
import diplomacy_rules as DR  # noqa: E402
import diplomacy_unit_cases as U  # noqa: E402
import economy as EC  # noqa: E402
import espionage as E  # noqa: E402
import research as R  # noqa: E402
import research_rules as RR  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from save_layout import (OPT_DIFFICULTY, OPT_GALAXY, OPT_INVADERS, OPT_TACTICAL_OFF, SEED_OFFSET,  # noqa: E402
                         STARDATE_OFFSET)

REC = D.REC


def make_dip(data: bytes, players: bytearray, n: int, tables: D.Tables, rt) -> D.Dip:
    """The diplomacy model on the player table of a save."""
    d = D.Dip(bytearray(players), n, Moo2Rng(int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little")), tables,
              stardate=int.from_bytes(data[STARDATE_OFFSET:STARDATE_OFFSET + 4], "little"), difficulty=data[OPT_DIFFICULTY],
              mode=0, galaxy_size=data[OPT_GALAXY], flux_state=0)
    d.research = rt
    d.tech_options = (data[OPT_TACTICAL_OFF], data[OPT_INVADERS])
    d.seen_systems = lambda a, b: 0
    d.star_offer = lambda g, t, f: -1
    d.star_offer_ok = lambda s, t, g: False
    d.colony_total = lambda e: 0
    d.star_overlap = lambda a, b: 0
    return d


def diff_lines(before: bytes, after: bytes) -> list:
    """The bytes of the player table that changed, as case lines."""
    return [f"d {i // REC} {i % REC} {b}" for i, (a, b) in enumerate(zip(before, after)) if a != b]


def case(path: Path, tables: D.Tables, rt, building_cost: tuple) -> list | None:
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != EC.SAVE_SIZE:
        return None
    g = EC.Game.from_save(data)
    n = g.num_players
    start = bytes(g.players.data)
    lines = [f"save {path.name}"]

    def dip_stage() -> None:
        """The diplomacy part of the turn."""
        d = make_dip(data, bytearray(start), n, tables, rt)
        try:
            D.pending_actions(d)
            D.turn_begin(d)
            AI.ai_planners(d)
            D.attitude_drift(d)
            AI.ai_messages(d)
            D.turn_start(d)
        except RuntimeError:
            lines.extend(["stage dip", "error"])
            return
        lines.extend(["stage dip", f"rng {d.rng.state}"])
        lines.extend(f"effect 0 {e[1]} {e[2]}" for e in d.effects if e[0] == "queue_offer")
        lines.extend(diff_lines(start, bytes(d.t)))

    def esp_stage() -> None:
        """The espionage part of the turn."""
        d = make_dip(data, bytearray(start), n, tables, rt)
        ro = R.Options(tactical_combat_off=data[OPT_TACTICAL_OFF], invader_attacks=data[OPT_INVADERS],
                       difficulty=data[OPT_DIFFICULTY], stardate_x10=d.stardate)
        w = E.World(d, bytearray(g.leaders.data), bytearray(g.colonies.data), g.num_colonies, rt[0], ro, building_cost,
                    [0] * 16, [1] * 8, lambda lid: False)
        try:
            E.turn(w)
        except RuntimeError:
            lines.extend(["stage esp", "error"])
            return
        lines.extend(["stage esp", f"rng {d.rng.state}"])
        lines.extend("effect " + " ".join(map(str, U.esp_effect(e))) for e in w.effects)
        lines.append("skills " + " ".join(map(str, w.skills)))
        lines.extend(diff_lines(start, bytes(d.t)))

    try:
        dip_stage()
        esp_stage()
    except (ValueError, IndexError, ZeroDivisionError, KeyError, TypeError):
        return None
    return lines + ["end"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    rt = RR.load()
    import dataclasses
    tables = dataclasses.replace(DR.load(), tier_rank=(0,) + tuple(rt[0].field_tier))
    cost = tuple(DR.parse((DR.RULES_DIR / "economy.rules").read_text(encoding="utf-8"))["economy.building_cost"][0])
    n = skipped = 0
    with a.out.open("w", encoding="utf-8", newline="\n") as f:
        for path in sorted(a.save_dir.glob("*")):
            if path.is_file():
                lines = case(path, tables, rt, cost)
                if lines:
                    f.write("\n".join(lines) + "\n")
                    n += 1
                else:
                    skipped += 1
    print(f"{n} saves -> {a.out} ({skipped} skipped)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
