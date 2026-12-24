# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Writes the case file of the data-gated parity test of leaders, events, council and end of the game (issue #129) from the
player's own saves.

    py -3 -I original/tools/leaders_save_cases.py --save-dir DIR --out local/tmp/m8-save-cases.txt

For every 1.31 save (208,000 bytes) in DIR the models run four stages on the tables of the save, with the generator state of
the save:

    stage leaders   leaders.turn (AI offers, experience, timers, the offer roll of every empire)
    stage events    events.determine_event then events.turn_effects (fixed stand-ins for the other subsystems' routines)
    stage council   council.hold_council with the human abstaining and accepting, then council.end_check
    stage endgame   endgame.ship_icons_update, then the final score of every empire (race cost record all zero)

The options and globals the stages read are taken from the save at the offsets of save_layout.py; the C++ test has the same
numbers. Not from the save: the winner of the council (it is in no save, a load sets it to "nobody") and, on purpose, the
stardate of the last event and the evaluation counter (fixed inputs, so that an event is due). Case file lines:

    save NAME
    stage NAME
    skip                       (the model raised: outside the tables, nothing is compared)
    rng N
    effect v1 v2 ...
    d TABLE POS VALUE          (changed table byte, tables in the order of the stage)
    list v1 v2 ...             (values returned: council state, final scores)
    end

The file holds values derived from the player's saves: keep it under local/, never commit it. The test
tests/sim/leaders_save_parity_test.cpp reads it with OPENMOO2_LEADERS_CASES=<file> and MOO2_SAVE_DIR=<folder>.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import council as C  # noqa: E402
import council_unit_cases as CU  # noqa: E402
import diplomacy as D  # noqa: E402
import economy as E  # noqa: E402
import endgame as G  # noqa: E402
import events as V  # noqa: E402
import events_unit_cases as EU  # noqa: E402
import leaders as L  # noqa: E402
import leaders_unit_cases as LU  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from save_layout import (COUNCIL_NEXT_TURN, COUNCIL_SESSION, MODE_OFFSET, OPT_EVENTS, OPT_GALAXY, OPT_INVADERS,  # noqa: E402
                         SEED_OFFSET, STAR_COUNT_OFFSET, STARDATE_OFFSET)

NO_WINNER = -1           # the winner of the council after a load
# the stardate of the last event and the evaluation counter: fixed inputs of the stage, so that an event is due
LAST_EVENT_AGO, DELAY = 100, 5


def u16(d, o):
    return int.from_bytes(d[o:o + 2], "little")


def s16(d, o):
    return int.from_bytes(d[o:o + 2], "little", signed=True)


def u32(d, o):
    return int.from_bytes(d[o:o + 4], "little")


def inputs(data) -> dict:
    """The options and globals of a save the stages read."""
    return dict(opt_events=data[OPT_EVENTS], opt_invaders=data[OPT_INVADERS], galaxy_size=data[OPT_GALAXY],
                mode=data[MODE_OFFSET], session=u16(data, COUNCIL_SESSION), next_turn=s16(data, COUNCIL_NEXT_TURN),
                winner=NO_WINNER)


def emit_stage(lines, name, before, after, rng, effects, lst):
    """Writes one stage: generator state, effects and the changed bytes."""
    lines.append(f"stage {name}")
    lines.append(f"rng {rng}")
    for e in effects:
        lines.append("effect " + " ".join(map(str, e)))
    for t, (a, b) in enumerate(zip(before, after)):
        lines.extend(f"d {t} {i} {b[i]}" for i in range(len(a)) if a[i] != b[i])
    if lst:
        lines.append("list " + " ".join(map(str, lst)))


def case(path: Path):
    """The case of one save, None for a file that is not a 1.31 save."""
    data = path.read_bytes()
    if len(data) != E.SAVE_SIZE:
        return None
    seed = u32(data, SEED_OFFSET)
    stardate = u32(data, STARDATE_OFFSET)
    nstars, opts = u16(data, STAR_COUNT_OFFSET), inputs(data)
    lines = [f"save {path.name}"]

    def stage(name, build, body):
        """Runs one stage on a fresh copy of the save and records it."""
        g = E.Game.from_save(data)
        w = build(g)
        before = [bytearray(t) for t in w.tables()]
        try:
            lst = body(w)
        except (IndexError, ValueError, ZeroDivisionError, KeyError, OverflowError):
            lines.extend([f"stage {name}", "skip"])
            return
        rng, fx = w.rng_state(), w.effects()
        emit_stage(lines, name, before, w.tables(), rng, fx, lst)

    class Leaders:
        """The leader part of the turn on a save."""
        def __init__(self, g):
            self.d = D.Dip(t=g.players.data, n=g.num_players, rng=Moo2Rng(seed))
            self.w = L.World(d=self.d, leaders=g.leaders.data, ships=g.ships.data, stars=g.stars.data, nstars=nstars,
                             stardate=stardate)

        def tables(self):
            return [self.d.t, self.w.leaders, self.w.ships, self.w.stars]

        def rng_state(self):
            return self.d.rng.state

        def effects(self):
            return [[LU.EFFECT[e[0]], *[int(x) for x in e[1:]], *([0] * (3 - len(e)))] for e in self.w.effects]

    class Events:
        """The event part of the turn on a save."""
        def __init__(self, g):
            self.g = g
            self.w = V.Ev(g=g, stardate=stardate, difficulty=g.difficulty, opt_events=opts["opt_events"],
                          opt_invaders=opts["opt_invaders"], mode=opts["session"], last_event=stardate - LAST_EVENT_AGO,
                          delay=DELAY, num_stars=nstars, rng=Moo2Rng(seed), hooks=EU.FixedHooks(1))

        def tables(self):
            g = self.g
            return [g.events.data, g.players.data, g.colonies.data, g.planets.data, g.stars.data, g.ships.data,
                    g.leaders.data]

        def rng_state(self):
            return self.w.rng.state

        def effects(self):
            return [EU.flat(e) for e in self.w.effects]

    class Council:
        """The council on a save."""
        def __init__(self, g):
            self.g = g
            n = g.num_players
            self.d = D.Dip(t=g.players.data, n=n, rng=Moo2Rng(seed))
            self.d.mode = opts["session"]
            marked = sum(1 for s in range(nstars) if g.stars.u8(s, 0x14) != 0xFF)
            human = next((p for p in range(n) if g.players.u8(p, 0x28) == 100), 0)
            self.c = C.Council(session=opts["session"], winner=opts["winner"], next_turn=opts["next_turn"],
                               current=human, difficulty=g.difficulty, mode=opts["mode"], star_count=nstars,
                               marked_stars=marked, stardate=stardate,
                               star_marks=[[g.stars.u8(s, 0x67 + p) for p in range(8)] for s in range(nstars)])

        def tables(self):
            return [self.g.players.data]

        def rng_state(self):
            return self.d.rng.state

        def effects(self):
            return [[CU.CEFFECT[e[0]]] + [int(x) for x in e[1:]] for e in self.d.effects]

        def state(self):
            c = self.c
            return [c.session, c.winner, c.next_turn, c.cand[0], c.cand[1], c.side, c.state, c.chosen, c.voter, c.weight,
                    c.total, c.tally[0], c.tally[1], c.cand_votes[0], c.cand_votes[1], self.d.mode, len(c.voters),
                    *c.voters, *c.votes]

    class Endgame:
        """The end of the game on a save."""
        def __init__(self, g):
            human = next((p for p in range(g.num_players) if g.players.u8(p, 0x28) == 100), 0)
            self.w = G.End(g=g, current=human, num_stars=nstars, galaxy_size=opts["galaxy_size"], stardate=stardate,
                           race_costs=bytes(64), spy_hook_may_get=lambda m, t: True)
            self.g = g

        def tables(self):
            g = self.g
            return [g.players.data, g.colonies.data, g.planets.data, g.stars.data, g.leaders.data, g.ships.data]

        def rng_state(self):
            return 0

        def effects(self):
            return [[CU.EEFFECT[e[0]]] + [int(x) for x in e[1:]] for e in self.w.effects]

    def leaders_body(w):
        L.turn(w.w)
        return []

    def events_body(w):
        V.determine_event(w.w)
        V.turn_effects(w.w)
        return []

    def council_body(w):
        C.hold_council(w.d, w.c, 2, 0)
        over = C.end_check(w.d, w.c)
        return w.state() + [int(over)]

    def endgame_body(w):
        G.ship_icons_update(w.w)
        out = []
        for e in range(w.w.n):
            f = G.final_score(w.w, e)
            out += [f[k] for k in ("conquest", "tech", "antares", "orion", "council", "captured", "people", "time",
                                   "total", "percent", "score")]
        return out

    stage("leaders", Leaders, leaders_body)
    stage("events", Events, events_body)
    stage("council", Council, council_body)
    stage("endgame", Endgame, endgame_body)
    lines.append("end")
    return lines


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--save-dir", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    a = ap.parse_args()
    out, n = [], 0
    for path in sorted(a.save_dir.glob("*.GAM")):
        lines = case(path)
        if lines is not None:
            out.extend(lines)
            n += 1
    a.out.write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
    print(f"{n} saves -> {a.out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
