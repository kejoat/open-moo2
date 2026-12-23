# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Check the model of the turn application (economy.py) against a before/after pair of the turn harness.

    py -3 -I original/tools/economy_turn.py BEFORE.GAM AFTER.GAM [--rng-before N --rng-after N | --run-json run.json]
        [--max-steps 2000000] [--json]

The harness (original/tools/turncmp) saves the game before and after one turn and records the generator state before
the turn and after it (run.json). The turn's colony step starts somewhere inside that stream, so the tool tries every
generator state between the two (the stream is a plain linear congruential sequence), runs `apply_all_colony_changes`
of the model on the "before" save and reports the states for which every colony of the "after" save is reproduced
exactly (population list, accumulators, integration state, ground forces, production progress and queue). Exit code 0
when at least one state matches. Needs the owner's own saves (never committed).
"""
from __future__ import annotations

import argparse
import copy
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import ai_colonies as AC  # noqa: E402
import ai_data as AD  # noqa: E402
import economy as E  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402

SEED_OFFSET = 0x257            # generator state inside a save file
COMPARED = ((0x0A, 1), (0xB4, 20), (0xDC, 1), (0x115, 4), (0x123, 2), (0x125, 2), (0x12C, 2), (0x12E, 2), (0x130, 6))


def apply_all(g: "E.Game", spy_added: bool = False) -> None:
    """Applies the turn's colony rules to every colony."""
    for c in range(g.num_colonies):
        if g.colonies.i8(c, 0) != -1 and g.colonies.u8(c, 6) == 0:
            E.apply_colony_changes(g, c, True, spy_added)


QUEUE_FIELDS = (0x115, 0x123, 0x125)     # compared only when nothing but the turn changed the queue


DATA_PASS = True      # run the AI data pass first (priority flags of the buying step, #127)
PLANNER = True       # run the AI planner model (jobs of the AI colonies) before the colony step (#122)


def run_planner(g: "E.Game", freighters: "dict[int, bool] | None" = None) -> None:
    """The AI planner of one turn for every AI empire (highest index first). Its random draws use a throw-away
    generator (the draws between the planner and the colony step are not known); the freighter top-up, which changes
    the food shipping, is forced from `freighters` (empire -> happened) when given."""
    keep = g.rng.state
    g.rng.state = 0x12345
    data = AD.compute(g) if DATA_PASS else None
    for p in range(g.num_players - 1, -1, -1):
        if g.is_ai(p):
            ai = AC.Ai(g, p)
            ai.freighter_hint = (freighters or {}).get(p, False)
            if data is not None:         # colonies an enemy ship is about to reach are bought first
                ai.priority = {c: data.colony_info[c * 7 + 5] for c in range(g.num_colonies)}
            ai.collect()
            ai.before_jobs()
            ai.jobs()
    g.rng.state = keep


def colony_signature(g: "E.Game", c: int, queue: bool = True) -> bytes:
    """The compared fields of a colony; the pops as a sorted list (the game reorders pops by job elsewhere; the jobs of
    AI colonies are changed by the AI planner before the step, so only their other bits are compared)."""
    col = g.colonies
    out = bytearray()
    for off, n in COMPARED:
        if queue or off not in QUEUE_FIELDS:
            out += bytes(col.data[col.off(c, off):col.off(c, off) + n])
    mask = ~0x180 if g.is_ai(g.owner(c)) and not PLANNER else ~0
    out += b"".join((w & mask).to_bytes(4, "little") for w in sorted(g.pops(c), key=lambda w: w & mask))
    return bytes(out)


def queue_edited(before: "E.Game", model: "E.Game", after: "E.Game", c: int) -> bool:
    """The queue head changed between the saves although the model left it alone: an order of the player or of the
    AI planner (which runs before the colony step), not the turn step."""
    q = lambda g: g.colonies.u16(c, 0x115)  # noqa: E731
    return q(model) == q(before) and q(after) != q(before)




def diff(model: "E.Game", after: "E.Game", before: "E.Game") -> list[int]:
    """Colonies whose result differs. Skipped: colonies where the model reports an automatic build choice (the
    original's builder picks a new item, not modelled) and colonies whose queue holds a ship item in the "after" save
    that the model did not put there (ship orders come from code outside the colony step)."""
    return [c for c in range(model.num_colonies)
            if model.colonies.i8(c, 0) != -1 and after.colonies.i8(c, 0) == model.colonies.i8(c, 0)
            and c not in skipped(model, after)
            and colony_signature(model, c, not queue_edited(before, model, after, c))
            != colony_signature(after, c, not queue_edited(before, model, after, c))]


def skipped(model: "E.Game", after: "E.Game") -> set[int]:
    """Colonies the comparison leaves out because the model does not handle them."""
    auto = {e[1] for e in model.effects if e[0] in ("autobuild", "ship_completion")}
    ship = {c for c in range(model.num_colonies) if model.colonies.i8(c, 0) != -1
            and after.colonies.i16(c, 0x115) < -99 and model.colonies.i16(c, 0x115) >= -99}
    return auto | ship


def freighter_hints(before: "E.Game", after: "E.Game") -> "dict[int, bool]":
    """Whether an AI empire's freighter top-up (+5 freighters) happened this turn: its freighter count rose and no
    colony of it completes a freighter item (which would explain the rise)."""
    out = {}
    for p in range(before.num_players):
        building = any(before.owner(c) == p and before.colonies.u16(c, 0x115) == 0xFFF1 for c in range(before.num_colonies))
        out[p] = after.players.u16(p, 0x36) > before.players.u16(p, 0x36) and not building
    return out


def planned(g: "E.Game", freighters: "dict[int, bool] | None" = None) -> "E.Game":
    """The game state when the colony step starts: the whole colony pass of the loaded save, then (when modelled) the
    AI planner of the turn. It does not depend on the generator state, so a search computes it once."""
    g = copy.deepcopy(g)
    E.all_colony_calculations(g)    # the game recomputes the colony pass when a save is loaded
    if PLANNER:
        run_planner(g, freighters)
    return g


def run_turns(g: "E.Game", turns: int, start: "E.Game | None" = None) -> None:
    """`turns` turn ends of the economy: the AI planner, then apply growth and production and recompute the whole
    colony pass. `start` is the planned state of the first turn (see `planned`); `g` receives the result."""
    if start is not None:
        g.colonies.data[:], g.players.data[:] = start.colonies.data, start.players.data
    else:
        g.__dict__.update(planned(g).__dict__)
    for t in range(turns):
        if t:
            if PLANNER:
                run_planner(g)
        apply_all(g)
        E.all_colony_calculations(g)


def search(before: bytes, after: bytes, rng_before: int, rng_after: int, max_steps: int, turns: int = 1) -> dict:
    """Try every generator state between the two saves as the start of the colony step; the result lists, for the
    best state, which colonies are reproduced (`exact`), differ (`bad`, split into empires of the human player and AI
    empires) and were skipped, and for how many states every colony matched."""
    gb, ga = E.Game.from_save(before), E.Game.from_save(after)
    rng = Moo2Rng(rng_before)
    states, n = [rng.state], 0
    while rng.state != rng_after and n < max_steps:
        rng.step()
        states.append(rng.state)
        n += 1
    if rng.state != rng_after:
        return {"error": f"after state {rng_after:#x} not reached within {max_steps} steps"}
    counted = [c for c in range(gb.num_colonies) if gb.colonies.i8(c, 0) != -1
               and ga.colonies.i8(c, 0) == gb.colonies.i8(c, 0)]
    all_exact, best = [], None
    hints = freighter_hints(gb, ga)
    base = planned(gb, hints)
    for k, st in enumerate(states):
        g = copy.deepcopy(gb)
        g.rng.state = st
        run_turns(g, turns, base)
        edited = [c for c in counted if queue_edited(gb, g, ga, c)
                  and 0xFFFD in (gb.colonies.u16(c, 0x115), ga.colonies.u16(c, 0x115))]
        if edited:      # a housing project was started / dropped first (growth depends on it): recompute from the new queue
            ge = copy.deepcopy(gb)
            for c in edited:
                ge.colonies.data[ge.colonies.off(c, 0x115):ge.colonies.off(c, 0x115) + 14] = \
                    ga.colonies.data[ga.colonies.off(c, 0x115):ga.colonies.off(c, 0x115) + 14]
            g = copy.deepcopy(gb)
            g.rng.state = st
            run_turns(g, turns, planned(ge, hints))
        bad = diff(g, ga, gb)
        if not bad:
            all_exact.append(k)
        if best is None or len(bad) < len(best[1]):
            best = (k, bad, sorted(skipped(g, ga)))
    k, bad, skip = best
    human = [c for c in bad if gb.is_ai(gb.owner(c)) is False]
    return {"steps": n, "colonies": len(counted), "exact_states": all_exact, "best_state": k,
            "bad": bad, "bad_human": human, "skipped": skip,
            "exact": len(counted) - len(bad) - len(skip), "rng_used": len(all_exact) < len(states)}


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("before", type=Path)
    ap.add_argument("after", type=Path)
    ap.add_argument("--run-json", type=Path, help="run.json of the harness run (rng_before_turn, rng_after_turn); "
                    "default: the states stored in the two saves")
    ap.add_argument("--rng-before", type=lambda s: int(s, 0))
    ap.add_argument("--rng-after", type=lambda s: int(s, 0))
    ap.add_argument("--turns", type=int, default=1, help="turn ends between the two saves (the generator stream is "
                    "then only searched for the first of them, the rest continues from the model's own state)")
    ap.add_argument("--max-steps", type=int, default=2_000_000)
    ap.add_argument("--json", action="store_true")
    a = ap.parse_args(argv)
    rb, ra = a.rng_before, a.rng_after
    if a.run_json:
        meta = json.loads(a.run_json.read_text())
        rb, ra = meta["rng_before_turn"], meta["rng_after_turn"]
    before, after = a.before.read_bytes(), a.after.read_bytes()
    if rb is None or ra is None:        # a save holds the generator state at +0x257
        rb, ra = (int.from_bytes(x[SEED_OFFSET:SEED_OFFSET + 4], "little") for x in (before, after))
    res = search(before, after, rb, ra, a.max_steps, a.turns)
    if a.json:
        print(json.dumps(res))
    elif "error" in res:
        print(res["error"])
    else:
        print(f"{a.before.name}: {res['colonies']} colonies, {res['steps']} generator steps; best start state "
              f"{res['best_state']}: {res['exact']} exact, {len(res['skipped'])} skipped (automatic build / ship), "
              f"unexplained {res['bad']}" + (" (human empire: " + str(res['bad_human']) + ")" if res["bad_human"] else "")
              + ("; the result depends on the generator state" if res["rng_used"] else ""))
    return 0 if not res.get("bad_human") and "error" not in res else 1


if __name__ == "__main__":
    sys.exit(main())
