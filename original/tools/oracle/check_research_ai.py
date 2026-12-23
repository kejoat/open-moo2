# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the AI's research choice: original/tools/research.py against the original's routines (issue #80).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_research_ai.py [--exe PATH] [-n 3000]
        [--seed 1] [--control]

Per case 1..5 random player records are poked into the emulator (random field/app states, race bytes, personality,
selectors, difficulty, stardate, options), then the original's choice routine (and the start-of-turn wrapper that stores
the pick) run and the result, the whole player records and the RNG state are compared with the Python model. The
12 per-kind "best tier of the other players" globals the routine fills are compared as well, and the value routine is
checked per app. `--control` runs the same cases against a model with one rule value changed and EXPECTS mismatches
(exit 0 only when it finds some): this shows that the check can fail. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import dataclasses
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import research as R  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle import check_research as C  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

ADDR = dict(choose=0xFD335, select=0xDC288, value=0xFC845, rivals=0xFD219)
G_DIFFICULTY, G_STARDATE, G_PLAYERS, G_RIVALS = 0x191CB0, 0x18AFD8, 0x191998, 0x1A310C
KIND_WEIGHT, TIER_FACTOR = 0x175196, 0x17B60C
REC = R.REC_SIZE


def read_ai_tables(o: Oracle) -> R.AiTables:
    """The AI's research weights read from the EXE."""
    kw = o.read(KIND_WEIGHT, 42 * 2)
    tf = o.read(TIER_FACTOR, 23 * 4)
    return R.AiTables(tuple(kw[0::2]), tuple(kw[1::2]), struct.unpack("<23I", tf))


def rand_world(rng: random.Random, t: R.Tables) -> list:
    """1..5 random player records; apps without a field (0xFFFF) never get a state (the original reads before the
    table for them and no real record has one)."""
    recs = []
    for _ in range(rng.randrange(1, 6)):
        rec = C.rand_rec(rng, t, "low")
        for a in range(212):
            if t.app_field[a] == -1:
                rec[R.OFF_APP_STATE + a] = 0
        if rng.random() < 0.6:
            for f in sorted(R.SPECIAL_FIELDS):
                rec[R.OFF_FIELD_STATE + f] = 3
        # fields the AI looks at: more researchable ones with selectable apps
        for f in range(1, 0x4B):
            if rng.random() < 0.25:
                rec[R.OFF_FIELD_STATE + f] = 2
        for a in range(212):
            if t.app_field[a] != -1 and rng.random() < 0.3:
                rec[R.OFF_APP_STATE + a] = 1
        if rng.random() < 0.06:                       # nothing selectable: the repeatable-field fallback
            for a in range(212):
                if rec[R.OFF_APP_STATE + a] == 1:
                    rec[R.OFF_APP_STATE + a] = 0
        rec[R.OFF_PERSONALITY] = rng.choice([0, 1, 2, 3, 4, 5, 6, 100, rng.randrange(256)])
        rec[R.OFF_GOAL_A] = rng.choice([0, 1, 2, 3, 4, rng.randrange(256)])
        rec[R.OFF_GOAL_B] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, rng.randrange(256)])
        for off in list(range(0x8A0, 0x8BC)):
            rec[off] = rng.choice([0, 0, 1, 0xFF, rng.randrange(256)])
        rec[R.OFF_GOVERNMENT] = rng.choice([0, 1, 2, 3, 4, 5, 6, 7, 0x80, 0xFF, rng.randrange(256)])
        rec[R.OFF_GAIN_FLAG] = rng.choice([0, 1])
        recs.append(rec)
    return recs


def poke_world(o: Oracle, recs: list, opts: R.Options, state: int) -> None:
    """Writes several player records and the options."""
    for i, rec in enumerate(recs):
        o.write(C.PLAYER + i * REC, bytes(rec))
    o.write(C.G_RESTRICT, bytes([opts.tactical_combat_off]))
    o.write(C.G_FLAG34, bytes([opts.invader_attacks]))
    o.write(G_DIFFICULTY, bytes([opts.difficulty]))
    o.w32(G_STARDATE, opts.stardate_x10)
    o.w16(G_PLAYERS, len(recs))
    o.write(G_RIVALS, bytes(24))
    o.w32(C.RNG_STATE, state)


def run(args) -> int:
    """Runs the checks of the AI's research choice."""
    o = Oracle.from_exe(args.exe)
    C.setup(o)
    t = C.read_tables(o)
    ai = read_ai_tables(o)
    if args.control:                       # one changed rule value: the check has to notice
        w = list(ai.kind_weight)
        w[3] += 1
        tf = list(ai.tier_factor)
        tf[5] += 1
        t_ai = dataclasses.replace(ai, kind_weight=tuple(w), tier_factor=tuple(tf))
    else:
        t_ai = ai
    rng = random.Random(args.seed)
    counts: dict = {}
    bad: list = []
    for _ in range(args.count):
        recs = rand_world(rng, t)
        p = rng.randrange(len(recs))
        opts = R.Options(tactical_combat_off=rng.choice([0, 0, 1]), invader_attacks=rng.choice([0, 1]),
                         difficulty=rng.choice([0, 1, 2, 3, 4, 4]),
                         stardate_x10=rng.choice([35000, 35100, 35149, 35150, 34999, 36000, rng.randrange(65536)]))
        state = rng.getrandbits(32)
        poke_world(o, recs, opts, state)
        # the 12 globals
        o.call(ADDR["rivals"], eax=p)
        got = struct.unpack("<12H", o.read(G_RIVALS, 24))
        want = R.rival_tiers(recs, p, t)
        counts["rivals"] = counts.get("rivals", 0) + 1
        if got != want:
            bad.append(("rivals", p, got, want))
        # value routine of one app
        a = rng.choice([x for x in range(1, 212) if t.app_field[x] != -1])
        poke_world(o, recs, opts, state)
        o.call(ADDR["rivals"], eax=p)                  # the value routine reads the globals of the line above
        r = o.call(ADDR["value"], eax=p, edx=a)
        counts["value"] = counts.get("value", 0) + 1
        try:
            wv = R.tech_value(recs, p, a, t, t_ai, opts, R.rival_tiers(recs, p, t))
            if r.eax != wv:
                bad.append(("value", a, hex(r.eax), hex(wv)))
        except ValueError:
            counts["skipped"] = counts.get("skipped", 0) + 1
        # the choice
        m = Moo2Rng(state)
        try:
            want_app = R.ai_choose_target_app(recs, p, t, t_ai, opts, m)
        except (RuntimeError, ValueError) as e:
            # the model refuses where the original would loop for ever: confirm that it really does not return
            poke_world(o, recs, opts, state)
            try:
                o.call(ADDR["choose"], eax=p, max_insn=400_000)
                bad.append(("hang-not-confirmed", p, str(e)))
            except OracleError:
                counts["hang_confirmed"] = counts.get("hang_confirmed", 0) + 1
            continue
        poke_world(o, recs, opts, state)
        try:
            r = o.call(ADDR["choose"], eax=p, max_insn=3_000_000)
        except OracleError:
            counts["original_hang"] = counts.get("original_hang", 0) + 1
            continue
        counts["choose"] = counts.get("choose", 0) + 1
        gstate = o.r32(C.RNG_STATE)
        if (r.eax & 0xFFFF) != (want_app & 0xFFFF) or gstate != m.state:
            bad.append(("choose", p, hex(r.eax & 0xFFFF), hex(want_app & 0xFFFF), hex(gstate), hex(m.state)))
        kind = "  (repeatable-field app)" if want_app > 0xCB or want_app < 0 else "  (weighted pick)"
        counts[kind] = counts.get(kind, 0) + 1
        if o.read(C.PLAYER, len(recs) * REC) != b"".join(bytes(x) for x in recs):
            bad.append(("choose-changed-records", p))
        # the start-of-turn wrapper (stores the pick and the field)
        w = [bytearray(x) for x in recs]
        m2 = Moo2Rng(state)
        try:
            R.ai_select_target(w, p, t, t_ai, opts, m2)
        except (RuntimeError, ValueError):
            continue
        if w[p][R.OFF_TARGET_APP] == 0xFF:
            continue
        poke_world(o, recs, opts, state)
        try:
            o.call(ADDR["select"], eax=C.PLAYER + p * REC, edx=p, max_insn=3_000_000)
        except OracleError:
            continue
        counts["select"] = counts.get("select", 0) + 1
        if o.read(C.PLAYER, len(recs) * REC) != b"".join(bytes(x) for x in w) or o.r32(C.RNG_STATE) != m2.state:
            bad.append(("select", p))
    for k, v in sorted(counts.items()):
        print(f"{k:22s} {v}")
    print(f"mismatches: {len(bad)}")
    for name in sorted({b[0] for b in bad}):
        print(f"  {name}: {sum(1 for b in bad if b[0] == name)}")
    for b in sorted(bad, key=lambda x: x[0])[:12]:
        print("MISMATCH", b)
    if args.control:
        print("negative control: mismatches expected ->", "OK" if bad else "FAILED (none found)")
        return 0 if bad else 1
    return 0 if not bad else 1


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(C.default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true", help="negative control: change one rule value, expect mismatches")
    a = ap.parse_args(argv)
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    return run(a)


if __name__ == "__main__":
    sys.exit(main())
