# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated parity test of fleet movement (issue #139) from the player's own saves.

    py -3 -I original/tools/movement_save_cases.py --save-dir DIR --out local/tmp/movement-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the model (movement.py) runs six stages on the tables of the save (after the
original's load fix-ups), with the generator state and the game mode of the save (the hyperspace-flux switch is not in a save: off); the nebula pictures are not in a
save, so there are none:

    stage pass      movement_pass (every ship in mode 1 or 2 takes one turn)
    stage empires   update_empires (supply range, best drive and parsecs per turn of every empire)
    stage etas      recompute_etas for every empire (-1)
    stage plan      plan_trip of every group (the ships of one empire in orbit at one star, the first four groups) to every
                    star and the extra map point; the trips are the list, nothing is changed
    stage order     the first four groups are ordered to the star (first star + 7) modulo the star count (plan + order)
    stage recall    recall_pass (supply recall, then the retreat pass)
    stage retreat   every third ship in orbit is put in mode 9, then retreat_pass

Case file lines (same layout as leaders_save_cases.py):

    save NAME
    stage NAME
    skip                       (the model raised: outside the tables, nothing is compared)
    error                      (the model's trip loop did not end)
    rng N
    effect v1 v2 ...
    d TABLE POS VALUE          (changed table byte; tables: players, ships, stars, leaders, colonies, planets)
    list v1 v2 ...             (values returned: the trips, then the empires' "moved" flags)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/movement_save_parity_test.cpp reads it with OPENMOO2_MOVEMENT_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import economy as E  # noqa: E402
import movement as M  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from movement_unit_cases import Strict, effect_row  # noqa: E402

SEED_OFFSET = 0x257
MODE_OFFSET = 0x2D         # the game mode byte of the header (docs/re/hotseat.md); the hyperspace-flux switch is not in a save: 0
MAX_GROUPS = 4


def groups_of(w: M.World) -> list:
    """The first groups: the ships of one empire in orbit at one star (slot order), by the slot of their first ship."""
    out, used = [], set()
    for i in range(w.n_ships):
        if i in used or w.lb(i, M.S_MODE) != 0 or w.sb(i, M.S_OWNER) >= 8 or w.sb(i, M.S_OWNER) < 0:
            continue
        star = M.s16(w.l16(i, M.S_TRIP))
        if not 0 <= star < M.STAR_COUNT_LIMIT:
            continue
        grp = [j for j in range(w.n_ships) if w.lb(j, M.S_MODE) == 0 and w.sb(j, M.S_OWNER) == w.sb(i, M.S_OWNER)
               and M.s16(w.l16(j, M.S_TRIP)) == star]
        used.update(grp)
        out.append(grp)
        if len(out) == MAX_GROUPS:
            break
    return out


def case(path: Path):
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    seed = int.from_bytes(data[SEED_OFFSET:SEED_OFFSET + 4], "little")
    lines = [f"save {path.name}"]

    def world() -> M.World:
        """The movement model's world on the save's tables."""
        g = E.Game.from_save(data)
        stars = Strict(g.stars.data + bytes(M.REC_STAR))              # the extra map point record
        return M.World(Strict(g.players.data), Strict(g.ships.data), stars, Strict(g.leaders.data),
                       Strict(g.colonies.data), Strict(g.planets.data), g.num_ships, g.num_stars, g.num_players,
                       g.num_colonies, [], data[MODE_OFFSET], 0, Strict(8), [], Moo2Rng(seed))

    def stage(name, body):
        """Runs one stage and records what changed."""
        w = world()
        tabs = [w.players, w.ships, w.stars, w.leaders, w.colonies, w.planets]
        before = [bytes(t) for t in tabs]
        lst, err = [], False
        try:
            lst = body(w)
        except RuntimeError:
            err = True
        except (IndexError, ValueError, ZeroDivisionError, KeyError, OverflowError):
            lines.extend([f"stage {name}", "skip"])
            return
        lines.append(f"stage {name}")
        if err:
            lines.append("error")
            return
        lines.append(f"rng {w.rng.state}")
        lines.extend("effect " + " ".join(map(str, effect_row(e))) for e in w.effects)
        for t, (a, b) in enumerate(zip(before, tabs)):
            lines.extend(f"d {t} {i} {b[i]}" for i in range(len(a)) if a[i] != b[i])
        lines.append("list " + " ".join(map(str, lst + list(w.moved))))

    def body_pass(w):
        M.movement_pass(w)
        return []

    def body_empires(w):
        M.update_empires(w)
        return []

    def body_etas(w):
        M.recompute_etas(w, -1)
        return []

    def body_plan(w):
        out = []
        for grp in groups_of(w):
            for dest in range(w.n_stars + 1):
                out += list(M.plan_trip(w, grp, dest))
        return out

    def body_order(w):
        out = []
        for grp in groups_of(w):
            dest = (M.s16(w.l16(grp[0], M.S_TRIP)) + 7) % max(1, w.n_stars)
            tr = M.plan_trip(w, grp, dest)
            M.set_destination(w, grp, dest, bytes(tr))
            out += list(tr)
        return out

    def body_recall(w):
        M.recall_pass(w)
        return []

    def body_retreat(w):
        n = 0
        for i in range(w.n_ships):
            if w.lb(i, M.S_MODE) == 0:
                if n % 3 == 0:
                    w.set8(i, M.S_MODE, M.MODE_RETREAT)
                n += 1
        M.retreat_pass(w, w.rng)
        return []

    for name, body in (("pass", body_pass), ("empires", body_empires), ("etas", body_etas), ("plan", body_plan),
                       ("order", body_order), ("recall", body_recall), ("retreat", body_retreat)):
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
