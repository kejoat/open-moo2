r"""Routine check of the AI colony planner (#122): the original's routines against `ai_colonies.py`.

    local\tools\oracle-venv\Scripts\python.exe -I original\tools\oracle\check_ai_colonies.py [SAVE.GAM ...]
        [--only qsort,compare,jobs] [-n 300] [--seed 1] [--exe PATH] [--control] [-v]

Checks: `qsort` (the original's library sort, record sizes 4 and 13, many ties, against `wc_qsort`: the whole
permutation must be equal), `compare` (the five pop comparators on random pops of random colonies), `jobs` (the job
assignment of one AI empire, routine for routine: whole colony, player and entry tables must be equal afterwards).
Exit code 0 only if every case matches; `--control` plants a model error per check, which must then fail.
"""
from __future__ import annotations

import argparse
import random
import struct
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
import ai_colonies as A  # noqa: E402
import economy as E  # noqa: E402
from oracle.check_economy import BASE_CACHES, diff_table, mutate  # noqa: E402
from oracle.check_rnd import default_exe  # noqa: E402
from oracle.emu import Oracle, OracleError  # noqa: E402
from oracle.save_state import SaveState  # noqa: E402

QSORT = 0x133EF4
SORT_COLONIES = 0xD5761
CMP_FIXED, CMP_FI, CMP_RI, CMP_FRI, CMP_FIR = 0xD5FA9, 0xD614D, 0xD6315, 0xD63A6, 0xD68CB
FN_COLLECT, FN_GIVEN_TAX = 0xD5795, 0xD6E1D
EMPIRE_BUILDING, COLONY_BUILDING, FRAME_UPDATE = 0xD10EE, 0xD2754, 0x129A00
G_I_AI, G_P_AI, G_OUR, G_N_UN, G_N_ALL, G_N_BLOCK, G_OUR_BLOCK, G_OUR_UN = (
    0x1A2234, 0x1A221C, 0x1A222C, 0x1A2236, 0x1A2238, 0x1A223A, 0x1A2220, 0x1A2230)
G_SORT_COLONY, G_SORT_ENTRY = 0x1A2224, 0x1A2228
RNG_STATE = 0x1B1E34
PLAYER_PTR = 0x18FF98
# segment register pushes / pops of the library routines (qsort and its helpers); Unicorn's flat model mishandles
# them (the stack becomes 16-bit), and the flat model needs none: they become NOPs in the emulator's memory only
SEGMENT_OPS = ((0x133E76, 3), (0x133E9A, 1), (0x133E9E, 1), (0x133E9F, 2), (0x133EA1, 2), (0x133EEC, 2),
               (0x133EEE, 2), (0x133EF0, 1), (0x133EF6, 1), (0x133EF7, 2), (0x133EF9, 2), (0x13423A, 3),
               (0x13425E, 1), (0x134282, 3), (0x1342A6, 1))


def patch_segment_ops(o: Oracle) -> None:
    for addr, n in SEGMENT_OPS:
        o.write(addr, b"\x90" * n)


def qsort_cases(o: Oracle, rng: random.Random, n_cases: int, control: bool) -> list[str]:
    """The original's qsort on arrays with many equal keys against the port; the stub compares the low 3 bits of the
    first byte of each record, the other bytes tag the records so the whole permutation is compared."""
    stub = o.alloc(64)
    # movzx eax,[eax]; movzx edx,[edx]; and eax,7; and edx,7; sub eax,edx; ret
    o.write(stub, bytes.fromhex("0fb600" "0fb612" "83e007" "83e207" "29d0" "c3"))
    buf = o.alloc(0x4000)
    errs = []
    for k in range(n_cases):
        size = rng.choice((4, 4, 13))
        n = rng.choice((0, 1, 2, 3, 5, 8, 15, 16, 17, 25, 29, 30, 31, 42, 43, 44, 60, 100, 250))
        n = min(n, 0x4000 // size)
        recs = [bytes([rng.randrange(rng.choice((2, 3, 8, 256))), i & 0xFF, i >> 8] + [rng.randrange(256) for _ in range(size - 3)])
                for i in range(n)]
        off = rng.choice((0, 0, 1, 2, 3))             # the array's address modulo 4
        o.write(buf + off, b"".join(recs))
        o.call(QSORT, eax=buf + off, edx=n, ebx=size, ecx=stub, max_insn=2_000_000)
        got = [o.read(buf + off + i * size, size) for i in range(n)]
        items = list(recs)
        A.wc_qsort(items, lambda a, b: (a[0] & 7) - (b[0] & 7), 4 if control else size, off == 0)
        if got != items:
            errs.append(f"qsort case {k} size {size} n {n}: first difference at "
                        f"{next(i for i in range(n) if got[i] != items[i])}")
    return errs


def prepare(o: Oracle, st: SaveState, save: bytes, run_step: bool = True) -> "E.Game":
    """Load a save into the emulator and the model and run the colony step of every colony on both."""
    st.load(save)
    for a in BASE_CACHES:
        o.w32(a, 0)
    g = E.Game.from_save(save)
    if run_step:
        for c in E.live_colonies(g):
            o.call(0xE1D59, eax=st.addr("colony", c))
            E.colony_pass(g, c)
    return g


def compare_cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool) -> list[str]:
    """The five pop comparators on random pop words of random colonies."""
    scratch = o.alloc(0x1000)
    entry = scratch + 0x100
    errs = []
    cmps = ((CMP_FIXED, "fixed"), (CMP_FI, "fi"), (CMP_RI, "ri"), (CMP_FRI, "fri"), (CMP_FIR, "fir"))
    for k in range(n_cases):
        save = mutate(base, rng)
        g = prepare(o, st, save)
        live = [c for c in E.live_colonies(g)]
        if not live:
            continue
        ai = A.Ai(g, 0)
        for _ in range(40):
            c = rng.choice(live)
            e = A.Entry(c)
            e.poll = rng.choice((0, 1, 5, 30, 255))
            o.write(entry, bytes([c]) + bytes(12))
            o.w8(entry + 7, e.poll)
            o.w32(G_SORT_COLONY, st.addr("colony", c))
            o.w32(G_SORT_ENTRY, entry)
            ai.sort_colony, ai.sort_entry = c, e
            words = []
            for _ in range(2):
                w = rng.getrandbits(32) & 0x7FF | (rng.choice(g.pops(c)) if g.pops(c) and rng.random() < 0.5 else 0)
                w = (w & ~0xF) | rng.choice((g.colonies.u8(c, 0), 0, 1, 2, 3, 8, 9, rng.randrange(8)))
                words.append(w)
            o.w32(scratch, words[0])
            o.w32(scratch + 4, words[1])
            for addr, name in cmps:
                got = o.call(addr, eax=scratch, edx=scratch + 4).eax
                got = got - (1 << 32) if got & 0x80000000 else got
                want = getattr(ai, "cmp_" + name)(words[0], words[1])
                if control and name == "fri":
                    want += 1
                if got != want:
                    errs.append(f"compare {name} case {k} colony {c} words {words[0]:#x} {words[1]:#x}: orig {got} model {want}")
    return errs


def entries_bytes(entries) -> bytes:
    out = bytearray()
    for e in entries:
        out += struct.pack("<BBBBBBBBhhB", e.c, e.farm_fixed, e.work_fixed, e.fixed, e.first, e.end, e.limit, e.poll,
                           e.hi, e.lo, e.flag)
        out += b"\0\0"[:0]
    return bytes(out)


def mutate_ai(save: bytes, rng: random.Random) -> bytes:
    """`mutate` plus the inputs the planner reads: personality, the research fallback flag, empty pop jobs."""
    b = bytearray(mutate(save, rng))
    g = E.Game.from_save(bytes(b))
    for p in range(g.num_players):
        po = E.PLAYER_OFF + p * E.PLAYER_SIZE
        b[po + E.P_KIND] = rng.choice((0, 1, 2, 3, 3, 4, 4, 5, 100))
        b[po + 0x59D] = rng.random() < 0.3
        struct.pack_into("<h", b, po + 0x36, rng.choice((0, 3, 10, 40, 200)))
    return bytes(b)


def jobs_cases(o: Oracle, st: SaveState, base: bytes, rng: random.Random, n_cases: int, control: bool,
               verbose: bool) -> list[str]:
    """The whole job assignment of one empire (collection, blockaded / unblockaded colonies, research / industry
    balance, building choice stubbed out, sanity check, farmers), original against model: whole colony and player
    tables, the generator state and the working entries must be equal."""
    buf = o.alloc(0x2000)
    o.replace(0xFE8BE, lambda oo, r: None)                    # screen update
    o.replace(0x1399FF, lambda oo, r: oo.write(r["eax"], oo.read(r["edx"], r["ebx"])))   # memmove (segment loads)
    o.replace(EMPIRE_BUILDING, lambda oo, r: None, 0)         # building choices: not part of this check
    o.replace(COLONY_BUILDING, lambda oo, r: None, 0)
    errs = []
    for k in range(n_cases + 1):
        save = base if k == 0 else mutate_ai(base, rng)
        g = prepare(o, st, save, run_step=False)
        o.call(0xE2B31, max_insn=80_000_000)
        E.all_colony_calculations(g)
        owners = sorted({g.colonies.i8(c, 0) for c in E.live_colonies(g)})
        if not owners:
            continue
        p = rng.choice(owners)
        seed = rng.getrandbits(32)
        o.w32(RNG_STATE, seed)
        g.rng.state = seed
        o.w16(G_I_AI, p)
        o.w32(G_P_AI, st.addr("player", p))
        o.w32(G_OUR, buf)
        o.write(buf, bytes(0x2000))
        o.call(FN_COLLECT)
        o.call(FN_GIVEN_TAX, max_insn=400_000_000)
        ai = A.Ai(g, p)
        ai.collect()
        if control:
            A.JOB_MASK_CONTROL = True
        ai.jobs()
        n = len(ai.entries)
        got = o.read(buf, 13 * n)
        errs_case = diff_table("colony", E.COLONY_SIZE, st.read_table("colony"), bytes(g.colonies.data))
        errs_case += diff_table("player", E.PLAYER_SIZE, st.read_table("player"), bytes(g.players.data))
        if o.r32(RNG_STATE) != g.rng.state:
            errs_case.append(f"rng state orig {o.r32(RNG_STATE):#x} model {g.rng.state:#x}")
        want = entries_bytes(ai.entries)
        if got != want:
            errs_case.append(f"entries orig {got.hex()} model {want.hex()}")
        if errs_case:
            errs.append(f"jobs case {k} player {p} ({n} colonies): " + "; ".join(errs_case[:4]))
    return errs


def run_checks(a) -> int:
    o = Oracle.from_exe(str(a.exe))
    patch_segment_ops(o)
    rng = random.Random(a.seed)
    only = set(a.only.split(",")) if a.only else {"qsort", "compare", "jobs"}
    bad = 0
    st = None
    saves = [p.read_bytes() for p in a.saves]
    if saves:
        st = SaveState(o, saves[0])       # maps the tables from the heap base: later allocations go behind them
        o._heap = st.nebula + 0x10000
    if "qsort" in only:
        errs = qsort_cases(o, rng, a.n * 10, a.control)
        print(f"qsort: {a.n * 10} cases, {len(errs)} mismatching")
        for e in errs[:5]:
            print("   ", e)
        bad += bool(errs)
    if "compare" in only:
        errs = []
        for sv in saves:
            errs += compare_cases(o, st, sv, rng, a.n, a.control)
        print(f"compare: {a.n * len(saves)} saves variations x 40 pairs x 5 comparators, {len(errs)} mismatching")
        for e in errs[:8]:
            print("   ", e)
        bad += bool(errs)
    if "jobs" in only:
        errs = []
        for sv in saves:
            errs += jobs_cases(o, st, sv, rng, a.n, a.control, a.verbose)
        print(f"jobs: {(a.n + 1) * len(saves)} cases, {len(errs)} mismatching")
        for e in errs[:8]:
            print("   ", e[:400])
        bad += bool(errs)
    return 1 if bad else 0


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("saves", nargs="*", type=Path)
    ap.add_argument("--exe", type=Path, default=default_exe())
    ap.add_argument("--only", default="")
    ap.add_argument("-n", type=int, default=300)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--control", action="store_true")
    ap.add_argument("-v", "--verbose", action="store_true")
    return run_checks(ap.parse_args(argv))


if __name__ == "__main__":
    sys.exit(main())
