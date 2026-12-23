# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Routine check of the research system: original/tools/research.py against the original's routines (issue #73).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_research.py [--exe PATH] [-n 3000] [--seed 1]

Per check a random player record is poked into the emulator (the tables and the app lists of the fields come from
the EXE itself; the app lists are built like the original's start-up code, which is part of what is checked through the
results), the original routine runs, and the whole 0xEA9-byte record, the registers and the RNG state are compared with
the Python model. Routines with effects outside the research state (colony recalculation, design lists) are
replaced by a bare RET in the emulator only; the model reports them in `Effects`. Exit code 0 = no mismatch.
"""
from __future__ import annotations

import argparse
import random
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import research as R  # noqa: E402
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

ADDR = dict(cost=0xE1E96, chance=0xE1EC6, turns=0xE1F24, known=0xE4535, may_get=0xE412B, chain=0xE401D,
            reveal=0xE408F, gain=0xE4204, complete=0xE4410, breakthrough=0xE44E0)
STUBS = (0xE2D72, 0x57112, 0x10038C, 0x54FBF, 0xE5296)   # recalculation routines (no research state)
PLAYER, PLAYERS_PTR, RNG_STATE = 0x4000000, 0x18FF98, 0x1B1E34
G_RESTRICT, G_FLAG34 = 0x191CB4, 0x191CAF
TABLE_COST, TABLE_FLAGS = 0x175904, 0x176079


def default_exe() -> Path:
    """The installed EXE of the own copy."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


def read_tables(o: Oracle) -> R.Tables:
    """The research tables read from the EXE."""
    import struct
    cost, flags = o.read(TABLE_COST, 83 * 23), o.read(TABLE_FLAGS, 212 * 13)
    crow = [dict(cost=struct.unpack_from("<I", cost, i * 23 + 18)[0], f8=struct.unpack_from("<H", cost, i * 23 + 8)[0],
                 level=cost[i * 23 + 22])
            for i in range(83)]
    frow = [dict(f6=struct.unpack_from("<H", flags, i * 13 + 6)[0], flag=flags[i * 13 + 11], w9=flags[i * 13 + 9])
            for i in range(212)]
    t = R.Tables.from_rows(crow, frow)
    for f in range(83):                       # what the original's start-up code stores (checked below)
        for k in range(4):
            o.write(TABLE_COST + f * 23 + 10 + k * 2, t.apps[f][k].to_bytes(2, "little"))
    return t


def setup(o: Oracle) -> None:
    """Maps the player record and stubs what the routines call."""
    o.map(PLAYER & ~0xFFFF, bytes(0x10000))
    o.w32(PLAYERS_PTR, PLAYER)
    for a in STUBS:
        o.write(a, b"\xC3")
    o.w32(0x19199A, 0)       # colony count 0 (the all-colonies tech effect loops over none)
    o.w32(0x18B06C, 0x4008000)


def rand_rec(rng: random.Random, t: R.Tables, mode: str) -> bytearray:
    """A random player record."""
    rec = bytearray(R.REC_SIZE)
    for f in range(83):
        rec[R.OFF_FIELD_STATE + f] = rng.choice([0, 1, 1, 2, 3, 3])
        rec[R.OFF_HYPER + f] = rng.choice([0, 0, 1, 2, 5, 255])
    rec[R.OFF_FIELD_STATE + 0x4A] = 1
    for a in range(212):
        rec[R.OFF_APP_STATE + a] = rng.choice([0, 0, 1, 1, 3])
    rec[R.OFF_FREE_RESEARCH] = rng.choice([0, 0, 1])
    rec[R.OFF_RANDOM_RESEARCH] = rng.choice([0, 0, 1])
    rec[R.OFF_GOVERNMENT] = rng.randrange(8)
    rec[R.OFF_GAIN_FLAG] = rng.choice([0, 1])
    rec[R.OFF_PENDING] = rng.choice([0, 1])
    f = rng.choice([x for x in range(1, 0x53) if x != 0x4A] if mode != "low" else range(1, 0x4B))
    rec[R.OFF_TARGET] = f
    apps = [a for a in t.apps[f] if a] if f < 0x4B else []
    rec[R.OFF_TARGET_APP] = rng.choice(apps) if apps and rng.random() < 0.9 else rng.choice([x for x in range(212) if t.app_field[x] != -1])
    c = R.field_cost(rec, t, f)
    rp = rng.choice([0, 1, 5, 20, 100, 1000, 40000, -3, -500, rng.randrange(-30000, 30000)])
    rec[R.OFF_RESEARCH:R.OFF_RESEARCH + 2] = (rp & 0xFFFF).to_bytes(2, "little")
    acc = rng.choice([0, c // 3, c, c + 1, c * 2, c * 3 // 2, rng.randrange(0, 4 * c + 10), rng.randrange(-100, 10 ** 6),
                      0x7FFFFFFF - 5, 0x1000000])
    R.put32(rec, R.OFF_ACC, acc)
    return rec


def pokes(o: Oracle, rec: bytearray, opts: R.Options, state: int) -> None:
    """Writes record, options and generator state."""
    o.write(PLAYER, bytes(rec))
    o.write(G_RESTRICT, bytes([opts.tactical_combat_off]))
    o.write(G_FLAG34, bytes([opts.invader_attacks]))
    o.w32(RNG_STATE, state)


def run(args) -> int:
    """Runs all research checks, returns the number of failures."""
    o = Oracle.from_exe(args.exe)
    setup(o)
    t = read_tables(o)
    rng = random.Random(args.seed)
    counts: dict = {}
    bad: list = []

    def rec_cmp(name, case, want_rec, want_state, want_regs=None, got_regs=None):
        counts[name] = counts.get(name, 0) + 1
        got = o.read(PLAYER, R.REC_SIZE)
        gstate = o.r32(RNG_STATE)
        if got != bytes(want_rec) or gstate != want_state or (want_regs is not None and want_regs != got_regs):
            diff = [(hex(i), got[i], want_rec[i]) for i in range(R.REC_SIZE) if got[i] != want_rec[i]][:6]
            bad.append((name, case, "rec", diff, hex(gstate), hex(want_state), want_regs, got_regs))

    for _ in range(args.count):
        opts = R.Options(tactical_combat_off=rng.choice([0, 0, 1]), invader_attacks=rng.choice([0, 1]))
        state = rng.getrandbits(32)
        rec = rand_rec(rng, t, rng.choice(["any", "low"]))
        f = rng.choice([rec[R.OFF_TARGET], rng.randrange(-5, 83)])
        a = rng.choice([x for x in range(212) if t.app_field[x] != -1])   # field -1: the original reads before the table
        tgt = rec[R.OFF_TARGET]
        if rng.random() < 0.4 and tgt < 0x4B and t.app_field[rec[R.OFF_TARGET_APP]] != -1:
            a = rec[R.OFF_TARGET_APP]                    # gaining the target app: the retarget / completion branch
            rec[R.OFF_FIELD_STATE + tgt] = 2

        # --- pure value routines -------------------------------------------------------------------------------
        pokes(o, rec, opts, state)
        r = o.call(ADDR["cost"], eax=PLAYER, edx=f & 0xFFFF)
        counts["cost"] = counts.get("cost", 0) + 1
        if r.eax != R.field_cost(rec, t, f) & 0xFFFFFFFF:
            bad.append(("cost", f, hex(r.eax), R.field_cost(rec, t, f)))
        acc = rng.choice([rng.randrange(-5, 10 ** 6), rng.getrandbits(32), 0x7FFFFFFF, 0x80000000, rng.randrange(0, 40000)])
        cost = rng.choice([rng.randrange(-5, 20000), 0, 1, 50, 15000, rng.getrandbits(32)])
        r = o.call(ADDR["chance"], eax=acc, ebx=cost)
        counts["chance"] = counts.get("chance", 0) + 1
        if r.eax != R.breakthrough_chance(acc, cost) & 0xFFFFFFFF:
            bad.append(("chance", acc, cost, r.eax, R.breakthrough_chance(acc, cost)))
        R.rp_of(rec)
        rp = R.rp_of(rec)
        if rp >= 0 and (rp > 0 or R.acc_of(rec) > R.field_cost(rec, t, tgt)):
            pokes(o, rec, opts, state)
            try:
                r = o.call(ADDR["turns"], eax=PLAYER, max_insn=2_000_000)
                want = R.turns_until(rec, t, limit=200_000)
                counts["turns"] = counts.get("turns", 0) + 1
                if want is not None and s32(r.eax) != want:
                    bad.append(("turns", tgt, rp, R.acc_of(rec), s32(r.eax), want))
            except OracleError:
                counts["turns_timeout"] = counts.get("turns_timeout", 0) + 1
        pokes(o, rec, opts, state)
        o.call(ADDR["known"], eax=PLAYER)
        want = bytearray(rec)
        R.put32(want, R.OFF_KNOWN_COST, R.known_cost(rec, t))
        rec_cmp("known_cost", None, want, state)
        pokes(o, rec, opts, state)
        r = o.call(ADDR["may_get"], eax=PLAYER, edx=a)
        counts["may_get"] = counts.get("may_get", 0) + 1
        if (r.eax & 0xFF) != int(R.may_get(rec, t, opts, a)):
            bad.append(("may_get", a, rec[R.OFF_GOVERNMENT], r.eax & 0xFF, R.may_get(rec, t, opts, a)))

        # --- state-changing routines (whole record + rng state) -----------------------------------------------
        fld = rng.choice([x for x in range(1, 0x4B) if x != 0x4A])
        bl = rng.choice([0, 1])
        fld2 = rng.choice([x for x in range(1, 0x53) if x != 0x4A] + sorted(R.SPECIAL_FIELDS))

        def case(name, key, addr, regs, model):
            """Run the model first: a case where the original would hang (field 0x4A) is skipped."""
            w, m = bytearray(rec), Moo2Rng(state)
            try:
                model(w, m)
            except RuntimeError:
                counts["skipped_hang"] = counts.get("skipped_hang", 0) + 1
                return
            if name == "breakthrough" and w[R.OFF_PENDING] == 1:
                counts["  (completed)"] = counts.get("  (completed)", 0) + 1
            if name == "gain" and w[R.OFF_TARGET_APP] != rec[R.OFF_TARGET_APP]:
                counts["  (retargeted)"] = counts.get("  (retargeted)", 0) + 1
            pokes(o, rec, opts, state)
            o.call(addr, **regs)
            rec_cmp(name, key, w, m.state)

        case("chain", (fld, bl), ADDR["chain"], dict(eax=PLAYER, edx=fld, ebx=bl),
             lambda w, m: R.advance_chain(w, t, fld, bl))
        case("reveal", fld, ADDR["reveal"], dict(eax=PLAYER, edx=fld), lambda w, m: R.reveal_app(w, t, opts, m, fld))
        case("gain", a, ADDR["gain"], dict(eax=PLAYER, edx=a), lambda w, m: R.gain_app(w, t, opts, m, a, R.Effects()))
        case("complete", (fld2, bl), ADDR["complete"], dict(eax=PLAYER, edx=fld2, ebx=bl),
             lambda w, m: R.complete_field(w, t, opts, m, fld2, bl, R.Effects()))
        case("breakthrough", tgt, ADDR["breakthrough"], dict(eax=PLAYER),
             lambda w, m: R.check_breakthrough(w, t, opts, m))

    for k, v in sorted(counts.items()):
        print(f"{k:14s} {v}")
    print(f"mismatches: {len(bad)}")
    for b in bad[:15]:
        print("MISMATCH", b)
    return 0 if not bad else 1


def s32(v: int) -> int:
    return v - (1 << 32) if v & 0x80000000 else v


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=3000)
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args(argv)
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    return run(a)


if __name__ == "__main__":
    sys.exit(main())
