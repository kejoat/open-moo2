# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""First routine check: the original's rnd (0x1247A0) against moo2rng.py and the C++ test vectors.

    local\tools\oracle-venv\Scripts\python.exe original\tools\oracle\check_rnd.py [--exe PATH] [-n 20000] [--seed 1]

Each (state, n) pair is poked into the state variable, rnd(n) is called in the emulator and result and new state
are compared with the Python reference. The 12-draw sequences of tests/sim/rng_vectors.hpp are replayed too.
n == 0 is skipped in both lists (the original faults there, see docs/re/rng.md). Exit code 0 only if everything matches.
"""
from __future__ import annotations

import argparse
import logging
import random
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from moo2rng import Moo2Rng  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402

RNG_RND, RNG_STATE = 0x1247A0, 0x1B1E34


def default_exe() -> Path:
    """original/install/1.31-en/ORION2.EXE of this checkout or of a parent checkout (git worktrees live inside it)."""
    for base in HERE.parents:
        p = base / "original" / "install" / "1.31-en" / "ORION2.EXE"
        if p.is_file():
            return p
    return HERE.parents[1] / "install" / "1.31-en" / "ORION2.EXE"


VECTORS = HERE.parents[2] / "tests" / "sim" / "rng_vectors.hpp"
EDGE_N = [0, 1, 2, 3, 7, 8, 100, 255, 256, 829, 1000, 65535, 65536, 0x7FFFFFFF, 0x80000000, 0x80000001,
          0xC0000000, 0xFFFFFFFE, 0xFFFFFFFF] + [1 << k for k in range(32)]
EDGE_STATE = [0, 1, 0x3039, 0x6B1ED3F1, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFE, 0xFFFFFFFF]


def faults_on_zero(o: Oracle) -> bool:
    """n == 0: the original divides before it tests n, so it raises a divide error (#DE) and never returns 1."""
    o.w32(RNG_STATE, 1234)
    try:
        o.call(RNG_RND, eax=0)
    except OracleError as e:
        return "interrupt 0x0" in str(e) and o.r32(RNG_STATE) == 1234
    return False


def rnd_once(o: Oracle, state: int, n: int) -> tuple[int, int]:
    """One draw of the original from a state: value and next state."""
    o.w32(RNG_STATE, state)
    r = o.call(RNG_RND, eax=n)
    return r.eax, o.r32(RNG_STATE)


def check_pairs(o: Oracle, pairs) -> tuple[int, list]:
    """Compares draws for pairs of state and limit."""
    bad = []
    total = 0
    for state, n in pairs:
        if n == 0:
            continue
        ref = Moo2Rng(state)
        want = (ref.rnd(n), ref.state)
        got = rnd_once(o, state, n)
        total += 1
        if got != want:
            bad.append((state, n, got, want))
    return total, bad


def check_vectors(o: Oracle, path: Path) -> tuple[int, int, list]:
    """Replay the C++ vectors: (sequences, draws, mismatches)."""
    text = path.read_text()
    rows = re.findall(r"\{\s*0x([0-9A-F]{8})U,\s*0x([0-9A-F]{8})U,\s*\{([^}]*)\},\s*0x([0-9A-F]{8})U,\s*\d+\s*\}", text)
    bad, draws, seqs = [], 0, 0
    for seed, n, res, after in rows:
        seed, n, after = int(seed, 16), int(n, 16), int(after, 16)
        if n == 0:
            continue
        seqs += 1
        want = [int(x) for x in re.findall(r"\d+", res)]
        o.w32(RNG_STATE, seed)
        got = [o.call(RNG_RND, eax=n).eax for _ in want]
        draws += len(want)
        if got != want or o.r32(RNG_STATE) != after:
            bad.append((seed, n, got, want))
    return seqs, draws, bad


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--exe", default=str(default_exe()))
    ap.add_argument("-n", "--count", type=int, default=20000, help="random (state, n) pairs")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("-v", "--verbose", action="store_true")
    a = ap.parse_args(argv)
    logging.basicConfig(level=logging.DEBUG if a.verbose else logging.WARNING, format="%(levelname)s %(message)s")
    if not Path(a.exe).is_file():
        print(f"EXE not found: {a.exe}", file=sys.stderr)
        return 2
    o = Oracle.from_exe(a.exe)
    rng = random.Random(a.seed)
    pairs = [(s, n) for s in EDGE_STATE for n in EDGE_N]
    pairs += [(rng.getrandbits(32), rng.choice([rng.getrandbits(k) for k in (4, 8, 16, 24, 31, 32)]))
              for _ in range(a.count)]
    total, bad = check_pairs(o, pairs)
    zero = faults_on_zero(o)
    print(f"n == 0: original raises a divide error with the state untouched: {zero} (not compared with the port)")
    print(f"pairs: {total} compared with moo2rng.py, {len(bad)} mismatches")
    seqs, draws, vbad = check_vectors(o, VECTORS) if VECTORS.is_file() else (0, 0, [])
    print(f"C++ vectors: {seqs} sequences / {draws} draws, {len(vbad)} mismatches")
    for b in (bad + vbad)[:10]:
        print("MISMATCH", b)
    return 0 if zero and not bad and not vbad else 1


if __name__ == "__main__":
    sys.exit(main())
