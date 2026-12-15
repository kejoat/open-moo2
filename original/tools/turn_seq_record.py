#!/usr/bin/env python3
"""Records the random draws and step markers of real turns of the original 1.31 (issue #134, docs/re/turn-sequence.md).

Builds on the RNG hook of docs/re/rng.md and the turn harness (original/tools/turncmp/session.py, instance ids 3-5
only). Besides every rnd(n) call (n, caller, state after) it records a MARKER for every direct call instruction inside
the end-of-turn routine and inside the routines of the first call level that draw random numbers or are labelled
(sites come from a call-site export of Ghidra, `original/tools/ghidra/CallSites.java`). The marker stub is placed
over the 5-byte CALL, saves the registers, appends (marker, EAX at the call, rng state) to the ring and jumps to the
real target, so the call returns to the original place.

  turn_seq_record.py record ID SAVE.GAM TAG [--turns N] [--depth D] --sites sites.csv --funcs cg.csv
  -> local/tmp/turn-sequence/rec/TAG-tK.txt  one line per event:
       R <n> <caller> <state_after>      rnd(n); caller = return address inside the calling routine (hex, Ghidra VA)
       S <seed>                          srand
       M <site> <eax>                    the call instruction at <site> is about to run, EAX = first argument
       H stardate <x10> mode <m> rng <state> players <ptr> <count> ...   first line: table pointers and counts before the turn
Everything is hex; no game data, only addresses and random values. Needs the owner's install and the headless runner
(runs on the owner's PC only). Memory layout (DOSBox linear, checked zero before use): stubs 0x60000.., ring 0xC00000.
"""
from __future__ import annotations

import argparse
import csv
import struct
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'turncmp'))
import turncmp as T  # noqa: E402
import session as S  # noqa: E402

CODE_DELTA = 0x224000          # Ghidra VA -> DOSBox linear (code), docs/re/rng.md
DATA_DELTA = 0x21E000          # Ghidra VA -> DOSBox linear (data)
# table pointers and counts (Ghidra data VA, width): used to turn marker arguments into record numbers
TABLES = (('players', 0x18FF98, 0x191998), ('colonies', 0x18AB18, 0x191996), ('ships', 0x18FF9C, 0x191994),
          ('stars', 0x18B06C, 0x19199A), ('planets', 0x18B0D4, None), ('leaders', 0x18B0DC, None))
STARDATE_VA, MODE_VA = 0x18AFD8, 0x191F3A
STATE = 0x3CFE34
RND_END, SRAND_MID = 0x124814, 0x12483E
RING = 0x70000
CAP = (0x9F000 - (RING + 0x10)) // 12
STUB, STUB2, MSTUB = 0x60000, 0x60400, 0x61000
MSTUB_END = RING
RND_VA = 0x1247A0
NOISE = {0xFE8BE, RND_VA}
MARK = 0xEE000000


def u32(x: int) -> bytes:
    return struct.pack('<I', x & 0xFFFFFFFF)


def jmp(src: int, dst: int) -> bytes:
    return b'\xe9' + struct.pack('<i', dst - (src + 5))


def rec_block(first: bytes, second: bytes) -> bytes:
    """push ebx/ecx/edx; if count < CAP: ecx = entry address, fill with `first` (sets [ecx]) and `second`; pop."""
    body = bytes.fromhex('8D0C5B' '8D0C8D') + u32(RING + 0x10) + first + bytes.fromhex('8B15') + u32(STATE) \
        + bytes.fromhex('895108') + second + bytes.fromhex('43' '891D') + u32(RING)
    return (bytes.fromhex('535152' '8B1D') + u32(RING) + bytes.fromhex('81FB') + u32(CAP) + b'\x73' + bytes([len(body)])
            + body + bytes.fromhex('5A595B'))


def select_sites(sites_csv: Path, cg_csv: Path, depth: int) -> list[tuple[int, int]]:
    """(site, target) pairs: all calls of the end-of-turn routine, plus (depth 2) the calls inside the routines it
    calls that draw random numbers (directly or below) or that this project has a label for."""
    labels = {int(r['address'], 16) for r in csv.DictReader(open(Path(__file__).resolve().parents[2] / 'docs' / 're'
                                                                 / 'labels.csv', encoding='utf8'))}
    cg: dict[int, list[int]] = {}
    for line in open(cg_csv):
        a, _, _, c = line.rstrip('\n').split(',')
        cg[int(a, 16)] = [int(x.split('x')[0], 16) for x in c.split()]
    memo: dict[int, bool] = {}

    def draws(a: int, seen=()) -> bool:
        if a in memo:
            return memo[a]
        if a not in cg or a in seen:
            return False
        r = RND_VA in cg[a] or any(draws(t, seen + (a,)) for t in cg[a] if t not in NOISE)
        memo[a] = r
        return r

    keep = {0x136B3}
    if depth >= 2:
        keep |= {t for t in cg[0x136B3] if t not in NOISE and t in cg and (draws(t) or t in labels)}
    out = []
    for line in open(sites_csv):
        site, target, fn = (int(x, 16) for x in line.strip().split(','))
        if fn in keep and target not in NOISE:
            out.append((site, target))
    return sorted(set(out))


def install(i: T.Instance, sites: list[tuple[int, int]]) -> int:
    if any(i.mem(RING, 0x1000)) or any(i.mem(STUB, 0x800)) or any(i.mem(MSTUB, 0xF000)):
        raise SystemExit('ring/stub area not zero (hook already installed?)')
    site, site2 = RND_END + CODE_DELTA, SRAND_MID + CODE_DELTA
    assert i.mem(site, 5) == bytes.fromhex('8b45fc89ec'), i.mem(site, 5).hex()
    assert i.mem(site2, 7) == bytes.fromhex('a334fe3c0089ec'), i.mem(site2, 7).hex()
    # rnd: n = [ebp-0x14], caller = [ebp+0x18]
    c = rec_block(bytes.fromhex('8B45EC' '8901' '8B5518' '895104'), b'') + bytes.fromhex('8B45FC89EC')
    c += jmp(STUB + len(c), site + 5)
    c2 = bytes.fromhex('A3') + u32(STATE) + b'\x50'
    c2 += rec_block(bytes.fromhex('31C0' '8901' '8B5518' '895104'), b'') + bytes.fromhex('58' '89EC')
    c2 += jmp(STUB2 + len(c2), site2 + 7)
    i.put(STUB, c)
    i.put(STUB2, c2)
    # marker stubs: one per call site
    blob, patches, at = bytearray(), [], MSTUB
    for s, t in sites:
        lin = s + CODE_DELTA
        b = i.mem(lin, 5)
        if b[0] != 0xE8 or lin + 5 + struct.unpack('<i', b[1:])[0] != t + CODE_DELTA:
            print(f'skip site {s:x}: bytes {b.hex()} are no call to {t:x}')
            continue
        stub = rec_block(b'\xc7\x01' + u32(MARK | s), bytes.fromhex('894104'))
        stub += jmp(at + len(stub), t + CODE_DELTA)
        patches.append((lin, b'\xe8' + struct.pack('<i', at - (lin + 5))))
        blob += stub
        at += len(stub)
    if at > MSTUB_END:
        raise SystemExit(f'marker stubs too large: {at - MSTUB:#x} bytes')
    i.put(RING, b'\0' * 16)
    i.put(MSTUB, bytes(blob))
    i.put(STUB, c)
    i.put(STUB2, c2)
    for lin, code in patches:
        i.put(lin, code)
    i.put(site, jmp(site, STUB))
    i.put(site2, jmp(site2, STUB2) + b'\x90\x90')
    return len(patches)


def read_ring(i: T.Instance) -> list[tuple[int, int, int]]:
    n = min(struct.unpack('<I', i.mem(RING, 4))[0], CAP)
    raw = b''
    for off in range(0, n * 12, 0x8000):
        raw += i.mem(RING + 0x10 + off, min(0x8000, n * 12 - off))
    return [struct.unpack_from('<III', raw, 12 * k) for k in range(n)]


def clear_ring(i: T.Instance) -> None:
    i.put(RING, b'\0\0\0\0')


def header(i: T.Instance) -> str:
    """One `H` line: stardate x 10, game mode, and per table pointer (flat address) and record count."""
    def rd(va: int, n: int) -> int:
        return int.from_bytes(i.mem(va + DATA_DELTA, n), 'little')
    out = [f'H stardate {rd(STARDATE_VA, 4)} mode {rd(MODE_VA, 1)} rng {rd(0x1B1E34, 4):08x}']
    for name, ptr, cnt in TABLES:
        out.append(f'{name} {rd(ptr, 4):x} {rd(cnt, 2) if cnt else 0}')
    return ' '.join(out)


def write_events(path: Path, ev: list[tuple[int, int, int]], head: str = '') -> None:
    with open(path, 'w', newline='\n') as f:
        if head:
            f.write(head + '\n')
        for n, caller, st in ev:
            if n & 0xFF000000 == MARK:
                f.write(f'M {n & 0xFFFFFF:x} {caller:x}\n')
            elif n == 0:
                f.write(f'S {st:08x}\n')
            else:
                f.write(f'R {n} {caller - CODE_DELTA:x} {st:08x}\n')


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('cmd', choices=['record'])
    ap.add_argument('id', type=int)
    ap.add_argument('save')
    ap.add_argument('tag')
    ap.add_argument('--turns', type=int, default=1)
    ap.add_argument('--depth', type=int, default=2)
    ap.add_argument('--sites', required=True)
    ap.add_argument('--funcs', required=True, help='call graph csv (CallGraph.java)')
    ap.add_argument('--seed', type=lambda s: int(s, 0), help='pin the RNG state before the first turn')
    ap.add_argument('--out', default=str(T.REPO / 'local' / 'tmp' / 'turn-sequence' / 'rec'))
    a = ap.parse_args()
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    i = S.load(a.id, Path(a.save))
    try:
        sites = select_sites(Path(a.sites), Path(a.funcs), a.depth)
        print(f'{install(i, sites)} marker stubs of {len(sites)} sites installed')
        i.hl('mouse', '--id', a.id, 300, 300, 'move')
        if a.seed is not None:
            i.put(T.RNG_ADDR, u32(a.seed))
        for k in range(1, a.turns + 1):
            clear_ring(i)
            start = i.rng()
            head = header(i)
            stuck = False
            try:
                S.end_turn(i)
            except T.HarnessError as e:     # a dialog after the turn change: the draws of the turn are in the ring
                print(f'turn {k}: {e} (recording what the ring holds)')
                stuck = True
            time.sleep(2)
            ev = read_ring(i)
            write_events(out / f'{a.tag}-t{k}.txt', ev, head)
            print(f'turn {k}: {len(ev)} events, start state {start:08x}, end state {i.rng():08x}')
            if stuck:
                break
    finally:
        i.stop()
    return 0


if __name__ == '__main__':
    sys.exit(main())
