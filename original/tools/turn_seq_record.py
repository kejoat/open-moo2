#!/usr/bin/env python3
# SPDX-License-Identifier: AGPL-3.0-only
# SPDX-FileCopyrightText: 2026 kejo.at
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
import os
import struct
import sys
import threading
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent / 'turncmp'))
import turncmp as T  # noqa: E402
import session as S  # noqa: E402

CODE_DELTA = 0x224000          # Ghidra VA -> DOSBox linear (code), docs/re/rng.md
# Other builds (issue #152): the 1.40b23 data object lies 0x8000 higher (code addresses are the 1.31 ones); set
# MOO2_DATA_SHIFT=0x8000 MOO2_RNG_ADDR=0x3D7E34 MOO2_INSTALL=1.40b23-en. The rng state address must match `rng_state`.
DATA_SHIFT = int(os.environ.get('MOO2_DATA_SHIFT', '0'), 0)
BUILD = os.environ.get('MOO2_BUILD', '')       # '150': the community 1.50 loader (own rnd in the extension, see install)
DATA_DELTA = 0x21E000 + DATA_SHIFT   # Ghidra VA (1.31 numbering) -> DOSBox linear (data)
# table pointers and counts (Ghidra data VA, width): used to turn marker arguments into record numbers
TABLES = (('players', 0x18FF98, 0x191998), ('colonies', 0x18AB18, 0x191996), ('ships', 0x18FF9C, 0x191994),
          ('stars', 0x18B06C, 0x19199A), ('planets', 0x18B0D4, None), ('leaders', 0x18B0DC, None))
STARDATE_VA, MODE_VA = 0x18AFD8, 0x191F3A
STATE = 0x3CFE34 + DATA_SHIFT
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
    """push ebx/ecx/edx; ecx = entry address of slot [RING] (entries wrap at CAP), fill it with `first` (sets [ecx])
    and `second`; the slot index wraps, the total counter at RING+4 only grows (poller: drain() below); pop."""
    body = bytes.fromhex('8D0C5B' '8D0C8D') + u32(RING + 0x10) + first + bytes.fromhex('8B15') + u32(STATE) \
        + bytes.fromhex('895108') + second + bytes.fromhex('43' '81FB') + u32(CAP) + bytes.fromhex('7202' '31DB') \
        + bytes.fromhex('891D') + u32(RING) + bytes.fromhex('FF05') + u32(RING + 4)
    return bytes.fromhex('535152' '8B1D') + u32(RING) + body + bytes.fromhex('5A595B')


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
        """Whether the routine or one it calls draws random numbers."""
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


def live_turn_sites(i: T.Instance, sites_csv: Path) -> list[tuple[int, int]]:
    """(site, target) of the end-of-turn routine's calls as they are in memory now: the call instruction addresses come
    from the call-site export (1.40b23), the targets are read live (1.50 reorders the calls and adds two calls into its
    extension, so the targets differ from the export)."""
    out = []
    for line in open(sites_csv):
        site, _, fn = (int(x, 16) for x in line.strip().split(','))
        if fn == 0x136B3:
            b = i.mem(site + CODE_DELTA, 5)
            if b[0] == 0xE8:
                out.append((site, site + 5 + struct.unpack('<i', b[1:])[0]))
    return sorted(set(out))


def find_rnd_150(i: T.Instance) -> int:
    """Linear address of the 5 bytes `xor edx,edx; div ecx; inc eax` that end the extension's own rnd (1.50 replaces the
    original rnd by a jump into it; same state variable, the same stream). At that point EBX = n."""
    pat = bytes.fromhex('a3') + u32(STATE) + bytes.fromhex('31d2f7f1405b5ec3')
    for base in range(0x440000, 0x470000, 0x8000):
        k = i.mem(base, 0x8000).find(pat)
        if k >= 0:
            return base + k + 5
    raise SystemExit('rnd of the 1.50 extension not found')


def install(i: T.Instance, sites: list[tuple[int, int]]) -> int:
    """Writes the stubs and patches the call sites of the running game."""
    if BUILD == '150':
        return install_150(i, sites)
    if any(i.mem(RING, 0x1000)) or any(i.mem(STUB, 0x800)) or any(i.mem(MSTUB, 0xF000)):
        raise SystemExit('ring/stub area not zero (hook already installed?)')
    site, site2 = RND_END + CODE_DELTA, SRAND_MID + CODE_DELTA
    assert i.mem(site, 5) == bytes.fromhex('8b45fc89ec'), i.mem(site, 5).hex()
    assert i.mem(site2, 7) == b'\xa3' + u32(STATE) + bytes.fromhex('89ec'), i.mem(site2, 7).hex()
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


def install_150(i: T.Instance, sites: list[tuple[int, int]]) -> int:
    """Same ring and marker stubs as install(); the rnd hook goes into the extension's rnd (find_rnd_150); no srand hook
    (the stream is only seeded by the load, the chain check shows a reseed as a broken chain)."""
    if any(i.mem(RING, 0x1000)) or any(i.mem(STUB, 0x800)) or any(i.mem(MSTUB, 0xF000)):
        raise SystemExit('ring/stub area not zero (hook already installed?)')
    site = find_rnd_150(i)
    orig = i.mem(site, 5)
    assert orig == bytes.fromhex('31d2f7f140'), orig.hex()
    # at the hook EBX = n x q and ECX = q (the rejection limit), so n = EBX / ECX; both were pushed by rec_block (+0xC, +8
    # after the extra push of EAX). The game's caller is the return address under the extension's thunk ([esp+0x24]).
    first = bytes.fromhex('50' '8B44240C' '31D2' 'F7742408' '8901' '8B542424' '895104' '58')
    c = rec_block(first, b'') + orig
    c += jmp(STUB + len(c), site + 5)
    i.put(STUB, c)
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
    for lin, code in patches:
        i.put(lin, code)
    i.put(site, jmp(site, STUB))
    return len(patches)


class Drain:
    """Reads the ring while the game runs: events are copied out by sequence number (total counter at RING+4), the ring
    wraps at CAP entries, so a turn of any length fits as long as it is polled before CAP new entries pile up."""

    def __init__(self, i: T.Instance):
        """Reads the event ring of the running game in the background."""
        self.i, self.seq, self.ev, self.lost = i, 0, [], 0
        self.lock, self.stop = threading.Lock(), threading.Event()

    def total(self) -> int:
        return struct.unpack('<I', self.i.mem(RING + 4, 4))[0]

    def poll(self) -> int:
        """Fetches the new events, under the lock."""
        with self.lock:
            return self._poll()

    def run(self) -> None:
        """Background loop: the harness calls (clicks, screenshots) block for seconds while the game runs on."""
        while not self.stop.is_set():
            try:
                self.poll()
            except OSError:
                pass
            time.sleep(0.05)

    def _poll(self) -> int:
        """Copies what the ring got since the last poll and counts what was lost."""
        tot = self.total()
        if tot <= self.seq:
            return 0
        first = self.seq
        if tot - first > CAP:               # more than a ring behind: the oldest entries are gone
            self.lost += tot - first - CAP
            first = tot - CAP
        raw, s0 = [], first
        while s0 < tot:                     # chunks, never across the wrap point
            n = min(0x2000, tot - s0, CAP - s0 % CAP)
            raw.append((s0, self.i.mem(RING + 0x10 + (s0 % CAP) * 12, n * 12)))
            s0 += n
        safe_from = max(first, self.total() - CAP)      # entries written while reading may have overwritten the oldest
        for s0, blob in raw:
            for k in range(len(blob) // 12):
                if s0 + k >= safe_from:
                    self.ev.append(struct.unpack_from('<III', blob, 12 * k))
                else:
                    self.lost += 1
        self.seq = tot
        return tot - first

    def reset(self) -> None:
        """Empties the record ring."""
        with self.lock:
            self.i.put(RING, b'\0' * 8)
            self.seq, self.ev, self.lost = 0, [], 0


def header(i: T.Instance) -> str:
    """One `H` line: stardate x 10, game mode, and per table pointer (flat address) and record count."""
    def rd(va: int, n: int) -> int:
        return int.from_bytes(i.mem(va + DATA_DELTA, n), 'little')
    out = [f'H stardate {rd(STARDATE_VA, 4)} mode {rd(MODE_VA, 1)} rng {rd(0x1B1E34, 4):08x}']
    for name, ptr, cnt in TABLES:
        out.append(f'{name} {rd(ptr, 4):x} {rd(cnt, 2) if cnt else 0}')
    return ' '.join(out)


def contacts(i: T.Instance) -> str:
    """`E contact` line: the 8 contact bytes (player +0x584) of every empire, to see which first contacts a turn made."""
    base = int.from_bytes(i.mem(0x18FF98 + DATA_DELTA, 4), 'little')
    n = int.from_bytes(i.mem(0x191998 + DATA_DELTA, 2), 'little')
    return 'E contact ' + ' '.join(i.mem(base + k * 0xEA9 + 0x584, 8).hex() for k in range(n))


def write_events(path: Path, ev: list[tuple[int, int, int]], head: str = '', tail: str = '') -> None:
    """Writes the events as text lines."""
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
        if tail:
            f.write(tail + '\n')


def play_turn(i: T.Instance, dr: Drain, actions: list[str], timeout: float = 150) -> bool:
    """Clicks TURN, then runs the scripted answers for the dialogs while draining the ring. Actions (`;`-separated in
    --do): `wait S`, `quiet S` (until the ring got nothing new for S seconds), `click X Y`, `rclick DX DY` / `rmove DX DY` (relative, no corner slam; for the tactical map), `snap NAME`.
    Returns True when the map shows the next stardate afterwards (the turn is over), False after `timeout` s."""
    w, rgb = i.snap('seq-t0')
    t0, d0 = T.crop_hash(rgb, w, T.TITLE_BOX), T.crop_hash(rgb, w, T.STARDATE_BOX)
    i.click(T.TURN_BUTTON, 0.2)
    i.hl('mouse', '--id', i.id, 300, 440, 'move')
    t_end = time.time() + timeout

    def wait(sec: float, quiet: bool = False) -> None:
        """Waits while the ring keeps being emptied."""
        end, last = time.time() + sec, time.time()
        while time.time() < min(end if not quiet else t_end, t_end):
            if dr.poll():
                last = time.time()
            elif quiet and time.time() - last >= sec:
                return
            time.sleep(0.3)

    for act in actions:
        w_ = act.split()
        if not w_:
            continue
        if w_[0] == 'wait':
            wait(float(w_[1]))
        elif w_[0] == 'quiet':
            wait(float(w_[1]), True)
        elif w_[0] == 'click':
            dr.poll()
            i.click((int(w_[1]), int(w_[2])), 0.2)
            i.hl('mouse', '--id', i.id, 300, 440, 'move')
        elif w_[0] in ('rclick', 'rmove'):
            # relative pointer move (no corner slam, so a tactical map keeps its view): `rclick DX DY` clicks there
            dr.poll()
            i.hl('mouse', '--id', i.id, '--rel', int(w_[1]), int(w_[2]), 'left' if w_[0] == 'rclick' else 'move')
            time.sleep(0.3)
        elif w_[0] == 'snap':
            i.snap(w_[1])
            print(f'  snap {i.capture / (w_[1] + ".png")}')
        else:
            raise SystemExit(f'unknown action {act!r}')
    while time.time() < t_end:
        dr.poll()
        w, rgb = i.snap('seq-t1')
        if T.crop_hash(rgb, w, T.TITLE_BOX) == t0 and T.crop_hash(rgb, w, T.STARDATE_BOX) != d0:
            time.sleep(1.5)
            dr.poll()
            w, r2 = i.snap('seq-t1')
            if T.crop_hash(r2, w, T.STARDATE_BOX) == T.crop_hash(rgb, w, T.STARDATE_BOX):
                return True
        time.sleep(0.5)
    return False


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
    ap.add_argument('--do', default='', help='scripted answers for dialogs of the first turn, see play_turn')
    ap.add_argument('--poke', action='append', default=[], help='ADDR:HEX linear address and bytes written before the turn')
    ap.add_argument('--cap', type=int, help='ring size in entries (default: the whole area; small values test the wrap)')
    ap.add_argument('--timeout', type=float, default=150)
    ap.add_argument('--out', default=str(T.REPO / 'local' / 'tmp' / 'turn-sequence' / 'rec'))
    a = ap.parse_args()
    if a.cap:
        global CAP
        CAP = a.cap
    out = Path(a.out)
    out.mkdir(parents=True, exist_ok=True)
    i = S.load(a.id, Path(a.save))
    dr = None
    try:
        sites = select_sites(Path(a.sites), Path(a.funcs), a.depth)
        if BUILD == '150':      # the routine's own calls come from memory (reordered by the patch)
            sites = [x for x in sites if not 0x136B3 < x[0] < 0x13830] + live_turn_sites(i, Path(a.sites))
        print(f'{install(i, sites)} marker stubs of {len(sites)} sites installed')
        i.hl('mouse', '--id', a.id, 300, 300, 'move')
        if a.seed is not None:
            i.put(T.RNG_ADDR, u32(a.seed))
        for pk in a.poke:
            ad, hx = pk.split(':')
            i.put(int(ad, 0), bytes.fromhex(hx))
        dr = Drain(i)
        threading.Thread(target=dr.run, daemon=True).start()
        for k in range(1, a.turns + 1):
            dr.reset()
            start = i.rng()
            head = header(i)
            before = contacts(i)
            ok = play_turn(i, dr, a.do.split(';') if k == 1 else [], a.timeout)
            if not ok:
                print(f'turn {k}: not finished in {a.timeout:.0f} s (recording what the ring holds)')
            time.sleep(1)
            dr.poll()
            write_events(out / f'{a.tag}-t{k}.txt', dr.ev, head, before.replace('E contact', 'E contact_before') + '\n' + contacts(i))
            print(f'turn {k}: {len(dr.ev)} events (lost {dr.lost}), start state {start:08x}, end state {i.rng():08x}')
            if not ok:
                break
    finally:
        if dr:
            dr.stop.set()
        i.stop()
    return 0


if __name__ == '__main__':
    sys.exit(main())
