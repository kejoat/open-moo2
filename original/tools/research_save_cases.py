# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated research parity test (issue #121) from the player's own saves.

    py -3 -I original/tools/research_save_cases.py --save-dir DIR --out local/tmp/research-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the model (research.py, numbers from data/rules/classic-1.31/research.rules) runs
three things on the player records of the save, with the options and the generator state taken from the save:

    stage turn      one research turn: check_breakthrough for the players last to first
    stage ai        the start-of-turn target choice of every AI empire (player byte +0x28 not 100), in order
    stage human     the list the choice dialog offers each human empire (+0x28 = 100)

Case file lines (`error` = the model raised RuntimeError: the original would not terminate):

    save NAME
    stage turn|ai
    error                             (optional; no changes follow)
    rng N                             (generator state after the stage)
    effect KIND PLAYER VALUE
    d PLAYER OFFSET VALUE             (changed record byte)
    stage human
    human PLAYER N v1 v2 ... vN       (column, field, apps ... flattened; `human PLAYER error`)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/research_save_parity_test.cpp reads it with OPENMOO2_RESEARCH_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
import research as R  # noqa: E402
import research_rules as RR  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from save_layout import (OPT_CIV, OPT_DIFFICULTY, OPT_INVADERS, OPT_TACTICAL_OFF, SEED_OFFSET,  # noqa: E402
                         STARDATE_OFFSET)
from research_unit_cases import EFFECT  # noqa: E402


def diff_lines(before: list, after: list) -> list:
    """The bytes of the player records that changed, as case lines."""
    return [f"d {i} {o} {b[o]}" for i, (a, b) in enumerate(zip(before, after)) for o in range(R.REC_SIZE) if a[o] != b[o]]


def case(path: Path, t: R.Tables, ai: R.AiTables) -> list | None:
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    g = E.Game.from_save(data)
    n = g.num_players
    start = [bytes(g.players.record(i)) for i in range(n)]
    opts = R.Options(tactical_combat_off=data[OPT_TACTICAL_OFF], invader_attacks=data[OPT_INVADERS],
                     civilization_level=data[OPT_CIV], difficulty=data[OPT_DIFFICULTY],
                     stardate_x10=int.from_bytes(data[STARDATE_OFFSET:STARDATE_OFFSET + 4], "little"))
    seed = int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little")
    lines = [f"save {path.name}"]

    def stage(name, body):
        """Runs one stage on a copy of the records and records it."""
        recs = [bytearray(r) for r in start]
        rng, fx = Moo2Rng(seed), R.Effects()
        try:
            body(recs, rng, fx)
        except RuntimeError:
            lines.extend([f"stage {name}", "error"])
            return
        lines.extend([f"stage {name}", f"rng {rng.state}"])
        lines.extend(f"effect {EFFECT[e[0]]} 0 {e[1] if len(e) > 1 else 0}" for e in fx.log)
        lines.extend(diff_lines(start, recs))

    def turn(recs, rng, fx):
        for p in range(n - 1, -1, -1):
            R.check_breakthrough(recs[p], t, opts, rng, fx)

    def ai_stage(recs, rng, fx):
        for p in range(n):
            if recs[p][R.OFF_PERSONALITY] != 100:
                R.ai_select_target(recs, p, t, ai, opts, rng)

    stage("turn", turn)
    try:
        stage("ai", ai_stage)
    except (ValueError, IndexError):
        return None
    lines.append("stage human")
    for p in range(n):
        if start[p][R.OFF_PERSONALITY] == 100:
            try:
                lst = []
                for col, f, apps in R.human_choices(bytearray(start[p]), t):
                    lst += [col, f, len(apps)] + list(apps)
                lines.append(f"human {p} {len(lst)} " + " ".join(map(str, lst)))
            except RuntimeError:
                lines.append(f"human {p} error")
    return lines + ["end"]


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    t, ai = RR.load()
    n = 0
    with a.out.open("w", encoding="utf-8", newline="\n") as f:
        for path in sorted(a.save_dir.glob("*")):
            if path.is_file():
                lines = case(path, t, ai)
                if lines:
                    f.write("\n".join(lines) + "\n")
                    n += 1
    print(f"{n} saves -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
