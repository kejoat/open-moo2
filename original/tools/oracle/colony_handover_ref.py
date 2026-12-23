# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
r"""Runs the original's colony hand-over (0xE481F) and colony destruction (0xDCDAC) of the council's bodies on a save in
the routine oracle and writes each result as a test case for the C++ port (issue #207).

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\colony_handover_ref.py OUTDIR SAVE.GAM [...]
        [--cases N] [--seed S]

Per case: OUTDIR/NAME.GAM (the save, with a few bytes of the chosen colony varied), OUTDIR/NAME.after.GAM (the tables and
the generator state as the routine left them) and OUTDIR/NAME.case (text: `op transfer|destroy COLONY OWNER`, the seed
and every draw). The routines run for real with everything they call; the screen stand-ins of battle_search_ref.py cover
the rest. Nothing of the game leaves the machine: the cases hold the player's data and stay under local/.
"""
from __future__ import annotations

import argparse
import logging
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
sys.path.insert(0, str(HERE.parent.parent))
from oracle.battle_search_ref import (F_RANDOM, G_PLAYER_NUM, RNG_STATE, TABLE_FILE_OFF, Runner, s16,  # noqa: E402
                                      write_case as _unused)
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import OracleError  # noqa: E402
from oracle.save_state import TABLES, TAIL, TAIL_START  # noqa: E402

log = logging.getLogger("colony_handover_ref")
F_TRANSFER, F_DESTROY = 0xE481F, 0xDCDAC
REC_COLONY = 0x169


def vary(save: bytes, colony: int, rng: random.Random) -> bytes:
    """A few real states of a colony record: byte +6 (0 = a normal colony), the transfer bytes +0x13F / +0x163."""
    b = bytearray(save)
    off = TABLES["colony"][0] + colony * REC_COLONY
    b[off + 6] = rng.choice((0, 0, 0, 1))
    b[off + 0x13F] = rng.choice((0, 0, 3))
    b[off + 0x163] = rng.choice((0, 0, 1))
    b[off + 0x129] = rng.choice((0, 0, 2))
    return bytes(b)


def run_case(runner: Runner, save: bytes, op: str, colony: int, owner: int, rng: random.Random):
    """One case: lets the original take over or destroy the colony and records before and after."""
    o = runner.o
    runner.st.load(save)
    o.w8(0x191F0D, 0)
    o.w8(0x191F3A, 0)
    o.w32(RNG_STATE, struct.unpack_from("<I", save, 0x257)[0])
    runner.draws, runner.calls, runner.cover = [], [], {}
    runner._stubs(rng, "real", [])
    seed = o.r32(RNG_STATE)
    ptr = runner.st.addr("colony", colony)
    if op == "transfer":
        o.call(F_TRANSFER, eax=ptr, edx=owner, max_insn=500_000_000)
    else:
        o.call(F_DESTROY, eax=ptr, edx=0xFFFFFFFF, max_insn=500_000_000)
    after = bytearray(save)
    for name, off in TABLE_FILE_OFF.items():
        after[off:off + TABLES[name][1] * TABLES[name][2]] = runner.st.read_table(name)
        cnt = TABLES[name][4]
        if cnt:
            after[TABLES[name][5]:TABLES[name][5] + 2] = o.read(cnt, 2)
    off = TAIL_START
    for dest, size in TAIL:
        after[off:off + size] = o.read(runner.st.nebula if dest == "nebula" else dest, size)
        off += size
    after[0x257:0x25B] = struct.pack("<I", o.r32(RNG_STATE))
    return bytes(after), seed, o.r32(RNG_STATE), list(runner.draws), list(runner.calls)


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("out", type=Path)
    ap.add_argument("saves", type=Path, nargs="+")
    ap.add_argument("--exe", type=Path, default=None)
    ap.add_argument("--cases", type=int, default=6, help="cases per save")
    ap.add_argument("--seed", type=int, default=1)
    a = ap.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(message)s")
    exe = a.exe or default_exe()
    a.out.mkdir(parents=True, exist_ok=True)
    rng = random.Random(a.seed)
    for sp in a.saves:
        save = sp.read_bytes()
        n_players = struct.unpack_from("<H", save, TABLES["player"][5])[0]
        n_colonies = struct.unpack_from("<H", save, TABLES["colony"][5])[0]
        co = TABLES["colony"][0]
        live = [c for c in range(n_colonies) if save[co + c * REC_COLONY] < n_players]
        runner = Runner(exe, save)
        for k in range(a.cases):
            colony = rng.choice(live)
            old = save[co + colony * REC_COLONY]
            op = "transfer" if k % 3 != 2 else "destroy"
            owner = rng.choice([p for p in range(n_players) if p != old])
            before = vary(save, colony, rng)
            name = f"{sp.stem}-{a.seed}-{k}"
            try:
                after, seed, end, draws, calls = run_case(runner, before, op, colony, owner, rng)
            except OracleError as e:
                log.warning("%s: the original did not finish: %s", name, e)
                runner = Runner(exe, save)
                continue
            (a.out / f"{name}.GAM").write_bytes(before)
            (a.out / f"{name}.after.GAM").write_bytes(after)
            lines = ["# colony hand-over case (original 0xE481F / 0xDCDAC in the routine oracle; local data, never commit)",
                     f"op {op} {colony} {owner}", f"seed {seed:#010x}", f"end {end:#010x}"]
            lines += [f"draw {n}" for n in draws]
            (a.out / f"{name}.case").write_text("\n".join(lines) + "\n", encoding="ascii")
            log.info("%s: %s colony %d (owner %d -> %d), %d draws, %d calls", name, op, colony, old, owner, len(draws), len(calls))
    return 0


if __name__ == "__main__":
    sys.exit(main())
